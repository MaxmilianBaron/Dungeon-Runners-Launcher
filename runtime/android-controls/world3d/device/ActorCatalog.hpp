#pragma once
#include "SkinCatalog.hpp"
#include "RigReader.hpp"

namespace world3d {
// Visual definitions contain model names. They do not say who is in a
// zone. Nothing is drawn until a corresponding live mesh is submitted.
struct ActorCatalog {
    using Text=Package::Text;
    using Reader=SkinCatalog::Reader;
    using Key=SkinIndex::Key;
    SkinCatalog catalog;
    U models=0,poses=0,skipped=0,sections=0,props=0;
    explicit ActorCatalog(SkinIndex& index):catalog(index){}
    // The package also uses Visual = D3D:Name for individual creatures
    // and doors. A skinned mesh alone is not proof of a character.
    static bool allowed(Text path){
        for(auto token:{"pvp","deathmatch","duel","arena"})
            if(SkinCatalog::has(path,token))return false;
        return true;
    }
    static bool source(Text path){
        return (SkinCatalog::begins(path,"npc\\")||SkinCatalog::begins(path,"creatures\\"))&&allowed(path);
    }
    static bool decoration(Text path){
        return SkinCatalog::begins(path,"terrain\\")&&allowed(path);
    }
    static bool whitespace(char c){return c==' '||c=='\r'||c=='\n'||c=='\t';}
    static bool ident(char c){
        return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_';
    }
    // Parse only standalone Visual = name assignments. Accept direct D3D references. Ignore comments,
    // paths to other definitions, aliases and script expressions.
    template<class Sink> static void scan(Text t,Sink sink){
        auto eat=[&](size_t& p){while(p<t.size()&&whitespace(t[p]))++p;};
        size_t p=0;
        while(p<t.size()){
            char c=t[p++];
            if(c=='/'&&p<t.size()&&t[p]=='/'){
                auto end=t.find('\n',p+1);if(end==Text::npos)return;
                p=end+1;continue;
            }
            if(c=='/'&&p<t.size()&&t[p]=='*'){
                auto end=t.find("*/",p+1);if(end==Text::npos)return;
                p=end+2;continue;
            }
            if(c=='"'){
                while(p<t.size()){
                    char next=t[p++];
                    if(next=='"')break;
                    if(next=='\\'&&p<t.size())++p;
                }
                continue;
            }
            if(!ident(c))continue;
            auto begin=p-1;
            while(p<t.size()&&ident(t[p]))++p;
            if(!Package::equal(t.substr(begin,p-begin),"Visual"))continue;
            if(begin&&t[begin-1]=='.')continue;
            eat(p);if(p==t.size()||t[p]!='=')continue;
            ++p;eat(p);
            if(p+3<=t.size()&&Package::equal(t.substr(p,3),"D3D")){
                auto colon=p+3;eat(colon);
                if(colon<t.size()&&t[colon]==':'){p=colon+1;eat(p);}
            }
            bool quote=p<t.size()&&t[p]=='"';
            if(quote)++p;
            auto start=p;
            while(p<t.size()&&ident(t[p]))++p;
            auto name=t.substr(start,p-start);
            if(quote){
                if(p>=t.size()||t[p]!='"')continue;
                ++p;
            }
            eat(p);
            if(!name.empty()&&name.size()<=128&&p<t.size()&&t[p]==';')sink(name);
        }
    }
    struct Segment {U first,last,lead,full,score;};
    std::vector<Segment> parts;
    // The animation tree can also contain independent lights, emitters
    // and props. Import validated leaf meshes only. Treat the richest
    // articulated body as the root, never the heaviest piece of clothing.
    bool model(const std::vector<Byte>& data,bool actors=true){
        constexpr char label[]="DFC3DSkinMeshNode";
        auto text=Package::view(data);
        auto& dst=catalog.target;
        const size_t start=dst.list.size(),jointStart=dst.joints.size();
        const auto labels=dst.bindings.size();
        auto cancel=[&](){dst.list.resize(start);dst.joints.resize(jointStart);dst.bindings.resize(labels);return false;};
        parts.clear();
        size_t p=0;
        U attempts=0,spent=0;
        while((p=text.find(Text(label,sizeof(label)),p))!=Text::npos){
            p+=sizeof(label);
            if(++attempts>256||spent>32*MiB)return cancel();
            Reader r{data.data()+p,data.size()-p};
            r.take(4);auto name=r.text();
            if(r.word()!=0||!r.take(68))continue;
            U animation=r.word();
            if(!r.good||animation>1||(animation&&!SkinCatalog::tracks(r)))continue;
            U before=U(dst.list.size());
            Skin skin{Skin::Actor,Skin::Gear};
            if(!catalog.mesh(r,true,skin))return cancel();
            auto& groups=catalog.sections;
            size_t end=data.size()-r.available;
            spent+=U(end-p);
            p=end;
            if(groups.empty())continue;
            U count=U(catalog.uv.size());
            U full=~U(0),major=groups.front().position,width=0;
            for(const auto& part:groups){
                if(part.count==count&&part.first==0){full=part.position;continue;}
                if(width<part.count){major=part.position;width=part.count;}
            }
            if(!width)major=full;
            if(major==~U(0))continue;
            const U weight=std::min(catalog.boneCount,128u)*4096u+std::min(count,4095u);
            // Old humanoid residents sometimes reuse the biped wardrobe.
            // Classify these by their authored node, not by actor positions.
            if(SkinCatalog::begins(name,"Imperial_Male")||SkinCatalog::begins(name,"Imperial_Female")){
                Skin wear=SkinCatalog::kind(name);
                for(const auto& part:groups){
                    auto& s=dst.list[part.position].skin;
                    s.family=wear.family;s.slot=wear.slot;
                    if(Package::equal(name,"Imperial_Male")||Package::equal(name,"Imperial_Female"))
                        s.slot=body(s,part.position==full);
                }
                continue;
            }
            if(actors)catalog.islands();
            parts.push_back({before,U(dst.list.size()),major,full,weight});
        }
        if(dst.list.size()==start)return false;
        if(!parts.empty()){
            const auto peak=std::max_element(parts.begin(),parts.end(),
                    [](const auto& a,const auto& b){return a.score<b.score;});
            const Key& key=dst.list[peak->lead].key;
            U id=mix(mix(key.uv,key.order),key.vertices);
            if(!id)id=1;
            for(auto& segment:parts){
                for(U k=segment.first;k<segment.last;++k){
                    auto& skin=dst.list[k].skin;
                    skin.rig=id;
                    if(k==peak->lead||k==peak->full)skin.slot=Skin::Main;
                }
            }
        }
        sections+=U(dst.list.size()-start);
        return true;
    }
    Skin::Slot body(const Skin& s,bool complete)const{
        if(complete)return Skin::Main;
        bool head=false;
        for(U j=0;j<s.count;++j){
            U k=catalog.target.joints[s.first+j].id;
            for(auto node:{"Bip01 L Calf","Bip01 R Calf","Bip01 L Thigh","Bip01 R Thigh"})
                if(k==SkinCatalog::jointName(node))return Skin::Main;
            if(k==SkinCatalog::jointName("Bip01 Head"))head=true;
        }
        return head?Skin::Head:Skin::Body;
    }
    static void removeAliases(std::vector<SkinIndex::Entry>& list,size_t characters){
        // A small decorative submesh can match a piece of clothing exactly.
        // Never let an environment fallback hide a character declaration.
        std::vector<Key> shapes;
        shapes.reserve(characters);
        for(size_t i=0;i<characters;++i)shapes.push_back(list[i].key);
        std::sort(shapes.begin(),shapes.end());
        auto used=std::remove_if(list.begin()+characters,list.end(),[&](const auto& entry){
            return std::binary_search(shapes.begin(),shapes.end(),entry.key);
        });
        list.erase(used,list.end());
    }
    // Read entity definitions once in package order. Authored character
    // declarations take precedence over scenery that reuses their shape.
    void load(Package& package,bool parallel=true){
        auto& index=catalog.target;
        models=poses=skipped=sections=props=0;
        catalog.load(package,false);
        std::vector<Byte> data;
        std::vector<U> sources,actors,scenery;
        for(auto& rec:package.table[Package::Entities]){
            auto path=package.name(rec.row);
            if(source(path)||decoration(path))sources.push_back(rec.row);
        }
        auto byPosition=[&](U a,U b){return package.location(a)<package.location(b);};
        std::sort(sources.begin(),sources.end(),byPosition);
        U scriptBudget[2]={12*MiB,4*MiB};
        for(U row:sources){
            bool prop=decoration(package.name(row));
            auto& remaining=scriptBudget[prop];
            auto& rows=prop?scenery:actors;
            if(remaining<32||rows.size()>=8192)continue;
            if(!package.load(row,std::min(512*1024u,remaining),data))continue;
            remaining-=U(data.size());
            scan(Package::view(data),[&](Text name){
                if(rows.size()>=8192||SkinCatalog::kind(name).known()||!allowed(name)||
                   SkinCatalog::begins(name,"GroundObject")||SkinCatalog::has(name,"MuzzleFlash"))return;
                U id=package.find(Package::Models,name);
                if(id)rows.push_back(id);
            });
        }
        auto sortRows=[&](auto& rows){
            std::sort(rows.begin(),rows.end(),byPosition);
            rows.erase(std::unique(rows.begin(),rows.end()),rows.end());
        };
        sortRows(actors);sortRows(scenery);
        auto read=[&](const std::vector<U>& rows,bool prop,U remaining,U limit){
            RigReader reader(parallel);
            for(size_t n=0;n<rows.size();++n){
                const U row=rows[n];
                if(remaining<128||!limit||index.list.size()>=SkinIndex::limit)break;
                if(prop&&std::binary_search(actors.begin(),actors.end(),row,byPosition))continue;
                --limit;
                if(!prop)++models;
                U next=!prop&&limit&&n+1<rows.size()?rows[n+1]:0;
                if(!reader.load(package,row,next,std::min(16*MiB,remaining),data)){++skipped;continue;}
                remaining-=U(data.size());
                if(Package::view(data).find("DFC3DSkinMeshNode")==Text::npos)continue;
                auto first=index.list.size(),joint=index.joints.size();
                if(!model(data,!prop)){++skipped;continue;}
                if(!prop){
                    U resource=Package::hash(package.name(row));
                    for(size_t j=first;j<index.list.size();j++)
                        if(index.list[j].skin.family==Skin::Actor)index.list[j].skin.resource=resource;
                    ++poses;
                    continue;
                }
                // Decorations animate in world space with the original depth
                // and material. They cannot own a player, gear or a floor.
                ++props;
                for(size_t i=first;i<index.list.size();++i)
                    index.list[i].skin={Skin::Scenery,Skin::Other};
                index.joints.resize(joint);
            }
        };
        read(actors,false,240*MiB,768);
        auto characterCount=index.list.size();
        read(scenery,true,80*MiB,3072);
        removeAliases(index.list,characterCount);
        index.seal(true);
    }
};
}
