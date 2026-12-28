#include "../device/WorldDamage.hpp"
#include <cassert>
#include <cstdio>
#include <random>
#include <limits>
#include <algorithm>
#include <array>

using namespace world3d;
using Damage=WorldDamage;
using Clip=Damage::Clip;

static constexpr int W=64,H=48;
struct Rect {
    int x,y,dx,dy;
    U color;
    bool stream;
    void submit(Damage& damage,U i)const{
        Mesh m{};
        m.start=stream?payload:capacity+color%777;
        m.source=stream?3:0;
        m.model.a[12]=float(x);
        m.model.a[13]=float(y);
        m.model.a[0]=float(dx);
        m.model.a[5]=float(dy);
        Piece p{};
        p.rect={float(x)/W,float(y)/H,float(x+dx)/W,float(y+dy)/H};
        damage.add(i,m,p,color,0,0);
    }
};
using SurfaceRaster=std::array<U,W*H>;
static void paint(SurfaceRaster& ink,SurfaceRaster& depth,const std::vector<Rect>& actors,Clip c,U clear){
    for(int y=c.bottom;y<c.top;++y){
        for(int x=c.left;x<c.right;++x){
            int at=y*W+x;
            ink[at]=clear;
            depth[at]=0;
            for(const auto& r:actors)if(x>=r.x&&x<r.x+r.dx&&y>=r.y&&y<r.y+r.dy){
                ink[at]=mix(ink[at],r.color);
                depth[at]=r.color;
            }
        }
    }
}

static void verifySceneReuse(){
    uint64_t page=0;
    Damage scene;
    Damage::View view{};
    view.w=W;view.h=H;
    U foreground=1,terrain=3,material=1,stop=64,stream=~U(0),glow=0;
    bool cover=false;
    auto sample=[&]{
        if(scene.begin(view,72)){
            scene.fresh.ground.push_back(terrain);
            for(U i=0;i<72;++i){
                Mesh m{};
                m.start=(i==stop||i==stream)?payload:capacity+4*i;
                m.source=i==stop?3:0;
                Piece piece{};
                piece.cover=cover&&i==5;
                piece.rect={.1f,.2f,.4f,.7f};
                scene.add(i,m,piece,i==4?material:1,i==70?foreground:0,i==1?glow:0);
            }
        }
        scene.finish(page);
        return scene.match;
    };
    assert(!sample()&&!sample()&&sample());
    assert(scene.available&&scene.cut==64);
    ++foreground;
    assert(sample());
    ++material;assert(!sample()&&sample());
    ++glow;assert(!sample()&&sample());
    ++terrain;assert(!sample()&&sample());
    cover=true;assert(!sample()&&sample());
    stream=9;assert(!sample()&&!sample()&&!scene.available);
    stream=49;assert(!sample()&&sample()&&scene.available&&scene.cut==49);
    stream=48;assert(!sample()&&!scene.available);
    stream=67;assert(!sample()&&sample()&&scene.available);
    stop=61;assert(!sample()&&sample());
    stop=32;assert(!sample()&&!scene.available);
    stop=64;
    assert(!sample()&&sample());
    ++view.lighting;assert(!sample()&&!sample()&&sample());
    ++view.epoch;assert(!sample()&&!sample()&&sample());
    ++view.generation;assert(!sample()&&!sample()&&sample());
    scene.reset();assert(!sample()&&!sample()&&sample());
}

