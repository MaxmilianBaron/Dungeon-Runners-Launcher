#pragma once
#include "Gles.hpp"
#include "Relief.hpp"

namespace world3d {
// The image and its velocity field belong to the same presented page.
// Only the producer samples the depth buffer, before it can be reused.
struct ReliefField {
    GLuint texture=0,fbo=0;
    int x=0,y=0;
    bool valid=false;
    U step=0;
    float scale=1.f;
    void inherit(const ReliefField& old,float left,const Plane& raw,const Plane& previous){
        if(!valid||!old.valid)return;
        if(scale==0.f){
            if(old.step==step)scale=old.scale*left;
            return;
        }
        scale=Relief::strideScale(raw,previous,scale,left);
    }
    void destroy(){
        glDeleteTextures(1,&texture);
        glDeleteFramebuffers(1,&fbo);
        *this={};
    }
    bool make(int width,int height){
        const int nx=Relief::columns(width),ny=Relief::columns(height);
        if(!texture||nx!=x||ny!=y){
            destroy();
            glGenTextures(1,&texture);
            glBindTexture(GL_TEXTURE_2D,texture);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RG8,nx,ny,0,GL_RG,GL_UNSIGNED_BYTE,nullptr);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glBindTexture(GL_TEXTURE_2D,0);
            glGenFramebuffers(1,&fbo);
            glBindFramebuffer(GL_FRAMEBUFFER,fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
            if(!texture||!fbo||glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){
                destroy();return false;
            }
            x=nx;y=ny;
        }else glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        return true;
    }
};

struct ReliefProgram {
    GLuint bake=0,grid=0;
    GLint matrix=-1,plane=-1,limit=-1,warp=-1,amount=-1,rail=-1,step=-1;
    void destroy(){
        glDeleteProgram(bake);glDeleteProgram(grid);*this={};
    }
    void init(AAssetManager* mgr){
        bake=program(mgr,"world3d/compose.vert","world3d/compose.frag","#define RELIEF_BAKE 1\n");
        grid=program(mgr,"world3d/compose.vert","world3d/compose.frag","#define RELIEF_GRID 1\n");
        if(!bake||!grid){destroy();return;}
        glUseProgram(bake);
        matrix=glGetUniformLocation(bake,"back");
        plane=glGetUniformLocation(bake,"plane");
        limit=glGetUniformLocation(bake,"density");
        glUniform1i(glGetUniformLocation(bake,"depthMap"),0);
        glUseProgram(grid);
        warp=glGetUniformLocation(grid,"warp");
        amount=glGetUniformLocation(grid,"previous");
        rail=glGetUniformLocation(grid,"rail");
        step=glGetUniformLocation(grid,"cell");
        glUniform1i(glGetUniformLocation(grid,"base"),0);
        glUniform1i(glGetUniformLocation(grid,"correction"),1);
        if(matrix<0||plane<0||limit<0||warp<0||amount<0||rail<0||step<0)destroy();
    }
    void build(ReliefField& out,const Plane& ground,const Matrix& old,const Matrix& now,GLuint depth,int width,int height)const{
        Relief frame;
        if(!bake||!depth||!frame.prepare(old,now))return;
        glActiveTexture(GL_TEXTURE0);
        if(out.make(width,height)){
            glViewport(0,0,out.x,out.y);
            glUseProgram(bake);
            glUniformMatrix4fv(matrix,1,GL_FALSE,frame.back.a);
            glUniformMatrix3fv(plane,1,GL_FALSE,ground.a);
            glUniform2f(limit,float(out.x)/Relief::cellLimit,float(out.y)/Relief::cellLimit);
            glBindTexture(GL_TEXTURE_2D,depth);
            glDrawArrays(GL_TRIANGLES,0,3);
            glBindTexture(GL_TEXTURE_2D,0);
            out.valid=true;
        }
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glViewport(0,0,width,height);
        if(glGetError()!=GL_NO_ERROR)out.destroy();
    }
    void present(const ReliefField& field,const Plane& ground,GLuint color,
                 float previous,float center,float sides,float corners)const{
        glUseProgram(grid);
        glUniformMatrix3fv(warp,1,GL_FALSE,ground.a);
        glUniform1f(amount,previous);
        glUniform3f(rail,center,sides,corners);
        glUniform3f(step,1.f/field.x,1.f/field.y,Relief::cellLimit*field.scale);
        glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,field.texture);
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,color);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,(field.x+1)*2,field.y);
    }
};
}
