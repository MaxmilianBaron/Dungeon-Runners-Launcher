#pragma once
#include "Waypoint.hpp"
#include "WorldDamage.hpp"
#include "Light.hpp"

namespace world3d {
struct WaypointFx {
    GLuint shader=0;
    GLint matrix=-1,side=-1,vertical=-1,phase=-1,base=-1;
    Waypoint spot;
    void destroy(){
        glDeleteProgram(shader);shader=0;spot={};
    }
    void init(AAssetManager* mgr){
        shader=program(mgr,"world3d/waypoint.vert","world3d/waypoint.frag","");
        if(!shader)return;
        matrix=glGetUniformLocation(shader,"worldToScreen");
        side=glGetUniformLocation(shader,"side");
        vertical=glGetUniformLocation(shader,"vertical");
        phase=glGetUniformLocation(shader,"time");
        base=glGetUniformLocation(shader,"position");
        if(matrix<0||side<0||vertical<0||phase<0||base<0)destroy();
    }
    void locate(const Matrix& vp,Vec eye,const WorldLight& world,const Plan& plan,const Mesh* list,
                const Package& package,const ImageCache& cache){
        spot={};
        if(!shader||!package.file)return;
        const auto row=package.find(Package::Images,"waypoint5");
        if(!row)return;
        U original=package.location(row);
        if(!original)return;
        for(const auto& lamp:world.spots)if(lamp.image&&lamp.range>27.f&&
            cache.entries[lamp.image].packageOffset==original&&
            spot.match(vp,eye,lamp.image,lamp.position,plan.items,list))return;
    }
    void dirty(WorldDamage& background,int w,int h)const{
        if(spot.opacity>0)background.fresh.dynamic.add(WorldDamage::bounds(spot.rect,w,h));
    }
    void paint(const Matrix& vp,const Frame& f,GLuint previous)const{
        if(!shader||spot.opacity<=0)return;
        glUseProgram(shader);
        glUniformMatrix4fv(matrix,1,GL_FALSE,vp.a);
        auto v=f.view.a;
        glUniform3f(side,v[0],v[4],v[8]);glUniform3f(vertical,v[1],v[5],v[9]);
        glUniform1f(phase,float(f.time%60000u)*.001f);
        glUniform4f(base,spot.center.x,spot.center.y,spot.center.z,spot.opacity);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        // Keep the portal bright on stone while retaining detail on lit ground.
        glBlendFuncSeparate(GL_ONE,GL_ONE_MINUS_SRC_COLOR,GL_ZERO,GL_ONE);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,4,30);
        glUseProgram(previous);
    }
};
}
