#pragma once
#include "SkinIndex.hpp"
#include "StaticModel.hpp"
#include "SkinMotion.hpp"
#include "ActionBook.hpp"

namespace world3d {
// Import topology and joint coefficients. This pass never retains a mesh, animation or material.
// Unsupported versions use the ordinary bounds-based actor path.
struct SkinCatalog {
    using Reader=StaticModel::Reader;
    using Text=Package::Text;
    SkinIndex& target;
    // Filled only when unpacking one selected animation library. Most
    // models never need a palette and the persistent cache contains no poses.
    std::vector<U>* palette=nullptr;
    std::vector<ActionBook::Tip>* tips=nullptr;
    // A wing can turn around a fixed joint centre. Retain one point on
    // the lever as well as the pivot, only for an active rigid bind pose.
    void tip(SkinIndex::Key shape,const Byte* matrix,U id,const Joint::Vertex* verts,
             const U* order,U count,Vec pivot){
        if(!tips||!id||id>ActionBook::limit||!count||tips->size()>=1024)return;
        Vec x,y,z;
        std::memcpy(&x,matrix,12);std::memcpy(&y,matrix+16,12);std::memcpy(&z,matrix+32,12);
        if(!(std::abs(x.length2()-1)+std::abs(y.length2()-1)+std::abs(z.length2()-1)<.0001f&&
             (Joint::cross(x,y)-z).length2()<.000001f))return;
        U pick=0;
        float best=.25f;
        for(U i=0;i<count;i++){
            float r=(verts[order[i]].p-pivot).length2();
            if(r>best&&r<1024){best=r;pick=order[i];}
        }
        if(best<=.25f)return;
        const Vec d=verts[pick].p-pivot;
        tips->push_back({shape,{Joint::dot(d,x),Joint::dot(d,y),Joint::dot(d,z)},id-1,pick});
    }
    std::vector<std::array<Byte,8>> uv;
    std::vector<Joint::Vertex> rests;
    struct Section {U first,count,position;};
    std::vector<Section> sections;
    std::vector<std::pair<U,U>> ranges;
    std::vector<U> vertexOrder;
    U nodes=0,boneCount=0;
    explicit SkinCatalog(SkinIndex& output):target(output){}
    static bool begins(Text name,Text prefix){
        return name.size()>=prefix.size()&&Package::equal(name.substr(0,prefix.size()),prefix);
    }
    static bool has(Text name,Text token){
        if(name.size()<token.size())return false;
        for(size_t i=0;i+token.size()<=name.size();i++)
            if(Package::equal(name.substr(i,token.size()),token))return true;
        return false;
    }
    static Skin kind(Text name){
        if(Package::equal(name,"Bling_Gnome_1"))return {Skin::CompanionA,Skin::Gear};
        if(Package::equal(name,"Bling_Gnome_2"))return {Skin::CompanionB,Skin::Gear};
        if(!(begins(name,"Human")||begins(name,"Imperial")))return {};
        Skin type;
        if(has(name,"Female"))type.family=Skin::HumanA;
        else if(has(name,"Male"))type.family=Skin::HumanB;
        else return {};
        if(has(name,"_Legs")||has(name,"_Pants"))type.slot=Skin::Main;
        else if(has(name,"_Torso")||has(name,"_Chest")||
                (type.family==Skin::HumanA&&has(name,"_Body")))type.slot=Skin::Body;
        else if(has(name,"_Head"))type.slot=Skin::Head;
        else if(has(name,"_Feet")||has(name,"_Boot"))type.slot=Skin::Boot;
        else type.slot=Skin::Gear;
        return type;
    }
    static bool strings(Reader& r){
        U n=r.word();
        if(n>2048)return false;
        for(U i=0;i<n;++i){r.word();r.text();if(!r.good)return false;}
        return r.good;
    }
    static bool tracks(Reader& r){
        if(r.kind()!="DFC3DAnimationController"||!r.take(4))return false;
        U sections=r.word();
        if(sections>2048)return false;
        for(U i=0;i<sections;++i){
            if(!r.take(4)||r.kind()!="DFC3DAnimationChannel"||!r.take(4))return false;
            for(U width:{16u,20u,16u}){
                const auto t=r.kind();
                if((t!="LinearVector3Controller"&&t!="LinearQuatController")||!r.take(7))return false;
                U n=r.word();
                if(n>65536||!r.take(n*width))return false;
            }
            if(!r.good||!r.available)return false;
            const Byte revision=*r.ptr;
            if(r.kind()!="DFC3DEventController"||!r.take(10))return false;
            U events=r.word();
            // The original controller stores a 16-byte field where newer
            // versions use one byte. Its version belongs to this track.
            if(events>1024||!r.take(events*SkinMotion::eventBytes(revision)))return false;
        }
        return r.good;
    }
    static U jointName(Text name){
        if(Package::equal(name,"Bone Pauldron L"))name="Bone Shoulder L";
        if(Package::equal(name,"Bone Pauldron R"))name="Bone Shoulder R";
        if(name.empty()||name.size()>128)return 0;
        U key=2166136261u;
        for(Byte c:name)key=mix(key,c);
        return key;
    }
    // Number the rigid islands in first-vertex order within a single
    // drawn section. Two variants can use unrelated bone names and
    // controller indices while having exactly the same partition.
    void islands(){
        if(!boneCount||boneCount>2048)return;
        for(auto& part:sections){
            if(part.first>rests.size()||part.count>rests.size()-part.first||
               part.count>SkinIndex::maxBindings-target.bindings.size())continue;
            auto& out=target.list[part.position].skin;
            if(out.family!=Skin::Actor||out.binding)continue;
            std::array<Byte,2048> map;
            std::fill_n(map.begin(),boneCount,Byte(0));
            U next=0;
            out.binding=U(target.bindings.size())+1;
            for(U k=0;k<part.count;k++){
                U id=rests[part.first+k].bone;
                if(id<boneCount&&!map[id]&&next<ActionBook::limit)map[id]=Byte(++next);
                target.bindings.push_back(id<boneCount?map[id]:0);
            }
        }
    }
    bool bones(Reader& r){
        U n=r.word();boneCount=n;
        if(n>2048)return false;
        auto poses=r.take(128*n);
        U strings=r.word();
        if(!r.good||strings>2048)return false;
        std::vector<U> code(n,0);
        std::vector<Byte> slot(n),weighted;
        if(palette){
            weighted.assign(n,0);
            for(const auto& v:rests)if(v.bone<n)weighted[v.bone]=1;
        }
        for(U k=0;k<strings;++k){
            U id=r.word();
            auto name=r.text();
            if(!r.good)return false;
            if(id<n){
                code[id]=jointName(name);
                if(palette){
                    if(!weighted[id])continue;
                    auto it=std::find(palette->begin(),palette->end(),code[id]);
                    U idx=U(it-palette->begin());
                    if(idx>=ActionBook::limit||!code[id])return false;
                    if(it==palette->end())palette->push_back(code[id]);
                    slot[id]=Byte(idx+1);
                    code[id]=slot[id];
                }else{
                    int at=ActionBook::slot(name);
                    if(at>=0&&U(at)<ActionBook::Left)slot[id]=Byte(at+1);
                }
            }
        }
        for(const auto& part:sections){
            auto& out=target.list[part.position].skin;
            if(!out.skeleton())continue;
            const auto* v=rests.data()+part.first;
            if((palette||out.human())&&part.count<=SkinIndex::maxBindings-target.bindings.size()){
                out.binding=U(target.bindings.size())+1;
                for(U k=0;k<part.count;k++)
                    target.bindings.push_back(v[k].bone<n?slot[v[k].bone]:0);
            }
            vertexOrder.clear();
            for(U j=0;j<part.count;++j)if(v[j].bone<n)vertexOrder.push_back(j);
            std::sort(vertexOrder.begin(),vertexOrder.end(),[&](U a,U b){
                return v[a].bone==v[b].bone?a<b:v[a].bone<v[b].bone;
            });
            out.first=U(target.joints.size());
            for(U begin=0;begin<vertexOrder.size()&&out.count<Joint::limit;){
                U end=begin+1,b=v[vertexOrder[begin]].bone;
                while(end<vertexOrder.size()&&v[vertexOrder[end]].bone==b)++end;
                Vec pivot;std::memcpy(&pivot,poses+128*b+64+48,12);
                if(tips)tip(target.list[part.position].key,poses+128*b+64,code[b],
                            v,vertexOrder.data()+begin,end-begin,pivot);
                Joint joint;
                if(target.joints.size()<16384&&joint.fit(code[b],pivot,v,vertexOrder.data()+begin,end-begin)){
                    target.joints.push_back(joint);++out.count;

                }
                begin=end;
            }
        }
        return true;
    }
    bool mesh(Reader& r,bool skinned,Skin skin){
        if(!strings(r))return false;
        U n=r.word();
        if(n>maxVerts)return false;
        if(skinned){
            uv.resize(n);rests.resize(n);sections.clear();ranges.clear();
            for(U j=0;j<n;++j){
                auto* v=r.take(32);
                if(!v)return false;
                std::memcpy(uv[j].data(),v+24,8);
                U influences=r.word();
                if(influences>20)return false;
                const Byte* weights=r.take(8*influences);
                if(!weights)return false;
                auto& rest=rests[j];
                rest.bone=~0u;
                std::memcpy(&rest.p,v,12);
                SkinMotion choice;
                for(U k=0;k<influences;++k){
                    U slot;float amount;
                    std::memcpy(&slot,weights+8*k,4);
                    std::memcpy(&amount,weights+8*k+4,4);
                    if(!choice.add(slot,amount))return false;
                }
                rest.bone=choice.joint();
            }
        }else{
            U fields=r.word();
            if(fields>15||!(fields&1))return false;
            U step=12+((fields&2)?12:0)+((fields&4)?4:0)+((fields&8)?8:0);
            if(!r.take(n*step))return false;
        }
        U indices=r.word();
        if(indices>maxTris*3||indices%3)return false;
        auto* elements=r.take(indices*2);
        U groups=r.word();
        if(!elements||groups>4096)return false;
        size_t main=target.list.size(),base=main;
        U largest=0,covered=0;
        for(U j=0;j<groups;++j){
            r.word();
            U start=r.word(),count=r.word(),at=r.word(),len=r.word();
            if(!r.good||start>n||count>n-start||at>indices||len>indices-at||len%3)return false;
            if(!skinned||count<3||!len)continue;
            if(target.list.size()>=SkinIndex::limit)return false;
            const Byte* part=elements+at*2;
            for(U i=0;i<len;++i)if(U(value16(part+2*i))-start>=count)return false;
            ranges.emplace_back(at,len);
            SkinIndex::Key k{count,len,2166136261u,SkinIndex::order(part,len,start)};
            for(U i=0;i<count;++i)k.uv=SkinIndex::signedUV(k.uv,uv[start+i].data());
            if(count>largest){largest=count;main=target.list.size();}
            sections.push_back({start,count,U(target.list.size())});
            target.list.push_back({k,{skin.family,Skin::Gear}});
        }
        if(!skinned)return r.take(40)!=nullptr;
        if(target.list.size()>base){
            auto& lead=target.list[main];
            lead.skin.slot=skin.companion()?(largest>=256?Skin::Main:Skin::Gear):skin.slot;
        }
        // The game can draw an entire equipment mesh in one pass, even
        // when the package splits the same mesh into material sections.
        // Match both layouts by the full UV sequence and triangle order.
        std::sort(ranges.begin(),ranges.end());
        for(const auto& part:ranges){
            if(part.first!=covered){covered=0;break;}
            covered+=part.second;
        }
        if(skin.skeleton()&&sections.size()>1&&covered==indices&&n>=3){
            if(target.list.size()>=SkinIndex::limit)return false;
            SkinIndex::Key k{n,indices,2166136261u,SkinIndex::order(elements,indices)};
            for(const auto& pair:uv)k.uv=SkinIndex::signedUV(k.uv,pair.data());
            sections.push_back({0,n,U(target.list.size())});
            target.list.push_back({k,skin});
        }
        return bones(r);
    }
    bool node(Reader& r,Skin skin,int level){
        if(level>32||++nodes>1024)return false;
        auto type=r.kind();
        if(type!="DFC3DNode"&&type!="DFC3DStaticMeshNode"&&type!="DFC3DSkinMeshNode")return false;
        r.take(4);r.text();
        U children=r.word();
        if(!r.good||children>1024-nodes)return false;
        for(U i=0;i<children;++i)if(!node(r,skin,level+1))return false;
        if(!r.take(68))return false;
        U animation=r.word();
        if(!r.good||animation>1||(animation&&!tracks(r)))return false;
        return type=="DFC3DNode"||mesh(r,type=="DFC3DSkinMeshNode",skin);
    }
    bool read(const std::vector<Byte>& data,Skin skin){
        if(data.empty()||data.size()>2*MiB||!skin.known())return false;
        const size_t start=target.list.size(),jointStart=target.joints.size(),labels=target.bindings.size();
        Reader r{data.data(),data.size()};
        nodes=0;
        if(!node(r,skin,0)||!r.good||r.available){target.list.resize(start);target.joints.resize(jointStart);target.bindings.resize(labels);return false;}
        return target.list.size()>start;
    }
    void load(Package& package,bool seal=true){
        target.list.clear();target.joints.clear();target.bindings.clear();
        struct Selection {U row,offset;Skin skin;};
        std::vector<Selection> rows;
        for(const auto& item:package.table[Package::Models]){
            const auto key=package.name(item.row);
            Skin s=kind(key);
            if(!s.known())continue;
            if(Package::equal(key,"Human_Female")||Package::equal(key,"Human_Male"))continue;
            if(rows.size()>=1024)break;
            rows.push_back({item.row,package.location(item.row),s});
        }
        std::sort(rows.begin(),rows.end(),[](auto& a,auto& b){return a.offset<b.offset;});
        std::vector<Byte> data;
        U cap=32*MiB;
        for(const auto& row:rows){
            if(cap<64||target.list.size()>=SkinIndex::limit)break;
            if(!package.load(row.row,std::min(2*MiB,cap),data))continue;
            cap-=U(data.size());
            read(data,row.skin);
        }
        if(seal)target.seal();
    }
};
}
