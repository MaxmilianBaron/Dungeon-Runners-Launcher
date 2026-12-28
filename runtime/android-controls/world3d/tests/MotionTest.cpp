#include "../device/Motion.hpp"
#include <cassert>
#include <cstdio>
using namespace world3d;
static bool near(float a,float b){return std::abs(a-b)<.00025f;}
static Matrix identity(){
    Matrix m{};
    m.a[0]=m.a[5]=m.a[10]=m.a[15]=1;
    return m;
}
int main(){
    Matrix original=identity(), dest=identity();
    dest.a[12]=.32f;dest.a[13]=-.13f;
    Plane warp;
    assert(warp.between(original,dest,8));
    assert(near(warp.a[6],.32f)&&near(warp.a[7],-.13f));
    Plane forward=Plane::ground({{1.8f,.2f,0,.4f,.1f,2,0,.04f,0,0,1,.06f,8,2,4,50}},.3f);
    Plane reverse;
    assert(forward.inverse(reverse));
    Plane check=forward*reverse;
    for(int i=0;i<9;i++)assert(near(check.a[i],i%4==0?1:0));
    assert(!warp.between(Matrix{},dest,8));
    Plan p;Motion m;
    p.figures.emplace_back();
    auto& actor=p.figures.front();
    actor.rect={.1f,.2f,.3f,.6f};actor.anchor={0,0,4};actor.center={0,0,1};
    actor.bounds.lo={0,0,0};actor.bounds.hi={3,4,15};actor.identity=25;
    Frame f{};f.epoch=5;f.time=100;
    m.prepare(p,original,f,1600,720);
    assert(m.old.size()==1&&m.remain(0)==0);
    f.time+=160;actor.center={.32f,-.13f,1};
    m.prepare(p,dest,f,1600,720);
    assert(near(m.remain(0),1)&&near(m.remain(80),.5f)&&m.remain(162)==0);
    assert(near(m.old.front().step.x,-.16f)&&near(m.old.front().step.y,.065f));
    f.time+=135;actor.identity=36;actor.center.x+=.12f;
    m.prepare(p,dest,f,1600,720);
    assert(m.remain(0)==0);
    f.epoch++;f.time+=126;actor.center.x+=.12f;
    m.prepare(p,original,f,1600,720);
    assert(m.remain(0)==0);
    f.time+=800;
    m.prepare(p,dest,f,1600,720);
    assert(m.remain(0)==0);
    m.reset();assert(m.old.empty());
    // Coincident screen rectangles still represent distinct 3D bodies.
    for(unsigned n=1;n<=64;n++){
        p.figures.resize(n,p.figures.front());
        for(unsigned i=0;i<n;++i){
            p.figures[i].identity=i+1;
            p.figures[i].center.z=float(i+1);
        }
        f.time+=100;
        m.prepare(p,dest,f,1600,720);
        assert(m.old.size()==n);
        for(unsigned i=0;i<n;++i)assert(m.old[i].identity==i+1);
    }
    puts("Motion, camera, cut, identity and coincident actors passed.");
}
