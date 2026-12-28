#include "../device/Motion.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;
static Vec onDisplay(const GroundContacts& c,const Plane& camera,float left) {
    GroundContacts::Corrections offsets{};
    c.evaluate(camera,left,offsets);
    const auto& s=c.steps[1];
    return s.feet.uv+s.screen*left+Vec{offsets[1].x,offsets[1].y,0};
}
static float pixels(Vec v){return std::hypot(v.x*1600,v.y*720);}
int main(){
    std::array<Byte,8*32> src{};
    Volume body;
    for(int i=0;i<8;i++){
        Vec p={i&1?3.f:-3.f,i&2?1.f:-1.f,i&4?16.f:0.f};
        std::memcpy(src.data()+i*32,&p,12);body.include(p);
    }
    Mesh m{};m.start=capacity;m.fvf=0x112;m.vertices=8;m.source=2;
    m.model.a[0]=m.model.a[5]=m.model.a[10]=m.model.a[15]=1;
    Matrix vp{};vp.a[0]=vp.a[5]=.08f;vp.a[9]=.05f;vp.a[15]=2;
    Footprint contact;
    U budget=8;
    contact.sample(nullptr,m,vp,{src.data(),U(src.size())},body,budget);
    assert(!budget&&contact.count==4&&contact.base.length2()<1.e-7f);
    assert(pixels(contact.uv-Vec{.5f,.5f,0})<.001f);
    Footprint empty;
    m.source=0;budget=8;
    empty.sample(nullptr,m,vp,{src.data(),U(src.size())},body,budget);
    assert(!empty.count&&budget==8);
    m.source=2;budget=7;
    empty.sample(nullptr,m,vp,{src.data(),U(src.size())},body,budget);
    assert(!empty.count&&budget==7);
    std::mt19937 rnd(3319);
    std::uniform_real_distribution<float> p(-1.f,1.f);
    float oldError=0,newError=0;
    for(int i=0;i<1400;i++){
        Plane first{{1.f,0.f,.03f*p(rnd), 0.f,1.f,.04f*p(rnd), .02f*p(rnd),.03f*p(rnd),1.f}};
        Plane next{{1.f,.008f,.016f*p(rnd), -.005f,1.f,.03f*p(rnd), .03f*p(rnd),.02f*p(rnd),1.f}};
        float phase=.45f+.43f*p(rnd);
        GroundContacts a,b;
        a.add(first,{.5f,.5f,0},{.013f*p(rnd),.012f*p(rnd),0},0,7,true,true);
        a.steps[1].feet=contact;
        Vec pose=contact.uv;
        assert(mapFoot(next,contact.uv,pose));
        Vec sway{p(rnd)*.009f,p(rnd)*.010f,0};
        b.add(next,pose+sway,contact.uv-pose,8,0,true,true);
        b.steps[1].feet={contact.base,pose,4};
        Vec last=onDisplay(a,first,phase);
        auto result=b.inherit(next,a,phase,first,1600,720);
        assert(result.checked==1&&!result.skipped&&result.soles==1&&result.followSoles==1);
        Plane full=continueGround(next,first,phase);
        float err=pixels(onDisplay(b,full,1)-last);
        oldError=std::max(oldError,result.soleBefore);
        newError=std::max(newError,err);
        assert(pixels(onDisplay(b,full,0)-pose)<.001f);
        b.steps[1].feet.base.x+=.6f;
        assert(!b.inherit(next,a,phase,first,1600,720).soles);
        b.steps[1].feet.base=contact.base;
        b.steps[1].planted=false;
        assert(!b.inherit(next,a,phase,first,1600,720).soles);
    }
    assert(oldError>10&&newError<.003f);
    std::printf("1400 planted boot handovers, movement, flight and rigid attachment exclusions. Before %.4f, after %.6f px\n",oldError,newError);
}
