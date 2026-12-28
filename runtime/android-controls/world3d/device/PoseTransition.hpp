#pragma once
#include "ActionTrack.hpp"
#include "RigidArc.hpp"

namespace world3d {
// When the source is blending out of one action and into another, neither
// clip explains both observations. Recover rigid rotations only from points
// that actually moved together. Preserve both measured endpoints and the
// existing limb trajectory of their centre.
struct PoseTransition {
    using Rotation=ActionBook::Quat;
    static constexpr U limit=ActionBook::limit;
    struct Group {
        U count=0,x=0,y=0;
        Vec center{},start{},measured{},bend{};
        float distance=0,area=0;
        Rotation spin{};
        bool valid=false;
        template<class V> void add(const V& point){
            center=center+point.relative;start=start+point.start;
            measured=measured+point.residual;
            bend=bend+point.bend;++count;
        }
        void average(){
            if(!count)return;
            float k=1.f/count;
            center=center*k;start=start*k;measured=measured*k;bend=bend*k;
        }
        // Build two right-handed orthogonal bases using the same stable
        // triangle. The trace and antisymmetric part give the relative
        // quaternion. A near flip is ambiguous without another sample.
        template<class V> void solve(const V* points){
            if(count<3||!(area>distance*.0001f))return;
            RigidArc::Frame a,b;
            if(!a.make(points[x].relative-center,points[y].relative-center)||
               !b.make(points[x].residual-measured,points[y].residual-measured))return;
            float trace=Joint::dot(a.x,b.x)+Joint::dot(a.y,b.y)+Joint::dot(a.z,b.z);
            if(!(trace>-.7f&&trace<=3.0001f))return;
            Vec skew=Joint::cross(a.x,b.x)+Joint::cross(a.y,b.y)+Joint::cross(a.z,b.z);
            const float w=.5f*std::sqrt(1+trace);
            const float inv=.25f/w;
            spin={skew.x*inv,skew.y*inv,skew.z*inv,w};
            valid=spin.unit();
        }
        template<class V> void check(const V& point){
            if(!valid)return;
            Vec radius=point.relative-center;
            Vec d=point.residual-measured-spin.rotate(radius);
            if(!(d.length2()<.0001f*(1.f+radius.length2())))valid=false;
        }
    };
    Group joint[limit]{};
    // Bone numbers have already been checked against the selected
    // skeleton. Parts with multiple possible owners stay on their arcs.
    template<class P>
    bool fit(ActionTrack& track,P* data,U size,U width,float angle,U cells){
        if(!data||size<3||width<1||width>limit||cells<3||cells>track.steps)return false;
        for(U i=0;i<size;i++){
            const auto& v=data[i];
            if(v.bone>width)return false;
            if(v.bone)joint[v.bone-1].add(v);
        }
        for(U i=0;i<width;i++)joint[i].average();
        for(U i=0;i<size;i++)if(data[i].bone){
            auto& g=joint[data[i].bone-1];
            float d=(data[i].relative-g.center).length2();
            if(d>g.distance){g.x=i;g.distance=d;}
        }
        for(U i=0;i<size;i++)if(data[i].bone){
            auto& g=joint[data[i].bone-1];
            float a=Joint::cross(data[g.x].relative-g.center,data[i].relative-g.center).length2();
            if(a>g.area){g.y=i;g.area=a;}
        }
        for(U i=0;i<width;i++)joint[i].solve(data);
        for(U i=0;i<size;i++)if(data[i].bone)joint[data[i].bone-1].check(data[i]);
        U assigned=0;
        for(U i=0;i<size;i++)if(data[i].bone){
            if(joint[data[i].bone-1].valid)++assigned;
            else data[i].bone=0;
        }
        if(assigned<3||assigned*10<size*7)return false;
        track.width=width;track.count=cells;track.assigned=assigned;
        track.path={};track.held=0;
        for(U c=0;c<cells;c++){
            float f=track.phase(c);
            auto yaw=ActionTrack::yaw(angle*f);
            for(U k=0;k<width;k++){
                const auto& g=joint[k];
                auto& row=track.knots[c][k];
                if(!g.valid||c==0){row.set({}, {},1);continue;}
                Vec at=g.center+(g.start-g.center)*f+g.bend*(4*f*(1.f-f));
                auto q=yaw*Rotation{}.blend(g.spin,f);
                row.set(q,yaw.rotate(at)-q.rotate(g.center),1);
            }
        }
        for(U i=0;i<size;i++)if(data[i].bone){
            auto& v=data[i];
            v.residual=v.source-track.endpoint()[v.bone-1](v.relative);
            if(!(v.residual.length2()<16.f))return false;
        }
        return true;
    }
};
} // namespace world3d
