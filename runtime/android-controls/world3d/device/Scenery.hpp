#pragma once
#include "WorldDamage.hpp"
#include <GLES3/gl3.h>

namespace world3d {
// A renderbuffer snapshot belongs exclusively to the producer context.
// Both attachments are restored together. Each character still tests against
// the correct wall even when translucent effects have to be repainted.
struct Scenery {
    GLuint fb=0,images[2]{};
    bool ready=false,failed=false;
    int width=0,height=0;
    bool color(int w,int h){
        if(failed||w<=0||h<=0||uint64_t(w)*h*4>8*MiB)return false;
        if(images[0]&&(width!=w||height!=h))destroy();
        if(images[0])return true;
        glGenRenderbuffers(1,images);
        glBindRenderbuffer(GL_RENDERBUFFER,images[0]);
        glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8,w,h);
        glBindRenderbuffer(GL_RENDERBUFFER,0);
        if(glGetError()!=GL_NO_ERROR||!images[0]){disable();return false;}
        width=w;height=h;
        return true;
    }
    void destroy(){
        if(fb)glDeleteFramebuffers(1,&fb);
        if(images[0]||images[1])glDeleteRenderbuffers(2,images);
        *this=Scenery{};
    }
    void disable(){destroy();failed=true;}
    bool reserve(int w,int h,GLuint target){
        if(!color(w,h))return false;
        if(fb)return true;
        glGenFramebuffers(1,&fb);
        glGenRenderbuffers(1,images+1);
        glBindRenderbuffer(GL_RENDERBUFFER,images[1]);
        glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,w,h);
        glBindFramebuffer(GL_FRAMEBUFFER,fb);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,images[0]);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,images[1]);
        bool ok=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER,target);
        if(glGetError()!=GL_NO_ERROR||!ok||!fb||!images[0]||!images[1])disable();
        return !failed;
    }
    bool copy(GLuint target,WorldDamage::Clip r,bool restore){
        auto slot=restore?GL_READ_FRAMEBUFFER:GL_DRAW_FRAMEBUFFER;
        glBindFramebuffer(slot,fb);
        glBlitFramebuffer(r.left,r.bottom,r.right,r.top,r.left,r.bottom,r.right,r.top,
                          GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT,GL_NEAREST);
        glBindFramebuffer(slot,target);
        if(glGetError()!=GL_NO_ERROR){disable();return false;}
        if(!restore)ready=true;
        return true;
    }
};
}
