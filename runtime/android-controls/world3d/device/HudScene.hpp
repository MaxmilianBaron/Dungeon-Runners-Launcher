#pragma once
#include "HudStream.hpp"
#include <algorithm>
#include <memory>

namespace world3d {
// Physical pixels measured from the top left. Commands are blended in
// submission order, including unchanged commands that overlap a repair.
struct HudRect {
    int l=0,t=0,r=0,b=0;
    bool empty()const{return l>=r||t>=b;}
    U area()const{return empty()?0:U(r-l)*U(b-t);}
    HudRect clip(HudRect a)const{
        return {std::max(l,a.l),std::max(t,a.t),std::min(r,a.r),std::min(b,a.b)};
    }
    void include(HudRect a){
        if(a.empty())return;
        if(empty()){*this=a;return;}
        l=std::min(l,a.l);t=std::min(t,a.t);r=std::max(r,a.r);b=std::max(b,a.b);
    }
    static HudRect scissor(const Panel& p,U fw,U fh,int w,int h){
        auto lo=[](U x,int n,U d){return int(uint64_t(x)*n/d);};
        auto hi=[](U x,int n,U d){return int((uint64_t(x)*n+d-1)/d);};
        return {lo(p.leftTop&65535,w,fw),lo(p.leftTop>>16,h,fh),
                hi(p.rightBottom&65535,w,fw),hi(p.rightBottom>>16,h,fh)};
    }
};

// Retain just the submitted vertices, matrices and texture revisions. The
// window and the GL worker alternate targets, so compare with the contents
// of this particular surface, never with the most recently displayed one.
struct HudScene {
    static constexpr U limit=256, vertexBudget=96*1024;
    struct Item {
        Panel command;
        uint64_t image,mask;
        HudRect box;
    };
    Item items[limit];
    Byte vertices[vertexBudget];
    U used=0,count=0,epoch=0,generation=0,fw=0,fh=0;
    int width=0,height=0;
    uint64_t ticket=0;
    HudRect dirty,aligned;
    U expected=0,prefix=0;
    bool shifted=false,unchanged=false;
    void start(const Frame& f,int w,int h){
        used=count=0;
        epoch=f.epoch;generation=f.generation;fw=f.viewWidth;fh=f.viewHeight;
        width=w;height=h;
        dirty=aligned={};
        expected=f.uiCount;
        shifted=false;
        unchanged=true;
    }
    bool fits(const Frame& f,int w,int h)const{
        return epoch==f.epoch&&generation==f.generation&&fw==f.viewWidth&&fh==f.viewHeight&&
               width==w&&height==h;
    }
    // Only the ordinary affine HUD needs a tighter bound than its scissor.
    // Unknown transforms, large cancelling terms or unusual vertices take
    // the original clip. Include the D3D9 half-pixel origin and leave room
    // for the GLES highp rasterizer's subpixel roundoff.
    HudRect extent(const Panel& p,const Byte* data)const{
        const HudRect clip=HudRect::scissor(p,fw,fh,width,height);
        const float* m=p.mvp.a;
        if(clip.empty()||m[3]!=0||m[7]!=0||m[11]!=0||m[15]!=1||p.count>2048)return clip;
        float lx=2,ly=2,hx=-2,hy=-2;
        for(U j=0;j<p.count;++j,data+=stride(p.fvf)){
            float v[3];
            std::memcpy(v,data,sizeof(v));
            float x=m[12],y=m[13];
            float range=std::abs(x)+std::abs(y);
            for(U k=0;k<3;++k){
                float a=m[k*4]*v[k],b=m[k*4+1]*v[k];
                range+=std::abs(a)+std::abs(b);
                x+=a;y+=b;
            }
            if(!(range<32.f))return clip;
            lx=std::min(lx,x);hx=std::max(hx,x);ly=std::min(ly,y);hy=std::max(hy,y);
        }
        auto px=[&](float x){return (.5f+.5f*(x+1.f/fw))*width;};
        auto py=[&](float y){return (.5f-.5f*(y-1.f/fh))*height;};
        return clip.clip({int(std::floor(px(lx)))-2,int(std::floor(py(hy)))-2,
                          int(std::ceil(px(hx)))+2,int(std::ceil(py(ly)))+2});
    }
    bool append(const HudScene* old,const Panel& p,const Byte* data,uint64_t image,uint64_t mask){
        if(!data||p.count>maxUiVertices||(p.fvf!=0x142&&p.fvf!=0x242))return false;
        const U bytes=stride(p.fvf)*p.count;
        if(count>=limit||bytes>vertexBudget-used)return false;
        Panel command=p;
        // Byte offsets may move with the scene payload. Revisions identify
        // changes to mutable images even if the driver reused a handle.
        if(p.material&dynamicId)command.material=dynamicId;
        if(p.mask&dynamicId)command.mask=dynamicId;
        const Item* prior=old&&count<old->count?&old->items[count]:nullptr;
        auto matches=[&](const Item* candidate){
            if(!candidate||candidate->image!=image||candidate->mask!=mask)return false;
            command.start=candidate->command.start;
            return !std::memcmp(&candidate->command,&command,sizeof(command))&&
                   !std::memcmp(old->vertices+candidate->command.start,data,bytes);
        };
        const bool equal=matches(prior);
        // A completely stable page needs neither a fresh vertex copy nor
        // a new command list. Materialize its prefix only on the first edit.
        if(unchanged&&old&&expected==old->count){
            if(equal){
                used+=bytes;++count;
                return true;
            }
            std::memcpy(items,old->items,count*sizeof(Item));
            std::memcpy(vertices,old->vertices,used);
        }
        unchanged=false;
        auto& item=items[count];
        item.command=command;
        item.image=image;item.mask=mask;
        // A tooltip can insert or remove panels before an otherwise stable
        // hotbar. Track a second, order-preserving alignment after the first
        // mismatch. Both repairs cover every unmatched old and new panel.
        const Item* alternate=nullptr;
        if(old&&expected!=old->count&&count<expected&&(shifted||!equal)){
            const int delta=int(old->count)-int(expected);
            const int index=int(count)+delta;
            if(!shifted){
                shifted=true;
                prefix=count;
                for(int k=int(count);k<index;++k)aligned.include(old->items[k].box);
            }
            if(index>=int(prefix))alternate=&old->items[index];
        }
        const bool reused=matches(alternate);
        if(equal)item.box=prior->box;
        else item.box=reused?alternate->box:extent(p,data);
        if(!equal){
            dirty.include(item.box);
            if(prior)dirty.include(prior->box);
        }
        if(shifted&&!reused){
            aligned.include(item.box);
            if(alternate)aligned.include(alternate->box);
        }
        item.command.start=used;
        std::memcpy(vertices+used,data,bytes);
        used+=bytes;++count;
        return true;
    }
    HudRect finish(const HudScene* old){
        const HudRect full{0,0,width,height};
        if(!old)return full;
        for(U j=count;j<old->count;++j)dirty.include(old->items[j].box);
        if(shifted&&count==expected&&aligned.area()<dirty.area())dirty=aligned;
        return dirty.area()>=full.area()*3/4?full:dirty;
    }
};

struct HudHistory {
    std::unique_ptr<HudScene> page[2],next;
    const HudScene* prior=nullptr;
    unsigned slot=0;
    uint64_t sequence=0;
    void clear(){
        for(auto& p:page)p.reset();
        next.reset();prior=nullptr;
    }
    bool begin(uint64_t ticket,const Frame& f,int w,int h){
        prior=nullptr;
        if(!f.uiCount||f.uiCount>HudScene::limit||!f.viewWidth||!f.viewHeight||
           w<=0||h<=0||w>16384||h>16384)return false;
        slot=page[0]&&(!page[1]||page[0]->ticket>page[1]->ticket)?1:0;
        if(ticket)for(unsigned j=0;j<2;++j){
            if(page[j]&&page[j]->ticket==ticket){
                slot=j;if(page[j]->fits(f,w,h))prior=page[j].get();
                break;
            }
        }
        if(!next)next.reset(new(std::nothrow) HudScene);
        if(!next)return false;
        next->start(f,w,h);
        return true;
    }
    uint64_t commit(){
        if(!++sequence){clear();return 0;}
        if(prior&&next->unchanged&&next->count==prior->count){
            page[slot]->ticket=sequence;
            prior=nullptr;
            return sequence;
        }
        next->ticket=sequence;
        page[slot].swap(next);
        prior=nullptr;
        return sequence;
    }
};
}
