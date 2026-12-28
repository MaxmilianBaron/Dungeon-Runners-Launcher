#pragma once
#include "RoomIndex.hpp"
#include <unordered_map>
#include <cstdlib>

namespace world3d {
// The local package can provide a wider view than the legacy viewport.
// Only authored surfaces with a matching live instance are authoritative.
// Generated rooms are never inferred from a seed or a different session.
struct Landscape {
    using Text=Package::Text;
    struct Material { U soil=0,grass=0,stone=0; bool plain=false,clamp=false,checkOpacity=false; };
    struct Surface {
        Matrix transform{};
        Volume bounds;
        U image,offset,count,triangles;
        Vec first,last;
    };
    struct Instance {
        Matrix model;
        U surface;
        bool witnessed=false,optional=false;
        bool canExtend()const{return !optional||witnessed;}
        void observe(U source,U expected){
            if(optional)witnessed=source&&source==expected;
        }
    };
    struct Placement { Matrix model; U type; bool structure=false,optional=false; };
    struct Batch { U first=0,last=0; };
    std::vector<Placement> pending;
    std::vector<Instance> tiles;
    std::vector<Surface> surfaces;
    std::vector<Byte> bytes;
    std::vector<Material> paint;
    std::unordered_map<U,Batch> models;
    std::unordered_map<U,U> definitions,materials;
    std::unordered_map<U,std::vector<U>> alternatives;
    std::vector<Byte> data,modelData;
    U zone=0,placed=0,visited=0;
    bool generated=false;
    RoomIndex rooms;
    static constexpr U limit=6*MiB;
    static bool space(char c){return c==' '||c=='\n'||c=='\t'||c=='\r';}
    static Text strip(Text value){
        while(!value.empty()&&space(value.front()))value.remove_prefix(1);
        while(!value.empty()&&space(value.back()))value.remove_suffix(1);
        if(value.size()>1&&value.front()=='"'&&value.back()=='"')value=value.substr(1,value.size()-2);
        return value;
    }
    static Text attribute(Text text,Text key){
        size_t pos=0;
        while((pos=text.find(key,pos))!=Text::npos) {
            size_t start=pos;
            pos+=key.size();
            if(start&&!space(text[start-1])&&text[start-1]!=';'&&text[start-1]!='{')continue;
            while(pos<text.size()&&space(text[pos]))++pos;
            if(pos>=text.size()||text[pos]!='=')continue;
            size_t end=text.find(';',++pos);
            if(end==Text::npos||end-pos>256)return {};
            return strip(text.substr(pos,end-pos));
        }
        return {};
    }
    static bool scalar(Text text,float& out){
        text=strip(text);
        if(text.empty()||text.size()>32)return false;
        char value[33]{};
        std::memcpy(value,text.data(),text.size());
        char* end=nullptr;
        out=std::strtof(value,&end);
        return end==value+text.size()&&std::abs(out)<=1e6f;
    }
    static bool position(Text xyz,Vec& v){
        size_t i=xyz.find(',');
        if(i==Text::npos)return false;
        size_t j=xyz.find(',',i+1);
        return j!=Text::npos&&scalar(xyz.substr(0,i),v.x)&&scalar(xyz.substr(i+1,j-i-1),v.y)&&
               scalar(xyz.substr(j+1),v.z);
    }
    static bool solidPart(Text part){
        auto at=part.find('{');
        if(at!=Text::npos){
            // The exporter numbers cloned nodes, for example "Blocking {}03".
            auto tag=strip(part.substr(at));
            if(tag.substr(0,2)!="{}"||tag.size()>5)return false;
            for(char c:tag.substr(2))if(c<'0'||c>'9')return false;
        }
        auto name=strip(part.substr(0,at));
        return Package::equal(name,"Walkable")||Package::equal(name,"Blocking");
    }
    static bool structure(Text path){
        if(path.size()<8||!Package::equal(path.substr(0,8),"terrain\\"))return false;
        path.remove_prefix(8);
        // A few structural families share directories with doors, particles
        // and moving liquid. Opt in only fixed meshes. The section, material,
        // placement and live-room checks still apply to every piece.
        auto family=[&](Text directory,std::initializer_list<Text> suffixes){
            if(path.size()<=directory.size()||!Package::equal(path.substr(0,directory.size()),directory))return false;
            for(Text option:suffixes)if(Package::equal(path.substr(directory.size()),option))return true;
            return false;
        };
        if(family("shadowtemple\\walk\\shad_",{"stairs_1","stairsup_1","stairsdown_1",
                  "base_incorner_1","base_outcorner_1","base_straight_1","base_straight_2",
                  "walk_1","walk_40_straight_1","walk_40_straight_2","walk_incorner_1",
                  "walk_incorner_2","walk_outcorner_1","walk_outcorner_2","walk_straight_1",
                  "walk_straight_2","walk_straight_3","walk_straight_4"})||
           family("lavacave\\lavariver\\cave_lavapool_",{"flat_1","incorner_1","incorner_2",
                  "outcorner_1","straight_1","straight_2","straight_3","straight_4"})||
           family("cat\\lib\\cat_",{"shelfwall_1","shelfwall_2","shelfwall_3","alcove_1","alcove_2"}))return true;
        // This library uses one folder for furniture as well as floors.
        // Include only its load-bearing pieces, never an interactive door.
        for(auto name:{"cat\\lib\\cat_floor_1","cat\\lib\\cat_lfloor_1",
                       "cat\\lib\\cat_lcorner_1","cat\\lib\\cat_lstraight_1",
                       "cat\\lib\\cat_lcap_1"})
            if(Package::equal(path,name))return true;
        while(true){
            auto sep=path.find('\\');
            if(sep==Text::npos)return false;
            Text folder=path.substr(0,sep);
            for(auto name:{"wall","walls","floor","floors","stairs"})
                if(Package::equal(folder,name))return true;
            path.remove_prefix(sep+1);
        }
    }
    struct Anchors {
        bool started=false,confirmed=false;
        float x=0,y=0;
        void observe(const Matrix& m){
            if(!started){x=m.a[12];y=m.a[13];started=true;}
            // Multiple material sections of the same wall, or a duplicate
            // draw at the same origin, are only one independent observation.
            else if(std::abs(x-m.a[12])>.1f||std::abs(y-m.a[13])>.1f)confirmed=true;
        }
    };
    void clear(){
        *this=Landscape{};
    }
    bool begin(Package& pkg,U key){
        clear();zone=key;
        if(!key||!pkg.load(pkg.find(Package::Layouts,key),MiB,data))return false;
        Text map=Package::view(data);
        generated=Package::equal(attribute(map,"Generated"),"true");
        if(generated){rooms.begin(pkg,map);return true;}
        return placements(pkg,map);
    }
    bool placements(Package& pkg,Text map){
        constexpr Text start="* extends ";
        size_t i=0;
        while((i=map.find(start,i))!=Text::npos&&pending.size()<8192){
            i+=start.size();
            if(!Package::equal(map.substr(i,8),"terrain."))continue;
            size_t brace=map.find('{',i);
            if(brace==Text::npos||brace-i>128)continue;
            Text raw=strip(map.substr(i,brace-i));
            size_t end=map.find('}',brace+1);
            if(end==Text::npos||end-brace>2048)continue;
            Text body=map.substr(brace+1,end-brace-1);
            if(body.find('{')!=Text::npos)continue;
            std::string kind(raw);
            std::replace(kind.begin(),kind.end(),'.','\\');
            U row=pkg.find(Package::Entities,kind);
            Vec point;
            if(!row||!position(attribute(body,"Position"),point))continue;
            float angle=0;
            Text heading=attribute(body,"Heading");
            if(!heading.empty()&&!scalar(heading,angle))continue;
            pending.push_back({StaticModel::pose(point,{0,0,angle}),row,structure(kind)});
        }
        return true;
    }
    bool room(Package& pkg,U row){
        if(!pkg.load(row,MiB,data))return false;
        Text map=Package::view(data);
        U floor=RoomIndex::floorSource(pkg,map);
        if(floor){
            // Deliberately one level. Authoritative positions stay local to
            // this room and attach() deduplicates common support surfaces.
            if(!pkg.load(floor,256*1024,modelData))return false;
            Text base=Package::view(modelData);
            auto head=strip(base.substr(0,base.find('{')));
            constexpr Text suffix=" extends base.World";
            if(head.size()<=suffix.size()||!Package::equal(head.substr(head.size()-suffix.size()),suffix)||
               !placements(pkg,base)||pending.size()>=8192)return false;
        }
        return placements(pkg,map)&&pending.size()<8192;
    }
    // A placeholder's preview mesh is not the selected tile. Include each
    // listed structural candidate in the matcher, but require a live match
    // before ever extending that variant into the margins.
    static std::vector<U> choices(Package& pkg,Text src){
        std::vector<U> picked;
        constexpr Text marker="StaticObject";
        while(!src.empty()){
            auto pos=src.find('\n');
            Text line=src.substr(0,pos);
            src=pos==Text::npos?Text{}:src.substr(pos+1);
            line=line.substr(0,line.find("//"));
            auto kind=attribute(line,marker);
            if(kind.empty())continue;
            if(!RoomIndex::allowed(kind)||kind.size()<=8||!Package::equal(kind.substr(0,8),"terrain."))return {};
            std::string name(kind);
            std::replace(name.begin(),name.end(),'.','\\');
            U entry=pkg.find(Package::Entities,name);
            if(!entry||picked.size()>=12)return {};
            if(std::find(picked.begin(),picked.end(),entry)==picked.end())picked.push_back(entry);
        }
        return picked;
    }
    U visual(Package& pkg,U row){
        auto it=definitions.find(row);
        if(it!=definitions.end())return it->second;
        U model=0;
        if(pkg.load(row,256*1024,data)){
            Text text=Package::view(data);
            if(generated&&text.find("StaticObjectPlaceholder")!=Text::npos){
                alternatives.emplace(row,choices(pkg,text));
            }else{
                Text name=attribute(text,"Visual");
                if(!name.empty())model=pkg.find(Package::Models,name);
            }
        }
        definitions.emplace(row,model);
        return model;
    }
    // Older single-layer floors use the default lighting state. Recognize
    // only that exact form. A translucent mask, a second sampler, or a
    // non-default render state must remain in the original view.
    static bool defaultStone(Text material){
        Text effect=attribute(material,"Effect");
        if(!Package::equal(effect,"Diffuse")&&!Package::equal(effect,"Diffuse_Clamp"))return false;
        const Text sampler=attribute(material,"Name"),file=attribute(material,"Filename");
        if(!Package::equal(sampler,"Diffuse")||file.empty()||Package::equal(file,"None"))return false;
        const Text wrap=attribute(material,"WrapMode");
        if(!Package::equal(wrap,"Clamp")&&!Package::equal(wrap,"Wrap")&&!Package::equal(wrap,"Repeat"))return false;
        const auto cast=attribute(material,"CastShadows");
        if(!cast.empty()&&!Package::equal(cast,"true")&&!Package::equal(cast,"false"))return false;
        return std::count(material.begin(),material.end(),'=')==(cast.empty()?4:5);
    }
    U layer(Package& pkg,Text name){
        U row=pkg.find(Package::Materials,name);
        if(!row)return 0;
        auto found=materials.find(row);
        if(found!=materials.end())return found->second;
        U& slot=materials[row];
        if(!pkg.load(row,65536,data)||paint.size()>=128)return 0;
        Text mat=Package::view(data);
        auto effect=attribute(mat,"Effect");
        Material m;
        m.clamp=Package::equal(effect,"Diffuse_Clamp");
        m.plain=m.clamp||Package::equal(effect,"Diffuse");
        if(m.plain){
            auto lit=attribute(mat,"Lighting");
            if(!Package::equal(lit,"true")){
                if(!lit.empty()||!defaultStone(mat))return 0;
                m.checkOpacity=true;
            }
        }else if(!Package::equal(effect,"VertexBlend3"))return 0;
        size_t i=0;
        while((i=mat.find("Texture",i))!=Text::npos){
            i+=7;
            auto stop=mat.find('}',i);
            if(stop==Text::npos)break;
            Text block=mat.substr(i,stop-i);
            auto channel=attribute(block,"Name");
            auto file=attribute(block,"Filename");
            if(file.empty()||Package::equal(file,"None"))continue;
            U img=pkg.find(Package::Images,file);
            if(!img)return 0;
            if(Package::equal(channel,"Diffuse"))m.soil=img;
            if(Package::equal(channel,"Diffuse2"))m.grass=img;
            if(Package::equal(channel,"Diffuse3"))m.stone=img;
        }
        if(m.plain){
            if(m.grass||m.stone)return 0;
            m.grass=m.soil;
        }
        if(!m.soil||!m.grass)return 0;
        paint.push_back(m);
        slot=U(paint.size());
        return slot;
    }
    void append(const StaticModel::Part& part, StaticModel::Section s,U material){
        if(!s.count||!s.indices||s.indices%3||s.count>maxVerts||s.indices>maxTris*3||
            s.first>part.vertices.size()||s.count>part.vertices.size()-s.first||
            s.start>part.indices.size()||s.indices>part.indices.size()-s.start||
            bytes.size()+s.count*36+align4(s.indices*2)>limit||surfaces.size()>=2048)return;
        for(U j=0;j<s.indices;++j){
            U value=part.indices[j+s.start];
            if(value<s.first||value>=s.first+s.count)return;
        }
        Surface chunk{};
        chunk.transform=part.transform;
        chunk.count=s.count;
        chunk.triangles=s.indices/3;
        chunk.image=material-1;
        chunk.offset=U(bytes.size());
        chunk.first=part.vertices[s.first].at;
        chunk.last=part.vertices[s.first+s.count-1].at;
        for(U j=s.first;j<s.first+s.count;++j)chunk.bounds.include(part.vertices[j].at);
        bytes.resize(chunk.offset+36*s.count+align4(2*s.indices));
        auto to=bytes.data()+chunk.offset;
        std::memcpy(to,part.vertices.data()+s.first,36*s.count);
        to+=36*s.count;
        for(U j=0;j<s.indices;j++){
            uint16_t index=uint16_t(part.indices[s.start+j]-s.first);
            std::memcpy(to+2*j,&index,2);
        }
        surfaces.push_back(chunk);
    }
    Batch unpack(Package& pkg,U row,bool structure){
        auto& range=models[(row<<1)|U(structure)];
        StaticModel model;
        if(!pkg.load(row,3*MiB,modelData)||!model.parse(modelData))return {};
        range.first=U(surfaces.size());
        for(auto& part:model.parts){
            if(part.vertices.empty()||part.indices.empty()||part.sections.empty())continue;
            const bool step=part.name=="Walka"&&part.sections.size()==1&&
                            Package::equal(part.sections.front().material,"shadowtemple stairs2");
            bool solid=structure&&(solidPart(part.name)||step);
            if(!part.colored&&!solid)continue;
            auto resolve=[&](Text material){
                U id=layer(pkg,material);
                if(!id)return 0u;
                return (paint[id-1].plain?solid:part.colored)?id:0u;
            };
            bool same=true;
            for(auto& section:part.sections)if(section.material!=part.sections[0].material)same=false;
            if(same){
                auto& s=part.sections[0];
                if(U material=resolve(s.material))
                    append(part,{s.material,0,U(part.vertices.size()),0,U(part.indices.size())},material);
            }else for(auto& s:part.sections){
                if(U material=resolve(s.material))append(part,s,material);
            }
        }
        range.last=U(surfaces.size());
        return range;
    }
    std::vector<U> canonical;
    U sameSurface(U k){
        // Tile files sometimes have different names but identical geometry
        // and material. Require identical packed vertex and index bytes.
        while(canonical.size()<=k){
            U index=U(canonical.size());
            const auto& s=surfaces[index];
            U id=index;
            for(U j=0;j<index;++j){
                const auto& other=surfaces[j];
                if(s.image==other.image&&s.count==other.count&&s.triangles==other.triangles&&
                   std::memcmp(bytes.data()+s.offset,bytes.data()+other.offset,
                               s.count*36+s.triangles*6)==0){id=j;break;}
            }
            canonical.push_back(id);
        }
        return canonical[k];
    }
    bool step(Package& pkg,U effort){
        while(tiles.size()<8192&&models.size()<1024&&effort>0){
            if(placed>=pending.size()){
                if(!generated||rooms.failed||rooms.active>=rooms.sources.size())return true;
                placed=0;
                pending.clear();
                if(!room(pkg,rooms.sources[rooms.active++])){
                    rooms.failed=true;
                    return true;
                }
                --effort;
                continue;
            }
            const auto current=pending[placed++];
            U row=visual(pkg,current.type);
            if(!row){
                if(generated&&current.structure&&!current.optional){
                    auto it=alternatives.find(current.type);
                    if(it!=alternatives.end()){
                        if(pending.size()+it->second.size()>8192){rooms.failed=true;return true;}
                        for(auto choice:it->second)pending.push_back({current.model,choice,true,true});
                    }
                }
                continue;
            }
            auto known=models.find((row<<1)|U(current.structure));
            Batch batch;
            if(known==models.end()){batch=unpack(pkg,row,current.structure);--effort;++visited;}
            else batch=known->second;
            for(U k=batch.first;k<batch.last&&tiles.size()<8192;++k){
                if(!current.structure&&paint[surfaces[k].image].plain)continue;
                auto world=combinedMatrix(surfaces[k].transform,current.model);
                if(generated)rooms.attach(world,sameSurface(k),!current.optional);
                else tiles.push_back({world,k});
            }
        }
        if(generated){
            if(models.size()>=1024)rooms.failed=true;
            return rooms.failed||(placed>=pending.size()&&rooms.active>=rooms.sources.size());
        }
        return placed>=pending.size()||tiles.size()>=8192||models.size()>=1024;
    }
    struct Observation { U start,vertices,triangles,format,role,material; Matrix model; };
    static_assert(sizeof(Observation)==88);
    std::vector<Observation> saved,live;
    U lastGeneration=0,arenaBytes=0,seenGeneration=0;
    bool repeated=false;
    bool unchanged(const Mesh* list,U count,U generation,MeshPool arena){
        // A bank entry is immutable within its generation. Never infer
        // identity from an offset in a transient frame buffer.
        live.clear();
        bool canReuse=generation&&arena.bytes;
        if(canReuse)for(U i=0;i<count;++i){
            auto& m=list[i];
            if(m.source>1||(m.fvf!=0x112&&m.fvf!=0x152))continue;
            if(m.start<capacity){canReuse=false;break;}
            live.push_back({m.start,m.vertices,m.triangles,m.fvf,m.source,m.material,m.model});
        }
        if(!canReuse||live.empty()){saved.clear();lastGeneration=0;return false;}
        bool identical=lastGeneration==generation&&arena.bytes>=arenaBytes&&
            saved.size()==live.size()&&!std::memcmp(saved.data(),live.data(),live.size()*sizeof(Observation));
        arenaBytes=arena.bytes;lastGeneration=generation;
        if(!identical)saved.swap(live);
        return identical;
    }
    void locate(const Byte* src,const Mesh* list,U count,MeshPool arena={},U generation=0){
        repeated=false;
        if(!generated||rooms.failed||rooms.samples.empty())return;
        if(seenGeneration!=generation){
            seenGeneration=generation;
            for(auto& instance:tiles)instance.witnessed=false;
        }
        repeated=unchanged(list,count,generation,arena);
        if(repeated)return;
        for(U i=0;i<count;++i){
            auto& m=list[i];
            if(m.source>1||(m.fvf!=0x112&&m.fvf!=0x152))continue;
            rooms.observe(m.model,[&](const Matrix& model,U surface){
                if(!matches(src,m,{model,surface},arena))return false;
                return corresponding(src,m,surface,arena);
            });
        }
        if(!rooms.select())return;
        tiles.clear();
        for(const auto& cell:rooms.previous){
            for(const auto& sample:rooms.samples){
                if(!cell.allows(sample.templates))continue;
                if(tiles.size()>=8192){tiles.clear();return;}
                tiles.push_back({RoomIndex::translate(sample.model,cell.x,cell.y),sample.surface,
                                 false,!cell.allows(sample.definite)});
            }
        }
    }
    bool corresponding(const Byte* src,const Mesh& m,U surface,MeshPool arena={},bool exactFaces=false)const{
        const auto& base=surfaces[surface];
        const auto* data=arena.at(src,m);
        U step=stride(m.fvf);
        if(m.vertices!=base.count||m.triangles!=base.triangles||step<20)return false;
        for(U k=0;k<base.count;++k){
            const auto* saved=bytes.data()+base.offset+36*k;
            const auto* live=data+step*k;
            if(std::memcmp(live,saved,12)||std::memcmp(live+step-8,saved+28,8))return false;
        }
        return !exactFaces||!std::memcmp(data+step*base.count,bytes.data()+base.offset+36*base.count,6*base.triangles);
    }
    bool matches(const Byte* src,const Mesh& m,const Instance& t,MeshPool arena={})const{
        auto& s=surfaces[t.surface];
        if(m.vertices!=s.count||m.triangles!=s.triangles)return false;
        bool plain=paint[s.image].plain;
        if(plain){
            if(m.source!=0||m.fvf!=0x112)return false;
        }else if(m.source!=1||m.fvf!=0x152)return false;
        for(U j=0;j<16;++j)
            if(std::abs(m.model.a[j]-t.model.a[j])>(j<12?.0006f:.035f))return false;
        // Check the actual geometry too. Similar layouts may have the same size
        // and transform but a different slope, stair or path after a game patch.
        auto from=arena.at(src,m);
        for(U i=0;i<5;++i){
            U idx=(s.count-1)*i/4;
            if(std::memcmp(from+idx*stride(m.fvf),bytes.data()+s.offset+idx*36,12)!=0)return false;
        }
        return true;
    }
};
}
