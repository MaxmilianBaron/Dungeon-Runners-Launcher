#pragma once
#include "Stream.hpp"
namespace world3d {
struct SceneVertex {
    static constexpr U unknown=~U(0);
    U fvf=unknown,start=unknown;
    GLuint buffer=0;
    void setVertex(const Mesh& m,GLuint stream){
        // The input bindings remain valid across material and shader changes.
        // A new pass starts with an unknown format.
        if(buffer==stream && fvf==m.fvf && start==m.start)return;
        start=m.start;
        if(buffer!=stream){
            buffer=stream;
            glBindBuffer(GL_ARRAY_BUFFER,buffer);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,buffer);
        }
        const U step=stride(m.fvf);
        U p=gpuOffset(m,0);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,step,reinterpret_cast<const void*>(uintptr_t(p)));
        p+=12;
        const auto select=[&](U attr,U bit){
            if(fvf==unknown||bool(fvf&bit)!=bool(m.fvf&bit)){
                if(m.fvf&bit)glEnableVertexAttribArray(attr);
                else glDisableVertexAttribArray(attr);
            }
        };
        select(1,0x10);select(2,0x40);select(3,0xf00);
        if(m.fvf&0x10){
            glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,step,reinterpret_cast<const void*>(uintptr_t(p)));p+=12;
        }
        if(m.fvf&0x40){
            glVertexAttribPointer(2,4,GL_UNSIGNED_BYTE,GL_TRUE,step,reinterpret_cast<const void*>(uintptr_t(p)));p+=4;
        }
        if(m.fvf&0x80)p+=4;
        if(m.fvf&0xf00)glVertexAttribPointer(3,2,GL_FLOAT,GL_FALSE,step,reinterpret_cast<const void*>(uintptr_t(p)));
        fvf=m.fvf;
    }
};
}
