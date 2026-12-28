#include "../device/MeshBank.hpp"
#include <cassert>
#include <cstdio>
#include <vector>
using namespace world3d;
int main(){
    std::vector<Byte> arena(bankCapacity);
    MeshBank a;
    MeshBank::Range r{7,109,42,15,12,0,3,44,1,32};
    U n=align4(3*32+6);
    U fills=0;
    auto complete=[&](Byte* p){++fills;std::memset(p,Byte(fills),n);return true;};
    assert(a.reuse(r,1,n,complete)==0);
    a.reset(arena.data());
    for(int k=0;k<8;++k)assert(a.reuse(r,1,n,complete)==0);
    assert(a.reuse(r,2,n,complete)==capacity&&a.hits==0);
    assert(a.reuse(r,3,n,complete)==capacity&&a.size==n&&a.saved==n&&fills==1);
    auto previous=r;
    ++r.verticesVersion;
    assert(a.reuse(r,4,n,complete)==0);
    assert(a.reuse(r,5,n,complete)==capacity+n&&fills==2);
    ++r.indicesVersion;
    assert(a.reuse(r,6,n,complete)==0);
    assert(!a.reuse(r,7,n,[](Byte*){return false;})&&a.size==2*n);
    assert(a.reuse(r,8,n,complete)==capacity+2*n);
    assert(a.reuse(previous,9,n,complete)==capacity&&arena[0]==1);
    ++r.vb;++r.ib;
    assert(!a.reuse(r,10,n,complete));
    assert(!a.reuse(r,11,bankCapacity,complete));
    assert(a.size==3*n&&fills==3);
    Frame f{};f.length=payload;
    Mesh m{};m.start=capacity;m.fvf=0x112;m.vertices=3;m.triangles=1;
    assert(!valid(m,f));
    assert(!valid(m,f,{nullptr,n}));
    assert(valid(m,f,{arena.data(),n}));
    assert(gpuOffset(m,4096)==4096);
    assert(!valid(m,f,{arena.data(),n-3}));
    m.start+=n;
    assert(!valid(m,f,{arena.data(),n}));
    assert(valid(m,f,{arena.data(),2*n}));
    assert((MeshPool{arena.data(),2*n}.at(nullptr,m)[0]==2));
    m.start=0xfffffffcu;
    assert(!valid(m,f,{arena.data(),bankCapacity}));
    a.reset(arena.data());
    assert(!a.reuse(previous,12,n,complete)&&a.hits==0&&a.saved==0);
    auto fill=[&](Byte* p){std::memset(p,0x33,n);return true;};
    assert(a.reuse(previous,13,n,fill)==capacity);
    ++previous.vb;
    assert(!a.reuse(previous,13,n,fill));
    assert(a.reuse(previous,14,n,fill)==capacity&&a.size==n&&a.collapsed==n);
    ++previous.vb;
    assert(!a.reuse(previous,14,n,fill));
    assert(a.reuse(previous,15,n,[&](Byte* ptr){fill(ptr);ptr[1]=0x27;return true;})==capacity+n);
    assert(a.size==n*2&&a.collapsed==n);
    a.reset(arena.data());
    assert(!a.collapsed);
    r.vb=0;
    assert(!a.reuse(r,13,n,complete)&&!a.reuse(r,14,n,complete)&&!a.size);
    std::puts("Geometry cache: revision, lifetime, packing failure, generation and bounds passed");
}
