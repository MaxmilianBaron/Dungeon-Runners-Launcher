#pragma once
#include "Package.hpp"
#include "Plan.hpp"
#include "HudStream.hpp"
namespace world3d {
// The local map reader accepts only immutable meshes. Skin, particle and
// animated nodes keep using their live poses. No estimated NPC locations.
struct StaticModel {
    using Text=Package::Text;
    struct Vertex {
        Vec at,normal;
        U paint;
        float u,v;
    };
    static_assert(sizeof(Vertex)==36);
    struct Section {
        Text material;
        U first,count,start,indices;
    };
    struct Part {
        U parent;
        Matrix transform{};
        Text name;
        std::vector<Vertex> vertices;
        std::vector<uint16_t> indices;
        std::vector<Section> sections;
        bool colored=false;
    };
    struct Reader {
        const Byte* ptr;
        size_t available;
        bool good=true;
        const Byte* take(size_t n){
            if(!good||n>available){good=false;return nullptr;}
            const Byte* cur=ptr;
            ptr+=n;available-=n;
            return cur;
        }
        U word(){auto p=take(4);return p?value32(p):0;}
        Text text(){
            size_t limit=std::min<size_t>(available,1024);
            auto end=static_cast<const Byte*>(std::memchr(ptr,0,limit));
            if(!end||!good){good=false;return {};}
            size_t n=size_t(end-ptr);
            auto value=take(n+1);
            return {reinterpret_cast<const char*>(value),n};
        }
        Text kind(){
            const Byte* version=take(1);
            if(!version)return {};
            if((*version==43||*version==44)&&available>=4){
                switch(value32(ptr)){
                    case 0xd7ffe0ef:take(4);return "DFC3DNode";
                    case 0x74a62fc4:take(4);return "DFC3DStaticMeshNode";
                }
            }
            return text();
        }
    };
    static Matrix pose(Vec p,Vec degrees,Vec scale={1,1,1}){
        constexpr float toRad=3.14159265359f/180.f;
        Vec a=degrees*toRad;
        float sx=std::sin(a.x),sy=std::sin(a.y),sz=std::sin(a.z);
        float cx=std::cos(a.x),cy=std::cos(a.y),cz=std::cos(a.z);
        return {{cz*cy*scale.x,sz*cy*scale.x,-sy*scale.x,0,
                 (cz*sy*sx-sz*cx)*scale.y,(sz*sy*sx+cz*cx)*scale.y,cy*sx*scale.y,0,
                 (cz*sy*cx+sz*sx)*scale.z,(sz*sy*cx-cz*sx)*scale.z,cy*cx*scale.z,0,
                 p.x,p.y,p.z,1}};
    }
    std::vector<Part> parts;
    U vertexTotal=0;
    bool mesh(Reader& read,Part& p){
        U slots=read.word();
        if(slots>512)return false;
        std::vector<std::pair<U,Text>> materials;
        materials.reserve(slots);
        for(U i=0;i<slots;i++){
            U slot=read.word();Text name=read.text();
            if(!read.good)return false;
            materials.emplace_back(slot,name);
        }
        U v=read.word(),flags=read.word();
        if(v>maxVerts||v>131072-vertexTotal||!(flags&1)||flags>15)return false;
        vertexTotal+=v;
        auto xyz=read.take(v*12);
        auto nrm=flags&2?read.take(v*12):nullptr;
        auto color=flags&4?read.take(v*4):nullptr;
        auto uv=flags&8?read.take(v*8):nullptr;
        U indices=read.word();
        if(indices>maxTris*3||indices%3)return false;
        auto elements=read.take(indices*2);
        U groups=read.word();
        if(groups>4096||!read.good)return false;
        for(U i=0;i<groups;i++){
            U id=read.word(),first=read.word(),count=read.word(),base=read.word(),size=read.word();
            if(!read.good||first>v||count>v-first||base>indices||size>indices-base||size%3)return false;
            if(!size||!count||slots==0)continue;
            Text mat;
            if(slots==1)mat=materials[0].second;
            else for(auto& m:materials)if(m.first==id){mat=m.second;break;}
            if(mat.empty())continue;
            p.sections.push_back({mat,first,count,base,size});
        }
        if(!read.take(40))return false;
        if(!uv||!xyz||!nrm||p.sections.empty())return true;
        p.vertices.resize(v);
        p.indices.resize(indices);
        p.colored=color!=nullptr;
        for(U i=0;i<v;i++){
            auto& out=p.vertices[i];
            std::memcpy(&out.at,xyz+12*i,12);
            std::memcpy(&out.normal,nrm+12*i,12);
            if(!(out.at.length2()<1.e12f&&out.normal.length2()<100.f))return false;
            out.paint=0xffffffff;
            if(color){
                U c=value32(color+i*4);
                out.paint=(c&0xff00ff00u)|((c&255u)<<16)|((c>>16)&255u);
            }
            std::memcpy(&out.u,uv+8*i,4);
            std::memcpy(&out.v,uv+8*i+4,4);
            if(!(std::abs(out.u)<1.e5f&&std::abs(out.v)<1.e5f))return false;
        }
        for(U j=0;j<indices;j++){
            U index=value16(elements+2*j);
            if(index>=v)return false;
            p.indices[j]=uint16_t(index);
        }
        return true;
    }
    bool node(Reader& read,U parent,int depth) {
        if(depth>32||parts.size()>=1024)return false;
        Text kind=read.kind();
        if(kind!="DFC3DNode"&&kind!="DFC3DStaticMeshNode")return false;
        read.take(4);
        U current=U(parts.size());
        parts.emplace_back();
        parts[current].parent=parent;
        parts[current].name=read.text();
        U children=read.word();
        if(children>1024-parts.size()||!read.good)return false;
        for(U i=0;i<children;++i)if(!node(read,current,depth+1))return false;
        if(!read.take(4))return false;
        auto transform=read.take(16*4);
        if(!transform||read.word()!=0||!read.good)return false;
        Vec t,a,k;
        std::memcpy(&t,transform,12);std::memcpy(&a,transform+12,12);std::memcpy(&k,transform+24,12);
        if(!(t.length2()<1.e12f&&a.length2()<1.e12f&&k.length2()<1.e8f))return false;
        parts[current].transform=pose(t,a,k);
        return kind=="DFC3DNode"||mesh(read,parts[current]);
    }
    // Text fields reference the supplied byte buffer during construction.
    bool parse(const std::vector<Byte>& source) {
        parts.clear();vertexTotal=0;
        if(source.empty()||source.size()>8*MiB)return false;
        Reader r{source.data(),source.size()};
        if(!node(r,~U(0),0)||!r.good||r.available){parts.clear();return false;}
        for(auto& p:parts){
            if(p.parent!=~U(0))p.transform=combinedMatrix(p.transform,parts[p.parent].transform);
            if(!finite(p.transform))return false;
        }
        return true;
    }
};
}