int main(){
    BackdropPolicy policy;
    for(int i=0;i<3;i++){assert(!policy.update(1,true));assert(!policy.reserve(1));}
    assert(!policy.update(1,true)&&policy.reserve(1));
    for(int i=0;i<4;i++)assert(!policy.update(1,false));
    assert(policy.update(1,false)&&!policy.reserve(1));
    assert(policy.update(2,true)&&!policy.reserve(2));
    assert(bridgeIncompleteFrame(true,true,true,2,450000000));
    assert(!bridgeIncompleteFrame(true,true,true,2,450000001));
    assert(!bridgeIncompleteFrame(true,true,true,3,200000000));
    assert(!bridgeIncompleteFrame(true,true,false,1,100000000));
    assert(!bridgeIncompleteFrame(false,true,true,1,100000000));
    assert(!bridgeIncompleteFrame(true,false,true,1,100000000));
    verifySceneReuse();
    Damage damage;
    Damage::View view{};
    view.w=W;view.h=H;
    view.epoch=42;view.generation=1;
    uint64_t stamps[2]{};
    SurfaceRaster color[2]{},depth{},wanted{},expectedDepth{};
    std::vector<Rect> shapes;
    U full=0,partial=0,empty=0;
    auto frame=[&](unsigned page){
        if(damage.begin(view,U(shapes.size()))){
            damage.fresh.ground.push_back(view.zone);
            for(U k=0;k<shapes.size();k++)shapes[k].submit(damage,k);
        }
        auto clip=damage.finish(stamps[page]);
        assert(clip.left>=0&&clip.right<=W&&clip.bottom>=0&&clip.top<=H);
        paint(wanted,expectedDepth,shapes,{0,0,W,H},view.sky);
        paint(color[page],depth,shapes,clip,view.sky);
        assert(wanted==color[page]&&depth==expectedDepth);
        if(clip.full(W,H))++full;
        else if(clip.empty())++empty;
        else ++partial;
        return clip;
    };
    for(U i=0;i<6;i++)frame(i%2);
    assert(empty==3);
    shapes={{5,5,4,4,10,true}};
    for(U i=0;i<9;++i){
        auto clip=frame(i%2);
        assert(!clip.empty()&&!clip.full(W,H));
        shapes[0].x+=3;shapes[0].color++;
    }
    // A previous colour page needs the union of two consecutive changes,
    // including the old position when a particle leaves the scene.
    shapes.clear();
    assert(!frame(1).empty());
    assert(!frame(0).empty());
    assert(frame(1).empty());
    auto barrier=[&]{
        assert(frame(0).full(W,H));
        for(U j=0;j<4;j++)frame(j%2);
    };
    ++view.generation;barrier();
    ++view.epoch;barrier();
    ++view.revision;barrier();
    ++view.lighting;barrier();
    ++view.sky;barrier();
    ++view.zone;barrier();
    view.lamps[1]=.003f;barrier();
    view.projection.a[5]=.0001f;barrier();
    view.camera.a[12]=1.f;barrier();
    damage.reset();barrier();
    stamps[0]=0;barrier();
    assert(Damage::bounds({0,0,std::numeric_limits<float>::infinity(),1},W,H).full(W,H));
    std::mt19937 rnd(35427);
    auto point=[&]{return Rect{int(rnd()%(W+10))-5,int(rnd()%(H+10))-5,
        1+int(rnd()%9),1+int(rnd()%13),1+U(rnd()%30000),rnd()%4==0};};
    for(U j=0;j<7000;++j){
        U n=U(shapes.size());
        U k=n?rnd()%n:0;
        switch(rnd()%19){
            case 0:case 1:case 2:if(n<9)shapes.push_back(point());break;
            case 3:case 4:if(n)shapes.erase(shapes.begin()+k);break;
            case 5:if(n)std::swap(shapes[rnd()%n],shapes[k]);break;
            case 6:if(n)shapes[k].stream=!shapes[k].stream;break;
            case 7:if(n)shapes[k].color++;break;
            case 8:view.sky++;break;
            case 9:view.lighting++;break;
            case 10:if(n)shapes[k].x--;break;
            case 11:if(n)shapes[k].y++;break;
            case 12:if(n)shapes[k]=point();break;
            case 13:if(rnd()%3==0)damage.reset();break;
        }
        frame(rnd()%2);
    }
    assert(partial>1400&&empty>100);
    std::printf("World reuse: %u complete, %u bounded, %u unchanged. Both colour targets and shared depth match.\n",full,partial,empty);
}
