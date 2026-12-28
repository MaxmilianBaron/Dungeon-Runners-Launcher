#include "../device/Plan.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;

int main(){
#ifdef MOBILE_SKIN_KEY
    {
        std::mt19937 rng(173);
        for(unsigned j=0;j<4096;++j){
            U vertices=3+rng()%512, count=3*(1+rng()%512);
            std::vector<Byte> buffer(32*vertices+count*2+1);
            for(auto& byte:buffer)byte=Byte(rng());
            auto* start=buffer.data()+(j&1);
            U layout=2166136261u;
            for(U k=0;k<vertices;++k)layout=SkinIndex::signedUV(layout,start+32*k+24);
            const U order=SkinIndex::order(start+32*vertices,count);
            auto signature=MOBILE_SKIN_KEY(start,vertices,count);
            assert(U(signature)==layout && U(signature>>32)==order);
        }
        puts("4096 Rust skin signatures match the source catalog");
    }
#endif

    std::array<Byte,104> data{};
    uint16_t indices[3]{0,1,2};
    std::memcpy(data.data()+96,indices,sizeof(indices));
    MeshPool bank{data.data(),U(data.size())};
    Mesh sample{};sample.fvf=0x112;sample.vertices=3;sample.triangles=1;
    sample.source=2;sample.start=capacity;
    SkinIndex catalog;
    SkinIndex::Key key{3,3,2166136261u,SkinIndex::order(data.data()+96,3)};
    for(int i=0;i<3;i++)key.uv=SkinIndex::signedUV(key.uv,data.data()+32*i+24);
    Skin head{Skin::HumanB,Skin::Head};
    catalog.list.push_back({key,head});
    catalog.list.push_back({key,head});
    catalog.seal();
    assert(catalog.list.size()==1&&catalog.identify(nullptr,sample,bank)==head);
    U topology=0,uv=0;
    assert(catalog.identify(nullptr,sample,bank,&topology,&uv)==head);
    assert(topology==key.order&&uv==key.uv);
    // Material or posed vertex positions must not change the original skin.
    ++sample.material;
    data[8]=42;
    assert(catalog.identify(nullptr,sample,bank)==head);
    data[8]=0;
    --sample.material;
    data[60]=5;
    assert(!catalog.identify(nullptr,sample,bank).known());
    data[60]=0;std::swap(data[96],data[98]);
    assert(!catalog.identify(nullptr,sample,bank).known());
    std::swap(data[96],data[98]);data[32]=11;sample.material=91;
    assert(catalog.identify(nullptr,sample,bank)==head);
    catalog.list.push_back({key,{Skin::HumanA,Skin::Head}});
    catalog.seal();
    assert(!catalog.identify(nullptr,sample,bank).known());

    // A companion with a denser skin crossed a runner on the frame in
    // which the legs grew slightly wider than their standing bounds.
    struct Shape {Skin skin; U id,count; Vec extent; float z;};
    std::vector<Shape> parts{
        {{Skin::HumanA,Skin::Body},1,308,{4.7f,6.5f,4.5f},14.8f},
        {{Skin::HumanA,Skin::Main},2,208,{3.4f,8.4f,10.4f},8.f},
        {{Skin::HumanA,Skin::Gear},3,460,{5.2f,7.5f,2.2f},13.4f},
        {{Skin::HumanA,Skin::Head},4,198,{1.6f,1.8f,2.4f},17.3f},
        {{Skin::HumanA,Skin::Boot},5,232,{2.4f,8.9f,7.3f},3.65f},
        {{Skin::CompanionA,Skin::Main},6,750,{5.3f,4.6f,6.1f},4.4f},
        {{Skin::CompanionA,Skin::Gear},7,92,{2.8f,2.5f,5.5f},3.7f},
        {{Skin::HumanB,Skin::Main},8,148,{3.f,5.f,9.5f},6.6f},
        {{Skin::HumanB,Skin::Head},9,211,{2.f,2.f,2.5f},17.f},
        {{Skin::Actor,Skin::Main,0,0,72},10,937,{7.1f,7.f,18.f},10.8f},
        {{Skin::Actor,Skin::Gear,0,0,72},11,797,{9.3f,7.f,19.f},13.f},
        {{Skin::Actor,Skin::Main,0,0,73},12,657,{7.f,7.5f,8.f},5.f},
        {{Skin::Actor,Skin::Boot,0,0,73},13,180,{5.f,4.f,5.f},3.f}
    };
    Plan p;std::mt19937 rng(114);
    for(U it=0;it<800;it++){
        std::shuffle(parts.begin(),parts.end(),rng);
        p.figures.clear();p.items.clear();
        std::vector<Mesh> meshes;
        for(int pass=0;pass<2;pass++)for(auto& part:parts){
            Vec center{0,0,part.z};
            if(part.skin.companion())center.x=std::sin(.1f*it)*4.5f;
            Piece a;a.skin=part.skin;a.visible=true;
            a.bounds.lo=center-part.extent*.5f;a.bounds.hi=center+part.extent*.5f;
            p.items.push_back(a);
            Mesh m{};m.source=2;m.identity=part.id;m.vertices=part.count;
            meshes.push_back(m);
        }
        p.assemble(meshes.data(),U(meshes.size()));
        assert(p.figures.size()==5);
        for(auto& a:p.items){
            const auto& g=p.figures[a.group];
            assert(g.skin.family==a.skin.family);
            assert(!g.skin.conflicts(a.skin));
            if(a.skin.family==Skin::Actor)assert(g.identity==(a.skin.rig==72?10u:12u));
            else assert(g.identity==(a.skin.companion()?6u:a.skin.family==Skin::HumanA?2u:8u));
        }
    }
    // Extended sleeves can reach beyond the root's unexpanded box. No
    // sibling, incompatible model, or ambiguous second root may claim one.
    for(U reverse=0;reverse<2;++reverse){
        auto seed=[](float x,U model,Skin::Slot slot=Skin::Main){
            Piece a{};a.skin={Skin::Actor,slot,0,0,42};a.skin.resource=model;a.visible=true;
            a.bounds.lo={x-1,-1,0};a.bounds.hi={x+1,1,6};
            return a;
        };
        Mesh a{};a.source=2;a.identity=900;a.vertices=120;
        Mesh meshes[3]={a,a,a};meshes[2].identity=901;
        auto left=seed(0,51),right=seed(22,51),arm=seed(9.4f,51,Skin::Gear);
        p.figures.clear();p.items=reverse?std::vector<Piece>{arm,right,left}:std::vector<Piece>{left,right,arm};
        p.assemble(meshes,3);
        assert(p.figures.size()==2);
        assert(p.items[0].group==p.items[2].group&&p.items[1].group!=p.items[2].group);
        assert(p.grouping(seed(11,51,Skin::Gear))==-1);
        assert(p.grouping(seed(-9.4f,52,Skin::Gear))==-1);
        assert(p.grouping(seed(-15.f,51,Skin::Gear))==-1);
        auto wrong=seed(-9.4f,51,Skin::Gear);wrong.skin.rig=180;
        assert(p.grouping(wrong)==-1);
        Figure group;
        Piece root=seed(0,0);root.skin.choices={51,52};
        group.add(root,a);group.add(arm,a);
        assert(group.skin.resource==51&&!group.skin.choices[0]);
        group.add(seed(1,52,Skin::Gear),a);
        assert(group.resourceConflict&&!group.skin.resource&&!group.skin.choices[0]);
        group.add(arm,a);
        assert(!group.skin.resource);
    }
    for(U count=2;count<=5;count++){
        SkinIndex sharing;
        for(U j=count;j>0;j--){
            Skin s={Skin::Actor,Skin::Main,0,0,611};s.resource=500+j;
            sharing.list.push_back({key,s});sharing.list.push_back({key,s});
        }
        sharing.seal(true);
        assert(sharing.list.size()==1);
        const auto& shared=sharing.list[0].skin;
        assert(!shared.resource);
        for(U i=0;i<4;i++)assert(shared.choices[i]==(i<count&&count<=4?501+i:0));
    }
    puts("Skin: 800 overlapping companion, runner, neighbour and two actor poses, duplicate passes and ambiguity passed.");
}
