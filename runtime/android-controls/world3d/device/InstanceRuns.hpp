#pragma once
#include "Plan.hpp"

namespace world3d {
#ifdef MOBILE_INSTANCE_RUNS
// Borrow the native frame in place. No per-object conversion or copy.
struct InstancePlan {
    const Mesh* mesh;
    const Byte *first,*src,*bank,*excluded;
    Byte* size;
    U *next,*candidates;
    U count,pitch,frameBytes,bankBytes,joined,comparisons,bytes;
};
static_assert(sizeof(Volume)==24&&sizeof(RectF)==16&&sizeof(bool)==1);
static_assert(offsetof(Piece,rect)==offsetof(Piece,bounds)+24 &&
              offsetof(Piece,visible)==offsetof(Piece,bounds)+40 &&
              offsetof(Piece,actor)==offsetof(Piece,bounds)+41 &&
              offsetof(Piece,cover)==offsetof(Piece,bounds)+42);
static_assert(Blend==1 && NoDepth==8 && NoWrite==16 && UseTint==1024 && Shadow==32768 && Screen==65536);
extern "C" void mobile_instances(InstancePlan*);
#endif

// A run contains several *instances* of one supplied opaque object. No
// approximate geometry matches or material-only substitutions. Keep all
// blended effects, actors, attachments and objects hiding the player in order.
struct InstanceRuns {
    static constexpr U limit=32, window=96;
    std::vector<U> next,candidates;
    std::vector<Byte> size;
    U joined=0,comparisons=0,bytes=0;

#ifndef MOBILE_INSTANCE_RUNS
    static bool eligible(const Piece& p,const Mesh& m) {
        return p.visible&&!p.actor&&!p.cover&&m.source==0&&
               !(m.flags&(Blend|NoWrite|Screen|Shadow));
    }
    static bool independent(const Piece& a,const Piece& b,const Mesh& am,const Mesh& bm){
        if(!a.rect.touches(b.rect))return true;
        if((am.flags|bm.flags)&NoDepth)return false;
        // With depth writes, opaque disjoint objects have no common
        // surface. Keep adjoining, coplanar and intersecting parts in order.
        const auto& x=a.bounds;
        const auto& y=b.bounds;
        return x.hi.x+1.f<y.lo.x||y.hi.x+1.f<x.lo.x||
               x.hi.y+1.f<y.lo.y||y.hi.y+1.f<x.lo.y||
               x.hi.z+1.f<y.lo.z||y.hi.z+1.f<x.lo.z;
    }
    bool equal(const Byte* src,const Mesh& a,const Mesh& b,MeshPool pool){
        if(a.material!=b.material||a.flags!=b.flags||a.vertices!=b.vertices||
           a.triangles!=b.triangles||a.fvf!=b.fvf||a.ref!=b.ref||
           a.blend!=b.blend||a.extra!=b.extra||
           ((a.flags&UseTint)&&a.tint!=b.tint))return false;
        if(a.start==b.start)return true;
        // Immutable ranges may be different copies of the same original
        // object. Skip an expensive comparison on very complex scenes.
        U length=a.vertices*stride(a.fvf)+a.triangles*6;
        if(bytes+length>2u*MiB)return false;
        bytes+=length;
        return !std::memcmp(pool.at(src,a),pool.at(src,b),length);
    }
#endif
    void prepare(const Plan& plan,const Mesh* meshes,const Byte* src,bool enabled,const Byte* excluded=nullptr){
        const U n=U(plan.items.size());
        size.assign(n,1);
        joined=comparisons=bytes=0;
        if(!enabled||n<2)return;
        next.resize(n);
        candidates.resize(n);
#ifdef MOBILE_INSTANCE_RUNS
        InstancePlan view{meshes,reinterpret_cast<const Byte*>(plan.items.data())+offsetof(Piece,bounds),
            src,plan.pool.data,excluded,size.data(),next.data(),candidates.data(),n,sizeof(Piece),
            capacity,plan.pool.bytes,0,0,0};
        mobile_instances(&view);
        joined=view.joined;comparisons=view.comparisons;bytes=view.bytes;
#else
        // Reverse chains keep candidates in original draw order. A hash
        // collision can only add a comparison. The exact test stays mandatory.
        U heads[256];
        std::fill_n(heads,256,n);
        U barrier=n;
        for(U i=n;i-- > 0;){
            const auto& item=plan.items[i];
            candidates[i]=n;
            if((excluded&&excluded[i])||!item.visible||item.cover)continue;
            const auto& m=meshes[i];
            if(!eligible(item,m)){barrier=i;continue;}
            U& head=heads[(m.material*31u+m.vertices*17u+m.triangles)&255u];
            if(head<barrier)candidates[i]=head;
            head=i;
        }
        constexpr U maxChecks=95000;
        for(U i=0;i<n&&comparisons<maxChecks;++i){
            if(!size[i])continue;
            U tail=i;
            for(U j=candidates[i];j<std::min(n,i+window)&&size[i]<limit&&comparisons<maxChecks;j=candidates[j]){
                if(!size[j])continue;
                const auto& item=plan.items[j];
                ++comparisons;
                if(!equal(src,meshes[i],meshes[j],plan.pool))continue;
                bool clear=true;
                for(U k=i+1;k<j&&clear;k++){
                    const auto& other=plan.items[k];
                    if(size[k]&&other.visible&&!other.actor&&!other.cover){
                        ++comparisons;
                        clear=independent(item,other,meshes[j],meshes[k]);
                    }
                }
                if(!clear)continue;
                next[tail]=j;tail=j;
                ++size[i];size[j]=0;++joined;
            }
        }
#endif
    }
    // A skipped instance after a background copy must never depend on a
    // draw that would only have run before the cut. Only starts in the
    // bounded merge window can cross it, including noncontiguous runs.
    bool crosses(U cut)const{
        if(!joined||!cut||cut>=size.size())return false;
        for(U i=cut>=window?cut-window+1:0;i<cut;i++){
            U at=i;
            for(U j=1;j<size[i];++j){
                at=next[at];
                if(at>=cut)return true;
            }
        }
        return false;
    }
    U gather(const Mesh* meshes,U first,Matrix* out)const{
        U n=size[first],i=first;
        for(U j=0;j<n;++j){
            out[j]=meshes[i].model;
            if(j+1<n)i=next[i];
        }
        return n;
    }
};

} // namespace world3d
