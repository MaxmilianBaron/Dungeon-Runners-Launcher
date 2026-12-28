#include "../device/Motion.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;
static bool close(float a,float b){return std::abs(a-b)<.00003f;}
static Matrix projection() {
    Matrix vp{};
    vp.a[0]=vp.a[5]=.0125f;
    vp.a[9]=.015f;
    vp.a[15]=1.f;
    return vp;
}
static Figure actor(float x,float y,float feet=0){
    Figure f;
    f.identity=111;
    f.bounds.lo={x-3,y-3,feet};
    f.bounds.hi={x+3,y+3,feet+19};
    f.place(projection());
    float l=.5f+.00625f*x,t=.5f+.00625f*y;
    f.rect={l-.04f,t-.01f,l+.04f,t+.2f};
    f.rect.align(1600,720);
    return f;
}
int main(){
    Plan p;Motion m;
    Frame f{};f.epoch=7;f.time=100;
    p.figures={actor(-6,0),actor(6,0)};
    m.prepare(p,projection(),f,1600,720);
    assert(m.old.size()==2);
    p.figures={actor(4,0),actor(-4,0)};
    f.time+=160;m.prepare(p,projection(),f,1600,720);
    assert(m.old.size()==2&&m.assignment[0]==1&&m.assignment[1]==0);
    assert(close(m.old.front().step.x,.0125f)&&close(m.old.back().step.x,-.0125f));
    // Both look identical and have the same distance to each prior pose.
    // They must not be animated towards an arbitrary old location.
    p.figures={actor(0,-2),actor(0,2)};
    f.time+=150;m.prepare(p,projection(),f,1600,720);
    assert(m.guarded==2);
    for(auto& q:m.old)assert(!q.step.x&&!q.step.y);
    // Equipment reaching below the feet leaves the character grounded.
    auto person=actor(0,5);
    Piece gear;gear.bounds.lo={-7,1,-17};gear.bounds.hi={5,4,22};
    person.add(gear,Mesh{});
    assert(person.anchor.z==0&&person.body.lo.z==0&&person.bounds.lo.z<0);
    // An idle jump in animation bounds must not drag the feet off the floor.
    m.reset();
    p.figures={actor(0,0)};
    f.time+=160;m.prepare(p,projection(),f,1600,720);
    p.figures={actor(.2f,.1f,9)};
    f.time+=160;m.prepare(p,projection(),f,1600,720);
    for(auto& q:m.old)assert(!q.step.x&&!q.step.y);
    Plane a,b;a.a[6]=.19f;b.a[6]=.22f;
    float left=remaining(200.f,125000000u);
    assert(close(left,.375f));
    auto combined=continueGround(b,a,left);
    assert(close(combined.a[6],.22f+.19f*.375f));
    assert(!remaining(165.f,199000000u));
    m.reset();
    p.figures={actor(0,0)};
    for(int i=0;i<3;i++){
        p.figures={actor(7.f*i,0)};
        f.time+=160;
        m.prepare(p,projection(),f,1600,720);
    }
    for(auto& q:m.old)assert(close(q.step.x,-7.f*.00625f)&&!q.step.y);
    std::puts("Foot contacts, overlapping figures, equal-cost paths, attachment swing and uneven frame timing passed.");
}
