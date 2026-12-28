#include "../device/RoomEvidence.hpp"
#include <cassert>
#include <limits>
using namespace world3d;
int main(){
    RoomEvidence index;
    index.span=360;
    auto matrix=[](float x,float y,float z=10.f){
        Matrix m{};m.a[0]=m.a[5]=m.a[10]=m.a[15]=1;
        m.a[12]=x;m.a[13]=y;m.a[14]=z;
        return m;
    };
    for(U i=1;i<=128;++i){
        index.active=i;
        for(auto tile:{matrix(20,20),matrix(40,20),matrix(80,20),matrix(80,100)})
            index.attach(tile,1);
        index.attach(matrix(240,40),i==1?11:12);
        index.attach(matrix(80,60),i==2?21:22);
    }
    assert(index.samples.size()==8);
    RoomEvidence::Local at;
    assert(index.local(matrix(-20,-20),at)&&at.ox==-360&&at.oy==-360&&at.x==340&&at.y==340);
    assert(!index.local(matrix(0,20),at));
    assert(!index.local(matrix(360,-20),at));
    assert(!index.local(matrix(.25f,80),at));
    assert(!index.local(matrix(34.48f,88),at));
    assert(index.local(matrix(-74.63f,40.81f),at)&&at.ox==-360&&at.oy==0&&at.x==285&&at.y==41);
    RoomEvidence fractional;
    fractional.span=360;
    fractional.active=1;
    for(auto m:{matrix(80.81f,10.37f),matrix(80.81f,110.37f),matrix(120.81f,10.37f)})
        fractional.attach(m,1);
    auto project=[&](float dx){
        for(const auto& part:fractional.samples){
            auto live=RoomEvidence::translate(part.model,-360,360);
            live.a[12]+=dx;
            fractional.observe(live,[&](const Matrix& m,U surface){
                return surface==1&&std::abs(live.a[12]-m.a[12])<.035f&&std::abs(live.a[13]-m.a[13])<.035f;
            });
        }
        return fractional.select();
    };
    assert(!project(.14f)&&project(.01f)&&fractional.previous.size()==1);
    assert(project(.14f)&&fractional.previous.empty());
    assert(!index.local(matrix(std::numeric_limits<float>::quiet_NaN(),40),at));
    assert(!index.local(matrix(40,INFINITY),at));
    auto observe=[&](int x,int y,U id){
        auto world=matrix(float(x-360),float(y+360));
        index.observe(world,[&](const Matrix& m,U surface){
            return surface==id&&!std::memcmp(m.a,world.a,sizeof(m.a));
        });
    };
    auto floor=[&](){
        observe(20,20,1);observe(40,20,1);observe(80,20,1);
    };
    floor();observe(20,20,1);observe(80,20,1);
    assert(!index.select()&&index.previous.empty());
    floor();observe(80,100,1);
    assert(index.select()&&index.previous.size()==1);
    const auto& cell=index.previous[0];
    assert(cell.candidates.count()==128);
    for(const auto& part:index.samples)assert(cell.allows(part.templates)==(part.surface==1));
    observe(80,100,1);floor();
    assert(!index.select());
    floor();observe(240,40,11);
    assert(index.select()&&index.previous.size()==1&&index.previous[0].candidates.count()==1);
    for(const auto& part:index.samples)
        assert(index.previous[0].allows(part.templates)==(part.surface==1||part.surface==11||part.surface==22));
    // Two mutually exclusive walls invalidate the entire supplementary cell.
    floor();observe(240,40,11);observe(80,60,21);
    assert(index.select()&&index.previous.empty());
    floor();observe(80,100,1);assert(index.select());
    // An empty frame cannot retain a room from a previous scene.
    assert(index.select()&&index.previous.empty()&&index.revision==5);
    RoomEvidence optional;
    optional.span=320;
    auto stone=matrix(30,40);
    optional.active=1;optional.attach(stone,31,false);
    optional.active=2;optional.attach(stone,31,true);
    assert(optional.samples.size()==1);
    const auto& sample=optional.samples.front();
    assert(sample.templates.count()==2&&!sample.definite.test(0)&&sample.definite.test(1));
    optional.active=1;optional.attach(stone,31,true);
    assert(optional.samples.size()==1&&sample.templates==sample.definite);
    return 0;
}
