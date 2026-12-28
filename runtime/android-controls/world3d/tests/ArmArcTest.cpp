#include "../device/ArmArc.hpp"
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>

using namespace world3d;
struct Row {Vec relative,start;};

static Vec turn(Vec a, Vec axis,float angle){
    float c=std::cos(angle),s=std::sin(angle);
    return a*c+Joint::cross(axis,a)*s+axis*((1-c)*Joint::dot(axis,a));
}

int main(){
    static_assert(ArmRig::armJoint(LegRig::code("Bip01 L Hand")));
    static_assert(ArmRig::armJoint(LegRig::code("Bip01 R Forearm")));
    static_assert(!ArmRig::armJoint(LegRig::code("Bip01 Head")));
    static_assert(!ArmRig::armJoint(LegRig::code("Bip01 R Foot")));
    std::mt19937 rng(456789);
    float baseline=0,after=0,peak=0;
    for(U k=0;k<2000;++k){
        auto r=[&](){return float(int(rng()%2048)-1024)/1024.f;};
        auto axis=[&](){
            Vec a{r(),r(),r()};
            if(a.length2()<.001f)a={0,0,1};
            return a*(1.f/std::sqrt(a.length2()));
        };
        Vec u=axis(),v=axis(),w=axis();
        float a=.21f+.7f*(1.f+r()),b=.22f+.66f*(1.f+r()),c=.21f+.62f*(1.f+r());
        Vec upper{0,.4f,-3.3f},lower{-2.9f,-1.7f,.45f};
        U side=k%2,first=3*side;
        auto shoulder=[&](float t){return Vec{side?1.9f:-1.9f,.15f*t,16.f-.35f*t};};
        auto elbow=[&](float t){return shoulder(t)+turn(upper,u,t*a);};
        auto wrist=[&](float t){return elbow(t)+turn(lower,v,t*b);};
        auto mount=[&](float t){return wrist(t)+turn({1.2f,.4f,.9f},w,t*c);};
        auto at=[&](U i,Vec d,float t){
            if(i==0)return shoulder(t)+turn(d,u,t*a);
            if(i==1)return elbow(t)+turn(d,v,t*b);
            return wrist(t)+turn(d,w,t*c);
        };
        ArmRig end{},start{};
        std::vector<Row> rows;
        const Vec refs[]={{.5f,-.2f,.4f},{1.6f,.2f,0},{.4f,1.3f,.6f}};
        const char* names[]={"Bip01 L UpperArm","Bip01 L Forearm","Bip01 L Hand",
                             "Bip01 R UpperArm","Bip01 R Forearm","Bip01 R Hand"};
        Joint joint{};joint.i=0;joint.j=1;joint.k=2;joint.side=1.f;
        for(U j=0;j<3;++j){
            auto code=LegRig::code(names[first+j]);
            end.observe({code,at(j,{},0)},joint,U(rows.size()));
            start.observe({code,at(j,{},1)},joint,U(rows.size()));
            for(Vec p:refs)rows.push_back({at(j,p,0),at(j,p,1)});
        }
        auto identity=[](Vec p){return p;};
        ArmArc arc;
        arc.make(end,start,rows,identity);
        assert(arc.enabled&&arc.sides[side].ready&&!arc.sides[1-side].ready);
        Vec bend{};
        assert(arc.skin(wrist(0),wrist(1),bend));
        assert(((wrist(0)+wrist(1))*.5f+bend-wrist(.5f)).length2()<.000001f);
        Vec tip{1.6f,-.3f,.2f};
        assert(arc.skin(at(2,tip,0),at(2,tip,1),bend));
        assert(((at(2,tip,0)+at(2,tip,1))*.5f+bend-at(2,tip,.5f)).length2()<.000001f);
        assert(!arc.skin({.1f,0,0},{.1f,0,0},bend));
        Row samples[5];
        Vec markers[]={{.5f,-.2f,.4f},{1.6f,.2f,0},{.4f,1.3f,.6f},{4.f,.2f,.1f},{.4f,-3.6f,.6f}};
        for(U i=0;i<5;i++)samples[i]={at(2,markers[i],0),at(2,markers[i],1)};
        RigidArc rotation;
        assert(rotation.fit(mount(0),mount(1),samples,5));
        auto correction=arc.attachment(mount(0),mount(1),rotation);
        for(int i=1;i<20;++i){
            float t=float(i)/20.f,weight=4.f*t*(1.f-t);
            auto plain=wrist(0)*(1.f-t)+wrist(1)*t;
            auto hand=plain+arc.sides[side].wrist*weight;
            auto contact=plain+(correction+rotation.mid(wrist(0),wrist(1)))*weight;
            auto slip=std::sqrt((hand-contact).length2());
            assert(slip<.001f);
            baseline+=std::sqrt((plain-wrist(t)).length2());
            after+=std::sqrt((contact-wrist(t)).length2());
            peak=std::max(peak,slip);
        }
        assert(arc.attachment(mount(0),Vec{},rotation).length2()==0);
        // The second wrist is visible but lacks a reference triangle or
        // motion. It must still disambiguate a hand crossing or a handoff.
        auto right=end,left=start;
        U other=3*(1-side)+2;
        right.pin[other].at=mount(0);right.seen|=(1u<<other);
        arc.make(right,start,rows,identity);
        assert(arc.enabled&&arc.attachment(mount(0),mount(1),rotation).length2()==0);
        left.pin[other].at=mount(1);left.seen|=(1u<<other);
        arc.make(end,left,rows,identity);
        assert(arc.enabled&&arc.attachment(mount(0),mount(1),rotation).length2()==0);
        left.pin[other].at=mount(1)+Vec{0,7,0};
        arc.make(end,left,rows,identity);
        assert((arc.attachment(mount(0),mount(1),rotation)-correction).length2()<1.e-6f);
        // Conflicting duplicate pins or a degenerate reference must not
        // create a curve. The other arm remains independently eligible.
        auto mixed=end;
        mixed.observe({LegRig::code(names[first+2]),wrist(0)+Vec{.5f,0,0}},joint,6);
        arc.make(mixed,start,rows,identity);assert(!arc.enabled);
        auto missing=start;missing.pin[first+1].at={};
        arc.make(end,missing,rows,identity);assert(!arc.enabled);
        auto broken=end;broken.pin[first+1].i=9999;
        arc.make(broken,start,rows,identity);assert(!arc.enabled);
        std::swap(rows[3],rows[4]);rows[5]=rows[3];
        arc.make(end,start,rows,identity);assert(!arc.enabled);
    }
    assert(after<.18f*baseline);
    std::printf("2000 articulated turns, mean path error %.5f -> %.5f, peak grip separation %.7f\n",
                baseline/38000,after/38000,peak);
}
