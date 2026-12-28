#include "../device/Motion.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;
static Vec uv(const Matrix& m,Vec p){
    Vec c=project(m,p);
    return {.5f*(1.f+c.x/c.z),.5f*(1.f+c.y/c.z),0};
}
static float error(Vec a,Vec b){return std::hypot((a.x-b.x)*1600,(a.y-b.y)*720);}
int main(){
    std::mt19937 rng(185);
    std::uniform_real_distribution<float> d(-1,1);
    Plan p;Ramp ramp;
    Matrix view{};view.a[10]=-.7f;view.a[2]=.7f;
    float high=0.f,flat=0.f;
    unsigned compared=0;
    for(int k=0;k<625;++k){
        Vec a{d(rng)*600,d(rng)*600,d(rng)*100};
        Vec tilt{d(rng)*.4f,d(rng)*.4f,0};
        Vec b=a+Vec{8,0,tilt.x*8},c=a+Vec{0,8,tilt.y*8};
        Vec first=a+Vec{3,2,tilt.x*3+tilt.y*2};
        float height;
        Vec gradient{};
        assert(Support::height(first,c,b,a,height,&gradient)&&std::abs(height-first.z)<.001f);
        assert((gradient-tilt).length2()<.000001f);
        if(gradient.length2()<.0002f)continue;
        Vec candidate;
        ramp={};
        p.measuredFloor=true;p.gradient=gradient;p.floorPoint=a;
        assert(!ramp.observe(p,view,candidate));
        p.floorPoint=first;
        assert(ramp.observe(p,view,candidate));
        Matrix src={{1.5f,0,0,0, 0,-1.2f,0,.7f, 0,1.5f,1,-.7f, 0,0,0,95}};
        Matrix dst=src;
        dst.a[0]+=d(rng)*.08f;dst.a[1]=d(rng)*.21f;
        dst.a[4]=d(rng)*.22f;dst.a[9]+=d(rng)*.15f;
        dst.a[11]+=d(rng)*.1f;
        for(auto* m:{&src,&dst}){
            Vec centre=project(*m,first);
            m->a[12]=-centre.x;m->a[13]=-centre.y;
            m->a[15]+=95.f-centre.z;
        }
        dst.a[12]+=d(rng)*20;dst.a[13]+=d(rng)*12;
        Plane warper,old;
        assert(warper.ramp(src,dst,first,candidate));
        assert(old.between(src,dst,first.z));
        for(int i=0;i<32;++i){
            Vec u{d(rng)*21,d(rng)*20,0};u.z=tilt.x*u.x+tilt.y*u.y;
            Vec v=first+u;
            auto at=uv(src,v),expect=uv(dst,v);
            Vec observed,level;
            assert(mapFoot(warper,at,observed)&&mapFoot(old,at,level));
            high=std::max(high,error(observed,expect));flat=std::max(flat,error(level,expect));
            ++compared;
        }
    }
    assert(high<.012f&&flat>2.f);
    Vec result;
    p.floorPoint.z+=2;
    assert(!ramp.observe(p,view,result));
    p.gradient={1,0,0};
    assert(!ramp.observe(p,view,result)&&!ramp.observe(p,view,result));
    p.gradient={.21f,.31f,0};
    assert(!ramp.observe(p,view,result)&&ramp.observe(p,view,result));
    assert(!ramp.observe(p,Matrix{},result));
    p.measuredFloor=false;assert(!ramp.observe(p,view,result));
    p.measuredFloor=true;assert(!ramp.observe(p,view,result));
    std::printf("Ramp: %u checks, max %.6f px vs %.3f px flat; rejected stair, cliff and missing support.\n",compared,high,flat);
}
