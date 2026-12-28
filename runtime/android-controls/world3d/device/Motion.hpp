#pragma once
#include "Contact.hpp"
#include "Correspondence.hpp"

namespace world3d {
struct Motion {
#ifdef MOBILE_SCENE
    MOBILE_SCENE scene;
#endif
    Matrix last{};
    std::vector<Track> old,now;
    std::vector<U> assignment;
    Correspondence matches;
    U guarded=0;
    Plane camera;
    Ramp ramp;
    Cadence cadence;
    U generation=0;
    U epoch=0,tick=0;
    float duration=0,ground=0;
    bool onFloor=false,onRamp=false;
    bool moving=false;
    void reset(){ramp={};ground=0;onFloor=false;cadence={};generation=0;old.clear();now.clear();assignment.clear();epoch=tick=0;duration=0;camera=Plane{};moving=false;}
    bool pivoting(const Plan& plan,U span)const{
        if(!plan.measuredFloor||span>ViewStep::maximumSpan)return false;
        for(const auto& g:plan.figures)if(g.follow&&g.supported&&g.keepFloor&&!g.shared)
            for(const auto& t:old)if(t.follow&&t.planted&&t.identity==g.identity)
                return (t.anchor-g.anchor).length2()<3.f*3.f;
        return false;
    }
    void prepare(const Plan& plan,const Matrix& vp,const Frame& f,int width,int height){
        U span=f.time-tick;
        bool continuous=epoch==f.epoch && generation==f.generation && tick!=0 && span>0 && span<480;
        Matrix previousMatrix=last;
        if(!continuous){onFloor=false;ground=0;ramp={};}
        // A raised model, a mount or an airborne character is not a terrain
        // probe. Preserve the last confirmed plane until a walkable triangle
        // is actually observed. Never carry it to a new scene.
        if(plan.measuredFloor){
            if(!onFloor||std::abs(plan.groundZ-ground)>.125f)ground=plan.groundZ;
            onFloor=true;
        }
        // Keep the last known plane if the camera crosses a temporary occluder.
        float z=ground;
        camera=Plane{};
        Vec tilt;
        onRamp=ramp.observe(plan,f.view,tilt);
        onRamp=continuous&&onRamp&&camera.ramp(last,vp,plan.floorPoint,tilt);
        if(continuous&&!onRamp
                &&!camera.map(Plane::ground(last,z),Plane::ground(vp,z),pivoting(plan,span)))continuous=false;
        if(!continuous)camera=Plane{};
        if(!continuous)cadence={};

        duration=continuous?cadence.advance(float(span)):0.f;
        epoch=f.epoch;tick=f.time;last=vp;generation=f.generation;
        moving=std::abs(camera.a[1])+std::abs(camera.a[3])+std::abs(camera.a[6])+std::abs(camera.a[7])+
            std::abs(camera.a[0]-1)+std::abs(camera.a[4]-1)>.0005f;
        bool cameraMoved=moving;
        now.clear();
        now.reserve(plan.figures.size());
        if(continuous)matches.assign(plan,old,float(span),assignment);
        else {matches.clear();assignment.clear();}
        guarded=matches.guarded;
#ifdef MOBILE_SCENE
        scene.begin(continuous);
#endif
        float oldLens=ApparentSize::lens(previousMatrix),lens=ApparentSize::lens(vp);
        for(U group=0;group<plan.figures.size();++group){
            const auto& g=plan.figures[group];
            Vec at=g.center;
            if(!g.rect.valid())continue;
            if(at.z<1.f)continue;
            Vec p={.5f+.5f*at.x/at.z,.5f+.5f*at.y/at.z,at.z};
            Vec delta{};
            float size=1.f;
            U prior=~U(0);
            if(continuous){
                Vec stable=project(previousMatrix,g.anchor);
                Vec fixed=cameraMoved&&stable.z>.1f?Vec{.5f+.5f*stable.x/stable.z,.5f+.5f*stable.y/stable.z,stable.z}:p;
                Vec origin=fixed;
                if(assignment[group]!=~U(0)){
                    Track& best=old[assignment[group]];
                    Vec difference=best.anchor-g.anchor;
                    float planar=difference.x*difference.x+difference.y*difference.y;
                    // Ignore idle sway. The vertical extent of a new animation
                    // is not a change of ground elevation or a jump.
                    if(planar>1.65f*1.65f && std::abs(difference.z)<.65f*std::sqrt(planar)+2.5f){
                        origin=best.clip;
                        if(std::abs(difference.z)<1.25f){
                            Vec foot=project(previousMatrix,{best.anchor.x,best.anchor.y,g.anchor.z});
                            if(foot.z>.1f)origin={.5f+.5f*foot.x/foot.z,.5f+.5f*foot.y/foot.z,foot.z};
                        }
                    }
                    if(std::abs(difference.z)<2.5f+.65f*std::sqrt(planar)){
                        prior=best.group;
                        size=ApparentSize::ratio(best.clip.z,oldLens,p.z,lens);
                    }
                }
                Vec d=origin-p;
                if(std::abs(d.x)<.38f&&std::abs(d.y)<.48f){
                    delta=d;
                    if(std::abs(d.x)*width+std::abs(d.y)*height>.6f)moving=true;
                    else delta={};
                }else{prior=~U(0);size=1.f;++guarded;}
                if(size!=1.f)moving=true;
            }
            if(!g.shared){
                Track t{g.anchor,p,g.identity,group,delta,g.follow};
                t.planted=g.supported;t.together=g.together;
#ifdef MOBILE_SCENE
                scene.add(t,prior==~U(0)?prior:assignment[group]);
#else
                if(prior!=~U(0))t.observe(old[assignment[group]],float(span));
#endif
                now.push_back(t);
            }
        }
#ifdef MOBILE_SCENE
        scene.finish(now,span);
#endif
        old.swap(now);
    }
    float remain(uint64_t ms)const{
        if(!moving||duration==0||ms>=duration)return 0;
        return 1.f-float(ms)/duration;
    }
};
} // namespace world3d
