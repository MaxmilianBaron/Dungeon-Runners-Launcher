#pragma once
#include "RoomEvidence.hpp"
#include "StaticModel.hpp"

namespace world3d {
// Restrict the template catalogue to the tile sets named by the active
// layout and its base definition in the installed game.
struct RoomIndex:RoomEvidence {
    using Text=Package::Text;
    static bool token(Text s){
        if(s.empty()||s.size()>96)return false;
        for(auto c:s){
            if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
               (c>='0'&&c<='9')||c=='_'||c=='-'||c=='.')continue;
            return false;
        }
        return true;
    }
    static bool allowed(Text s){
        if(!token(s))return false;
        for(auto part:{"arena","pvp","duel","deathmatch"}){
            auto p=Text(part);
            for(size_t n=0;n+p.size()<=s.size();++n)if(Package::equal(p,s.substr(n,p.size())))return false;
        }
        return true;
    }
    // A portal or stairs can be a short derived record. Only a top-level
    // tiles.* declaration may supply a base floor. An entity in its body
    // must not introduce another template.
    static Text parent(Text src){
        auto word=[&](){
            auto start=src.find_first_not_of(" \n\r\t");
            if(start==Text::npos)return Text{};
            src.remove_prefix(start);
            auto end=src.find_first_of(" \n\r\t{");
            Text value=src.substr(0,end);
            src.remove_prefix(value.size());
            return value;
        };
        if(word()!="*"||word()!="extends")return {};
        Text name=word();
        if(name.size()<=6||!Package::equal(name.substr(0,6),"tiles.")||
           name.back()=='.'||name.find("..")!=Text::npos||!allowed(name))return {};
        return name;
    }
    static U floorSource(const Package& package,Text src){
        Text name=parent(src);
        if(name.empty())return 0;
        std::string path(name);
        std::replace(path.begin(),path.end(),'.','\\');
        return package.find(Package::Entities,path);
    }
    // Parse only tile references, not encounter tables, NPCs or loot.
    static void scan(Text t,std::vector<std::string>& prefixes,int& size){
        while(!t.empty()){
            size_t end=t.find('\n');
            Text line=t.substr(0,end);
            t=end==Text::npos?Text{}:t.substr(end+1);
            line=line.substr(0,line.find("//"));
            auto head=line.find_first_not_of(" \t\r");
            if(head==Text::npos)continue;
            line.remove_prefix(head);
            auto key=line.substr(0,line.find_first_of(" \t="));
            auto sep=line.find('=');
            if(sep==Text::npos)continue;
            auto at=line.find_first_not_of(" \t",sep+1);
            if(at==Text::npos)continue;
            line.remove_prefix(at);
            auto tag=line.substr(0,line.find_first_of(" \t;\r"));
            if(Package::equal(key,"TileSize")&&tag.size()<=4){
                int value=0;
                for(auto c:tag){
                    if(c<'0'||c>'9'){value=0;break;}
                    value=value*10+c-'0';
                }
                if(value>=64&&value<=1024)size=value;
            }else if(Package::equal(key,"TileSet")&&tag.size()>=4&&allowed(tag)){
                bool duplicate=false;
                for(const auto& item:prefixes)if(Package::equal(item,tag)){duplicate=true;break;}
                if(!duplicate&&prefixes.size()<65)prefixes.emplace_back(tag);
            }
        }
    }
    void begin(Package& package,Text config){
        std::vector<std::string> prefixes;
        auto at=config.find("extends ");
        if(at!=Text::npos&&at<128){
            auto desc=config.substr(at+8);
            auto name=desc.substr(0,desc.find_first_of(" \t\r\n{"));
            if(allowed(name)&&Package::equal(name.substr(0,5),"base.")){
                std::string base(name);
                std::replace(base.begin(),base.end(),'.','\\');
                std::vector<Byte> bytes;
                if(package.load(package.find(Package::Entities,base),262144,bytes))
                    scan(Package::view(bytes),prefixes,span);
            }
        }
        scan(config,prefixes,span);
        if(!span||prefixes.empty()||prefixes.size()>64)return;
        for(const auto& record:package.table[Package::Rooms]){
            auto name=package.name(record.row);
            for(const auto& group:prefixes){
                if(!Package::equal(name.substr(0,group.size()),group))continue;
                if(!allowed(name))break;
                if(sources.size()>=limit){sources.clear();failed=true;return;}
                sources.push_back(record.row);break;
            }
        }
    }
};
}
