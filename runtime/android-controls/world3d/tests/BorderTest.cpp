#include "../device/Border.hpp"
#include <cassert>
#include <random>
#include <cstdio>
using namespace world3d;
int main(){
    std::mt19937 engine(3421);
    std::uniform_real_distribution<float> rd(-1,1);
    unsigned visible=0,edge=0;
    for(int trial=0;trial<80000;++trial){
        Matrix p{},m{};
        for(float& a:p.a)a=rd(engine);
        for(float& a:m.a)a=rd(engine);
        p.a[15]*=trial%7?6.f:100000.f;
        for(int k=12;k<15;++k)m.a[k]*=42.f;
        Volume shape;
        shape.include(Vec{rd(engine)*11.f,rd(engine)*10.f,rd(engine)*20.f});
        shape.include(Vec{rd(engine)*11.f,rd(engine)*10.f,rd(engine)*20.f});
        Piece live{};live.projectTo(p,shape,m);
        Border sample;sample.set(m,shape);
        for(float aspect:{.48f,.6f,.749f,.992f}){
            unsigned bits=sample.projectTo(p,aspect);
            assert(bool(bits)==live.visible);
            if(!live.visible)continue;
            ++visible;
            assert(bool(bits&Border::left)==(live.rect.l<(1-aspect)*.5f));
            assert(bool(bits&Border::right)==(live.rect.r>(1+aspect)*.5f));
            if(bits>1)++edge;
        }
    }
    assert(edge>5000&&visible>edge);
    printf("320000 wide viewport checks, %u visible, %u clipped to the margins\n",visible,edge);
}
