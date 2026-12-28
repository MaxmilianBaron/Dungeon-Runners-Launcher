#include "../device/Motion.hpp"
#include <cassert>
#include <cstdio>

using namespace world3d;
static Figure actor(U id,float x,float y,float z,float height=18){
    Figure g;
    g.identity=id;g.rect={.4f,.3f,.6f,.7f};
    g.bounds.lo={x-1,y-1,z};g.bounds.hi={x+1,y+1,z+height};
    return g;
}
int main(){
    Matrix vp{};
    vp.a[0]=vp.a[5]=1;vp.a[15]=100;
    Frame f{};f.epoch=8;f.generation=11;f.time=100;
    Motion m;Plan p;
    auto frame=[&](bool supported,float height){
        auto* g=p.focus.choose(p.figures,vp,f);
        p.focused=g!=nullptr;
        p.measuredFloor=p.focused&&supported;
        // The animated model is deliberately high when the floor is missing.
        p.groundZ=height;
        if(g)g->supported=supported;
        m.prepare(p,vp,f,1600,720);
        return g;
    };
    p.figures={actor(10,1,4,50),actor(11,0,4,50,5)};
    assert(frame(true,50)->identity==10&&m.onFloor&&m.ground==50);
    for(int i=1;i<=360;++i){
        f.time+=100;
        p.figures={actor(9,0,4,74),actor(10,3,4,50),actor(11,0,4,50,5)};
        if(i%2==0)std::swap(p.figures[0],p.figures[1]);
        if(i%3==0)p.figures={actor(9,0,4,74)};
        auto* g=frame(i%4!=0,i%4==0?83.f:50.f);
        if(i%3==0)assert(!g);
        else assert(g&&g->identity==10);
        assert(m.onFloor&&m.ground==50);
    }
    f.time+=100;p.figures={actor(10,1,4,61)};
    auto* g=frame(false,61);
    assert(g&&g->follow&&g->anchor.z==61&&!g->supported&&m.ground==50);
    f.time+=100;p.figures={actor(10,1,4,51)};
    assert(frame(true,51)&&m.ground==51);
    // Changed gear must be reacquired once the former topology expires.
    for(int j=0;j<5;++j){
        f.time+=100;p.figures={actor(20,0,4,51)};
        assert((frame(true,51)!=nullptr)==(j==4));
    }
    f.epoch++;f.time+=100;p.figures={actor(11,0,4,50,5)};
    assert(!frame(true,90)&&!m.onFloor&&m.ground==0);
    f.time+=100;p.figures={actor(27,0,4,110)};
    assert(frame(false,110)&&!m.onFloor&&m.ground==0);
    f.time+=100;f.generation++;p.figures={actor(33,0,4,-42)};
    assert(frame(true,-42)&&m.onFloor&&m.ground==-42);
    // A turn can briefly shift the actor away from screen centre.
    // The widened margin never permits first acquisition or a new identity.
    f.epoch++;f.time+=100;p.figures={actor(10,16,4,50)};
    assert(!frame(true,50)&&p.focus.reason==Focus::Gate);
    f.time+=100;p.figures={actor(10,10,4,50)};
    assert(frame(true,50)&&p.focus.reason==Focus::Found);
    f.time+=100;p.figures={actor(10,17,4,50),actor(11,0,4,50)};
    assert(frame(true,50)->identity==10);
    f.time+=100;p.figures={actor(10,16,4,58)};
    assert(!frame(false,58)&&p.focus.reason==Focus::Range);
    f.time+=100;p.figures={actor(10,21,4,50)};
    assert(!frame(true,50)&&p.focus.reason==Focus::Gate);
    f.time+=100;p.figures={actor(10,16,4,50)};
    assert(!frame(true,50)&&p.focus.reason==Focus::Range);
    f.time+=100;p.figures={actor(11,0,4,50)};
    assert(!frame(true,50)&&p.focus.reason==Focus::Appearance);
    f.epoch++;f.time+=100;p.figures.clear();
    assert(!frame(true,50)&&p.focus.reason==Focus::Empty);
    // A centred body can disappear behind a crowd for one or two updates.
    // The remaining matching mesh is far off centre. It must not move the
    // floor or make the returning actor interpolate from a neighbour.
    for (U j=0; j<1200; ++j) {
        ++f.epoch; f.time+=100;
        float z=float(int(j%157)-76);
        U key=100+j;
        p.figures={actor(key,.25f,4,z)};
        assert(frame(true,z)&&m.onFloor&&m.ground==z);
        const U span=80+j%111;
        const float side=(j%3 ? 1.f : -1.f)*(21.f+j%20);
        for (U k=0; k<=j%2; ++k) {
            f.time+=span;
            p.figures={actor(key,side,4,z-6),actor(key+1,0,4,z+9)};
            if ((k+j)%2) std::swap(p.figures[0],p.figures[1]);
            assert(!frame(false,z+9) && p.focus.reason==Focus::Gate);
            assert(m.onFloor&&m.ground==z);
            for (const auto& t:m.old) assert(!t.follow);
        }
        f.time+=span;
        p.figures={actor(key,side,4,z-6),actor(key,.25f,4,z)};
        if (j%2) std::swap(p.figures[0],p.figures[1]);
        auto* back=frame(true,z);
        assert(back&&back->anchor.x==.25f&&back->identity==key&&m.ground==z);
        assert(!back->linkSpan&&m.assignment[1-j%2]==Correspondence::none);
    }
    puts("Focus: 360 passes and 1200 crowd occlusions; replacement, slopes and zone reset passed.");
}
