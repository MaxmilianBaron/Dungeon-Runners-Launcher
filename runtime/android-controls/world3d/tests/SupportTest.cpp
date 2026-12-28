#include "../device/Motion.hpp"
#include <cassert>
#include <cstdio>
using namespace world3d;
int main(){
    float z=0;
    Vec a{0,0,9},b{4,0,11},c{0,4,9};
    assert(Support::height({2,1,25},a,b,c,z)&&z==10.f);
    assert(Support::height({2,1,25},a,c,b,z)&&z==10.f);
    assert(!Support::height({3,2,10},a,b,c,z));
    assert(!Support::height({2,1,10},a,b,b,z));
    assert(!Support::height({1,1,10},a,b,{0,4,70},z));
    std::array<Byte,104> data{};
    auto put=[&](size_t k,const Vec& v){std::memcpy(data.data()+k*32,&v,12);};
    put(0,a);put(1,b);put(2,c);
    uint16_t faces[3]={0,1,2};
    std::memcpy(data.data()+96,faces,6);
    Mesh m{};m.start=capacity;m.fvf=0x112;m.vertices=3;m.triangles=1;
    m.model.a[0]=m.model.a[5]=m.model.a[10]=m.model.a[15]=1;
    MeshPool bank{data.data(),U(data.size())};
    std::vector<Piece> hits(1);hits[0].visible=true;
    VolumeCache cache;
    Frame f{};f.epoch=74;f.generation=3;
    cache.begin(f,bank);
    Volume local;
    assert(cache.read(nullptr,m,local)&&!cache.hits&&local.hi.z==11);
    hits[0].bounds=local;
    Vec feet{2,1,10.45f};U budget=8000;
    assert(Support::locate(feet,nullptr,&m,hits,bank,budget)&&feet.z==10.f);
    const float prior=10.f,lower=9.f;
    for(float lift:{1.62f,1.67f,1.95f}){
        feet.z=prior+lift;
        assert(!Support::locate(feet,nullptr,&m,hits,bank,budget));
        assert(!Support::locate(feet,nullptr,&m,hits,bank,budget,nullptr,&lower));
        assert(Support::locate(feet,nullptr,&m,hits,bank,budget,nullptr,&prior)&&feet.z==prior);
    }
    feet.z=13.f;
    assert(!Support::locate(feet,nullptr,&m,hits,bank,budget,nullptr,&prior));
    feet.z=10.f;
    for(auto mask:{Blend,NoWrite,NoDepth,Shadow}){
        m.flags=mask;
        assert(!Support::locate(feet,nullptr,&m,hits,bank,budget));
    }
    m.flags=0;feet.z=16.f;
    assert(!Support::locate(feet,nullptr,&m,hits,bank,budget)&&feet.z==16.f);
    feet.z=10.f;data[100]=0xff;
    assert(!Support::locate(feet,nullptr,&m,hits,bank,budget));
    assert(cache.read(nullptr,m,local)&&cache.hits==1);
    put(1,{2,0,12});++f.generation;cache.begin(f,bank);local={};
    assert(cache.read(nullptr,m,local)&&!cache.hits&&local.hi.z==12);
    put(1,{4,0,19});++f.epoch;cache.begin(f,bank);local={};
    assert(cache.read(nullptr,m,local)&&!cache.hits&&local.hi.z==19);
    Plan p;auto& actor=p.figures.emplace_back();
    actor.bounds.lo={-2,-2,0};actor.bounds.hi={2,2,19};
    actor.pivot={0,0,7};actor.core=1;actor.coreIdentity=31;
    Piece adjacent;adjacent.bounds.lo={-2,-1,0};adjacent.bounds.hi={2,1,6};
    assert(p.grouping(adjacent,2,52)==-1);
    adjacent.bounds.lo={0,-1,0};adjacent.bounds.hi={4,1,14};
    assert(p.grouping(adjacent,1,31)==-1);
    adjacent.bounds.lo={-2,-1,0};adjacent.bounds.hi={2,1,14};
    assert(p.grouping(adjacent,1,31)==0);
    puts("Sloped ground, room surfaces, animation clearance, epoch invalidation and crossed companions passed.");
}
