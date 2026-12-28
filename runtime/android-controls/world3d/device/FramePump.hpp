#pragma once
#include "Display.hpp"
#include <EGL/egl.h>
#include <condition_variable>
#include <mutex>
#include <pthread.h>

namespace world3d {
// The window thread only composites a completed set of textures. The worker
// prepares a second, disjoint set on an offscreen context. Framebuffers never
// cross EGL contexts. Each context has exclusive use of its shader programs.
struct FramePump {
    Display display;
    Picture page[2];
    EGLDisplay connection=EGL_NO_DISPLAY;
    EGLSurface target=EGL_NO_SURFACE;
    EGLContext producer=EGL_NO_CONTEXT;
    enum Status { starting, running, unavailable, failed } status=starting;
    pthread_t thread{};
    std::mutex guard;
    std::condition_variable changed;
    int width=0,height=0,front=0;
    bool stopping=false,work=false,pending=false,aborted=false;
    bool animate=false;
    PageFences fences;
    PublishedPage submitted;
    U asyncPages=0,delayedPages=0;
    U previous=0,zone=0;
    uint64_t since=0;
    Byte* stream=nullptr;
    AAssetManager* assets=nullptr;

    static void* enter(void* self){
        static_cast<FramePump*>(self)->loop();
        return nullptr;
    }
    void notify(Status code){
        std::lock_guard<std::mutex> l(guard);
        status=code;
        changed.notify_one();
    }
    bool openContext(){
        connection=eglGetCurrentDisplay();
        EGLContext context=eglGetCurrentContext();
        EGLint id=0,n=0;
        if(connection==EGL_NO_DISPLAY||context==EGL_NO_CONTEXT||
           !eglQueryContext(connection,context,EGL_CONFIG_ID,&id))return false;
        EGLConfig config=nullptr;
        EGLint exact[]={EGL_CONFIG_ID,id,EGL_NONE};
        EGLint surface=0;
        if(!eglChooseConfig(connection,exact,&config,1,&n)||n<1||
           !eglGetConfigAttrib(connection,config,EGL_SURFACE_TYPE,&surface)||
           !(surface&EGL_PBUFFER_BIT))return false;
        EGLint attr[]={EGL_WIDTH,1,EGL_HEIGHT,1,EGL_NONE};
        target=eglCreatePbufferSurface(connection,config,attr);
        if(target==EGL_NO_SURFACE)return false;
        EGLint version[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
        producer=eglCreateContext(connection,config,context,version);
        return producer!=EGL_NO_CONTEXT;
    }
    void closeContext(){
        if(producer!=EGL_NO_CONTEXT)eglDestroyContext(connection,producer);
        if(target!=EGL_NO_SURFACE)eglDestroySurface(connection,target);
        producer=EGL_NO_CONTEXT;
        target=EGL_NO_SURFACE;
    }
    bool init(Byte* data,AAssetManager* mgr){
        stream=data;assets=mgr;
        if(openContext()&&!pthread_create(&thread,nullptr,enter,this)){
            {
                std::unique_lock<std::mutex> l(guard);
                changed.wait(l,[this]{return status!=starting;});
            }
            if(status==running)return true;
            pthread_join(thread,nullptr);
        }
        closeContext();
        if(status==failed)return false;
        // A GLES 3 driver without an offscreen configuration can still run
        // the same renderer synchronously on the window thread.
        status=unavailable;
        return display.init(data,mgr);
    }
    void readAhead(){
        const auto* c=display.pipe.c;
        auto& ground=display.land;
        if(!ground.pending(load(&c->mapKey)))return;
        // Never delay publication of the frame we just finished. Keep the
        // lock only for the work check so neither touch nor display waits on
        // file I/O. Bound by both elapsed time and a finite number of steps.
        const uint64_t until=nanos()+10000000;
        for(U pass=0;pass<24;++pass){
            {
                std::lock_guard<std::mutex> l(guard);
                if(stopping||submitted.recover||(work&&!pending&&!fences.retired))break;
            }
            if(load(&c->pressure)>=2||!ground.pending(load(&c->mapKey)))break;
            ground.readAhead();
            if(nanos()>=until)break;
        }
    }
    void loop(){
        pthread_setname_np(pthread_self(),"SceneComposer");
        if(!eglMakeCurrent(connection,target,target,producer)){
            notify(unavailable);
            return;
        }
        if(!display.init(stream,assets)){
            display.close();
            eglMakeCurrent(connection,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
            notify(failed);
            return;
        }
        glFinish();
        notify(running);
        for(;;){
            int w,h,index;
            {
                std::unique_lock<std::mutex> l(guard);
                changed.wait(l,[this]{return stopping||submitted.recover||(work&&!pending&&!fences.retired);});
                if(stopping)break;
                if(submitted.recover){
                    l.unlock();
                    glFinish();
                    l.lock();
                    submitted.synchronous=true;
                    submitted.release();
                    __android_log_print(ANDROID_LOG_WARN,"WorldDisplay","Page fence recovery after %u pages",asyncPages);
                    continue;
                }
                w=width;h=height;
                index=1-front;
                const Picture& shown=page[front];
                const float left=since&&shown.relief.valid&&shown.relief.scale>0.f?
                    shown.pace.fraction(shown.duration,nanos()-since):0.f;
                display.travel.visible(shown.relief.step,left,shown.camera);
                work=false;
            }
            Picture& p=page[index];
            display.exchange(p);
            if(display.w!=w||display.h!=h)display.resize(w,h);
            bool updated=display.produce(false);
            if(updated)display.describe(p);
            display.exchange(p);
            // Only the producer accesses submitted until pending is set.
            // workerUs measures CPU submission latency, excluding later polls.
            if(updated){
                const bool fallback=submitted.synchronous;
                submitted.submit();
                if(!fallback&&submitted.synchronous)
                    __android_log_print(ANDROID_LOG_WARN,"WorldDisplay","Page fence allocation unavailable");
                store(&display.pipe.c->workerUs,U((nanos()-p.timestamp)/1000));
            }
            {
                std::lock_guard<std::mutex> l(guard);
                if(updated)pending=true;
                aborted=!display.drawable;
                // Wake the window after submission, not while the producer
                // is filling the back page. A failed page can revoke display.
                if(updated||aborted){
                    U* stamp=&display.pipe.c->composerStamp;
                    store(stamp,load(stamp)+1);
                }
            }
            if(updated&&display.drawable)readAhead();
        }
        submitted.release();
        for(auto& p:page)p.destroy();
        display.close();
        eglMakeCurrent(connection,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        eglReleaseThread();
    }
    void resize(int w,int h){
        if(status!=running){display.resize(w,h);return;}
        std::lock_guard<std::mutex> l(guard);
        width=w;height=h;
        previous=0;since=0;
    }
    int tick(){
        if(status!=running)return display.tick();
        if(width<=0||height<=0)return 0;
        Control& c=*display.pipe.c;
        U active=load(&c.epoch),sequence=load(&c.frame);
        store(&c.heartbeat,load(&c.heartbeat)+1);
        uint64_t now;
        bool invalid;
        {
            std::lock_guard<std::mutex> l(guard);
            if(!fences.ready())store(&c.fencePolls,load(&c.fencePolls)+1);
            // The producer can finish between entering tick and taking the
            // lock. A time read before the lock can precede the new page
            // and wrap unsigned elapsed time, blanking a perfectly fresh frame.
            now=nanos();
            const bool waiting=pending&&submitted.ticket;
            const bool waited=waiting&&submitted.polls;
            if(pending&&submitted.ready()){
                if(waiting){
                    if(waited)++delayedPages;
                    if(++asyncPages%256==0)
                        __android_log_print(ANDROID_LOG_INFO,"WorldDisplay","Page fences %u delayed %u",asyncPages,delayedPages);
                }
                auto& old=page[front];
                auto& next=page[1-front];
                if(since&&old.epoch==active&&next.epoch==active&&next.duration>0.f){
                    const uint64_t dt=now-since;
                    const float left=old.pace.fraction(old.duration,dt);
                    // Carry the actual displayed plane into the next page, including
                    // the turn correction when the view changes.
                    Plane priorPlane=old.cameraAt(left);
                    next.unfinished=safeCarry(next.camera,priorPlane,left);
                    if(next.unfinished<left){
                        priorPlane=old.camera;
                        next.unfinished=safeCarry(next.camera,priorPlane,left);
                    }
                    if(next.sparks.valid&&old.sparks.valid&&next.sparks.span>0.f&&
                       (next.sparks.center-old.sparks.center).length2()<.01f)
                        next.sparks.span=std::min(480.f,next.sparks.span+left*old.sparks.span);
                    if(next.moving&&old.moving){
#ifdef MOBILE_STEP
                        const auto step=MOBILE_STEP(next.duration,float(next.sampled-old.sampled),
                                                    float(dt)*1.e-6f,old.pace.distance,next.unfinished);
                        next.duration=step.span;
                        next.pace.distance=step.distance;
                        next.pace.tail=step.tail;
#else
                        next.duration=next.pace.adjust(next.duration,float(next.sampled-old.sampled),old.pace,next.unfinished);
#endif
                        store(&c.motionSteps,load(&c.motionSteps)+1);
                        if(old.duration>0.f && float(dt)*.000001f>=old.duration+old.pace.tail+16.66f)
                            store(&c.motionHolds,load(&c.motionHolds)+1);
                    }
                    if(next.unfinished>0.f){
                        next.carryView(old,priorPlane);
                        store(&c.carryCount,load(&c.carryCount)+1);
                    }
                    store(&c.flowCount,load(&c.flowCount)+1);
                }
                if(old.timestamp)fences.retire();
                if(old.epoch!=next.epoch){
                    store(&c.contactChecks,0);store(&c.contactCuts,0);store(&c.focusChecks,0);
                    store(&c.priorDrift,0);store(&c.joinedDrift,0);store(&c.focusDrift,0);
                    store(&c.largestShift,0);store(&c.corrected,0);
                    store(&c.soleChecks,0);store(&c.focusSoles,0);
                    store(&c.soleBefore,0);store(&c.soleAfter,0);
                }
                front=1-front;
                pending=false;
                since=now;
            }
            invalid=aborted;
            if(zone!=active||sequence!=previous){
                work=true;
                previous=sequence;zone=active;
            }
            if(submitted.recover||(work&&!fences.retired))changed.notify_one();
        }
        const Picture& p=page[front];
        if(!active||!since||invalid||p.epoch!=active||p.world.w!=width||
           p.world.h!=height||now-p.timestamp>1400000000||load(&c.epoch)!=active){
            store(&c.accept,0);store(&c.uiAccepted,0);
            glBindFramebuffer(GL_FRAMEBUFFER,0);
            glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);
            return 0;
        }
        animate=display.present(p,width,height,since);
        fences.mark();
        if(p.approved>=2)store(&c.accept,active);
        store(&c.uiAccepted,p.gui.visible?active:0);
        return (!p.gui.visible&&load(&c.blocking)==active&&p.hud)?int(p.hud):0;
    }
    // Called only by the window thread after tick. A page may still be in
    // flight even if the guest hasn't published another frame.
    bool needsFrame(){
        if(status!=running)return true;
        std::lock_guard<std::mutex> l(guard);
        if(pending||fences.retired||!since||aborted)return true;
        const auto& p=page[front];
        if(!fittedView(p.playable,width))return true;
        return animate;
    }
    void close(bool current){
        if(status==running){
            if(current)glFinish();
            {
                std::lock_guard<std::mutex> l(guard);
                fences.release(current);
                stopping=true;
                changed.notify_one();
            }
            pthread_join(thread,nullptr);
            closeContext();
        }else if(current)display.close();
        else display.pipe.release();
    }
};
} // namespace world3d
