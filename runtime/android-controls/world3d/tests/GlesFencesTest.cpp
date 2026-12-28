#include <cassert>
#include <cstdio>
#include <cstdint>
#include <vector>

// Deterministic GL queue for the two scheduling policies. IDs only belong
// to this test. Never load a driver from a portable host-side unit test.
using GLsync=unsigned*;
using GLenum=unsigned;
enum : GLenum { GL_ALREADY_SIGNALED=1,GL_CONDITION_SATISFIED,GL_TIMEOUT_EXPIRED,
               GL_WAIT_FAILED,GL_SYNC_FLUSH_COMMANDS_BIT,GL_SYNC_GPU_COMMANDS_COMPLETE };
static unsigned work=0,done=0,waits=0,flushes=0,finishes=0,alive=0,peak=0;
static bool exhausted=false;
static bool signalOnWait=false;
static GLenum response=GL_ALREADY_SIGNALED;
static GLsync glFenceSync(GLenum how,unsigned flags){
    assert(how==GL_SYNC_GPU_COMMANDS_COMPLETE&&!flags);
    if(exhausted)return nullptr;
    ++alive;
    return new unsigned(work);
}
static void glDeleteSync(GLsync s){assert(alive);delete s;--alive;}
static void glFlush(){++flushes;}
static void glFinish(){++finishes;done=work;}
static GLenum glClientWaitSync(GLsync fence,unsigned flags,uint64_t time){
    assert(fence&&((flags==0&&!time)||(flags==GL_SYNC_FLUSH_COMMANDS_BIT&&time>0)));
    ++waits;
    if(signalOnWait&&time){done=*fence;return GL_CONDITION_SATISFIED;}
    if(response==GL_ALREADY_SIGNALED||response==GL_CONDITION_SATISFIED)done=*fence;
    return response;
}
#include "../device/GlesFences.hpp"
using namespace world3d;
static void check(unsigned count){
    DrawWindow window;
    work=done=waits=flushes=finishes=peak=0;
    window.init("PowerVR Rogue GE8320");
    for(unsigned i=1;i<=count;++i){
        work=i;
        if(work-done>peak)peak=work-done;
        assert(peak<=DrawWindow::capacity);
        window.submit(i);
        assert(alive<=1);
    }
    window.drain();
    assert(alive==0);
}
int main(){
    PublishedPage page;
    page.submit();
    assert(flushes==1&&alive==1&&!finishes);
    response=GL_TIMEOUT_EXPIRED;
    for(int i=0;i<3;i++)assert(!page.ready()&&!page.recover);
    response=GL_CONDITION_SATISFIED;
    assert(page.ready()&&!alive&&!page.polls&&!finishes);
    for(auto error:{GL_WAIT_FAILED,GL_TIMEOUT_EXPIRED}){
        page.submit();
        response=error;
        for(int i=0;i<4;i++)assert(!page.ready());
        assert(page.recover&&alive==1&&!finishes);
        response=GL_ALREADY_SIGNALED;
        assert(!page.ready());
        glFinish();
        page.release();
        assert(page.ready()&&!alive);
        finishes=0;
    }
    exhausted=true;
    page.submit();
    assert(page.ready()&&finishes==1&&page.synchronous);
    exhausted=false;
    page.submit();
    assert(page.ready()&&finishes==2&&!alive);
    PublishedPage abandoned;
    abandoned.submit();
    abandoned.release();
    assert(!alive);
    for(GLenum state:{GL_ALREADY_SIGNALED,GL_CONDITION_SATISFIED,GL_WAIT_FAILED,GL_TIMEOUT_EXPIRED}){
        response=state;
        for(unsigned n:{1u,63u,64u,65u,127u,128u,129u,1024u,4096u})check(n);
    }
    response=GL_ALREADY_SIGNALED;
    check(128);
    assert(waits==2&&!finishes&&flushes==2);
    response=GL_TIMEOUT_EXPIRED;
    signalOnWait=true;
    check(128);
    assert(waits==4&&!finishes&&done==128);
    signalOnWait=false;
    check(128);
    assert(waits==4&&finishes==2);
    exhausted=true;
    check(4096);
    assert(finishes==64&&peak==64);
    exhausted=false;
    DrawWindow native;
    for(const char* type:std::vector<const char*>{nullptr,"Adreno","Mali","PowerVR Rogue GE8300"}){
        flushes=finishes=waits=0;
        native.init(type);
        for(unsigned i=1;i<=512;++i)native.submit(i);
        native.drain();
        assert(!finishes&&!waits&&flushes==(native.flushGroups?4u:0u));
    }
    PageFences window;
    work=done=waits=flushes=finishes=0;
    response=GL_ALREADY_SIGNALED;
    for(unsigned i=1;i<=120;++i){
        work=i;
        window.mark();assert(alive==1);
    }
    window.retire();
    assert(window.ready()&&done==120&&waits==1&&!finishes&&!flushes&&!alive);
    response=GL_TIMEOUT_EXPIRED;
    work=121;
    window.mark();window.retire();
    assert(window.retired&&flushes==1&&waits==2);
    work=122;
    window.mark();
    assert(!window.ready()&&alive==2);
    response=GL_CONDITION_SATISFIED;
    assert(window.ready()&&done==121&&alive==1);
    window.retire();assert(window.ready()&&done==122&&!alive);
    response=GL_TIMEOUT_EXPIRED;
    ++work;window.mark();window.retire();
    for(unsigned i=1;i<11;++i)assert(!window.ready());
    assert(window.ready()&&finishes==1&&done==work);
    response=GL_WAIT_FAILED;
    ++work;window.mark();window.retire();
    assert(window.ready()&&finishes==2&&done==work);
    exhausted=true;
    ++work;window.mark();window.retire();assert(finishes==3&&done==work);
    exhausted=false;
    ++work;window.mark();window.release(true);assert(!alive);
    std::puts("GLES: bounded worker queue, page lifetime, polling, error and timeout fallbacks passed.");
}
