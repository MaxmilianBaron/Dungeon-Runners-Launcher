#ifdef NDEBUG
#error HUD benchmark requires assertions enabled
#endif
#ifdef HUD_REFERENCE
#include HUD_REFERENCE
#else
#include "../device/HudScene.hpp"
#endif
#include <cassert>
#include <cstdio>
#include <ctime>
#include <vector>
using namespace world3d;

static double micros(){
    timespec t{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t);
    return t.tv_sec*1e6+t.tv_nsec/1000.;
}
int main(){
    HudHistory history;
    Frame f{};
    f.epoch=7;f.generation=3;f.viewWidth=960;f.viewHeight=720;f.uiCount=74;
    Panel p{};
    p.fvf=0x142;p.primitive=4;p.count=24;p.rightBottom=960|(720u<<16);
    p.mvp.a[0]=p.mvp.a[5]=p.mvp.a[10]=p.mvp.a[15]=1;
    const unsigned size=stride(p.fvf)*p.count;
    std::vector<Byte> src(size*f.uiCount);
    uint64_t tickets[2]{};
    for(unsigned change:{74u,73u,0u}){
        unsigned repaired=0;
        double start=micros();
        for(unsigned n=0;n<2002;n++){
            auto& ticket=tickets[n%2];
            assert(history.begin(ticket,f,960,720));
            for(unsigned i=0;i<f.uiCount;i++){
                p.start=i*size;p.tint=i;
                if(i==change)src[p.start+12]=Byte((n/2)&1);
                assert(history.next->append(history.prior,p,src.data()+p.start,1,0));
            }
            auto damage=history.next->finish(history.prior);
            if(n>=2&&!damage.empty())++repaired;
            ticket=history.commit();
            if(n==1)start=micros();
        }
        assert(repaired==(change==74?0u:2000u));
        std::printf("%.3f ",(micros()-start)/2000);
    }
    std::puts("");
}
