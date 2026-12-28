#include "../device/RigidArc.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;

struct Sample {Vec relative,start;};

static Vec turn(Vec a, Vec axis,float angle){
    float c=std::cos(angle),s=std::sin(angle);
    return a*c+Joint::cross(axis,a)*s+axis*((1-c)*Joint::dot(axis,a));
}

int main(){
    std::mt19937 rng(768);
    float baseline=0,after=0,peak=0;
    for(int k=0;k<2000;++k){
        auto r=[&](){return float(int(rng()%2048)-1024)/1024.f;};
        Vec origin{2.1f,3.8f,12.3f},last{1.9f,-.2f,11.1f};
        Vec axis{r(),r(),r()};
        if(axis.length2()<.001f)axis={0,0,1};
        axis=axis*(1.f/std::sqrt(axis.length2()));
        float theta=.25f+.90f*(1.f+r());
        Sample a[23]{};
        for(auto& v:a){
            Vec p={r()*1.7f,r()*3.4f,r()};
            v.relative=origin+p;v.start=last+turn(p,axis,theta);
        }
        RigidArc fit;
        assert(fit.fit(origin,last,a,23));
        for(auto& v:a){
            Vec p=v.relative-origin,q=v.start-last;
            Vec d=fit.mid(v.relative,v.start);
            float L=std::sqrt(p.length2());
            peak=std::max(peak,std::sqrt(((p+q)*.5f+d-turn(p,axis,.5f*theta)).length2()));
            for(int j=0;j<=32;++j){
                float t=j/32.f;
                Vec flat=p*(1.f-t)+q*t;
                Vec rounded=flat+d*(4.f*t*(1.f-t));
                if(!j||j==32)assert((rounded-flat).length2()==0);
                if(L<.1f)continue;
                baseline=std::max(baseline,1.f-std::sqrt(flat.length2())/L);
                after=std::max(after,std::abs(1.f-std::sqrt(rounded.length2())/L));
            }
        }
        // Reject flexible cloth or a pivot that belongs to another actor.
        a[17].start.z+=.33f;
        assert(!fit.fit(origin,last,a,23));
        assert(!fit.fit(origin,last+Vec{.57f,0,0},a,23));
    }
    assert(peak<.0001f&&baseline>.46f&&after<.031f);
    Sample invalid[4]{};
    RigidArc fit;
    assert(!fit.fit({},{},invalid,4));
    assert(!fit.fit({},{},invalid,2));
    std::printf("2000 rotating attachments, 46000 samples, peak length error %.4f -> %.4f, midpoint %.6f\n",baseline,after,peak);
}
