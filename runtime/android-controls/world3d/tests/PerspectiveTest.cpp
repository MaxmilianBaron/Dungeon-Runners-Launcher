#include "../device/Motion.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;
static Vec onScreen(const GroundContacts& poses,Vec local,float left) {
    GroundContacts::Corrections c{};
    poses.evaluate({},left,c);
    auto& p=poses.steps[1];Vec center=p.end+p.screen*left;
    return center+Vec{c[1].x,c[1].y,0}+local*c[1].zoom;
}
static float error(Vec p){return std::hypot(1600*p.x,720*p.y);}
int main(){
    std::mt19937 prng(921);
    std::uniform_real_distribution<float> f(.75f,1.3f);
    float worst=0,unscaled=0;
    for(int k=0;k<256;k++){
        GroundContacts c;
        Vec pos{.4f,.3f,0},step{.08f,-.04f,0};
        c.add({},pos,step,7,5,true,true);
        const float from=90*f(prng),to=90*f(prng);
        const auto scale=ApparentSize::ratio(from,1,to,1);
        c.steps[1].size=scale;
        Vec corner{.07f,.22f,0};
        for(int i=0;i<32;++i){
            float left=float(i)/31;
            Vec expected=pos+step*left+corner*(to/(from*left+to*(1-left)));
            worst=std::max(worst,error(onScreen(c,corner,left)-expected));
            unscaled=std::max(unscaled,error(pos+step*left+corner-expected));
            assert(error(onScreen(c,{},left)-pos-step*left)<.001f);
        }
        // An early game frame must carry the portion of the zoom that
        // has not yet been displayed, independent of the actor's pose.
        float left=.3f;
        GroundContacts b;
        b.add({},pos-step,step,8,7,true,true);
        b.steps[1].size=1.1f;
        auto metrics=b.inherit({},c,left,{},1600,720);
        assert(metrics.checked==1);
        assert(error(onScreen(b,corner*(1.f/1.1f),1)-onScreen(c,corner,left))<.001f);
        assert(error(onScreen(b,{},1)-onScreen(c,{},left))<.001f);
    }
    assert(worst<.2f&&unscaled>20);
    assert(ApparentSize::ratio(5,1,100,1)==1);
    assert(ApparentSize::ratio(0,1,100,1)==1);
    assert(ApparentSize::ratio(100,0,100,1)==1);
    assert(ApparentSize::ratio(110,1,110,1)==1);
    Matrix m{};m.a[0]=1.2f;m.a[4]=1.6f;
    assert(std::abs(ApparentSize::lens(m)-2)<.00001f);
    // Opposite poses and different body heights do not change the ratio.
    for(float h:{18.f,10.f,3.f}){
        Plan p;Motion a;Frame frame{};frame.time=200;frame.generation=frame.epoch=1;
        Matrix vp{};vp.a[0]=vp.a[5]=1;vp.a[15]=100;
        auto& body=p.figures.emplace_back();
        body.rect={.4f,.3f,.6f,.7f};body.identity=10;
        body.bounds.lo={-1,0,0};body.bounds.hi={1,2,18};
        body.place(vp);a.prepare(p,vp,frame,1600,720);
        frame.time+=160;body.bounds.hi.z=h;body.place(vp);
        a.prepare(p,vp,frame,1600,720);
        assert(a.old.front().clip.z==100);
        frame.time+=160;vp.a[15]=80;body.place(vp);
        a.prepare(p,vp,frame,1600,720);
        assert(a.old.front().clip.z==80);
    }
    printf("Perspective: 8192 points, 256 handovers, rigid roots and poses. Worst %.4f px vs %.2f without zoom.\n",worst,unscaled);
}
