#pragma once
#include "WaypointFx.hpp"
#include "ReliefGles.hpp"

namespace world3d {
// The world depth image is shared between the two producer buffers. Keep
// only the visible part under the portal, owned by this presentation page.
struct SparkPage {
    GLuint texture=0,target=0;
    int width=0,height=0;
    WorldDamage::Clip rect{};
    Matrix transform{};
    Vec side{},vertical{},center{};
    float opacity=0,span=0;
    U sampled=0;
    bool valid=false,failed=false;
    void destroy(){
        if(texture)glDeleteTextures(1,&texture);
        if(target)glDeleteFramebuffers(1,&target);
        *this={};
    }
    void fail(){destroy();failed=true;}
    void plan(const Waypoint& spot,int w,int h,const Matrix& vp,const Frame& f,U elapsed){
        valid=false;
        if(failed||spot.opacity<=0)return;
        auto area=WorldDamage::bounds(spot.rect,w,h);
        if(area.empty())return;
        int a=(area.right-area.left+63)&~63,b=(area.top-area.bottom+63)&~63;
        // On very close views use the original in-scene effect instead.
        if(uint64_t(a)*b>512u*512u)return;
        if(!texture||a>width||b>height){
            destroy();
            glGenTextures(1,&texture);
            glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);
            glTexImage2D(GL_TEXTURE_2D,0,GL_R32UI,a,b,0,GL_RED_INTEGER,GL_UNSIGNED_INT,nullptr);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glBindTexture(GL_TEXTURE_2D,0);
            glGenFramebuffers(1,&target);
            glBindFramebuffer(GL_FRAMEBUFFER,target);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
            bool ok=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
            glBindFramebuffer(GL_FRAMEBUFFER,0);
            if(glGetError()!=GL_NO_ERROR||!texture||!target||!ok){fail();return;}
            width=a;height=b;
        }
        rect=area;center=spot.center;opacity=spot.opacity;
        transform=vp;
        const auto* v=f.view.a;
        side={v[0],v[4],v[8]};vertical={v[1],v[5],v[9]};
        sampled=f.time;span=elapsed<480?float(elapsed):0.f;
        valid=true;
    }
    bool copy(GLuint source,GLuint pack,GLint origin,int w,int h){
        if(!valid)return true;
        // A subrect depth blit can leave stale boundary texels on a reused
        // surface. Preserve the float bits from the same lookup as the world3d.
        glBindFramebuffer(GL_FRAMEBUFFER,target);
        glViewport(0,0,rect.right-rect.left,rect.top-rect.bottom);
        glUseProgram(pack);
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,source);
        glUniform2i(origin,rect.left,rect.bottom);
        glDrawArrays(GL_TRIANGLES,0,3);
        glBindTexture(GL_TEXTURE_2D,0);
        glViewport(0,0,w,h);
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        if(glGetError()==GL_NO_ERROR)return true;
        fail();return false;
    }
    float time(float amount)const{
        float ms=float(sampled%60000u)-span*amount;
        return (ms<0?ms+60000.f:ms)*.001f;
    }
};

// A separate, immutable program handle keeps display uniforms isolated
// from the effect drawn by the worker on legacy and memory-limited paths.
struct SparkProgram {
    GLuint shader=0,pack=0;
    GLint origin=-1;
    GLint matrix=-1,side=-1,vertical=-1,phase=-1,base=-1,window=-1,inverse=-1,cell=-1,area=-1,edge=-1;
    void destroy(){
        glDeleteProgram(shader);glDeleteProgram(pack);*this={};
    }
    void init(AAssetManager* mgr){
        shader=program(mgr,"world3d/waypoint.vert","world3d/waypoint.frag","#define LIVE_SPARK 1\n");
        if(!shader)return;
        pack=program(mgr,"world3d/waypoint.vert","world3d/waypoint.frag","#define SPARK_COPY 1\n");
        if(!pack){destroy();return;}
        glUseProgram(pack);
        origin=glGetUniformLocation(pack,"origin");
        glUniform1i(glGetUniformLocation(pack,"sourceDepth"),0);
        glUseProgram(shader);
        matrix=glGetUniformLocation(shader,"worldToScreen");
        side=glGetUniformLocation(shader,"side");
        vertical=glGetUniformLocation(shader,"vertical");
        phase=glGetUniformLocation(shader,"time");
        base=glGetUniformLocation(shader,"position");
        inverse=glGetUniformLocation(shader,"toScreen");
        cell=glGetUniformLocation(shader,"cell");
        window=glGetUniformLocation(shader,"window");
        area=glGetUniformLocation(shader,"extent");
        edge=glGetUniformLocation(shader,"edge");
        glUniform1i(glGetUniformLocation(shader,"maskDepth"),0);
        glUniform1i(glGetUniformLocation(shader,"correction"),1);
        if(origin<0||matrix<0||side<0||vertical<0||phase<0||base<0||inverse<0||cell<0||window<0||area<0||edge<0)
            destroy();
    }
    void present(const SparkPage& page,const ReliefField& field,const Plane& camera,GLuint terrain,int w,int h,
                 float amount,float center,float sides,float corners)const{
        if(!shader||!page.valid)return;
        Plane inv;
        if(!continueGround({},camera,amount).inverse(inv))return;
        const auto r=page.rect;
        glUseProgram(shader);
        glUniformMatrix4fv(matrix,1,GL_FALSE,page.transform.a);
        glUniformMatrix3fv(inverse,1,GL_FALSE,inv.a);
        glUniform3f(side,page.side.x,page.side.y,page.side.z);
        glUniform3f(vertical,page.vertical.x,page.vertical.y,page.vertical.z);
        glUniform1f(phase,page.time(amount));
        glUniform4f(base,page.center.x,page.center.y,page.center.z,page.opacity);
        glUniform4f(window,.5f*w,.5f*h,float(r.left),float(r.bottom));
        glUniform2i(area,r.right-r.left,r.top-r.bottom);
        glUniform3f(edge,center,sides,corners);
        glActiveTexture(GL_TEXTURE1);
        if(field.valid&&amount>0){
            glBindTexture(GL_TEXTURE_2D,field.texture);
            glUniform2f(cell,amount*Relief::cellLimit*field.scale/field.x,amount*Relief::cellLimit*field.scale/field.y);
        }else{
            glBindTexture(GL_TEXTURE_2D,terrain);
            glUniform2f(cell,0,0);
        }
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,page.texture);
        glEnable(GL_BLEND);
        // Keep the portal bright on stone while retaining detail on lit ground.
        glBlendFuncSeparate(GL_ONE,GL_ONE_MINUS_SRC_COLOR,GL_ZERO,GL_ONE);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,4,30);
        glDisable(GL_BLEND);
    }
};
}
