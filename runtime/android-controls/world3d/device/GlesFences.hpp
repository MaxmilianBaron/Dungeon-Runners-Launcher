#pragma once
#include <cstring>

namespace world3d {
// The producer flushes its own context before handing the fence to the
// window. A failed cross-context poll must be recovered on the producer.
struct PublishedPage {
    GLsync ticket=nullptr;
    unsigned polls=0;
    bool recover=false, synchronous=false;
    void submit(){
        if(!synchronous)ticket=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
        if(ticket)glFlush();
        else {synchronous=true;glFinish();}
    }
    bool ready(){
        if(!ticket)return true;
        if(recover)return false;
        const GLenum result=glClientWaitSync(ticket,0,0);
        if(result==GL_ALREADY_SIGNALED||result==GL_CONDITION_SATISFIED){
            release();
            return true;
        }
        if(result!=GL_TIMEOUT_EXPIRED||++polls>=4)recover=true;
        return false;
    }
    void release(){
        if(ticket)glDeleteSync(ticket);
        ticket=nullptr;polls=0;recover=false;
    }
};
// The window context alone inserts and checks these fences. Never wait for
// the consumer inside the offscreen context, which may be waiting for us.
struct PageFences {
    GLsync sampled=nullptr, retired=nullptr;
    unsigned polls=0;

    // Fence every sampled scene page before handing the frame to the compositor.
    void mark(){
        if(sampled)glDeleteSync(sampled);
        sampled=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
    }
    bool ready(){
        if(!retired)return true;
        GLenum state=glClientWaitSync(retired,0,0);
        if(state==GL_TIMEOUT_EXPIRED&&++polls<12)return false;
        if(state!=GL_ALREADY_SIGNALED&&state!=GL_CONDITION_SATISFIED)glFinish();
        glDeleteSync(retired);
        retired=nullptr;
        return true;
    }
    void retire(){
        // Only one page may be retired. A lost fence cannot be interpreted
        // as approval to overwrite a texture still being sampled.
        if(retired){
            glFinish();
            glDeleteSync(retired);
        }
        polls=0;
        retired=sampled;
        sampled=nullptr;
        if(!retired)glFinish();
        else if(!ready())glFlush();
    }
    void release(bool current){
        if(current&&retired)glDeleteSync(retired);
        if(current&&sampled)glDeleteSync(sampled);
        retired=sampled=nullptr;
        polls=0;
    }
};

// Indexed draws on the GE8320 can stall when its tile queue grows without
// a completion barrier. Submit a half window, overlap the following half,
// then wait only on the earlier work. At most 128 draws remain outstanding.
struct DrawWindow {
    static constexpr unsigned step=64;
    static constexpr unsigned capacity=2*step;
    bool flushGroups=false, limitGroups=false;
    GLsync previous=nullptr;
    void init(const char* gpu){
        flushGroups=gpu&&std::strstr(gpu,"PowerVR");
        limitGroups=flushGroups&&std::strstr(gpu,"GE8320");
    }
    void drain(){
        if(!previous)return;
        // submit() already flushed this fence. Avoid flushing the following
        // half window when the previous one has completed in the meantime.
        GLenum state=glClientWaitSync(previous,0,0);
        if(state==GL_TIMEOUT_EXPIRED)
            state=glClientWaitSync(previous,GL_SYNC_FLUSH_COMMANDS_BIT,18000000);
        if(state!=GL_ALREADY_SIGNALED&&state!=GL_CONDITION_SATISFIED)glFinish();
        glDeleteSync(previous);
        previous=nullptr;
    }
    void submit(unsigned draws){
        if(!flushGroups||draws%step!=0)return;
        if(!limitGroups){
            if(draws%capacity==0)glFlush();
            return;
        }
        drain();
        previous=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
        if(previous)glFlush();else glFinish();
    }
};
} // namespace world3d
