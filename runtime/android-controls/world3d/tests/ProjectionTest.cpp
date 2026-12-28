#include "../device/Plan.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;

int main(){
    Frame f{};
    f.count=224;f.length=payload+256*85;f.vertexBytes=f.length-payload;
    f.materials=16;f.epoch=5;f.generation=3;
    f.viewWidth=960;f.viewHeight=720;
    Matrix vp{};
    for(int i=0;i<16;i+=5)vp.a[i]=1;
    f.view=f.projection=vp;
    std::vector<Byte> src(f.length);
    auto* list=reinterpret_cast<Mesh*>(src.data()+sizeof(Frame));
    Plan plan;
    std::mt19937 rand(120);
    U visible=0,hidden=0;
    for(U round=0;round<60;++round){
        ++f.number;f.time+=72;
        for(U j=0;j<85;j++){
            auto at=src.data()+payload+256*j;
            for(U k=0;k<6;k++){
                float point[]={float(int(rand()%10)-5)/30.f,float(int(rand()%10)-5)/40.f,.3f+.08f*k};
                std::memcpy(at+32*k,point,sizeof(point));
                U uv=rand();std::memcpy(at+32*k+24,&uv,4);
            }
            uint16_t ids[6]={0,1,2,2,3,4};
            std::memcpy(at+32*6,ids,sizeof(ids));
        }
        for(U i=0;i<f.count;++i){
            Mesh m{};
            m.source=2;m.fvf=0x112;m.vertices=6;m.triangles=1;
            m.start=payload+256*(i%40);
            m.model=vp;m.model.a[12]=float(int((i%40)*13+round)%59-30)*.07f;
            if(i%11==0)m.model.a[12]+=.25f;
            if(i%13==0)m.triangles=2;
            if(i%29==0)m.source=0;
            m.flags=i%3==0?Alpha:0u;
            m.material=rand()%15+1;
            list[i]=m;
        }
        // Different positions can share a slot even though their draws do not.
        list[21]=list[1];
        list[21].start=payload+256*84;
        auto slot=[](U offset){return ((offset>>2)*2654435761u)>>24;};
        assert(slot(list[1].start)==slot(list[21].start));
        auto& m=list[1];
        const Byte* data=src.data()+m.start;
        SkinIndex::Key key{6,3,2166136261u,SkinIndex::order(data+192,3)};
        for(int i=0;i<6;i++)key.uv=SkinIndex::signedUV(key.uv,data+32*i+24);
        plan.skins.list.clear();
        plan.skins.list.push_back({key,{Skin::HumanA,Skin::Head}});
        plan.skins.seal();
        assert(plan.build(src.data(),f,vp,1600,720));
        auto sameVec=[](Vec l,Vec r){return l.x==r.x&&l.y==r.y&&l.z==r.z;};
        U culled=0;
        for(U i=0;i<f.count;++i){
            const auto& mesh=list[i];
            Volume object;
            assert(object.bounds(src.data(),mesh));
            Piece ref;
            ref.projectTo(vp,object,mesh.model);
            const auto& p=plan.items[i];
            assert(ref.visible==p.visible);
            assert(sameVec(ref.bounds.lo,p.bounds.lo)&&sameVec(ref.bounds.hi,p.bounds.hi));
            if(ref.visible){
                ++visible;
                assert(ref.rect.l==p.rect.l&&ref.rect.r==p.rect.r&&ref.rect.t==p.rect.t&&ref.rect.b==p.rect.b);
                Skin skin=plan.skins.identify(src.data(),mesh,{},&ref.topology,&ref.textureLayout);
                assert(skin==p.skin&&ref.topology==p.topology&&ref.textureLayout==p.textureLayout);
            }else{++hidden;++culled;}
        }
        assert(culled==plan.culled);
    }
    list[41]=list[1];list[41].material=f.materials+1;
    assert(!plan.build(src.data(),f,vp,1600,720));
    list[41]=list[1];list[41].model.a[7]=1.e9f;
    assert(!plan.build(src.data(),f,vp,1600,720));
    assert(visible&&hidden);
    std::printf("Projection: %u visible and %u culled draws with shared and changing skin ranges.\n",visible,hidden);
}
