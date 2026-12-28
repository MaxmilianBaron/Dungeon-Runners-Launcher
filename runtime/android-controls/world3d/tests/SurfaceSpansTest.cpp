#include "../device/SurfaceSpans.hpp"
#include <cassert>
#include <cstdio>
using namespace world3d;

int main(){
    Mesh m{};m.fvf=0x112;m.ref=128;
    for(U f=0;f<(1u<<19);++f){
        m.flags=f;
        const U rest=f&~(BackCull|FrontCull|ClampX|ClampY);
        auto pick=SurfaceSpans::choose(m,true,false,true,true);
        if(!rest)assert(pick==solidPass);
        else if(rest==Alpha||rest==(Alpha|NoDepth))assert(pick==leafPass);
        else assert(pick==generalPass);
        assert(SurfaceSpans::choose(m,true,true,true,true)==generalPass);
        assert(SurfaceSpans::choose(m,true,false,false,false)==generalPass);
        assert(SurfaceSpans::choose(m,false,false,true,false)==generalPass);
    }
    m.flags=Alpha;
    for(U ref=0;ref<256;++ref){
        m.ref=ref;
        assert((SurfaceSpans::choose(m,false,false,true,true)==leafPass)==(ref==128));
    }
    m.ref=128;m.extra=3;
    assert(SurfaceSpans::choose(m,true,false,true,true)==generalPass);
    m.extra=0;m.source=2;
    assert(SurfaceSpans::choose(m,true,false,true,true)==generalPass);
    m.source=0;m.fvf=0x152;
    assert(SurfaceSpans::choose(m,true,false,true,true)==generalPass);
    Plan p;InstanceRuns runs;std::vector<Byte> replaced(20),out;
    p.items.resize(20);runs.size.assign(20,1);
    for(auto& q:p.items)q.visible=true;
    p.items[2].actor=true;p.items[4].visible=false;p.items[8].cover=true;
    replaced[9]=1;runs.size[11]=0;runs.size[13]=5;runs.size[16]=2;
    auto classify=[](U i){
        if(i<6||i==13)return solidPass;
        if(i==10||i==14||i==17||i==19)return generalPass;
        return leafPass;
    };
    assert(SurfaceSpans::assign(out,p,runs,replaced,20,classify)==17);
    assert(out==std::vector<Byte>({1,1,0,1,0,1,0,0,0,0,0,0,0,1,0,0,0,0,0,0}));
    runs.size[15]=2;runs.size[18]=4;
    assert(SurfaceSpans::assign(out,p,runs,replaced,20,classify)==17);
    assert(out==std::vector<Byte>({1,1,0,1,0,1,0,0,0,0,0,0,0,1,0,2,2,0,2,0}));
    assert(SurfaceSpans::assign(out,p,runs,replaced,0,classify)==0);
    assert(out.empty());
    std::puts("Surface spans: 524288 flag patterns, 256 thresholds and mixed object runs");
}
