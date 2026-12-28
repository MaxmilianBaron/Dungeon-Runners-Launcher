#pragma once
#include "SkinIndex.hpp"
#include <array>
namespace world3d {
// The projected leg of a running character can change direction by more
// than a right angle between game updates. Resolve joint locations from
// the rig even when its trousers and boots use separate materials.
struct LegRig {
    enum Id : U { LHip,LKnee,LAnkle,RHip,RKnee,RAnkle,Count };
    Vec pos[Count]{};
    U seen=0,ambiguous=0;
    static constexpr U code(const char* s){
        U value=2166136261u;
        while(*s)value=(value^U(*s++))*16777619u;
        return value;
    }
    void add(U id,Vec p){
        static constexpr U keys[]={
            code("Bip01 L Thigh"),code("Bip01 L Calf"),code("Bip01 L Foot"),
            code("Bip01 R Thigh"),code("Bip01 R Calf"),code("Bip01 R Foot")};
        for(U j=0;j<Count;++j){
            if(keys[j]!=id)continue;
            U mask=1u<<j;
            if(seen&mask){
                if((pos[j]-p).length2()>.09f)ambiguous|=mask;
            }else{
                pos[j]=p;
                seen|=mask;
            }
            return;
        }
    }
    template<class Rig>
    Joint::Point measure(const SkinIndex& skins,const Skin& part,const Byte* src,const Mesh& m,
                         Vec anchor,Rig& arms,U first){
        if(!part.skeleton()||!part.count)return {};
        Joint::Point points[Joint::limit];
        const Joint* pins[Joint::limit];
        U count=skins.sample(part,src,m,points,pins);
        Joint::Point mount{};
        bool unique=true;
        for(U i=0;i<count;i++){
            Joint::Point pt{points[i].id,points[i].pos-anchor};
            add(pt.id,pt.pos);
            arms.observe(pt,*pins[i],first);
            if(!i)mount=pt;
            else if(mount.id!=pt.id||(mount.pos-pt.pos).length2()>.0025f)unique=false;
        }
        return unique?mount:Joint::Point{};
    }
    bool ready()const{return seen==((1u<<Count)-1)&&!ambiguous;}
};

struct StrideArc {
    struct Segment {
        Vec end,start,u,v,base,arc;
        float inv=0;
        bool set(Vec a,Vec b,Vec c,Vec d,Vec inherited){
            end=a;start=b;u=c-a;v=d-b;base=inherited;
            float m=u.length2(),n=v.length2(),sum=(u+v).length2();
            if(!(m>.25f&&m<324.f&&n>.8f*m&&n<1.25f*m&&sum>.33f*(m+n)))return false;
            inv=1.f/(m+n);
            // The arc through the midpoint bisects the two directions.
            // Endpoints are always the untouched measured vertices.
            arc=(u+v)*(.5f*((std::sqrt(m)+std::sqrt(n))/std::sqrt(sum)-1.f));
            return arc.length2()<16.f;
        }
        void sample(Vec p,Vec q,float& error,Vec& correction)const{
            Vec x=p-end,y=q-start;
            float t=std::clamp((Joint::dot(x,u)+Joint::dot(y,v))*inv,0.f,1.f);
            float cost=(x-u*t).length2()+(y-v*t).length2();
            if(cost<error){error=cost;correction=base+arc*t;}
        }
    };
    Segment bones[4]{};
    bool enabled=false;
    float reach=0,ceiling=0,maximum=0;
    // Rigs with missing pins or a change of proportions retain the base
    // interpolation. A rigid camera turn alone requires no leg correction.
    bool make(const LegRig& end,const LegRig& start){
        enabled=false;maximum=0;
        if(!end.ready()||!start.ready())return false;
        for(int i=0;i<2;++i){
            auto& thigh=bones[2*i];
            auto& shin=bones[2*i+1];
            auto p=&end.pos[3*i],q=&start.pos[3*i];
            if(!thigh.set(p[0],q[0],p[1],q[1],{})||!shin.set(p[1],q[1],p[2],q[2],thigh.arc))return false;
            auto size=thigh.u.length2();
            if(shin.u.length2()>2.56f*size||shin.u.length2()<.39f*size)return false;
            maximum=std::max({maximum,thigh.arc.length2(),(thigh.arc+shin.arc).length2()});
        }
        if(maximum<.0004f||maximum>16.f)return false;
        maximum=std::sqrt(maximum);
        reach=std::min(bones[0].u.length2(),bones[2].u.length2())*1.1f;
        ceiling=std::max(bones[0].end.z,bones[2].end.z)+std::sqrt(reach)*.17f;
        enabled=true;
        return true;
    }
    Vec correction(Vec p,Vec q)const{
        if(!enabled||p.z>ceiling)return {};
        Vec delta{};
        float best=reach;
        for(auto& limb:bones)limb.sample(p,q,best,delta);
        // Keep the correction continuous at the outer edge of the rig.
        if(best>.55f*reach)delta=delta*((reach-best)/(.45f*reach));
        // For all t, (1-t)*z0 + t*z1 + 4t(1-t)*d must stay above the
        // lower of the observed soles and the measured ground.
        if(delta.z<0.f){
            const float floor=std::min({0.f,p.z,q.z});
            const float extent=std::sqrt(p.z-floor)+std::sqrt(q.z-floor);
            delta.z=std::max(delta.z,-.25f*extent*extent);
        }
        return delta;
    }
};
} // namespace world3d
