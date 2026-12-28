#include "../device/Plan.hpp"
#include <cassert>
#include <cstdio>
using namespace world3d;

static Figure standing(float x,float h=18) {
    Figure g;
    g.bounds.lo={x-3,-3,40};
    g.bounds.hi={x+3,3,40+h};
    g.rect={.4f,.3f,.6f,.68f};
    g.place(Matrix{});
    return g;
}
static Mesh place(Vec position) {
    Mesh m{};
    m.model.a[12]=position.x;
    m.model.a[13]=position.y;
    m.model.a[14]=position.z;
    return m;
}
static void crossed(){
    Plan p;
    auto hero=standing(0);hero.skin={Skin::HumanA,Skin::Main};
    auto creature=standing(7);creature.skin={Skin::Actor,Skin::Main};
    Piece item{};
    item.rect={.42f,.45f,.68f,.53f};
    item.bounds.lo={1,-1,50};item.bounds.hi={9,1,55};
    auto m=place({6,0,52});
    m.fvf=0x112;m.vertices=8;
    m.model.a[0]=m.model.a[5]=m.model.a[10]=m.model.a[15]=1;
    Byte data[8*32]{};
    for(U i=0;i<8;i++){
        Vec v={-.5f*float(i),.7f,.1f};
        std::memcpy(data+32*i,&v,sizeof(v));
    }
    for(U first:{0u,1u}){
        p.figures.resize(2);p.figures[first]=hero;p.figures[1-first]=creature;
        p.hands.hands.assign(2,HandContact::Pair{});
        p.hands.hands[first].note(1,{3,0,52});
        p.hands.budget=128;
        // The item's pivot is much closer to the creature. The grip at
        // the other end of the item still meets the human wrist.
        assert(p.attachment(item,m)==int(1-first));
        assert(p.attachment(item,m,data)==int(first));
        p.hands.budget=0;
        assert(p.attachment(item,m,data)==int(1-first));
        p.hands.budget=256;
        m.flags=Blend;
        assert(p.attachment(item,m,data)==int(1-first));
        m.flags=0;
        p.figures[1-first].skin.family=Skin::HumanB;
        p.hands.hands[1-first].note(0,{3.1f,0,52});
        assert(p.attachment(item,m,data)==-1);
        p.hands.hands[1-first].note(0,{5,2,52});
        assert(p.attachment(item,m,data)==int(first));
        p.hands.begin(p.skins,nullptr,nullptr,{}, {},2);
        assert(p.attachment(item,m,data)==int(1-first));
    }
}
int main() {
    crossed();
    Plan p;
    p.figures.push_back(standing(0));
    Piece item{};
    item.rect={.42f,.45f,.68f,.53f};
    item.bounds.lo={1,-1,50};item.bounds.hi={9,1,55};
    assert(p.attachment(item,place({2,0,52}))==0);
    // A long branch projects over the person while its origin belongs to the terrain.
    assert(p.attachment(item,place({20,0,40}))==-1);
    assert(p.attachment(item,place({0,0,31}))==-1);
    assert(p.attachment(item,place({0,0,64}))==-1);
    // Overlapping geometry is not always mounted to the nearest actor.
    p.figures.push_back(standing(7));
    assert(p.attachment(item,place({6,0,52}))==1);
    assert(p.attachment(item,place({3.5f,0,52}))==-1);
    // Previously attached pieces must not extend the next search.
    p.figures.resize(1);
    p.figures.front().add(item,Mesh{});
    item.rect={.63f,.44f,.67f,.54f};
    assert(p.attachment(item,place({2,0,52}))==-1);
    // Test a small actor with an accessory mounted close to the floor.
    p.figures.front()=standing(0,7);
    item.rect={.42f,.35f,.48f,.44f};
    item.bounds.lo={-4,-6,39.8f};item.bounds.hi={.1f,0,44.5f};
    assert(p.attachment(item,place({-1,-1.7f,40.5f}))==0);
    assert(p.attachment(item,place({.1f,-4.f,41}))==-1);
    item.bounds.lo.z-=40.f;
    assert(p.attachment(item,place({0,0,41}))==-1);
    std::puts("Rigid mount, overlap, ambiguity, scale, floor and non-recursive reach passed.");
}
