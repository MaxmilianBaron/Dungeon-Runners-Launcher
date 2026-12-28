#pragma once
#include "ActorCatalog.hpp"
#include <type_traits>

namespace world3d {
// App-private, disposable cache of topology keys, bone ordinals and joint coefficients.
// Never store a model, texture, pose, player or zone. All records have
// identical scalar layouts on 32- and 64-bit Android.
struct RigCache {
    using Entry=SkinIndex::Entry;
    using Binding=SkinIndex::Binding;
    static constexpr U magic=0x53474952u,version=9,maxJoints=16384;
    struct Header {
        U signature,revision,size,directory,entries,joints,bindings,checksum;
    };
    static_assert(sizeof(Entry)==60&&sizeof(Joint)==40&&sizeof(Header)==32);
    static_assert(std::is_trivially_copyable_v<Entry>&&std::is_trivially_copyable_v<Joint>);
    static U checksum(const SkinIndex& data){
        auto v=crc32(0,reinterpret_cast<const Byte*>(data.list.data()),U(sizeof(Entry)*data.list.size()));
        if(!data.joints.empty())v=crc32(v,reinterpret_cast<const Byte*>(data.joints.data()),U(sizeof(Joint)*data.joints.size()));
        if(!data.bindings.empty())v=crc32(v,reinterpret_cast<const Byte*>(data.bindings.data()),U(data.bindings.size()*sizeof(Binding)));
        return U(v);
    }
    static U revision(const Package& pkg){
        return U(crc32(0,pkg.directory.data(),U(pkg.directory.size())));
    }
    static bool valid(const SkinIndex& in){
        if(in.list.empty()||in.list.size()>SkinIndex::limit||in.joints.size()>maxJoints)return false;
        if(in.bindings.size()>SkinIndex::maxBindings)return false;
        U count=0;
        const Entry* prev=nullptr;
        for(auto& row:in.list){
            auto& key=row.key;
            auto& s=row.skin;
            if((prev&&!(prev->key<key))||key.vertices<3||key.vertices>maxVerts||!key.indices||
               key.indices>maxTris*3||key.indices%3||s.family>Skin::Scenery||s.slot>Skin::Gear||
               s.first>in.joints.size()||s.count>Joint::limit||s.count>in.joints.size()-s.first)return false;
            if(s.resource&&s.family!=Skin::Actor)return false;
            for(size_t i=0;i<s.choices.size();i++)if(s.choices[i]){
                if(s.family!=Skin::Actor||s.resource||!s.choices[1]||
                   (i&&(!s.choices[i-1]||s.choices[i-1]>=s.choices[i])))return false;
            }
            if(s.binding){
                const bool local=s.family==Skin::Actor&&!s.resource;
                if(!s.human()&&!local)return false;
                auto* slots=in.slots(s,key.vertices);
                if(!slots||s.binding!=count+1)return false;
                for(U k=0;k<key.vertices;k++){
                    U a=slots[k]&255,b=slots[k]>>8;
                    if(local){if(b||a>ActionBook::limit)return false;continue;}
                    if(a>ActionBook::Left||b>ActionBook::Left||(b&&(!a||b<=a)))return false;
                }
                count+=key.vertices;
            }
            if((s.family==Skin::Actor)!=(s.rig!=0))return false;
            if(s.family==Skin::Scenery&&(s.count||s.slot!=Skin::Other))return false;
            for(U j=0;j<s.count;++j){
                auto& pin=in.joints[s.first+j];
                if(!pin.id||std::max({pin.i,pin.j,pin.k})>=key.vertices||
                   !(pin.side>0&&pin.side<1.e9f&&pin.base>0&&pin.base<1.e9f&&pin.third>0&&pin.third<1.e9f)||
                   !(std::abs(pin.x)+std::abs(pin.y)+std::abs(pin.z)<1000.f))return false;
            }
            prev=&row;
        }
        return count==in.bindings.size();
    }
    static bool read(FILE* f,const Package& pkg,SkinIndex& out){
        Header h{};
        if(!f||std::fread(&h,sizeof(h),1,f)!=1||h.signature!=magic||h.revision!=version||
           h.size!=pkg.extent||h.directory!=revision(pkg)||!h.entries||
           h.entries>SkinIndex::limit||h.joints>maxJoints||h.bindings>SkinIndex::maxBindings)return false;
        SkinIndex temp;
        temp.list.resize(h.entries);temp.joints.resize(h.joints);temp.bindings.resize(h.bindings);
        if(std::fread(temp.list.data(),sizeof(Entry),h.entries,f)!=h.entries||
           (h.joints&&std::fread(temp.joints.data(),sizeof(Joint),h.joints,f)!=h.joints)||
           (h.bindings&&std::fread(temp.bindings.data(),sizeof(Binding),h.bindings,f)!=h.bindings)||
           std::fgetc(f)!=EOF||std::ferror(f)||h.checksum!=checksum(temp)||!valid(temp))return false;
        out=std::move(temp);
        return true;
    }
    static bool load(const char* file,const Package& pkg,SkinIndex& out){
        if(!file||!file[0])return false;
        FILE* f=std::fopen(file,"rb");
        if(!f)return false;
        bool ok=read(f,pkg,out);
        std::fclose(f);
        return ok;
    }
    static bool write(const char* file,const Package& pkg,const SkinIndex& data){
        if(!file||!file[0]||!valid(data))return false;
        std::string staged=std::string(file)+".tmp";
        std::remove(staged.c_str());
        FILE* f=std::fopen(staged.c_str(),"wb");
        if(!f)return false;
        Header h{magic,version,pkg.extent,revision(pkg),U(data.list.size()),U(data.joints.size()),U(data.bindings.size()),checksum(data)};
        bool done=std::fwrite(&h,sizeof(h),1,f)==1&&
                  std::fwrite(data.list.data(),sizeof(Entry),h.entries,f)==h.entries&&
                  (!h.joints||std::fwrite(data.joints.data(),sizeof(Joint),h.joints,f)==h.joints)&&
                  (!h.bindings||std::fwrite(data.bindings.data(),sizeof(Binding),h.bindings,f)==h.bindings);
        if(std::fclose(f)==0&&done&&std::rename(staged.c_str(),file)==0)return true;
        std::remove(staged.c_str());
        return false;
    }
};
}
