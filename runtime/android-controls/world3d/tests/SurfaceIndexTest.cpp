#include "../device/Figure.hpp"
#include <cassert>
#include <cstdio>
#include <random>

using namespace world3d;

int main(){
    std::mt19937 gen(78139);
    auto pick=[&](){return float(int(gen()%20001)-10000)*.001f;};
    SurfaceIndex surfaces;
    Frame f{};f.epoch=12;f.generation=8;
    Mesh m{};m.start=capacity;m.fvf=0x112;m.triangles=433;m.vertices=m.triangles*3;
    m.model.a[0]=m.model.a[5]=m.model.a[10]=m.model.a[15]=1;
    auto bytes=m.vertices*32+m.triangles*6;
    std::vector<Byte> bank(bytes);
    MeshPool pool{bank.data(),bytes};
    auto* faces=reinterpret_cast<uint16_t*>(bank.data()+m.vertices*32);
    std::vector<Piece> items(1);
    auto& p=items[0];p.visible=true;
    p.bounds.lo={-2000,-2000,-2000};p.bounds.hi={2000,2000,2000};
    U hits=0,hidden=0,checks=0;
    for(U pass=0;pass<72;pass++){
        if(pass%3==0){
            if(pass%2)++f.epoch;else ++f.generation;
            for(U t=0;t<m.triangles;t++){
                float x=(int((t/2)%15)-7)*1.5f,y=(int((t/2)/15)-7)*1.5f;
                Vec base={x,y,pick()*.1f},a=base+Vec{1.5f,0,.2f},b=base+Vec{0,1.5f,.5f};
                if(t%2)base=base+Vec{1.5f,1.5f,.7f};
                Vec triangle[]={base,a,b};
                for(U k=0;k<3;k++){
                    U j=3*t+k;
                    std::memcpy(bank.data()+32*j,&triangle[k],12);
                    faces[j]=j%97?uint16_t(j):0xffff;
                }
            }
        }
        m.model.a[12]=pass%3==1?0.f:pick()*120;
        m.model.a[13]=pass%3==1?0.f:pick()*120;
        surfaces.begin(f,pool);
        if(pass%3==0)assert(surfaces.cells.empty());
        auto cell=surfaces.find(m);
        assert(cell&&surfaces.find(m)==cell);
        for(U trial=0;trial<80;trial++){
            Vec foot{pick()+m.model.a[12],pick()+m.model.a[13],pick()*.28f};
            Vec a=foot,b=foot,ta{},tb{};
            U n=trial%3?m.triangles:U(gen()%m.triangles),q=n;
            float prior=foot.z-1.82f;
            const float* priorPtr=trial%2?&prior:nullptr;
            bool ah=Support::locate(a,nullptr,&m,items,pool,n,&ta,priorPtr);
            bool bh=Support::locate(b,nullptr,&m,items,pool,q,&tb,priorPtr,&surfaces);
            assert(ah==bh&&a.z==b.z&&(ta-tb).length2()==0&&n==q);
            Vec from=foot+Vec{pick(),pick(),4},to=foot-Vec{pick(),pick(),2};
            bool blocked=p.obscures(nullptr,m,from,to,pool);
            assert(blocked==p.obscures(nullptr,m,from,to,pool,cell));
            hits+=ah;hidden+=blocked;checks++;
        }
    }
    assert(hits>1000&&hidden>2000&&hidden<checks);
    surfaces.begin(f,{pool.data,pool.bytes-1});assert(surfaces.cells.empty());
    m.start=payload;assert(!surfaces.find(m));
    std::printf("Surface index matches %u full scans, %u supports, %u blocked views\n",checks,hits,hidden);
}
