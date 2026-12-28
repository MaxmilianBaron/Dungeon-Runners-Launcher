#include "../device/Contact.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;
static Vec sample(const Plane& camera,const GroundContacts& path,U k,float left){
    GroundContacts::Corrections offsets{};
    path.evaluate(camera,left,offsets);
    const auto& step=path.steps[k];
    Vec extra{offsets[k].x,offsets[k].y,0};
    return step.end+step.screen*left+extra;
}
static float pixels(Vec d){return std::hypot(d.x*1600.f,d.y*720.f);}
int main(){
    std::mt19937 gen(25);
    std::uniform_real_distribution<float> p(-1.f,1.f);
    float largest=0,old=0;
    for(int pass=0;pass<1500;++pass){
        Plane camera{{1+.08f*p(gen),.16f*p(gen),.14f*p(gen),
                      .16f*p(gen),1+.08f*p(gen),.14f*p(gen),
                      .25f*p(gen),.25f*p(gen),1.f}};
        Vec start{.5f+.31f*p(gen),.5f+.31f*p(gen),0};
        Vec end;
        assert(mapFoot(camera,start,end));
        GroundContacts a;
        U k=a.add(camera,end,start-end,2,1);
        assert(k==1);
        for(int i=0;i<=24;++i){
            float left=i/24.f;
            const auto background=continueGround(Plane{},camera,left);
            Vec observed,linear;
            assert(mapFoot(background,sample(camera,a,k,left),observed));
            assert(mapFoot(background,end+(start-end)*left,linear));
            largest=std::max(largest,pixels(observed-end));
            old=std::max(old,pixels(linear-end));
        }
        // A new game step can arrive mid-turn. Carry the remaining motion
        // through two additional views, including a change of actor order.
        Plane combined=camera;
        for(U j=0;j<2;++j){
            float left=.45f+.32f*p(gen);
            Vec last=sample(combined,a,k,left);
            Plane second{{1.f,.04f,0.f, -.04f,1.f,.05f, .013f,.029f,1.f}};
            Vec goal;
            assert(mapFoot(second,end,goal));
            goal.x+=p(gen)*.071f;
            goal.y+=p(gen)*.071f;
            GroundContacts b;
            k=b.add(second,goal,end-goal,3+j,2+j);
            b.inherit(second,a,left);
            combined=continueGround(second,combined,left);
            assert(pixels(sample(combined,b,k,1.f)-last)<.004f);
            assert(pixels(sample(combined,b,k,0.f)-goal)<.002f);
            end=goal;a=b;
        }
    }
    assert(old>5.f&&largest<.003f);
    // A player's leaning torso used to cause a discontinuity even when a
    // boot was planted. Do not apply a ground contact to an airborne pose.
    for(bool planted:{false,true}){
        GroundContacts a,b;
        a.add({}, {.5f,.3f,0}, {.1f,.07f,0},12,1,true,true);
        b.add({}, {.61f,.41f,0}, {-.11f,-.1f,0},2,12,planted,true);
        auto m=b.inherit({},a,.6f,{},1600,720);
        auto d=pixels(sample({},a,1,.6f)-sample({},b,1,1.f));
        if(planted){
            assert(m.checked==1&&m.followed==1&&m.prior>7.f&&m.after<.001f&&d<.001f);
        }else assert(m.checked==0&&d>7.f);
    }
    GroundContacts batch;
    for(U k=1;k<GroundContacts::limit;++k)assert(batch.add({}, {}, {}, k,0)==k);
    assert(batch.add({}, {}, {}, 1,1)==0);
    Plane bad{};bad.a[8]=0;
    Vec result;assert(!mapFoot(bad,{},result));
    Cadence clock;
    assert(clock.advance(250.f)==250.f);
    for(int i=0;i<20;++i){
        float t=clock.advance(i%2?277.f:203.f);
        assert(t>=230.f&&t<=300.f);
    }
    std::printf("1500 camera paths, 37500 foot checks, 3000 interrupted turns. Max error %.6f px, old max %.2f px.\n",largest,old);
}
