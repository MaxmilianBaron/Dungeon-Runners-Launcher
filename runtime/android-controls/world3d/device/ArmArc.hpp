#pragma once
#include "RigidArc.hpp"
#include "StrideArc.hpp"

namespace world3d {
// Keep one well-conditioned reference triangle per pivot in this pose only.
// Repeated submeshes must agree about the pivot. No assumption about equip
// slots, handedness or which character owns a nearby object is necessary.
struct ArmRig {
    enum Id : U { LShoulder,LElbow,LWrist,RShoulder,RElbow,RWrist,Count };
    struct Pin { Vec at; U i,j,k; float span; };
    Pin pin[Count]{};
    U seen=0,ambiguous=0;
    static constexpr U keys[]={
            LegRig::code("Bip01 L UpperArm"),LegRig::code("Bip01 L Forearm"),LegRig::code("Bip01 L Hand"),
            LegRig::code("Bip01 R UpperArm"),LegRig::code("Bip01 R Forearm"),LegRig::code("Bip01 R Hand")};
    static constexpr bool armJoint(U id){
        for(U key:keys)if(key==id)return true;
        return false;
    }
    void observe(Joint::Point point,const Joint& joint,U first){
        for(U j=0;j<Count;j++)if(keys[j]==point.id){
            auto& p=pin[j];
            if((seen&(1u<<j))&&(p.at-point.pos).length2()>.09f)ambiguous|=1u<<j;
            if(joint.side>p.span)p={point.pos,first+joint.i,first+joint.j,first+joint.k,joint.side};
            seen|=1u<<j;
            break;
        }
    }
    bool has(U j)const{return (seen&~ambiguous&(1u<<j))!=0;}
    bool ready()const{
        auto mask=seen&~ambiguous;
        return (mask&6)==6||(mask&48)==48;
    }
};

// The chain is evaluated after removing the shared body turn. Rotate the
// forearm around the measured elbow and then carry its end displacement
// into the wrist and any rigid part mounted at the same point. Every test
// is local to the same tracked body and uses both samples of the pair.
struct ArmArc {
    struct Path {
        RigidArc motion;
        Vec shift{};
        float reach=0;
        bool active=false;
        Vec offset(Vec p,Vec q)const{return shift+motion.mid(p,q);}
        bool follows(Vec p,Vec q)const{
            float distance=(p-motion.p).length2();
            return distance<=reach&&motion.residual(p,q)<.00025f*(1.f+distance);
        }
        template<class Points>
        bool fit(const ArmRig::Pin& end,Vec start,const Points& rows){
            if(std::max({end.i,end.j,end.k})>=rows.size())return false;
            const auto& a=rows[end.i];const auto& b=rows[end.j];const auto& c=rows[end.k];
            motion.p=end.at;motion.q=start;
            if(!motion.a.make(b.relative-a.relative,c.relative-a.relative)||
               !motion.b.make(b.start-a.start,c.start-a.start)||!motion.solve(true))return false;
            reach=324.f;
            return follows(a.relative,a.start)&&follows(b.relative,b.start)&&follows(c.relative,c.start);
        }
        bool carry(Vec p,Vec q,Vec& next){
            float len=(p-motion.p).length2();
            if(!(len>.25f&&len<324.f&&follows(p,q)))return false;
            reach=std::min(324.f,1.8f*len+4.f);
            Vec delta=offset(p,q);
            if(!(delta.length2()<=9.f))return false;
            next=delta;
            active=motion.gain>0||shift.length2()>.0001f;
            return true;
        }
    };
    struct Side {
        Path upper,lower,palm;
        bool ready=false,hasTip=false,hasFrom=false;
        Vec tip{},from{},wrist{};
    };
    Side sides[2]{};
    bool enabled=false;
    template<class Points,class Transform>
    void make(const ArmRig& end,const ArmRig& start,const Points& rows,Transform transform){
        *this=ArmArc{};
        if(!end.ready()||!start.ready())return;
        for(U side=0;side<2;++side){
            U j=3*side;
            auto common=[&](U k){return end.has(k)&&start.has(k);};
            // The other wrist can still rule out an ambiguous grip even if
            // this side has no elbow sample or is completely stationary.
            auto& measured=sides[side];
            measured.hasTip=end.has(j+2);measured.hasFrom=start.has(j+2);
            if(measured.hasTip)measured.tip=end.pin[j+2].at;
            if(measured.hasFrom)measured.from=transform(start.pin[j+2].at);
            if(!common(j+1)||!common(j+2))continue;
            Side test{};
            Vec elbow=transform(start.pin[j+1].at);
            if(!test.lower.fit(end.pin[j+1],elbow,rows))continue;
            if(common(j)&&test.upper.fit(end.pin[j],transform(start.pin[j].at),rows))
                test.upper.carry(end.pin[j+1].at,elbow,test.lower.shift);
            test.tip=measured.tip;test.from=measured.from;
            test.hasTip=test.hasFrom=true;
            if(!test.lower.carry(test.tip,test.from,test.wrist))continue;
            if(test.palm.fit(end.pin[j+2],test.from,rows)){
                test.palm.shift=test.wrist;
                test.palm.reach=25.f;
                test.palm.active=test.palm.motion.gain>0||test.wrist.length2()>.0001f;
            }
            if(!test.upper.active&&!test.lower.active&&!test.palm.active)continue;
            test.ready=true;
            sides[side]=test;enabled=true;
        }
    }
    // A skinned sleeve may share a draw with the torso. Change only the
    // vertices that follow the same motion in the two measured frames.
    bool skin(Vec p,Vec q,Vec& bend)const{
        float best=1.e6f;
        Vec choice{};
        for(const auto& side:sides){
            if(!side.ready)continue;
            for(const auto* bone:{&side.palm,&side.lower,&side.upper}){
                if(!bone->active)continue;
                float size=(p-bone->motion.p).length2();
                if(size>bone->reach)continue;
                float error=bone->motion.residual(p,q);
                if(!(error<best&&error<.00025f*(1.f+size)))continue;
                Vec delta=bone->offset(p,q);
                if(!(delta.length2()<=16.f))continue;
                best=error;choice=delta;
            }
        }
        if(best>=1.e6f)return false;
        bend=choice;return true;
    }
    // Accommodate mounts at a slight authored offset. If both hands
    // qualify or the pivot changes hands, keep the measured rigid motion.
    Vec attachment(Vec end,Vec start,const RigidArc& rotation)const{
        const Side* selected=nullptr;
        for(const auto& side:sides){
            if(!side.ready)continue;
            float a=(side.tip-end).length2(),b=(side.from-start).length2();
            if(!(a<7.84f&&b<7.84f))continue;
            if(a>.0225f||b>.0225f){
                if(rotation.valid){
                    if(!(rotation.residual(side.tip,side.from)<.04f))continue;
                }else if(!side.palm.active||!side.palm.follows(end,start))continue;
            }
            if(selected)return {};
            selected=&side;
        }
        if(!selected)return {};
        const auto& other=sides[selected==&sides[0]?1:0];
        // Treat an exactly colocated alternative wrist as decisive. With
        // only one sample, a displaced wrist can be the support hand on
        // a two-handed object. Proximity alone cannot establish a swap.
        auto contested=[paired=other.hasTip&&other.hasFrom](Vec anchor,Vec chosen,Vec second){
            float a=(chosen-anchor).length2(),b=(second-anchor).length2();
            return b<=.0225f||(paired&&b<=a+.01f);
        };
        if((other.hasTip&&contested(end,selected->tip,other.tip))||
           (other.hasFrom&&contested(start,selected->from,other.from)))return {};
        if(rotation.valid)return selected->wrist-rotation.mid(selected->tip,selected->from);
        return selected->palm.active?selected->palm.offset(end,start):selected->wrist;
    }
};
} // namespace world3d
