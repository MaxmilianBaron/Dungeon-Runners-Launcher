#pragma once
#include "GroundLayer.hpp"

namespace world3d {
// A local, filtered receiver mask. One channel holds coverage from the
// sunlight pass. The second keeps the actual ground elevation so a bridge
// or a second floor cannot project its cached shadow onto a different level.
struct GroundShadow {
    static constexpr int size=512;
    GLuint shader=0,texture=0,target=0,nearest=0;
    GLint models=-1,origin=-1;
    bool valid=false,disabled=false;
    void init(AAssetManager* mgr){
        shader=program(mgr,"world3d/sun.vert","world3d/sun.frag","#define SUN_RECEIVER 1\n");
        if(!shader)return;
        glUseProgram(shader);
        glUniform1i(glGetUniformLocation(shader,"heights"),6);
        models=glGetUniformLocation(shader,"transforms[0]");
        origin=glGetUniformLocation(shader,"origin");
        if(models<0||origin<0)disabled=true;
    }
    void release(){
        if(target)glDeleteFramebuffers(1,&target);
        if(texture)glDeleteTextures(1,&texture);
        if(nearest)glDeleteSamplers(1,&nearest);
        texture=target=nearest=0;
        valid=false;
    }
    void destroy(){
        release();
        glDeleteProgram(shader);
        shader=0;disabled=false;
    }
    bool reserve(){
        if(texture&&target&&nearest)return true;
        glGenSamplers(1,&nearest);
        glGenTextures(1,&texture);
        glGenFramebuffers(1,&target);
        if(!nearest||!texture||!target)return false;
        // Read raw heights during this pass. The main shader still owns a
        // comparison sampler on unit three.
        glSamplerParameteri(nearest,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glSamplerParameteri(nearest,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glSamplerParameteri(nearest,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glSamplerParameteri(nearest,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glSamplerParameteri(nearest,GL_TEXTURE_COMPARE_MODE,GL_NONE);
        glBindTexture(GL_TEXTURE_2D,texture);
        glTexStorage2D(GL_TEXTURE_2D,3,GL_RG8,size,size);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,2);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER,target);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
        return glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    }
    // Called only when the light map itself has changed. Always use real
    // floor vertices from the active, authenticated ground layer. No
    // projection is stored on disk and no readback is needed.
    void project(const GroundLayer& layer,const ImageCache& cache,Vec center,GLuint heights){
        valid=false;
        if(!shader||disabled||!layer.hasReceivers())return;
        glActiveTexture(GL_TEXTURE6);
        bool ready=reserve();
        if(ready){
            glBindFramebuffer(GL_FRAMEBUFFER,target);
            glViewport(0,0,size,size);
            glDisable(GL_DEPTH_TEST);
            glClearColor(0,0,0,0);
            glClear(GL_COLOR_BUFFER_BIT);
            glUseProgram(shader);
            glUniform3f(origin,center.x,center.y,center.z);
            glBindSampler(6,nearest);
            glBindTexture(GL_TEXTURE_2D,heights);
            glBindBuffer(GL_ARRAY_BUFFER,layer.vb);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,layer.vb);
            glEnableVertexAttribArray(0);
            std::array<Matrix,32> batch;
            U calls=0;
            for(size_t i=0;i<layer.visible.size();){
                const auto& t=layer.map.tiles[layer.visible[i++].tile];
                const auto& s=layer.map.surfaces[t.surface];
                if(layer.map.paint[s.image].plain)continue;
                U n=1;batch[0]=t.model;
                while(i<layer.visible.size()&&n<batch.size()){
                    const auto& next=layer.map.tiles[layer.visible[i].tile];
                    if(next.surface!=t.surface)break;
                    batch[n++]=next.model;++i;
                }
                glUniformMatrix4fv(models,GLsizei(n),GL_FALSE,batch[0].a);
                auto at=[&](U offset){return reinterpret_cast<const void*>(uintptr_t(s.offset+offset));};
                glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,36,at(0));
                glDrawElementsInstanced(GL_TRIANGLES,GLsizei(3*s.triangles),
                        GL_UNSIGNED_SHORT,at(36*s.count),GLsizei(n));
                cache.submit(++calls);
            }
            glDisableVertexAttribArray(0);
            glEnable(GL_DEPTH_TEST);
            glBindFramebuffer(GL_FRAMEBUFFER,0);
            glBindSampler(6,0);
            glBindTexture(GL_TEXTURE_2D,texture);
            glGenerateMipmap(GL_TEXTURE_2D);
        }
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glBindTexture(GL_TEXTURE_2D,0);
        glActiveTexture(GL_TEXTURE0);
        GLenum status=glGetError();
        if(!ready||status!=GL_NO_ERROR){
            release();disabled=true;
        }else valid=true;
    }
};
} // namespace world3d
