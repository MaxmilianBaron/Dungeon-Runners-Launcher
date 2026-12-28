#pragma once
#include "Gles.hpp"
#include "Light.hpp"

namespace world3d {
// Programs have independent uniform locations even when they share the
// source. Keep material bindings local to the currently selected pass.
struct SurfaceUniforms {
    GLint vp=-1,horizon=-1;
    GLint hero=-1,camera=-1,mask=-1,glow=-1;
    GLint model=-1,material=-1,tint=-1,exposure=-1;
    GLint origin=-1,spots=-1,radiance=-1;
    void init(GLuint shader,bool repeated){
        glUseProgram(shader);
        auto at=[shader](const char* name){return glGetUniformLocation(shader,name);};
        vp=at("viewProjection");
        horizon=at("horizon");hero=at("hero");camera=at("camera");mask=at("cutaway");
        model=at(repeated?"transforms[0]":"model");
        material=at("material");tint=at("tint");exposure=at("exposure");glow=at("glow");
        origin=at("sunOrigin");spots=at("lamps[0]");radiance=at("radiance[0]");
        glUniform1i(at("diffuse"),0);
        glUniform1i(at("detail"),1);
        glUniform1i(at("emission"),2);
        glUniform1i(at("sunlight"),3);
        glUniform1i(at("soil"),5);
    }
    void view(const Plan& plan,const Matrix& projection,Vec from,Vec sky,int w,int h)const{
        glUniform4f(hero,plan.hero.x,plan.hero.y,plan.hero.z,plan.focused?1.f:0.f);
        glUniform4f(camera,from.x,from.y,from.z,0);
        glUniformMatrix4fv(vp,1,GL_FALSE,projection.a);
        glUniform4f(exposure,207.f,483.f,.93f,.055f);
        glUniform3f(horizon,sky.x,sky.y,sky.z);
    }
    void lights(const WorldLight& sun)const{
        glUniform3f(origin,sun.center.x,sun.center.y,sun.center.z);
        sun.apply(spots,radiance);
    }
};
} // namespace world3d
