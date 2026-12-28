#include "../device/HudScene.hpp"
#include <cassert>
#include <cstdio>
#include <limits>
#include <utility>
#include <vector>

using namespace world3d;
struct Point {float x,y,z;U rgba;float u,v;};
static_assert(sizeof(Point)==24);
int main(){
    HudHistory history;
    Frame f{};
    f.epoch=7;f.generation=3;f.viewWidth=800;f.viewHeight=600;f.uiCount=1;
    Panel p{};
    p.fvf=0x142;p.primitive=6;p.count=4;p.rightBottom=800|(600u<<16);
    p.mvp.a[0]=p.mvp.a[5]=p.mvp.a[10]=p.mvp.a[15]=1;
    p.material=dynamicId|0x178;
    Point pts[]={{-.9f,.2f,0,10,0,0},{-.8f,.2f,0,10,1,0},
                 {-.8f,.3f,0,10,1,1},{-.9f,.3f,0,10,0,1}};
    uint64_t image=1,mask=0;
    uint64_t ticket[2]{};
    auto append=[&](){assert(history.next->append(history.prior,p,reinterpret_cast<const Byte*>(pts),image,mask));};
    auto draw=[&](int page,int w=960,int h=720,int count=1){
        f.uiCount=count;
        assert(history.begin(ticket[page],f,w,h));
        for(int i=0;i<count;++i)append();
        auto r=history.next->finish(history.prior);
        ticket[page]=history.commit();
        return r;
    };
    constexpr U full=960*720;
    assert(draw(0).area()==full&&draw(1).area()==full);
    assert(!draw(0,960,720,3).empty());
    auto* stable=history.page[history.slot].get();
    assert(draw(0,960,720,3).empty());
    assert(stable==history.page[history.slot].get());
    // Change the final quad after sharing a prefix, then verify every byte
    // on both the edited page and the independently rotating other target.
    for(int pass=0;pass<2;++pass){
        assert(history.begin(ticket[0],f,960,720));
        append();append();++pts[1].rgba;append();--pts[1].rgba;
        auto damage=history.next->finish(history.prior);
        assert(damage.empty()==(pass==1));
        ticket[0]=history.commit();
        const auto& saved=*history.page[history.slot];
        for(unsigned j=0;j<3;j++){
            if(j==2)++pts[1].rgba;
            assert(!std::memcmp(saved.vertices+saved.items[j].command.start,pts,sizeof pts));
            if(j==2)--pts[1].rgba;
        }
    }
    assert(draw(1).empty());
    auto sequence=[&](std::initializer_list<float> offsets){
        f.uiCount=U(offsets.size());
        assert(history.begin(ticket[0],f,960,720));
        for(float x:offsets){p.mvp.a[12]=x;append();}
        p.mvp.a[12]=0;
        auto damage=history.next->finish(history.prior);
        ticket[0]=history.commit();
        return damage;
    };
    sequence({0,1.5f});
    auto inserted=sequence({0,.4f,1.5f});
    assert(inserted.l>200&&inserted.r<310&&!inserted.empty());
    auto removed=sequence({0,1.5f});
    assert(removed.area()==inserted.area());
    // A copy of the prefix inside a new block must still be repainted.
    auto repeated=sequence({0,.4f,0,1.5f});
    assert(repeated.l<=48&&repeated.r<310);
    auto changed=sequence({0,1.4f});
    assert(changed.l<=48&&changed.r>=816);
    // Enumerate all transitions between lists of up to four commands.
    // At every probe outside the repair, the ordered layers must be identical.
    auto apply=[&](unsigned code){
        f.uiCount=0;
        for(unsigned n=code;n;n=(n-1)/3)++f.uiCount;
        assert(history.begin(ticket[0],f,960,720));
        unsigned layers[2]{};
        while(code){
            unsigned id=(code-1)%3;
            code=(code-1)/3;
            p.mvp.a[12]=id==2?1.5f:0.f;
            p.tint=id;
            append();
            auto& layer=layers[id==2];
            layer=4*layer+id+1;
        }
        auto damage=history.next->finish(history.prior);
        ticket[0]=history.commit();
        p.tint=0;p.mvp.a[12]=0;
        return std::make_pair(damage,std::make_pair(layers[0],layers[1]));
    };
    for(unsigned a=1;a<=120;++a)for(unsigned b=1;b<=120;++b){
        auto before=apply(a).second;
        auto [repair,after]=apply(b);
        if(before.first!=after.first)assert(repair.l<=48&&repair.r>=96);
        if(before.second!=after.second)assert(repair.l<=768&&repair.r>=816);
        if(before!=after)assert(repair.t<=252&&repair.b>=288);
    }
    sequence({0});
    p.start=0x7000;p.material=dynamicId|0x700;
    assert(draw(0).empty()&&draw(1).empty());
    image++;
    assert(draw(0).area()>0&&draw(0).empty()&&draw(1).area()>0);
    mask++;
    assert(draw(0).area()>0&&draw(0).empty());
    pts[2].rgba++;
    assert(draw(0).area()>0&&draw(0).empty());
    for(auto& q:pts)q.x+=1.3f;
    HudRect move=draw(0);
    assert(move.l<=48&&move.r>=720&&move.t<=252&&move.b>=288&&move.area()<full/8);
    assert(draw(0).empty()&&!draw(1).empty());
    assert(!draw(1,960,720,2).empty());
    assert(!draw(1).empty()&&draw(1).empty());
    p.leftTop=540|(240u<<16);p.rightBottom=560|(270u<<16);
    assert(draw(1).area()>0&&draw(1).empty());
    p.tint++;
    auto clip=draw(1);
    assert(clip.l>=648&&clip.r<=672&&clip.t>=288&&clip.b<=324);
    p.leftTop=0;p.rightBottom=800|(600u<<16);
    p.mvp.a[3]=.1f;
    assert(draw(0).area()==full);
    p.mvp.a[3]=0;pts[1].y=std::numeric_limits<float>::quiet_NaN();
    assert(draw(1).area()==full);
    pts[1].y=.2f;
    f.epoch++;
    assert(draw(0).area()==full&&draw(1).area()==full);
    f.generation++;
    assert(draw(0).area()==full&&draw(1).area()==full);
    assert(draw(0,1280,960).area()==1280*960);
    assert(draw(0,1280,960).empty());
    f.viewWidth=801;
    assert(draw(0,1280,960).area()==1280*960);
    assert(history.begin(ticket[0],f,1280,960));
    p.count=maxUiVertices;
    assert(!history.next->append(history.prior,p,reinterpret_cast<const Byte*>(pts),image,mask));
    f.uiCount=HudScene::limit+1;
    assert(!history.begin(ticket[0],f,1280,960));
    history.clear();p.count=4;
    assert(draw(0).area()==full);
    HudRect odd=HudRect::scissor(p,801,600,961,721);
    assert(!odd.l&&!odd.t&&odd.r==960&&odd.b==721);
    std::printf("HUD changes, rotation, removal, texture updates, clips and bounds passed\n");
}
