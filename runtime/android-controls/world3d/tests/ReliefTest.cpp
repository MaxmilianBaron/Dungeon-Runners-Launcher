#include "../device/Relief.hpp"
#include "../device/HudStream.hpp"
#include <cassert>
#include <limits>
#include <cstdio>
using namespace world3d;
struct Vec4 { float x,y,z,w; };
static Vec4 clip(const Matrix& m,Vec4 v){
    const auto* a=m.a;
    return {a[0]*v.x+a[4]*v.y+a[8]*v.z+a[12]*v.w,
            a[1]*v.x+a[5]*v.y+a[9]*v.z+a[13]*v.w,
            a[2]*v.x+a[6]*v.y+a[10]*v.z+a[14]*v.w,
            a[3]*v.x+a[7]*v.y+a[11]*v.z+a[15]*v.w};
}
static Matrix look(float heading,float cx,float cy,float pitch){
    float s=std::sin(heading),c=std::cos(heading);
    float e=std::cos(pitch),h=std::sin(pitch);
    Matrix m{{-s,-c*h,c*e,0, c,-s*h,s*e,0, 0,e,h,0,0,0,0,1}};
    Vec4 o=clip(m,{cx,cy,20,1});
    m.a[12]=-o.x;m.a[13]=-o.y;m.a[14]=-o.z-178;
    Matrix projection{{.779f,0,0,0, 0,1.732f,0,0, 0,0,-1.0016694f,-1, 0,0,-1.0016694f,0}};
    return combinedMatrix(m,projection);
}
static void verifyTurn(){
    int count=0;
    float worst=0,separation=0;
    double average=0,prior=0;
    for(float center:{-3400.f,0.f,750.f,2900.f})
        for(float arc:{-.14f,-.08f,.04f,.12f})
        for(int i=0;i<36;i++){
            const float a=i*.1745329252f;
            const auto view=[&](float t){return look(a-t*arc,center,-center,.67f);};
            Plane h;
            assert(h.between(view(1),view(0),20));
            for(int step=0;step<=20;step++){
                float t=step*.05f;
                Plane arcEndpoint=Relief::turn(h,t),mid=continueGround({},arcEndpoint,t);
                assert(mid.clearOfHorizon());
                for(int j=0;j<12;++j){
                    float heading=j*.523598776f;
                    Vec4 point{center+52.f*std::cos(heading),-center+52.f*std::sin(heading),20.f,1.f};
                    auto uv=[&](float s){
                        Vec4 p=clip(view(s),point);
                        return Vec{.5f+.5f*p.x/p.w,.5f+.5f*p.y/p.w,0};
                    };
                    auto pixels=[](Vec d){return std::hypot(d.x*1600,d.y*720);};
                    Vec pos=uv(t),end=uv(0),start=uv(1),target,baseline;
                    assert(mapFoot(mid,pos,target)&&mapFoot(continueGround({},h,t),pos,baseline));
                    float error=pixels(target-end);
                    worst=std::max(worst,error);
                    average+=error;
                    prior+=pixels(baseline-end);
                    GroundContacts contacts;
                    GroundContacts::Corrections offsets{};
                    assert(contacts.add(h,end,start-end,0,0,true,true)==1);
                    contacts.evaluate(arcEndpoint,t,offsets);
                    Vec sample=end+(start-end)*t+Vec{offsets[1].x,offsets[1].y,0},ground;
                    assert(mapFoot(mid,sample,ground));
                    separation=std::max(separation,pixels(ground-end));
                    ++count;
                }
            }
        }
    printf("Turn: %d samples, linear %.4f, recovered %.4f, max %.4f, feet %.4f px\n",count,prior/count,average/count,worst,separation);
    fflush(stdout);
    assert(average*8<prior&&worst<.08f&&separation<.02f);
    Plane degenerate{{1,0,0,0,0,0,0,0,1}};
    assert(Relief::turn(degenerate,.5f).a[4]==0);
}
static void stopping(){
    TravelHistory trail;
    Matrix start=look(.2f,60,-72,.6f),end=look(.2f,60,-64,.6f);
    Plane motion;
    assert(motion.between(start,end,0));
    assert(trail.update(true,true,80,start,end,motion));
    assert(!trail.held&&trail.stamp==80);
    for(int i=1;i<=14;++i){
        trail.visible(80,.4f,motion);
        assert(trail.update(true,false,80+64*i,end,end,{}));
        assert(trail.held&&trail.stamp==80);
        assert(!std::memcmp(trail.start.a,start.a,sizeof(start.a)));
    }
    trail.visible(80,0.f,motion);
    assert(!trail.update(true,false,1200,end,end,{}));
    assert(!trail.held&&!trail.stamp);
    assert(trail.update(true,true,1260,start,end,motion));
    assert(!trail.update(false,false,1340,end,end,{}));
    assert(!trail.update(true,false,1400,end,end,{}));
    assert(trail.update(true,true,1420,start,end,motion));
    trail.visible(80,.75f,motion); // stale page
    assert(!trail.update(true,false,1440,end,end,{}));
    assert(trail.update(true,true,1460,start,end,motion));
    trail.visible(1460,.75f,motion);
    assert(!trail.update(true,false,1480,end,start,{})); // changed camera
    assert(trail.update(true,true,1500,start,end,motion));
    trail.visible(1500,.75f,{});   // finished transform
    assert(!trail.update(true,false,1520,end,end,{}));
    assert(trail.update(true,true,1540,start,end,motion));
    trail.visible(1540,.75f,motion);
    assert(trail.update(true,false,1560,end,end,{}));
    assert(!trail.update(true,false,1580,end,end,{})); // no new display request
}
static void strideTest(){
    Plane walk,prior;
    walk.a[6]=.08f;
    prior.a[6]=.04f;
    auto span=[&](float t){return Relief::strideScale(walk,prior,1.f,t);};
    assert(span(.5f)==1.25f&&span(0.f)==1.f&&span(-1)==1.f);
    prior.a[6]=.16f;assert(span(.75f)==1.52f);
    prior.a[6]=-.04f;assert(span(.5f)==1.f);
    prior.a[6]=.08f;prior.a[7]=.08f;assert(span(.5f)==1.f);
    walk.a[6]=0.f;assert(span(.5f)==1.f);
    walk.a[7]=.08f;prior.a[6]=0.f;assert(span(.5f)==1.5f);
}
static void handoffTest(){
    Plane previous,step;
    TerrainHandoff departure;
    assert(!departure.depart(step,previous,170.f));
    for(float side:{-1.f,1.f}){
        step.a[6]=side*.09f;
        assert(departure.depart(step,previous,195.f)&&departure.fromStill);
        assert(departure.weight(1.f)>.8f&&departure.weight(.65f)==0.f);
        assert(std::abs(departure.at(step,1.f).a[6])<1e-6f);
        assert(departure.correction(1.f)==0.f);
        assert(!departure.depart(step,step,180.f)&&departure.weight(1.f)==0.f);
    }
    assert(!departure.depart(step,{},500.f));
    step.a[4]=1.20f;assert(!departure.depart(step,{},175.f));
    step.a[4]=1.f;step.a[6]=.50f;assert(!departure.depart(step,{},155.f));
    step.a[6]=.325f;step.a[7]=.07f;previous.a[6]=.021f;
    assert(departure.begin(step,previous,1.f,.4f,176.f));
    assert(!departure.fromStill&&departure.span<.25f&&departure.span>0.f);
    assert(std::abs(departure.correction(1.f-departure.span))<4.2f);
    step.a[7]=0.f;
    previous.a[6]=.06f;
    step.a[6]=.09f;
    TerrainHandoff movement;
    for(float side:{1.f,-1.f}){
        step.a[6]=side*.09f;
        for(float t:{0.f,.25f,.6f,1.f}){
            assert(movement.begin(step,previous,1.3f,t,180.f));
            const auto pose=movement.at(continueGround(step,previous,t),1.f);
            assert(std::abs(pose.a[6]-t*.06f)<1.e-6f);
            assert(std::abs(movement.correction(1.f)-t*1.3f)<1.e-6f);
            assert(std::abs(movement.correction(0.f)+1.5f*1.3f*side)<1.e-6f);
            assert(movement.weight(1.f)>.8f&&movement.weight(1.f)<1.f);
            for(int i=1;i<=16;i++)assert(movement.weight(i/16.f)>=movement.weight((i-1)/16.f));
            assert(!movement.weight(0.f)&&!movement.weight(.65f)&&!movement.weight(2.f));
        }
    }
    assert(movement.begin(step,previous,1.f,0.f,320.f));
    assert(!movement.weight(1.f-57.f/320.f));
    assert(!movement.begin(step,previous,1.f,.5f,30.f)&&movement.weight(1.f)==0.f);
    assert(!movement.begin(step,previous,1.f,1.f,800.f));
    assert(!movement.begin({},previous,1.f,.5f,190.f));
    assert(!movement.begin(step,{},1.f,.5f,190.f));
    assert(!movement.begin(step,previous,0.f,.5f,190.f));
    step.a[6]=.4f;assert(!movement.begin(step,previous,1.f,0.f,180.f));
    assert(movement.begin(step,previous,1.f,0.f,240.f));
    assert(movement.span<=.2f&&movement.weight(1.f)>.8f);
    assert(departure.depart(step,{},240.f));
    step.a[3]=.27f;
    assert(!movement.begin(step,previous,1.f,0.f,240.f));
    step.a[3]=0;step.a[6]=.48f;
    assert(!movement.begin(step,previous,1.f,0.f,400.f));
    assert(!departure.depart(step,{},400.f));
    step.a[6]=.09f;step.a[7]=.08f;
    assert(!movement.begin(step,previous,1.f,.1f,180.f));
    step.a[7]=0;step.a[5]=.96f;
    assert(!movement.begin(step,previous,1.f,0.f,180.f));
    step.a[5]=0;step.a[0]=0.f;
    assert(!movement.begin(step,previous,1.f,.5f,180.f));
    step.a[0]=1.f;step.a[6]=std::numeric_limits<float>::quiet_NaN();
    assert(!movement.begin(step,previous,1.f,0.f,180.f));
}
int main(){
    handoffTest();
    strideTest();
    stopping();
    verifyTurn();
    Relief patch;
    assert(Relief::columns(1600)==67&&Relief::columns(720)==30&&Relief::columns(7680)==256);
    Matrix test=look(.7f,75,0,.7f);
    assert(!patch.prepare(test,test)&&!patch.prepare(test,{}));
    Matrix bad=test;
    bad.a[5]=std::numeric_limits<float>::quiet_NaN();
    assert(!patch.prepare(test,bad));
    double sum=0,corrected=0;
    float visible=0,worst=0,atFloor=0;
    int count=0;
    for(float scale:{0.f,600.f,4000.f,-3000.f})for(int tick=0;tick<36;++tick){
        const float angle=tick*.174533f;
        const Matrix current=look(angle,scale,-scale,.64f);
        const Matrix prev=look(angle-.045f,scale+2,-scale-3,.605f);
        Plane h;
        assert(h.between(prev,current,20)&&patch.prepare(prev,current));
        for(float x=-60;x<=60;x+=15)for(float y=-60;y<=60;y+=15)for(float height=0;height<=60;height+=10){
            Vec4 world{scale+x,-scale+y,20+height,1.f};
            auto a=clip(current,world),v=clip(prev,world);
            assert(a.w>0 && v.w>0);
            Vec4 ndc{a.x/a.w,a.y/a.w,float(std::round(double(a.z/a.w)*16777215.)/16777215.-1.),1.f};
            auto restored=clip(patch.back,ndc);
            auto predict=[&](Vec4 b){
                float w=h.a[2]*b.x+h.a[5]*b.y+h.a[8]*b.w;
                return Vec{800*(h.a[0]*b.x+h.a[3]*b.y+h.a[6]*b.w)/w,
                       360*(h.a[1]*b.x+h.a[4]*b.y+h.a[7]*b.w)/w,0};
            };
            Vec destination{ndc.x*800,ndc.y*360,0};
            Vec expected=predict(v),estimate=predict(restored);
            float before=std::sqrt((destination-expected).length2());
            float residual=std::sqrt((estimate-expected).length2());
            if(std::abs(ndc.x)<=1&&std::abs(ndc.y)<=1&&std::abs(v.x)<=v.w&&std::abs(v.y)<=v.w)
                visible=std::max(visible,residual);
            if(!height)atFloor=std::max(atFloor,before);
            sum+=before;corrected+=residual;worst=std::max(worst,residual);++count;
        }
    }
    printf("Depth transform: %d points, direct %.3f, recovered %.4f, max %.4f, visible %.4f, floor %.4f px\n",count,sum/count,corrected/count,worst,visible,atFloor);
    fflush(stdout);
    // Include 24-bit depth rounding. Stay within an eighth of one pixel at
    // the most oblique view and one hundredth on average.
    assert(worst<.125f&&corrected/count<.01&&atFloor<.02f&&sum>corrected*50);
}
