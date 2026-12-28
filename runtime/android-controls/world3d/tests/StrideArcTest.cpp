#include "../device/StrideArc.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;

static LegRig pose(float angle,float bend){
    LegRig rig;
    auto vector=[](float a,float r){return Vec{std::sin(a)*r,0,-std::cos(a)*r};};
    for(float side:{-1.f,1.f}){
        bool left=side<0;
        Vec hip{0,2.f*side,10.8f};
        Vec knee=hip+vector(angle*side,4.91f),ankle=knee+vector(bend*side,4.87f);
        rig.add(LegRig::code(left?"Bip01 L Thigh":"Bip01 R Thigh"),hip);
        rig.add(LegRig::code(left?"Bip01 L Calf":"Bip01 R Calf"),knee);
        rig.add(LegRig::code(left?"Bip01 L Foot":"Bip01 R Foot"),ankle);
    }
    assert(rig.ready());
    return rig;
}

static void reject(){
    auto a=pose(.45f,-.41f),b=pose(-.4f,.79f);
    StrideArc stride;
    assert(stride.make(a,b));
    assert(!stride.make(a,a)&&!stride.enabled);
    assert(!stride.make(LegRig{},b));
    auto mismatch=a;
    mismatch.pos[4].z+=2.2f;
    assert(!stride.make(mismatch,b));
    a.add(LegRig::code("Bip01 L Foot"),a.pos[2]+Vec{.05f,.02f,0});
    assert(a.ready());
    a.add(LegRig::code("Bip01 L Foot"),a.pos[2]+Vec{1,1,1});
    assert(!a.ready()&&a.ambiguous==(1u<<2));
    assert(!stride.make(a,b)&&!stride.enabled);
    assert(stride.correction(b.pos[5],a.pos[5]).length2()==0);
}

int main(){
    reject();
    std::mt19937 rand(2416);
    float compressed=0,after=0,mid=0;
    for(int k=0;k<2000;++k){
        float r=.25f+float(rand()%450)*.001f,s=.35f+float(rand()%620)*.001f;
        auto a=pose(r,-s),b=pose(-r,s);
        StrideArc stride;
        assert(stride.make(a,b));
        assert(stride.correction({0,0,15},{0,0,15}).length2()==0);
        for(int i=0;i<6;++i){
            auto u=a.pos[i],v=b.pos[i],arc=stride.correction(u,v);
            assert(arc.length2()<=stride.maximum*stride.maximum+.00001f);
            if(i%3==0)continue;
            auto p=a.pos[i-1],q=b.pos[i-1],knee=stride.correction(p,q);
            float length=std::sqrt((u-p).length2());
            for(int j=0;j<=16;++j){
                float t=j/16.f,g=4.f*t*(1.f-t);
                Vec chord=(u-p)*(1.f-t)+(v-q)*t;
                Vec limb=chord+(arc-knee)*g;
                if(j==0||j==16)assert((limb-chord).length2()==0.f);
                compressed=std::max(compressed,1.f-std::sqrt(chord.length2())/length);
                float diff=std::abs(1.f-std::sqrt(limb.length2())/length);
                after=std::max(after,diff);
                if(j==8)mid=std::max(mid,diff);
            }
            if(i%3==2){
                u.z=float(int(rand()%510)-50)/100.f;
                v.z=float(int(rand()%510)-50)/100.f;
                auto d=stride.correction(u,v);
                float floor=std::min({0.f,u.z,v.z});
                for(int j=0;j<=70;++j){
                    float t=j/70.f;
                    float z=u.z+(v.z-u.z)*t+4.f*t*(1-t)*d.z;
                    assert(z>=floor-1.e-5f);
                }
            }
        }
    }
    assert(compressed>.42f&&after<.026f&&mid<1.e-5f);
    printf("2000 gait pairs, 136000 segments: maximum shortening %.4f -> %.4f, midpoint %.6f\n",compressed,after,mid);
}
