#include "../device/Figure.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;

static bool refBounds(const Byte* src,const Mesh& m,Volume& out) {
    for(U i=0;i<m.vertices;i++){
        Vec p;
        std::memcpy(&p,src+m.start+i*stride(m.fvf),12);
        if(!(std::abs(p.x)<1e7f&&std::abs(p.y)<1e7f&&std::abs(p.z)<1e7f))return false;
        out.include(p);
    }
    return true;
}
static void check(Volume expected,Volume actual){
    auto same=[](Vec l,Vec r){return l.x==r.x&&l.y==r.y&&l.z==r.z;};
    assert(same(expected.lo,actual.lo)&&same(expected.hi,actual.hi));
}
static U exercise(){
    std::mt19937 rand(55271);
    U trials=0;
    for(U fmt:{0x112,0x152,0x242,0x142,0x144,0x102,0x104,0x42,0x44,0x1c4,0x1c2,0x252,0x212}){
        for(U i=0;i<96;i++){
            Mesh m{};m.fvf=fmt;m.start=(i%4)*4;
            m.vertices=i<18?i+1:3+rand()%900;
            std::vector<Byte> bytes(m.start+stride(fmt)*m.vertices,0xff);
            for(U j=0;j<m.vertices;++j){
                Vec v{float(int(rand()%9000)-4500)/13.f,float(int(rand()%30)-15),float(int(rand()%67890)-30000)/7.f};
                std::memcpy(bytes.data()+m.start+j*stride(fmt),&v,12);
            }
            auto compare=[&]{
                Volume reference,actual;
                if(i%5==1)reference.include(Vec{-121.f,11.f,522.f});
                actual=reference;
                bool ok=refBounds(bytes.data(),m,reference);
                assert(ok==actual.bounds(bytes.data(),m));
                if(ok)check(reference,actual);
                ++trials;
            };
            compare();
            constexpr U invalid[]={0x7f800000,0xff800000,0x7fc00000,0x7f800001,
                                   0xffc00000,0xff800001,0x4b189680,0xcb189680};
            for(U word:invalid){
                U pos=m.start+rand()%m.vertices*stride(fmt)+(rand()%3)*4;
                U old;
                std::memcpy(&old,bytes.data()+pos,4);
                std::memcpy(bytes.data()+pos,&word,4);compare();
                std::memcpy(bytes.data()+pos,&old,4);
            }
            for(U q:{0u,0x80000000u,1u,0x80000001u,0x4b18967fu,0xcb18967fu}){
                for(U j=0;j<m.vertices;j++)std::memcpy(bytes.data()+m.start+j*stride(fmt),&q,4);
                compare();
            }
        }
    }
    return trials;
}
#ifndef BOUNDS_BENCH
int main(){
    std::printf("Bounds: %u exact ranges in 13 vertex layouts, including rejected coordinates.\n",exercise());
}
#endif
