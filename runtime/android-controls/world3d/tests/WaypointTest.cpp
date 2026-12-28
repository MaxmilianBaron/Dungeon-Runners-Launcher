#include "../device/Waypoint.hpp"
#include <cassert>
#include <cstdio>

using namespace world3d;
int main(){
    std::vector<Piece> pieces(4);
    Mesh m[4]{};
    for(size_t j=0;j<3;j++){pieces[j].visible=true;m[j].material=27;}
    pieces[0].bounds={{-7,-7,14},{7,7,62}};
    pieces[1].bounds={{-7,-7,0},{7,7,10}};
    pieces[2].bounds={{-14,-14,10.5f},{14,14,11.5f}};
    m[2].flags=Blend|NoWrite;
    Waypoint w;
    const Matrix pv={{.01f,0,0,0,0,.01f,0,0,0,0,.01f,0,0,0,0,1}};
    const Vec eye{0,-100,55};
    auto match=[&](Vec at){
        return w.match(pv,at,27,{0,0,9},pieces,m);
    };
    assert(match(eye)&&w.opacity==1&&w.rect.valid()&&w.center.z==11);
    assert(!match({0,0,13})&&!w.opacity);
    assert(!match({0,-500,0})&&!w.opacity);
    assert(match({0,-45,10})&&w.opacity>0&&w.opacity<1);
    for(int k=0;k<3;k++){
        pieces[k].visible=false;
        assert(!match(eye)&&w.opacity==0);
        pieces[k].visible=true;
        m[k].material=28;
        assert(!match(eye)&&w.opacity==0);
        m[k].material=27;
        pieces[k].actor=true;
        assert(!match(eye)&&w.opacity==0);
        pieces[k].actor=false;
    }
    for(U t=0;t<360;t++){
        float r=.0174532925f*t;
        float half=11.4f*(std::abs(std::cos(r))+std::abs(std::sin(r)));
        pieces[2].bounds={{-half,-half,10.5f},{half,half,11.5f}};
        assert(match(eye));
    }
    pieces[3]=pieces[1];m[3]=m[1];
    assert(!match(eye));
    pieces[3].visible=false;
    m[2].flags=Blend;
    assert(!match(eye));
    m[2].flags|=NoWrite;
    pieces[2].bounds.lo.x+=10;
    assert(!match(eye));
    std::puts("Waypoint: stable halo through 360 rotations, hidden and ambiguous anchors excluded");
}
