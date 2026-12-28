#pragma once
#include "Figure.hpp"
#include <vector>

namespace world3d {
// A snapshot needs full resolution colour and depth. On small devices
// wait for a stable view before allocating it, and release after a pan.
struct BackdropPolicy {
    unsigned stable=0, idle=0;
    bool update(U pressure,bool reusable){
        stable=reusable?std::min(stable+1,4u):0;
        idle=reusable?0:std::min(idle+1,36u);
        return pressure>=2 || idle>=(pressure?5u:36u);
    }
    bool reserve(U pressure)const{return pressure==0||(pressure==1&&stable>=4);}
};

inline bool bridgeIncompleteFrame(bool threaded,bool visible,bool populated,
                                  unsigned failures,uint64_t elapsed){
    // Only the threaded path has an untouched front page.
    return threaded&&visible&&populated&&failures<=2&&elapsed<=450000000ULL;
}

// The world colour target alternates between two pages. Only the producer
// touches depth, so it always holds the last completed world. A partial
// clear must repair both, including the location vacated by a moving object.
struct WorldDamage {
    struct Clip {
        int left=0,bottom=0,right=0,top=0;
        bool empty()const{return left>=right||bottom>=top;}
        bool full(int w,int h)const{return left==0&&bottom==0&&right==w&&top==h;}
        void add(Clip r){
            if(r.empty())return;
            if(empty()){*this=r;return;}
            left=std::min(left,r.left);bottom=std::min(bottom,r.bottom);
            right=std::max(right,r.right);top=std::max(top,r.top);
        }
        bool intersects(Clip r)const{
            return !empty()&&!r.empty()&&left<r.right&&bottom<r.top&&right>r.left&&top>r.bottom;
        }
    };
    struct View {
        U epoch=0,generation=0,zone=0,revision=0,lighting=0,sky=0;
        int w=0,h=0;
        Matrix camera{},projection{};
        float lamps[21]{};
    };
    static_assert(sizeof(View)==(8+32+21)*4);
    struct Record {
        Mesh mesh;
        Clip clip;
        U image,layer,flags;
        bool equal(const Record& b)const{
            return image==b.image&&layer==b.layer&&flags==b.flags&&
                   std::memcmp(&mesh,&b.mesh,sizeof(mesh))==0;
        }
    };
    struct History {
        std::vector<Record> stable;
        std::vector<U> ground;
        Clip dynamic;
        U prefix=0;
        void clear(){stable.clear();ground.clear();dynamic={};prefix=0;}
    };
    History old,fresh;
    View key{};
    Clip last{},change{};
    std::vector<Clip> extent;
    uint64_t serial=0,prior=0;
    bool sameView=false,tracking=false;
    bool match=false,available=false;
    U cut=0;

    // Projected corners can lie well beyond the viewport. Clamp before
    // converting to integer coordinates. Expand to whole 2x2 derivative
    // groups with an extra raster margin for thin edges.
    static Clip bounds(RectF rect,int w,int h){
        if(!rect.valid()||!std::isfinite(rect.l)||!std::isfinite(rect.r)||
           !std::isfinite(rect.b)||!std::isfinite(rect.t))return {0,0,w,h};
        auto pixel=[](float v,int size){return int(std::max(0.f,std::min(v,1.f))*float(size));};
        return {std::max(0,pixel(rect.l,w)-4)&~1,std::max(0,pixel(rect.t,h)-4)&~1,
                std::min(w,(pixel(rect.r,w)+6)&~1),std::min(h,(pixel(rect.b,h)+6)&~1)};
    }
    void reset(){tracking=false;prior=0;last=change={};old.clear();fresh.clear();}
    // Arm only after two matching camera samples. No list or region work
    // is needed during a continuous pan. A changed light or map tag is a
    // hard barrier just like a different view.
    bool begin(const View& view,U count){
        sameView=tracking&&!std::memcmp(&view,&key,sizeof(view));
        key=view;
        fresh.clear();
        match=false;available=sameView;cut=count;
        if(sameView)extent.resize(count);
        return sameView;
    }
    void add(U i,const Mesh& m,const Piece& piece,U image,U layer,U flags){
        auto clip=extent[i]=bounds(piece.rect,key.w,key.h);
        // Only the append-only geometry bank proves mesh identity across
        // frames. Streamed particles, skin, foreground fades and all their
        // earlier extents must always be redrawn.
        if(!piece.cover&&i<cut){
            // The first streamed range may be a moving prop, even with no
            // effects in sight. Retain the immutable prefix before that
            // range. The caller also checks for an instance run across it.
            if(m.source>1||m.start<capacity){
                cut=i;
                fresh.prefix=U(fresh.stable.size());
            }
        }
        if(m.start<capacity||piece.cover||m.source>1)fresh.dynamic.add(clip);
        else fresh.stable.push_back({m,clip,image,layer,flags});
    }
    Clip finish(uint64_t& page){
        const Clip all{0,0,key.w,key.h};
        Clip delta=all;
        available=available&&fresh.prefix>=48;
        if(sameView&&prior&&fresh.ground==old.ground){
            delta=old.dynamic;
            delta.add(fresh.dynamic);
            // Common edges remain valid even if objects enter, leave, or
            // exchange positions within the middle of the ordered stream.
            size_t a=old.stable.size(),b=fresh.stable.size(),j=0;
            while(j<a&&j<b&&old.stable[j].equal(fresh.stable[j]))++j;
            match=available&&fresh.prefix==old.prefix&&j>=fresh.prefix;
            while(a>j&&b>j&&old.stable[a-1].equal(fresh.stable[b-1])){--a;--b;}
            for(;a>j;--a)delta.add(old.stable[a-1].clip);
            for(;b>j;--b)delta.add(fresh.stable[b-1].clip);
        }
        change=all;
        if(page&&tracking){
            if(page==serial)change=delta;
            else if(page+1==serial){change=delta;change.add(last);}
        }
        if(!change.empty()&&
           int64_t(change.right-change.left)*(change.top-change.bottom)*10>=int64_t(key.w)*key.h*8)
            change=all;
        last=delta;
        std::swap(old,fresh);
        prior=sameView?serial:0;
        tracking=true;
        ++serial;
        if(!serial){change=all;++serial;tracking=false;}
        page=serial;
        return change;
    }
};
}
