#include "../device/RigCache.hpp"
#include "../device/ActionSource.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
using namespace world3d;
static void controllers(){
    using Node=ActionSource::Node;
    Byte first[40]{},copy[40]{};
    Node a{},b{};
    a.channels.push_back({10,{},{first,2,2},{}});
    b.channels.push_back({5,{},{},{}});
    b.channels.push_back({10,{},{copy,2,2},{}});
    b.channels.push_back({15,{},{},{}});
    copy[39]=2;
    assert(!ActionSource::combine(a,b)&&a.channels.size()==1);
    copy[39]=0;
    assert(ActionSource::combine(a,b)&&a.channels.size()==3);
    for(U j=0;j<3;j++)assert(a.channels[j].code==5+5*j);
    b.channels[1].rot.ticks=3;
    assert(!ActionSource::combine(a,b)&&a.channels.size()==3);
}
int main(int argc,char** argv){
    controllers();
    assert(argc==3);
    std::vector<std::string> seen;
    ActorCatalog::scan(R"(// Visual = Wrong;
            /* Visual = Skip; */ Visual = "First";
            Style = "Visual = Quoted;"; Visual = ALIAS:Other; Derived.Visual=Member;
            visual=Second; Visual = path.wrong; // Visual = Skip;
            OtherVisual = Ignore; Class VisualOpacity; Visual = D3D:Bird; Visual=d3d : "Bridge"; Visual=D3D:Bad.path;
            )",[&](Package::Text value){seen.emplace_back(value);});
    assert(seen==std::vector<std::string>({"First","Second","Bird","Bridge"}));
    assert(ActorCatalog::source("NPC\\Various\\base\\Visuals"));
    assert(!ActorCatalog::source("scenery\\visuals"));
    assert(ActorCatalog::source("creatures\\ambient\\bird"));
    assert(ActorCatalog::decoration("terrain\\city\\building"));
    assert(!ActorCatalog::decoration("terrain\\arena\\building"));
    assert(!ActorCatalog::source("NPC\\pvp\\resident"));
    std::vector<SkinIndex::Entry> declarations{
        {{10,21,0,1},{Skin::HumanB,Skin::Boot}},
        {{10,21,0,1},{Skin::Scenery,Skin::Other}},
        {{10,21,0,2},{Skin::Scenery,Skin::Other}}};
    ActorCatalog::removeAliases(declarations,1);
    assert(declarations.size()==2&&declarations[0].skin.slot==Skin::Boot&&declarations[1].key.order==2);
    Package pkg;
    assert(pkg.open(argv[1]));
    SkinIndex index;
    ActorCatalog catalog(index);
    auto began=std::chrono::steady_clock::now();
    catalog.load(pkg);
    auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-began).count();
    printf("Models %u poses %u skipped %u sections %u shapes %zu joints %zu ms %lld\n",
            catalog.models,catalog.poses,catalog.skipped,catalog.sections,index.list.size(),
            index.joints.size(),(long long)ms);
    int types[Skin::Scenery+1]{},roots[Skin::Scenery+1]{};
    for(auto& row:index.list){
        ++types[row.skin.family];if(row.skin.slot==Skin::Main)++roots[row.skin.family];
        if(row.skin.family==Skin::Actor)assert(row.skin.rig);
        if(row.skin.family==Skin::Actor||row.skin.family==Skin::HumanB)
            for(auto n:{148u,293u,211u,652u,750u,937u,797u,780u,935u})if(row.key.vertices==n)
                printf("Shape %u, %u tris family %u slot %u rig %u pins %u\n",n,row.key.indices/3,row.skin.family,row.skin.slot,row.skin.rig,row.skin.count);
    }
    for(unsigned i=0;i<=Skin::Scenery;i++)printf("family %u known %d roots %d\n",i,types[i],roots[i]);
    printf("animated props %u\n",catalog.props);
    assert(catalog.poses>=80&&catalog.props>=22&&catalog.skipped==0);
    assert(types[Skin::Scenery]>=49&&roots[Skin::Scenery]==0);
    U creature=0,garb=0;
    for(const auto& row:index.list){
        if(row.key.vertices==937&&row.key.indices==1261*3)creature=row.skin.rig;
        if(row.key.vertices==797&&row.key.indices==838*3)garb=row.skin.rig;
    }
    assert(creature&&creature==garb);
    assert(RigCache::valid(index));
    SkinIndex serial;
    ActorCatalog(serial).load(pkg,false);
    assert(serial.list.size()==index.list.size()&&serial.joints.size()==index.joints.size());
    assert(!std::memcmp(serial.list.data(),index.list.data(),index.list.size()*sizeof(SkinIndex::Entry)));
    assert(!std::memcmp(serial.joints.data(),index.joints.data(),index.joints.size()*sizeof(Joint)));
    assert(serial.bindings==index.bindings&&!serial.bindings.empty());
    U alternatives=0;
    for(auto& row:serial.list){
        if(!row.skin.choices[0])continue;
        auto& option=row.skin.choices;
        auto saved=option;
        ++alternatives;
        assert(!row.skin.resource&&option[1]);
        option[1]=option[0];
        assert(!RigCache::valid(serial));
        option=saved;option[0]=0;
        assert(!RigCache::valid(serial));
        option=saved;row.skin.resource=option[0];
        assert(!RigCache::valid(serial));
        row.skin.resource=0;
    }
    assert(alternatives&&RigCache::valid(serial));
    printf("Shared actor shapes %u, invalid groups rejected\n",alternatives);
    serial.bindings[0]=255;
    assert(!RigCache::valid(serial)&&RigCache::checksum(serial)!=RigCache::checksum(index));
    serial.bindings=index.bindings;
    auto firstBound=std::find_if(serial.list.begin(),serial.list.end(),[](auto& row){return row.skin.binding!=0;});
    assert(firstBound!=serial.list.end());
    firstBound->skin.binding=~0u;
    assert(!RigCache::valid(serial)&&!serial.slots(firstBound->skin,firstBound->key.vertices));
    // Two actual packed resources, each with a separate checksum and size.
    U a=0,b=0;
    for(const auto& record:pkg.table[Package::Models]){
        U row=record.row;
        if(!SkinCatalog::kind(pkg.name(row)).known())continue;
        auto r=pkg.directory.data()+row;
        if(value32(r+20)!=1||value32(r+16)<65536||value32(r+16)>300000)continue;
        if(!a)a=row;else {b=row;break;}
    }
    assert(a&&b);
    std::vector<Byte> first,second,read;
    assert(pkg.load(a,MiB,first)&&pkg.load(b,MiB,second));
    {
        RigReader stream;
        for(int i=0;i<64;++i){
            assert(stream.load(pkg,a,b,MiB,read)&&read==first);
            if(i%4==0)assert(!stream.load(pkg,b,0,4,read)&&read.empty());
            else if(i%4==1)assert(stream.load(pkg,a,0,MiB,read)&&read==first);
            else assert(stream.load(pkg,b,0,MiB,read)&&read==second);
        }
        pkg.directory[b+4]^=1;
        assert(stream.load(pkg,a,b,MiB,read)&&read==first);
        assert(!stream.load(pkg,b,0,MiB,read)&&read.empty());
        pkg.directory[b+4]^=1;
        assert(stream.load(pkg,a,b,MiB,read)&&read==first);
        assert(stream.load(pkg,b,0,MiB,read)&&read==second);
    }
    for(int i=0;i<32;++i){
        RigReader interrupted;
        assert(interrupted.load(pkg,a,b,MiB,read)&&read==first);
    }
    std::puts("Catalog: ordered and sequential data identical, partial and cancelled reads OK.");
    assert(!std::fopen(argv[2],"rb"));
    assert(RigCache::write(argv[2],pkg,index));
    began=std::chrono::steady_clock::now();
    SkinIndex saved;
    assert(RigCache::load(argv[2],pkg,saved));
    auto micros=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-began).count();
    printf("cache read %lld us, %zu bytes\n",(long long)micros,sizeof(RigCache::Header)+saved.list.size()*sizeof(SkinIndex::Entry)+saved.joints.size()*sizeof(Joint)+saved.bindings.size()*sizeof(SkinIndex::Binding));
    assert(saved.bindings==index.bindings);
    assert(RigCache::checksum(saved)==RigCache::checksum(index));
    pkg.directory.back()^=1;
    assert(!RigCache::load(argv[2],pkg,saved));
    pkg.directory.back()^=1;
    auto fp=std::fopen(argv[2],"rb+");assert(fp);
    assert(!std::fseek(fp,38,SEEK_SET));int c=std::fgetc(fp);
    assert(!std::fseek(fp,38,SEEK_SET)&&std::fputc(c^1,fp)!=EOF);std::fclose(fp);
    assert(!RigCache::load(argv[2],pkg,saved));
    assert(RigCache::checksum(saved)==RigCache::checksum(index));
    assert(!std::remove(argv[2]));
}
