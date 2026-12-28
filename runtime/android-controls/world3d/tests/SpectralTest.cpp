#include "../device/Spectral.hpp"
#include <cassert>
#include <cstdio>
using namespace world3d;
int main(){
    Mesh part{};
    part.flags=Blend|Add|NoDepth|BackCull;
    part.tint=0x80ffffff;part.blend=0x40205;part.fvf=0x112;
    part.model.a[12]=2.75f;
    Spectral s;
    assert(!s.accepts(1,part));
    s.pass.push_back({1,part.blend,part.tint,part.flags});
    auto& w=s.pass.front();
    w.note({LegRig::code("Bip01 L Foot"),{0,0,0}});
    assert(w.count==0);
    w.note({LegRig::code("Bip01 R Hand"),{0,0,0}});
    w.note({LegRig::code("Bip01 R Hand"),{0,0,0}});
    w.pieces=1;
    assert(w.count==1&&!s.accepts(1,part));
    w.pieces=2;
    assert(s.accepts(1,part)&&!s.accepts(0,part));
    for(U i:{0u,U(Shadow),U(Multiply),U(Screen)}){
        auto bad=part;
        bad.flags=i==0?Blend:bad.flags|i;
        assert(!s.accepts(1,bad));
    }
    Mesh other=part;other.source=3;assert(!s.accepts(1,other));
    other=part;other.tint^=1;assert(!s.accepts(1,other));
    other=part;other.model.a[12]=3;assert(!s.accepts(1,other));
    auto second=w;second.group=2;second.hands[0].x=5.5f;
    s.pass.push_back(second);
    // Two guards pass one another. Only restore the link once unambiguous.
    assert(!s.accepts(1,part)&&!s.accepts(2,part));
    part.model.a[12]=4.6f;
    assert(!s.accepts(1,part)&&s.accepts(2,part));
    s.begin({},nullptr,nullptr,{},{});
    assert(!s.accepts(2,part));
    std::puts("Spectral: owner confirmed, particles and ambiguous overlaps skipped");
}
