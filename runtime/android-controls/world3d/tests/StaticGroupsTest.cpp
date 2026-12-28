#include "../device/StaticGroups.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;

int main(){
    std::vector<Byte> pool;
    Plan p;InstanceRuns runs;StaticGroups packed;Frame f{};
    std::vector<Mesh> meshes;
    std::vector<Byte> replaced,fast;
    f.epoch=1;f.generation=3;
    auto create=[&](U count,U v=3){
        ++f.generation;
        f.count=count;
        meshes.assign(count,{});
        replaced.assign(count,0);
        fast.assign(count,0);
        runs.size.assign(count,1);
        p.items.assign(count,{});
        pool.assign(count*align4(v*32+6),0);
        for(U j=0;j<count;++j){
            auto& m=meshes[j];
            m.vertices=v;m.triangles=1;m.fvf=0x112;
            m.flags=Blend|NoWrite;m.material=20;
            U offset=align4(v*32+6)*j;
            m.start=capacity+offset;
            m.model.a[0]=1.f;m.model.a[12]=float(j);
            std::memset(pool.data()+offset,int(j+13),32*v);
            const uint16_t tri[3]={0,1,uint16_t(v-1)};
            std::memcpy(pool.data()+offset+v*32,tri,6);
            p.items[j].visible=true;
        }
        p.pool={pool.data(),U(pool.size())};
    };
    auto build=[&]{return packed.build(p,meshes.data(),f,runs,replaced,fast);};
    create(3);
    assert(build()&&packed.changed&&packed.merged==2);
    assert(packed.parts[0].count==3&&packed.parts[1].count==0&&packed.parts[2].count==0);
    uint16_t out[9]{};
    std::memcpy(out,packed.storage.data()+288,18);
    for(U k=0;k<9;k++){
        assert(out[k]==k);
        assert(packed.storage[288+18+k]==k/3);
        assert(packed.storage[k*32]==k/3+13);
    }
    meshes[1].model.a[12]=998;
    assert(build()&&!packed.changed);
    ++f.epoch;assert(build()&&packed.changed);
    ++f.generation;assert(build()&&packed.changed);
    packed.invalidate();assert(build()&&packed.changed);
    p.pool.bytes-=3;assert(!build());
    ++f.generation;
    p.pool.bytes=U(pool.size());
    pool[96]=3;assert(!build());
    pool[96]=0;assert(build()&&packed.changed);
    meshes[1].start=payload;assert(!build());
    create(2);
    assert(build());
    for(auto& q:std::array<U*,7>{{&meshes[1].fvf,&meshes[1].flags,&meshes[1].source,
        &meshes[1].extra,&meshes[1].blend,&meshes[1].ref,&meshes[1].material}}){
        ++*q;assert(!build());--*q;
    }
    meshes[0].flags=meshes[1].flags=UseTint;
    meshes[0].tint=1;assert(!build());meshes[1].tint=1;assert(build());
    replaced[1]=1;assert(!build());replaced[1]=0;
    fast[0]=1;assert(!build());fast[1]=1;assert(build());
    runs.size[1]=2;assert(!build());runs.size[1]=0;assert(!build());runs.size[1]=1;
    p.items[0].cover=true;assert(!build());p.items[0].cover=false;
    p.items[1].actor=true;assert(!build());p.items[1].actor=false;
    p.items[1].visible=false;assert(!build());
    create(100);
    assert(build()&&packed.merged==96&&packed.parts[0].count==32&&packed.parts[96].count==4);
    // Appending new groups only uploads new bytes. A turn that reveals
    // earlier objects must reuse the exact previous offsets.
    create(9);
    for(U i=0;i<9;i++)meshes[i].material=i/3;
    p.items[3].visible=p.items[4].visible=p.items[5].visible=false;
    assert(build()&&packed.changed&&packed.dirty==0&&packed.spans.size()==2);
    const auto old=packed.storage;
    const auto tail=packed.parts[6].base;
    p.items[3].visible=p.items[4].visible=p.items[5].visible=true;
    assert(build()&&packed.dirty==old.size()&&packed.parts[6].base==tail);
    assert(packed.parts[3].base==old.size()&&std::equal(old.begin(),old.end(),packed.storage.begin()));
    for(unsigned i=0;i<3;i++)std::swap(meshes[i],meshes[6+i]);
    assert(build()&&!packed.changed&&packed.parts[0].base==tail&&packed.parts[6].base==0);
    // An offset alone does not prove a record match even within one bank.
    auto sample=packed.keys;
    auto part=packed.parts[0];
    const auto hash=StaticGroups::signature(sample.data(),part.count);
    ++sample[0].faces;
    assert(!packed.find(part,sample.data(),hash));
    // Rotate among distinct ranges that cannot all stay in the GPU budget.
    // Previously cached records must disappear when compacting the prefix.
    create(6,13000);
    for(U i=0;i<6;i++)meshes[i].material=i/2;
    for(U j=0;j<90;j++){
        for(U i=0;i<6;i++)p.items[i].visible=i/2!=j%3;
        assert(build()&&packed.changed&&packed.dirty==0&&packed.spans.size()==2);
        assert(packed.storage.size()<=StaticGroups::budget);
        assert(build()&&!packed.changed);
    }
    create(6,14000);
    assert(build()&&packed.storage.size()<=StaticGroups::budget);
    assert(packed.parts[0].count==4&&packed.parts[4].count==1);
    create(2,34000);assert(!build());
    create(280,17);
    std::mt19937 rand(71125);
    for(U trial=0;trial<1000;trial++){
        bool valid=false;
        for(U i=0;i<f.count;++i){
            meshes[i].material=rand()%6;
            p.items[i].actor=rand()%11==0;
            fast[i]=Byte(rand()%2);
            if(i&&meshes[i].material==meshes[i-1].material&&!p.items[i].actor&&
                !p.items[i-1].actor&&fast[i]==fast[i-1])valid=true;
        }
        assert(build()==valid);
        if(!valid)continue;
        U seen=0;
        for(U i=0;i<f.count;){
            auto& part=packed.parts[i];
            assert(part.count>=1&&i+part.count<=f.count);
            if(part.count>1){
                assert(part.base+part.bytes<=packed.storage.size());
                U v0=part.base;
                for(U k=0;k<part.count;k++){
                    assert(!p.items[i+k].actor&&fast[i+k]==fast[i]);
                    assert(meshes[i+k].material==meshes[i].material);
                    U offset=meshes[i+k].start-capacity;
                    assert(!std::memcmp(pool.data()+offset,packed.storage.data()+v0+32*17*k,32*17));
                    assert(packed.storage[v0+32*part.vertices+6*part.faces+k*17]==k);
                }
                seen+=part.count-1;
            }
            i+=part.count;
        }
        assert(seen==packed.merged&&build()&&!packed.changed);
    }
    std::puts("Rigid groups: original ordering, material and visibility barriers, byte ranges, lifetime and 1000 mixed frames verified.");
}
