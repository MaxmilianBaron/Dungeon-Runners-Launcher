#pragma once
#include "InstanceRuns.hpp"
#include <array>

namespace world3d {
// Form a single indexed draw from adjacent rigid mesh ranges. The shader
// still multiplies the original vertex by its own model matrix. No model is
// duplicated, sorted or flattened. Alpha blending keeps submission order.
struct StaticGroups {
    static constexpr U limit=InstanceRuns::limit, budget=2*MiB;
    struct Record {
        U offset,verts,faces,first;
        bool operator==(const Record& b)const{
            return offset==b.offset&&verts==b.verts&&faces==b.faces&&first==b.first;
        }
    };
    struct Part {
        U base=0,bytes=0,vertices=0,faces=0;
        Byte count=1;
    };
    struct Stored { U signature,first,offset,link; };
    std::array<U,1024> heads{};
    std::vector<Stored> spans;
    std::vector<Part> parts;
    std::vector<Record> keys,active;
    std::vector<Byte> storage;
    U epoch=0,generation=0,bank=0,merged=0;
    // Only the new suffix needs uploading. At capacity rebuild the list
    // from the visible subset instead of growing with the length of play.
    U dirty=0;
    bool changed=false;

    static bool match(const Mesh& a,const Mesh& b){
        return a.material==b.material&&a.flags==b.flags&&a.ref==b.ref&&
               a.blend==b.blend&&a.extra==b.extra&&
               (!(a.flags&UseTint)||a.tint==b.tint);
    }
    void invalidate(){
        active.clear();spans.clear();heads.fill(0);storage.clear();dirty=0;
    }
    static U signature(const Record* run,U count){
        U h=count;
        for(U j=0;j<count;++j)h=mix(h,run[j].offset);
        return (h>>16)^h;
    }
    bool find(Part& range,const Record* run,U h)const{
        for(U link=heads[h&1023];link;){
            auto& span=spans[link-1];
            // Offsets and a hash alone do not describe the index ranges.
            if(span.signature==h&&active[span.first].first==range.count&&
                std::equal(run,run+range.count,&active[span.first])){
                range.base=span.offset;
                return true;
            }
            link=span.link;
        }
        return false;
    }
    bool append(const MeshPool& pool){
        U next=0;
        for(auto& range:parts){
            if(range.count<=1)continue;
            const Record* run=keys.data()+next;
            next+=range.count;
            const U h=signature(run,range.count);
            if(find(range,run,h))continue;
            if(range.bytes>budget-storage.size()||active.size()+range.count>maxCalls*2)return false;
            range.base=U(storage.size());
            if(!storage.capacity())storage.reserve(budget);
            storage.resize(range.base+range.bytes);
            Byte* out=storage.data()+range.base;
            Byte* index=out+range.vertices*32;
            Byte* slot=index+range.faces*6;
            U base=0;
            for(U k=0;k<range.count;k++){
                const auto& q=run[k];
                const U bytes=q.verts*32+q.faces*6;
                if(q.offset>=pool.bytes||bytes>pool.bytes-q.offset)return false;
                const Byte* input=pool.data+q.offset;
                std::memcpy(out+base*32,input,q.verts*32);
                std::memset(slot+base,int(k),q.verts);
                input+=q.verts*32;
                for(U l=0;l<q.faces*3;l++){
                    uint16_t src;
                    std::memcpy(&src,input,2);
                    if(src>=q.verts)return false;
                    uint16_t target=uint16_t(base+src);
                    std::memcpy(index,&target,2);
                    input+=2;index+=2;
                }
                base+=q.verts;
            }
            U& head=heads[h&1023];
            spans.push_back({h,U(active.size()),range.base,head});
            head=U(spans.size());
            active.insert(active.end(),run,run+range.count);
        }
        return true;
    }
    bool build(const Plan& plan,const Mesh* meshes,const Frame& frame,
               const InstanceRuns& runs,const std::vector<Byte>& replaced,
               const std::vector<Byte>& solid){
        U n=frame.count;
        parts.assign(n,{});
        merged=0;
        keys.clear();
        changed=false;
        if(epoch!=frame.epoch||generation!=frame.generation||plan.pool.bytes<bank)invalidate();
        if(!plan.pool.data||!plan.pool.bytes||n==0)return false;
        U used=0;
        auto good=[&](U i){
            const auto& m=meshes[i];
            const auto& p=plan.items[i];
            return !replaced[i]&&p.visible&&!p.cover&&!p.actor&&m.fvf==0x112&&
                   m.source==0&&m.start>=capacity&&runs.size[i]==1;
        };
        for(U i=0;i+1<n;){
            if(!good(i)){++i;continue;}
            const auto& a=meshes[i];
            U j=i+1,v=a.vertices,t=a.triangles;
            while(j<n&&j-i<limit&&good(j)&&solid[i]==solid[j]&&match(a,meshes[j])){
                const auto& b=meshes[j];
                if(v+b.vertices>maxVerts||t+b.triangles>maxTris)break;
                v+=b.vertices;t+=b.triangles;++j;
            }
            U bytes=align4(33*v+6*t);
            if(j==i+1||bytes>budget-used){i=j;continue;}
            parts[i]={used,bytes,v,t,Byte(j-i)};
            for(U k=i;k<j;k++){
                const auto& m=meshes[k];
                keys.push_back({m.start-capacity,m.vertices,m.triangles,k==i?j-i:0});
                if(k!=i)parts[k].count=0;
            }
            merged+=j-i-1;
            used+=bytes;
            i=j;
        }
        if(!used)return false;
        dirty=U(storage.size());
        if(!append(plan.pool)){
            bool canRepack=dirty!=0;
            invalidate();
            if(!canRepack||!append(plan.pool)){
                invalidate();
                return false;
            }
        }
        epoch=frame.epoch;generation=frame.generation;bank=plan.pool.bytes;
        changed=dirty<storage.size();
        return true;
    }
};
} // namespace world3d
