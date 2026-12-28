#include "../device/Motion.hpp"
#include <cassert>
#include <cstdio>
#include <random>
#include <set>
using namespace world3d;
static Matrix view(float angle){
    Matrix v{};
    float c=std::cos(angle),s=std::sin(angle);
    v.a[0]=c*.009f;v.a[1]=-s*.006f;
    v.a[4]=s*.009f;v.a[5]=c*.006f;
    v.a[9]=.008f;v.a[15]=1;
    return v;
}
static Figure actor(Vec p,const Matrix& v){
    Figure b;
    b.identity=123;
    b.bounds.lo=p-Vec{2,2,0};
    b.bounds.hi=p+Vec{2,2,5};
    b.place(v);
    float x=(b.center.x+1)*.5f,y=(b.center.y+1)*.5f;
    b.rect={x-.011f,y-.01f,x+.011f,y+.045f};
    b.supported=true;
    return b;
}
static void exclusive(const Motion& m){
    std::set<U> used;
    for(auto k:m.assignment)if(k!=Correspondence::none)assert(used.insert(k).second);
}
int main(){
    std::mt19937 gen(2315);
    U matches=0,byMotion=0;
    for(U trial=0;trial<800;++trial) {
        Motion m;
        Frame f{};f.epoch=44;f.time=100;
        float speed=.014f+.0001f*(gen()%440);
        float start=-speed*570;
        // Two visually identical creatures run towards each other. In the
        // middle each one is nearer the previous position of the other.
        // Shuffle renderer submission order without changing their motion.
        bool previousReversed=false;
        for(int frame=0;frame<8;++frame){
            float a=start+speed*160*frame;
            auto vp=view(.09f*frame);
            Plan p;
            bool reversed=gen()&1;
            p.figures={actor({a,.5f,0},vp),actor({-a,-.5f,0},vp)};
            if(reversed)std::swap(p.figures[0],p.figures[1]);
            auto old=m.old;
            m.prepare(p,vp,f,1600,720);
            exclusive(m);
            if(frame){
                assert(m.assignment.size()==2);
                for(U i=0;i<2;++i){
                    U k=m.assignment[i];
                    assert(k!=Correspondence::none);
                    assert(old[k].group==(i^(reversed!=previousReversed)));
                    ++matches;
                }
                byMotion+=m.matches.changed+m.matches.resolved;
            }
            previousReversed=reversed;
            f.time+=160;
        }
    }
    assert(byMotion>1200);
    // No reliable velocity on first sight or after re-entry. Never guess.
    Motion m;
    auto v=view(0);
    Frame f{};f.epoch=10;f.time=123;
    Plan p;
    auto run=[&](std::initializer_list<Vec> points,U ms){
        p.figures.clear();
        for(Vec a:points)p.figures.push_back(actor(a,v));
        f.time+=ms;
        m.prepare(p,v,f,1600,720);
        exclusive(m);
    };
    run({{-3,0},{3,0}},100);
    run({{0,1},{0,-1}},100);
    assert(m.guarded==2&&m.old.size()==2);
    run({{105,2}},190);
    assert(m.assignment[0]==Correspondence::none);
    // Identical positions lose their old labels instead of swapping rigid parts.
    run({{-8,0},{8,0}},139);
    run({{0,0},{0,0}},160);
    assert(m.guarded==2);
    // Stable neighbour locks, letting one small adjacent step resolve.
    run({{10,0},{12,0}},800);
    run({{10,0},{10.99f,0}},134);
    assert(m.matches.resolved==1&&m.matches.total==2);
    run({{10,0},{12,0}},700);
    // Never carry velocity through an epoch, a stall or a teleport.
    assert(m.duration==0&&m.assignment.empty());
    f.epoch++;
    run({{11,0},{13,0}},160);
    assert(m.duration==0&&m.old[0].history==0);
    Track s{},d{};
    s.planted=true;d.planted=true;
    s.anchor={0,0,0};d.anchor={7,1,1};d.observe(s,167);
    assert(d.history==1&&d.advance(167).length2()==0);
    s.anchor={13,1,1};s.observe(d,151);
    assert(s.history==2&&s.advance(170).length2()>1);
    assert(s.advance(400).length2()==0&&s.advance(10).length2()==0);
    Track turn{};turn.planted=true;turn.anchor={13,8,1};turn.observe(s,150);
    assert(turn.advance(150).length2()==0);
    Track air{};air.anchor={20,1,1};air.observe(s,150);
    assert(air.history==0);
    std::printf("Crossings: %u measured pairs, %u links recovered or corrected, no swaps\n",matches,byMotion);
}
