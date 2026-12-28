#include "../device/HudStream.hpp"
#include <cassert>
#include <vector>
#include <limits>
using namespace world3d;
int main(){
    std::vector<Byte> memory(capacity);
    PanelWriter writer;
    PanelReader reader;
    Frame f{};
    f.viewWidth=1600; f.viewHeight=720; f.length=payload;
    Matrix unit{};
    unit.a[0]=unit.a[5]=unit.a[10]=unit.a[15]=1;
    PanelCamera cam{unit,unit,0,0,1600,720};
    cam.projection.a[0]=.75f;
    cam.view.a[12]=.32f;
    Panel p{};
    p.fvf=0x142;p.count=4;p.primitive=6;p.mvp=unit;
    p.rightBottom=1600|(720u<<16);
    Panel wire{};
    for(U i=0;i<1000;++i){
        if(i==500){cam.x=1300;cam.y=10;cam.w=cam.h=200;}
        if(i==750)cam.projection.a[5]=.5f;
        p.start=f.length;p.mvp.a[13]=float(i/3)*.125f;
        Panel legacy=p;wire=p;
        assert(writer.encode(legacy,cam,memory.data(),f,96,false));
        U before=f.length;
        assert(writer.encode(wire,cam,memory.data(),f,96,true));
        assert(f.length-before==((i==0||i==500||i==750)?sizeof(cam):0));
        assert(wire.start==f.length);
        f.length+=96;
        Panel actual=wire;
        assert(reader.decode(actual,memory.data(),f));
        legacy.start=actual.start;
        assert(reader.decode(legacy,memory.data(),f));
        assert(!std::memcmp(&actual,&legacy,sizeof(Panel)));
    }
    for(U at:{1u,payload+1,wire.start,capacity,0x0fffffffu}){
        Panel bad=wire;bad.primitive=(at<<4)|6;
        assert(!reader.decode(bad,memory.data(),f));
    }
    PanelReader fresh;
    cam.view.a[0]=std::numeric_limits<float>::quiet_NaN();
    std::memcpy(memory.data()+writer.offset,&cam,sizeof(cam));
    assert(!fresh.decode(wire,memory.data(),f));
    cam.view=unit;cam.x=1500;
    assert(!writer.encode(p,cam,memory.data(),f,96,true));
    cam.x=1200;
    f.length=capacity-96;p.start=f.length;
    assert(writer.encode(p,cam,memory.data(),f,96,true));
    assert(p.primitive==6&&p.start==capacity-96);
    f.length+=96;
    assert(reader.decode(p,memory.data(),f));
}
