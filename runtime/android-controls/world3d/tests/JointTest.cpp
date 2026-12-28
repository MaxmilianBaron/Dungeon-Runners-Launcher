#include "../device/Plan.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;

static Mesh shape(U start,U label,Vec shift,float angle,float scale) {
    Mesh m{};m.fvf=0x112;m.vertices=4;m.source=2;
    m.identity=label;m.start=start;
    auto& a=m.model.a;
    a[0]=a[5]=std::cos(angle)*scale;
    a[1]=std::sin(angle)*scale;a[4]=-a[1];
    a[10]=scale;a[12]=shift.x;a[13]=shift.y;a[14]=shift.z;a[15]=1;
    return m;
}
int main(){
    std::array<Byte,4*128> src{};
    auto put=[&](U pos,const Joint::Vertex* points){
        for(U j=0;j<4;j++)std::memcpy(src.data()+pos+j*32,&points[j].p,12);
    };
    Joint::Vertex root[4]={{{-1,0,2},1},{{1,0,2},1},{{0,-.8f,1},1},{{0,.4f,1},1}};
    Joint::Vertex plate[4]={{{2,0,4},1},{{4.45f,0,4},1},{{3,.8f,5},1},{{3,-.4f,5},1}};
    const U order[]={0,1,2,3};
    Joint a,b;
    Vec pivot{0,0,3.54f};
    assert(!a.fit(1,pivot,root,order,2));
    assert(!a.fit(0,pivot,root,order,4));
    Joint::Vertex zero[4]{};
    assert(!a.fit(1,pivot,zero,order,4));
    assert(a.fit(71,pivot,root,order,4));
    assert(b.fit(71,pivot,plate,order,4));
    for(U pos:{0u,128u})put(pos,root);
    for(U pos:{256u,384u})put(pos,plate);

    Plan p;
    p.skins.joints={a,b};
    std::mt19937 rng(412);
    std::array<U,4> permutation{0,1,2,3};
    float peak=0;
    for(U j=0;j<1200;++j){
        std::shuffle(permutation.begin(),permutation.end(),rng);
        p.items.clear();p.figures.clear();
        Mesh meshes[4];
        Vec feet[]={{0,0,0},{.4f+float(j%20)*.4f,0,0}};
        for(U k=0;k<4;++k){
            const U i=permutation[k],owner=i&1;
            const bool gear=i>=2;
            auto& m=meshes[k];
            m=shape(i*128,gear?22:21,feet[owner],float(j)*.007f+owner*.931f,.75f+float(j%12)*.07f);
            Piece piece;piece.visible=true;
            piece.skin={Skin::HumanA,gear?Skin::Gear:Skin::Main,U(gear),1};
            Vec center=point(m.model,gear?Vec{2.8f,0,4}:Vec{0,0,1});
            Vec extent=gear?Vec{1,1,1}:Vec{2,2,2};
            piece.bounds.lo=center-extent;piece.bounds.hi=center+extent;
            p.items.push_back(piece);
            Joint::Point observed;
            assert((gear?b:a).sample(src.data()+m.start,m,observed));
            float err=std::sqrt((observed.pos-point(m.model,pivot)).length2());
            assert(err<.0002f);peak=std::max(peak,err);
        }
        p.assemble(meshes,4,src.data());
        assert(p.figures.size()==2);
        for(U k=0;k<4;++k){
            auto& g=p.figures[p.items[k].group];
            Vec v=g.pivot-feet[permutation[k]&1];
            assert(std::abs(v.x)+std::abs(v.y)<.0001f);
        }
    }
    Mesh m=shape(0,21,{0,0,0},0,1);
    Joint::Point out;
    m.vertices=2;assert(!a.sample(src.data(),m,out));m.vertices=4;
    float displaced=125;
    std::memcpy(src.data()+32*a.i,&displaced,4);
    assert(!a.sample(src.data(),m,out));
    // Reversed draw order and two skins with the same UV/triangle signature.
    SkinIndex index;
    index.joints={b,a,a};
    for(U slot:{0u,1u,2u})index.list.push_back({{4,6,42,33},{Skin::HumanA,Skin::Main,slot,1}});
    index.seal();assert(index.list.size()==1&&index.list[0].skin.count==2);
    std::array<Joint::Point,Joint::limit> samples;
    assert(index.sample(index.list[0].skin,src.data()+128,m,samples.data())==1);
    Skin bad{Skin::HumanA,Skin::Main,~0u,1};
    assert(!index.sample(bad,src.data(),m,samples.data()));
    printf("Joints: 1200 crossing pairs, rotated gaps, scale, duplicate binds and invalid ranges, max %.6f.\n",peak);
}
