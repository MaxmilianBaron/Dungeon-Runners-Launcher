#include "../device/Contact.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;
struct Measure {
    double sum=0,squares=0,lag=0;
    unsigned count=0,frozen=0;
    double variance()const{return squares/count-std::pow(sum/count,2);}
    void add(double speed,double latency){
        assert(speed>=-.001);
        ++count;sum+=speed;squares+=speed*speed;lag+=latency;
        if(speed<.0001)++frozen;
    }
};
static Measure drive(bool changed){
    Measure m;
    for(int round=0;round<24;++round){
        std::mt19937 r(231+round);
        std::normal_distribution<float> jitter(0,1);
        Pace previous;
        Cadence cadence;
        double t=0,arrived=0,aim=0,start=0,where=0;
        float duration=0;
        constexpr double refresh=1000./60.;
        int count=0;
        for(int i=0;i<320;++i){
            float target=120+float(round%6)*23;
            float dt=std::clamp(target+(.06f+round%4*.04f)*target*jitter(r)+
                                    (r()%18?0.f:53.f),70.f,365.f);
            double instant=aim+dt+std::clamp(34.f+jitter(r)*10,10.f,65.f);
            double present=std::round(instant/refresh)*refresh;
            float left=0;
            while((count+1)*refresh<present+.01){
                double before=where;
                t=(++count)*refresh;
                uint64_t ns=uint64_t(std::max(0.,(t-arrived)*1e6));
                left=previous.fraction(duration,ns);
                where=aim+(start-aim)*left;
                if(i>10)m.add((where-before)/refresh,t-where);
            }
            duration=cadence.advance(dt);
            if(changed){
                Pace next;
                duration=next.adjust(duration,dt,previous,left);
                previous=next;
            }
            arrived=present;start=where;aim+=dt;
        }
    }
    return m;
}
int main(){
    std::mt19937 rng(7019);
    Pace prior;
    for(int i=0;i<4096;i++){
        Pace step;
        float t=step.adjust(12.f+rng()%420,float(12+rng()%460),prior,(rng()%100)*.01f);
        assert(step.fraction(t,0)==1.f);
        float x=1;
        for(int k=1;k<=450;k++){
            float v=step.fraction(t,k*1000000ull);
            assert(v>=0.f && v<=x);x=v;
        }
        assert(x==0&&t+step.tail<=440.001f);
        prior=step;
    }
    Pace cut;
    assert(!cut.adjust(0,0,prior,1)&&!cut.fraction(0,1100)&&!cut.distance);
    auto before=drive(false),after=drive(true);
    std::printf("Pacing: %u virtual refreshes, speed deviation %.3f -> %.3f, resting frames %u -> %u, lag %.2f -> %.2f ms.\n",
        after.count,std::sqrt(before.variance()),std::sqrt(after.variance()),before.frozen,after.frozen,
        before.lag/before.count,after.lag/after.count);
    assert(after.variance()<before.variance()*.62);
    assert(after.frozen*3<before.frozen);
    assert((after.lag-before.lag)/before.count<23.);
}
