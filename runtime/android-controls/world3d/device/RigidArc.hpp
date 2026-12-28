#pragma once
#include "Joint.hpp"

namespace world3d {
// Coordinates are relative to the measured body contact, with the common
// turn already removed. Fit an additional rotation only to genuinely rigid
// parts. Invalid mounts, skin flex and axial flips keep the unmodified pair.
struct RigidArc {
    struct Frame {
        Vec x,y,z;
        bool make(Vec u,Vec v){
            auto a=u.length2();
            Vec w=Joint::cross(u,v);
            auto b=w.length2();
            if(!(a>.01f&&a<900.f&&b>a*.0001f))return false;
            x=u*(1.f/std::sqrt(a));
            z=w*(1.f/std::sqrt(b));
            y=Joint::cross(z,x);
            return true;
        }
        Vec project(Vec p)const{return {Joint::dot(p,x),Joint::dot(p,y),Joint::dot(p,z)};}
    };
    Frame a{},b{};
    Vec p{},q{},axis{};
    float gain=0,maximum=0;
    bool valid=false;
    Vec mid(Vec x,Vec y)const{
        auto sum=(x-p)+(y-q);
        return (sum-axis*Joint::dot(sum,axis))*gain;
    }
    float residual(Vec x,Vec y)const{
        return (a.project(x-p)-b.project(y-q)).length2();
    }
    bool solve(bool keepStill){
        float cosine=.5f*(Joint::dot(a.x,b.x)+Joint::dot(a.y,b.y)+Joint::dot(a.z,b.z)-1.f);
        if(keepStill&&cosine>=.996f&&cosine<=1.0001f){
            gain=0;axis={};return true;
        }
        if(!(cosine<.996f&&cosine>-.52f))return false;
        auto spin=Joint::cross(a.x,b.x)+Joint::cross(a.y,b.y)+Joint::cross(a.z,b.z);
        float size=spin.length2();
        if(!(size>.0001f))return false;
        axis=spin*(1.f/std::sqrt(size));
        gain=.5f*(1.f/std::sqrt(.5f*(1.f+cosine))-1.f);
        return true;
    }
    template<class P> bool fit(Vec end,Vec start,const P* points,U count){
        valid=false;maximum=0;
        if(!points||count<3||count>16384||!(end.length2()<4096.f&&start.length2()<4096.f))return false;
        p=end;q=start;
        U i=0,j=0;
        float best=0;
        for(U k=0;k<count;k++){
            float d=(points[k].relative-p).length2();
            if(d>best){i=k;best=d;}
        }
        best=0;
        Vec u=points[i].relative-p;
        for(U k=0;k<count;k++){
            float d=Joint::cross(u,points[k].relative-p).length2();
            if(d>best){j=k;best=d;}
        }
        if(!a.make(u,points[j].relative-p)||!b.make(points[i].start-q,points[j].start-q))return false;
        if(!solve(false))return false;
        for(U k=0;k<count;k++){
            const auto& v=points[k];
            const float length=(v.relative-p).length2();
            if(!(residual(v.relative,v.start)<.00025f*(1.f+length)))return false;
            maximum=std::max(maximum,mid(v.relative,v.start).length2());
        }
        valid=maximum>.0001f&&maximum<=16.f;
        if(valid)maximum=std::sqrt(maximum);
        return valid;
    }
};
} // namespace world3d
