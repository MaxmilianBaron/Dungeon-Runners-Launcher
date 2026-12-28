#include "../device/LampContact.hpp"
#include <cassert>
#include <cstdio>

using namespace world3d;
int main(){
    std::vector<Piece> pieces(3);
    Mesh m[3]{};
    for(size_t j=0;j<3;j++){pieces[j].visible=true;m[j].material=27;}
    pieces[0].bounds={{-7,-7,14},{7,7,62}};
    pieces[1].bounds={{-7,-7,0},{7,7,10}};
    pieces[2].bounds={{-7,-7,-24},{7,7,-4}};
    auto verify=[&](bool fit,float range=31.f){
        for(int i=-10;i<=10;i++){
            Vec start={i*.025f,i*.035f,15.5f+.18f*i};
            Vec point=LampContact::resolve(start,range,27,pieces,m);
            Vec want=fit?Vec{0,0,8.99f}:start;
            assert((want-point).length2()<1.e-7f);
        }
    };
    verify(true);
    verify(false,27.f);
    auto& p=pieces[1];
    p.visible=false;verify(false);p.visible=true;
    p.actor=true;verify(false);p.actor=false;
    for(U flag:{Blend,Shadow,NoDepth,NoWrite}){m[1].flags=flag;verify(false);}
    m[1].flags=0;
    m[1].source=1;verify(false);m[1].source=0;
    m[1].material=28;verify(false);m[1].material=27;
    p.bounds.lo.x+=5;p.bounds.hi.x+=5;verify(false);
    p.bounds={{-1,-1,0},{1,1,10}};verify(false);
    p.bounds={{-40,-40,0},{40,40,10}};verify(false);
    p.bounds={{-7,-7,0},{7,7,20}};verify(false);
    p.bounds={{-7,-7,0},{7,7,1}};verify(false);
    p.bounds={{-7,-7,0},{7,7,10}};
    std::swap(pieces[0],pieces[1]);
    verify(true);
    std::puts("LampContact: stable support during motion, no unrelated lights changed");
}
