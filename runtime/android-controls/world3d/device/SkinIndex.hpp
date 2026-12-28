#pragma once
#include "Joint.hpp"
#include <algorithm>
#include <array>
#include <vector>

namespace world3d {
// Root ownership comes from the skeleton in the installed package. The
// geometry stream itself carries no player ID. Keep the two separate.
struct Skin {
    enum Family : U { Unspecified, HumanA, HumanB, CompanionA, CompanionB, Actor, Scenery };
    enum Slot : U { Other, Main, Body, Head, Boot, Gear };
    Family family=Unspecified;
    Slot slot=Other;
    U first=0,count=0,rig=0;
    U binding=0; // one-based offset to vertex assignments
    U resource=0; // source of a self-contained actor rig, never a player ID
    // A compact group of possible package resources for a shared shape.
    // Unknown or larger groups stay on measured motion.
    using Sources=std::array<U,4>;
    Sources choices{};
    bool companion()const{return family==CompanionA||family==CompanionB;}
    bool human()const{return family==HumanA||family==HumanB;}
    bool known()const{return family!=Unspecified;}
    bool skeleton()const{return human()||family==Actor;}
    bool conflicts(Skin b)const{return known()&&b.known()&&(family!=b.family||(family==Actor&&rig!=b.rig));}
    bool operator==(const Skin& s)const{return slot==s.slot&&family==s.family&&rig==s.rig;}
};

// Draw-call offsets, cosmetics and animation poses can change between
// samples. Texture coordinates and the index order remain fixed. Treat an
// ambiguous topology as unknown and let the spatial matcher handle it.
struct SkinIndex {
    // Each byte is a one-based joint. A topology shared by two cosmetic
    // variants may use different joints at an otherwise identical vertex.
    using Binding=uint16_t;
    static Binding merge(Binding prior,Binding extra){
        if(!extra||prior==0xffff||extra==(prior&255)||extra==(prior>>8))return prior;
        if(!prior)return extra;
        if(prior>255||extra>255)return 0xffff;
        return Binding(std::min(prior,extra)|(std::max(prior,extra)<<8));
    }
    struct Key {
        U vertices,indices,uv,order;
        bool operator<(const Key& k)const {
            if(vertices!=k.vertices)return vertices<k.vertices;
            if(indices!=k.indices)return indices<k.indices;
            if(uv!=k.uv)return uv<k.uv;
            return order<k.order;
        }
    };
    struct Entry {Key key; Skin skin;};
    std::vector<Entry> list;
    std::vector<Joint> joints;
    static constexpr U maxBindings=MiB;
    std::vector<Binding> bindings;
    const Binding* slots(const Skin& skin,U count)const{
        if(!skin.skeleton()||!skin.binding||skin.binding-1>bindings.size()||
           count>bindings.size()-(skin.binding-1))return nullptr;
        return bindings.data()+skin.binding-1;
    }
    U sample(const Skin& skin,const Byte* src,const Mesh& m,Joint::Point* points,const Joint** pins=nullptr)const{
        if(skin.first>joints.size()||skin.count>Joint::limit||skin.count>joints.size()-skin.first)return 0;
        U n=0;
        for(U j=0;j<skin.count;++j){
            const auto& pin=joints[skin.first+j];
            if(!pin.sample(src,m,points[n]))continue;
            if(pins)pins[n]=&pin;
            ++n;
        }
        return n;
    }
    static constexpr U limit=8192;
    static U signedUV(U prev,const Byte* point){
        U words[2];
        std::memcpy(words,point,8);
        return mix(mix(prev,words[0]),words[1]);
    }
    static U order(const Byte* data,U count,U first=0){
        U d=2166136261u;
        for(U i=0;i<count;i++){
            uint16_t n;
            std::memcpy(&n,data+i*2,2);
            d=mix(d,U(n)-first);
        }
        return d;
    }
    void seal(bool actorIslands=false){
        std::sort(list.begin(),list.end(),[](auto& a,auto& b){return a.key<b.key;});
        // Cosmetic variants can share UVs and index order but have
        // different bind positions. Keep their alternative triangles;
        // sample() will discard triangles whose lengths disagree.
        std::vector<Joint> samples;
        samples.reserve(joints.size());
        std::vector<Binding> links;
        links.reserve(bindings.size());
        size_t used=0;
        for(size_t begin=0;begin<list.size();){
            size_t end=begin+1;
            Entry row=list[begin];
            while(end<list.size()&&!(row.key<list[end].key)){
                if(!(row.skin==list[end].skin))row.skin={};
                else if(row.skin.resource!=list[end].skin.resource)row.skin.resource=0;
                ++end;
            }
            if(actorIslands&&row.skin.family==Skin::Actor&&!row.skin.resource){
                auto& choices=row.skin.choices;
                U usedChoices=0;
                for(size_t j=begin;j<end;++j){
                    U id=list[j].skin.resource;
                    if(!id){usedChoices=0;break;}
                    if(std::find(choices.begin(),choices.end(),id)!=choices.end())continue;
                    if(usedChoices==choices.size()){usedChoices=0;break;}
                    choices[usedChoices++]=id;
                }
                if(usedChoices<2)choices={};
                else std::sort(choices.begin(),choices.begin()+usedChoices);
            }
            row.skin.first=U(samples.size());
            row.skin.count=0;
            if(row.skin.known())for(size_t k=begin;k<end;++k){
                const Skin& source=list[k].skin;
                if(source.first>joints.size()||source.count>joints.size()-source.first)continue;
                for(U j=0;j<source.count&&row.skin.count<Joint::limit;++j){
                    const auto& pin=joints[source.first+j];
                    auto equal=[&](const Joint& a){
                        return a.id==pin.id&&a.i==pin.i&&a.j==pin.j&&a.k==pin.k&&
                               a.side==pin.side&&a.base==pin.base&&a.third==pin.third&&
                               a.x==pin.x&&a.y==pin.y&&a.z==pin.z;
                    };
                    if(std::any_of(samples.begin()+row.skin.first,samples.end(),equal))continue;
                    samples.push_back(pin);
                    ++row.skin.count;
                }
            }
            // A cosmetic variant may share the topology but not its
            // dominant joint. Resolve pairs by testing both endpoints.
            U count=row.key.vertices;
            auto* mapping=slots(row.skin,count);
            const bool local=actorIslands&&row.skin.family==Skin::Actor;
            // Unique actors have a named animation source. Only keep
            // anonymous partitions for shapes shared by multiple sources.
            if(local&&row.skin.resource)mapping=nullptr;
            row.skin.binding=0;
            if(mapping&&count<=maxBindings-links.size()){
                row.skin.binding=U(links.size())+1;
                links.insert(links.end(),mapping,mapping+count);
                auto* assigned=links.data()+row.skin.binding-1;
                for(size_t j=begin+1;j<end;j++){
                    auto* other=slots(list[j].skin,count);
                    if(!other){links.resize(row.skin.binding-1);row.skin.binding=0;break;}
                    if(std::memcmp(mapping,other,count*sizeof(Binding)))for(U k=0;k<count;k++)
                        assigned[k]=local?(assigned[k]==other[k]?assigned[k]:0):merge(assigned[k],other[k]);
                }
                if(row.skin.binding)for(U k=0;k<count;k++)if(assigned[k]==0xffff)assigned[k]=0;
            }
            list[used++]=row;
            begin=end;
        }
        list.resize(used);joints.swap(samples);bindings.swap(links);
    }
    Skin identify(const Byte* src,const Mesh& m,MeshPool arena,U* topology=nullptr,U* textureLayout=nullptr)const{
        if(list.empty()||m.source!=2||m.fvf!=0x112)return {};
        Key key{m.vertices,3u*m.triangles,0,0};
        auto less=[](const Entry& e,const Key& k){return e.key<k;};
        auto first=std::lower_bound(list.begin(),list.end(),key,less);
        if(first==list.end()||first->key.vertices!=key.vertices||first->key.indices!=key.indices)return {};
        const auto* start=arena.at(src,m);
#ifdef MOBILE_SKIN_KEY
        const auto signature=MOBILE_SKIN_KEY(start,m.vertices,key.indices);
        key.uv=U(signature);
        key.order=U(signature>>32);
#else
        key.uv=2166136261u;
        for(U i=0;i<m.vertices;++i)key.uv=signedUV(key.uv,start+i*32+24);
        key.order=order(start+m.vertices*32,key.indices);
#endif
        if(topology)*topology=key.order;
        if(textureLayout)*textureLayout=key.uv;
        auto it=std::lower_bound(first,list.end(),key,less);
        return it!=list.end()&&!(key<it->key)?it->skin:Skin{};
    }
};
}
