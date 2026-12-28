#include "../device/SurfaceBudget.hpp"
#include <cassert>
#include <cstdio>
using namespace world3d;
struct Entry{
    U gl=0,stamp=0,bytes=0;
    bool panelOnly=false;
};
int main(){
    std::array<Entry,16> images{};
    auto free=[](Entry& x){x={};};
    const auto low=SurfaceBudget::forLevel(2);
    images[0]={1,100,116*MiB};
    images[1]={2,98,1*MiB};
    images[2]={3,97,5*MiB};
    images[3]={4,96,1*MiB};
    images[4]={5,89,1*MiB};
    images[5]={6,97,1*MiB,true};
    assert(low.retire(images,100,free)==5*MiB);
    assert(images[0].gl&&images[1].gl&&images[2].gl);
    assert(!images[3].gl&&!images[4].gl&&!images[5].gl);
    images[0].bytes=130*MiB;
    assert(low.retire(images,100,free)==0);
    assert(images[0].gl&&images[1].gl&&!images[2].gl);
    images={};
    images[0]={1,~U(0),3*MiB};
    assert(low.retire(images,2,free)==3*MiB);
    assert(!low.retire(images,10,free)&&!images[0].gl);

    // Crossing a visibility boundary every five frames should need one
    // load per surface. An inactive one must still expire.
    // A group exceeding the budget used to purge every returning tile.
    images={};
    images[0]={1,97,8*MiB};
    images[1]={2,97,4*MiB};
    images[2]={3,97,3*MiB};
    images[3]={4,96,2*MiB};
    assert(low.retire(images,100,free)==6*MiB);
    assert(!images[0].gl&&images[1].gl&&!images[2].gl&&images[3].gl);
    images={};
    U builds=0;
    for(U t=0;t<400;++t){
        auto& current=images[(t/5)%2];
        if(!current.gl){current={1,t,4*MiB};++builds;}
        current.stamp=t;
        assert(low.retire(images,t,free)<=6*MiB);
    }
    assert(builds==2);
    assert(low.retire(images,412,free)==0&&!images[0].gl&&!images[1].gl);
    for(U pressure=0;pressure<4;++pressure){
        auto b=SurfaceBudget::forLevel(pressure);
        for(U t=0;t<1200;++t){
            auto& current=images[t%images.size()];
            current={1,t,(1+t%5)*MiB};
            auto kept=b.retire(images,t,free);
            U active=0,idle=0;
            for(auto x:images)if(x.gl){
                assert(t-x.stamp<=b.oldest);
                (t-x.stamp>b.base?idle:active)+=x.bytes;
            }
            assert(current.gl&&idle==kept&&kept<=b.extra);
            assert(!kept||active+kept<=b.limit);
        }
    }
    puts("World images: return trips, pressure, age, byte ceiling and tick rollover passed");
}
