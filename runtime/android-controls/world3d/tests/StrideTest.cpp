#include "../device/Motion.hpp"
#include <cassert>
#include <cstdio>

using namespace world3d;
static Figure actor(float x,U id=71,U style=4,float z=10.f){
    Figure g;g.identity=id;
    g.rect={.4f,.3f,.6f,.7f};
    g.bounds.lo={x-1,3,z};g.bounds.hi={x+1,5,z+18.f};
    for(U t=0;t<6;t++){
        Mesh m{};
        m.source=2;m.vertices=110+t;m.triangles=65;
        m.material=t==5?id:t+style;
        g.outfit.add(m);g.outfit.add(m);
    }
    assert(g.outfit.count==6);
    return g;
}
struct Sample {
    Plan p;Motion m;Frame f{};
    Sample(){
        f.time=300;f.epoch=14;f.generation=3;
        f.view.a[0]=f.view.a[5]=f.view.a[10]=f.view.a[15]=1;
        p.figures={actor(0)};
        Figure* g=frame(0,0);
        assert(g&&!g->linkSpan);
        (void)g;
    }
    Figure* frame(float camera,U interval){
        Matrix vp{};vp.a[0]=vp.a[5]=1;vp.a[15]=100;
        vp.a[12]=f.view.a[12]=-camera;
        f.time+=interval;
        auto* g=p.focus.choose(p.figures,vp,f);
        p.focused=p.measuredFloor=g!=nullptr;
        if(g){g->supported=true;p.groundZ=g->anchor.z;}
        m.prepare(p,vp,f,1600,720);
        return g;
    }
};
int main(){
    struct Crossing {U ms;float step,pan;};
    for(auto c:{Crossing{193,36.19f,36.72f},{214,37.84f,36.72f},{175,31.07f,32.64f},
                {190,11.49f,13.05f},{254,33.84f,32.35f},{247,22.61f,17.41f}}){
        for(U i=0;i<200;++i){
            Sample s;
            float d=i%2==0?1.f:-1.f;
            s.p.figures={actor(d*c.step,71+(i%3)),actor(d*c.step+20,99)};
            if(i%5==1)std::swap(s.p.figures[0],s.p.figures[1]);
            auto* g=s.frame(d*c.pan,c.ms);
            assert(g&&g->follow&&g->linkSpan==c.ms);
            assert(!s.m.assignment.empty()&&s.m.assignment[i%5==1?1:0]==0);
            assert(!s.m.old.empty());
        }
    }
    for(U j=0;j<8;++j){
        Sample s;
        s.p.figures={actor(36.19f,73)};
        if(j==0)s.p.figures.push_back(actor(36.19f,73));
        if(j==1)s.p.figures={actor(36.19f,73,55)};
        if(j==2){s.f.view.a[2]=.6f;s.f.view.a[10]=.8f;}
        if(j==3)s.f.view.a[14]=10;
        if(j==4)s.p.figures={actor(36.19f,73,4,27)};
        if(j==5)s.p.figures={actor(74,71)};
        if(j==6)s.p.figures={actor(36.19f,71)};
        if(j==7){s.p.figures.clear();assert(!s.frame(0,10));s.p.figures={actor(36.19f,73)};}
        assert(!s.frame(j==5?74.f:j==6?28.f:36.72f,193));
    }
    for(int test=0;test<7;++test){
        Sample s;
        const float distance=test==4?76.f:56.8f;
        s.p.figures={actor(distance,test==1?73:71,test==2?50:4)};
        if(test==5)s.p.figures.push_back(actor(distance+.02f,71));
        if(test==6)s.f.view.a[14]=8;
        auto* next=s.frame(test==4?76.f:test==3?62.f:58.73f,381);
        if(!test){
            assert(next&&next->linkSpan==381&&s.m.assignment.size()==1&&s.m.assignment[0]==0);
        }else assert(!next);
    }
    for(int cut=0;cut<3;++cut){
        Sample s;
        if(cut==0)++s.f.epoch;
        if(cut==1)++s.f.generation;
        s.p.figures={actor(36)};
        auto* next=s.frame(36,cut==2?605:193);
        assert(next&&!next->linkSpan&&s.m.assignment.empty());
    }
    auto player=[](float x,U style){
        Figure g=actor(x,style+211,style*100);g.core=3;g.pivot=g.bounds.center();
        g.skin={Skin::HumanA,Skin::Main};
        return g;
    };
    for(U trial=0;trial<600;++trial){
        Sample s;
        s.f.epoch++;
        const U slot=trial%5;
        float dx=(trial&1)?-17.4f:17.4f;
        s.p.figures.clear();
        for(U j=0;j<5;++j)s.p.figures.push_back(j==slot?player(.53f,2):player(.015f*j,9));
        auto* start=s.frame(0,175);
        assert(start&&start->identity==220&&s.p.focus.spawn.count==5);
        // The others remain at the waypoint. Only the player steps
        // with the camera. Draw order and facing must not matter.
        s.p.figures={player(.15f,9),player(dx,2)};
        if(trial%3==0)std::swap(s.p.figures[0],s.p.figures[1]);
        auto* active=s.frame(dx,151+trial%133);
        assert(active&&active->identity==213&&active->priorSlot==slot);
        assert(!s.p.focus.spawn.count&&s.m.assignment[trial%3?1:0]==slot);
        s.p.figures={player(dx*2,2),player(dx*2+.1f,9)};
        active=s.frame(dx*2,200);
        assert(active&&active->identity==213&&!s.p.focus.spawn.count);
    }
    for(U cut=0;cut<5;++cut){
        Sample s;s.f.epoch++;
        s.p.figures={player(0,9),player(cut==1?4.f:.65f,2)};
        if(cut==2)s.p.figures.push_back(player(.86f,2));
        s.frame(0,155);
        if(cut==3){s.p.figures.clear();s.frame(0,40);}
        s.p.figures={player(cut==4?11.f:36.f,cut==0?4:2)};
        assert(!s.frame(cut==4?0.f:36.f,193));
    }
    puts("Spawn: 600 five-player starts, ambiguous twins, stale and unconfirmed origins passed.");
    puts("Stride: 1200 measured steps, cut, orbit, zoom, crossing and mismatched outfit checks passed.");
}
