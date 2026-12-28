#include "../device/InstanceRuns.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;
static void bankPairs(){
    std::array<Byte,1024> a{},b{},src{};
    Mesh m[2]{};
    for(U i=0;i<2;++i){
        m[i].vertices=5;m[i].triangles=1;m[i].fvf=0x112;
        m[i].start=capacity+256*i;
    }
    Plan plan;plan.items.resize(2);
    for(auto& part:plan.items)part.visible=true;
    Frame f{};f.epoch=42;f.generation=3;
    InstanceRuns runs;
    auto check=[&](const Byte* bank,U n,bool joined){
        plan.pool={bank,n};plan.volumes.begin(f,plan.pool);
        runs.prepare(plan,m,src.data(),true);
        assert(runs.joined==U(joined));
        assert(runs.bytes==m[0].vertices*stride(m[0].fvf)+6);
    };
    check(a.data(),512,true);
    for(int excluded:{0,1}){
        Byte skip[2]{};skip[excluded]=1;
        runs.prepare(plan,m,src.data(),true,skip);
        assert(!runs.joined&&runs.size[0]==1&&runs.size[1]==1);
    }
    std::swap(m[0],m[1]);check(a.data(),1024,true);
    b[421]=1;check(b.data(),1024,false);
    check(b.data(),1024,false);
    b[421]=0;f.generation++;check(b.data(),1024,true);
    b[421]=1;f.epoch++;check(b.data(),1024,false);
    b[421]=0;check(b.data(),512,true);
    m[0].vertices=m[1].vertices=6;b[440]=1;
    check(b.data(),512,false);check(b.data(),512,false);
    m[0].vertices=m[1].vertices=5;check(b.data(),512,true);
    m[0].start=256;check(b.data(),512,true);
    src[421]=1;check(b.data(),512,false);
    m[0].start=capacity+256;
    f.generation=0;check(b.data(),512,true);check(b.data(),512,true);
}

int main(){
    bankPairs();
    std::array<Byte,1024> blob{};
    Plan p;InstanceRuns runs;
    std::vector<Mesh> all(100);
    p.items.resize(all.size());
    for(U i=0;i<all.size();i++){
        auto& m=all[i];
        m.vertices=3;m.triangles=1;m.fvf=0x112;m.start=0;
        m.model.a[0]=m.model.a[5]=m.model.a[10]=m.model.a[15]=1;
        m.model.a[12]=float(i);
        auto& g=p.items[i];
        g.visible=true;g.bounds.lo={0,0,0};g.bounds.hi={5,5,5};
        g.rect={0,0,1,1};
    }
    auto build=[&]{runs.prepare(p,all.data(),blob.data(),true);};
    build();
    assert(runs.joined==96);
    for(U i=0;i<=100;++i)assert(runs.crosses(i)==(i%32!=0&&i<100));
    Matrix packed[32]{};
    assert(runs.gather(all.data(),32,packed)==32);
    for(U k=0;k<32;++k)assert(packed[k].a[12]==float(k+32));
    p.items.resize(3);all.resize(3);
    // Meshes on either side of an actor must retain their depth and draw order.
    p.items[1].actor=true;
    build();assert(!runs.joined&&!runs.crosses(1)&&!runs.crosses(2));
    p.items[1].actor=false;
    all[1].material=12;
    build();assert(!runs.joined);
    p.items[1].rect={0,0,.4f,.9f};p.items[2].rect={.5f,.5f,.9f,.9f};
    build();assert(runs.joined==1&&runs.size[0]==2);
    assert(runs.crosses(1)&&runs.crosses(2)&&!runs.crosses(3));
    all[2].start=128;build();assert(runs.joined);
    blob[128+101]=1;build();assert(!runs.joined);
    blob[128+101]=0;build();assert(runs.joined);
    all[1].flags=Blend;build();assert(!runs.joined);
    all[1].flags=0;all[2].flags=NoWrite;build();assert(!runs.joined);
    all[2].flags=0;all[2].source=1;build();assert(!runs.joined);
    all[2].source=0;p.items[2].actor=true;build();assert(!runs.joined);
    p.items[2].actor=false;p.items[2].cover=true;build();assert(!runs.joined);
    p.items[2].cover=false;all[2].extra=2;build();assert(!runs.joined);
    all[2].extra=0;all[0].flags=all[2].flags=UseTint;all[2].tint=1;build();assert(!runs.joined);
    all[0].flags=all[2].flags=0;all[2].tint=0;
    all.resize(216,all[0]);p.items.resize(216,p.items[0]);
    for(U j=0;j<all.size();++j)all[j].material=j;
    build();
    assert(!runs.joined&&!runs.comparisons);
    all[2].material=256; // Hash collision with material 0.
    build();
    assert(!runs.joined&&runs.comparisons==1);
    all[2].material=0;
    p.items[1].actor=true;
    build();
    assert(!runs.joined&&!runs.comparisons);
    std::vector<Byte> excluded(all.size());
    excluded[1]=1;
    runs.prepare(p,all.data(),blob.data(),true,excluded.data());
    assert(runs.joined==1&&runs.next[0]==2);
    excluded[2]=1;
    runs.prepare(p,all.data(),blob.data(),true,excluded.data());
    assert(!runs.joined);
    p.items[1].actor=false;
    std::mt19937 rand(4172);
    unsigned joined=0;
    for(int test=0;test<150;++test){
        for(U j=0;j<all.size();++j){
            auto& m=all[j];auto& r=p.items[j];
            m.material=rand()%6;
            m.flags=rand()%34==1?Blend:0u;
            m.model.a[12]=float(j);
            float x=(rand()%40)/45.f;
            r.rect={x,.2f,x+.12f,.4f};
            r.bounds.lo={0,0,0};r.bounds.hi={1,1,1};
        }
        build();joined+=runs.joined;
        std::vector<U> order(all.size(),~0u);
        U slot=0;
        for(U j=0;j<all.size();++j)if(runs.size[j]){
            U n=runs.gather(all.data(),j,packed);
            assert(n&&n<=32);
            for(U k=0;k<n;++k){
                U q=U(packed[k].a[12]);
                assert(q<order.size()&&order[q]==~0u);
                order[q]=slot++;
            }
        }
        assert(slot==all.size());
        for(U j=0;j<all.size();++j)for(U k=j+1;k<all.size();++k){
            if(p.items[j].rect.touches(p.items[k].rect)||all[j].flags==Blend||all[k].flags==Blend)
                assert(order[j]<order[k]);
        }
    }
    assert(joined==13141);
    runs.prepare(p,all.data(),blob.data(),false);
    assert(!runs.joined);
    for(auto count:runs.size)assert(count==1);
    std::printf("Instances: 32400 transforms, %u saved, exact order for overlaps and barriers.\n",joined);
}
