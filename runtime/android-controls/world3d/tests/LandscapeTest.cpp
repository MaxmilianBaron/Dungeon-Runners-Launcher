#include "../device/Landscape.hpp"
#include <cassert>
using namespace world3d;
int main(int argc,char** argv){
    Package p;Landscape map;
    assert(argc>=2&&p.open(argv[1]));
    assert(Landscape::structure("terrain\\cat\\lib\\cat_lfloor_1"));
    assert(Landscape::structure("Terrain\\Ice\\Walls\\hall"));
    assert(!Landscape::structure("terrain\\cat\\lib\\cat_ldoor_1"));
    assert(!Landscape::structure("terrain\\cat\\lib\\cat_lfloor_10"));
    assert(!Landscape::structure("props\\stairs\\table"));
    assert(Landscape::solidPart("Walkable {}")&&Landscape::solidPart("blocking"));
    assert(!Landscape::solidPart("Blocking {dynamic}")&&!Landscape::solidPart("walkableX"));
    std::string base="Material { Effect = Diffuse_Clamp; Texture { Filename = flagstone; Name = Diffuse; WrapMode = Repeat; } }";
    assert(Landscape::defaultStone(base));
    assert(Landscape::defaultStone("CastShadows = false; "+base));
    assert(Landscape::defaultStone("Effect=Diffuse; Name=Diffuse; Filename=tile; WrapMode=Clamp;"));
    for(auto invalid:{"AlphaTest=true; ","AlphaBlendEnable=true; ","Lighting=false; ","SrcBlend=One; ",
                      "Name=Diffuse2; ","CastShadows=unknown; ","ColorKey=Black; ","Lighting=; "})
        assert(!Landscape::defaultStone(invalid+base));
    assert(!Landscape::defaultStone("Effect=Glow; Name=Diffuse; Filename=tile; WrapMode=Clamp;"));
    assert(!Landscape::defaultStone("Effect=Diffuse; Name=Diffuse; Filename=None; WrapMode=Repeat;"));
    assert(RoomIndex::parent("  * extends tiles.forest.portal\n{")=="tiles.forest.portal");
    assert(RoomIndex::parent("*\t extends TILES.D.ROOM{")=="TILES.D.ROOM");
    for(auto invalid:{"* extends base.World","* extends tiles.","* extends tiles..stair",
                      "* extends tiles.rock.", "* extends tiles.zone/stone", "* extends tiles.duel.entry",
                      "* extends tilesX.stone", "{ * extends tiles.box.stairs }"})
        assert(RoomIndex::parent(invalid).empty());
    assert(Landscape::structure("terrain\\shadowtemple\\walk\\shad_stairsdown_1"));
    assert(Landscape::structure("terrain\\lavacave\\lavariver\\cave_lavapool_flat_1"));
    assert(!Landscape::structure("terrain\\shadowtemple\\walk\\shad_base_door_1"));
    assert(!Landscape::structure("terrain\\lavacave\\lavariver\\lavacave_lava_big_01"));
    assert(!Landscape::structure("terrain\\cat\\lib\\cat_shelfwall_11"));
    assert(Landscape::solidPart("Blocking {}03")&&Landscape::solidPart("Walkable {}001"));
    assert(!Landscape::solidPart("Blocking {}foo")&&!Landscape::solidPart("Blocking {}0023"));
    assert(!Landscape::solidPart("Walka")&&!Landscape::solidPart("Walkable {FX}03"));
    Landscape::Instance locked{{},3,false,true};
    assert(!locked.canExtend());
    locked.observe(18,19);assert(!locked.canExtend());
    locked.observe(18,18);assert(locked.canExtend());
    locked.observe(0,0);assert(!locked.canExtend());
    Landscape::Instance permanent{{},3};
    assert(permanent.canExtend());
    assert(Landscape::choices(p,"StaticObject = actor.rock;").empty());
    assert(Landscape::choices(p,"StaticObject = terrain.unknown;").empty());
    assert(Landscape::choices(p,"// StaticObject = terrain.cat.lib.cat_floor_1;").empty());
    const auto alternatives=Landscape::choices(p,
        "StaticObject = terrain.cat.lib.cat_floor_1;\nStaticObject = terrain.cat.lib.cat_floor_3;\nStaticObject = terrain.cat.lib.cat_floor_1;");
    assert(alternatives.size()==2);
    Matrix witness{};
    Landscape::Anchors refs;
    refs.observe(witness);witness.a[14]=1;witness.a[12]=.05f;refs.observe(witness);
    assert(!refs.confirmed);
    witness.a[13]=2;refs.observe(witness);assert(refs.confirmed);
    Vec tmp;
    assert(!Landscape::position("3,1",tmp)&&!Landscape::position("3,2e420,0",tmp));
    assert(!map.begin(p,0));
    assert(map.begin(p,Package::hash("dungeon00_level01"))&&map.generated&&map.pending.empty());
    assert(!map.begin(p,Package::hash("missing zone"))&&map.pending.empty());
    for(const auto& [key,base]:{std::pair{"tutorial","10dew"},std::pair{"town","8b"},
                               std::pair{"pvp_start","9hub"}}){
        assert(map.begin(p,Package::hash(key))&&!map.generated);
        assert(!map.step(p,0));
        while(!map.step(p,4)){}
        std::printf("%s: %zu objects, %zu models, %zu chunks (%zu KiB), %zu surfaces, %zu materials\n",
                key,map.pending.size(),map.models.size(),map.surfaces.size(),map.bytes.size()/1024,
                map.tiles.size(),map.paint.size());
        assert(map.paint.size()>0&&!map.bytes.empty()&&!map.tiles.empty());
        if(argc<3)continue;
        std::string file=std::string(argv[2])+"/frame"+base+".bin";
        FILE* in=std::fopen(file.c_str(),"rb");assert(in);
        std::vector<Byte> snapshot(4096+slots*capacity);
        assert(std::fread(snapshot.data(),1,snapshot.size(),in)==snapshot.size());std::fclose(in);
        const auto* c=reinterpret_cast<Control*>(snapshot.data());
        U count=0,maxMatch=0;
        for(U i=0;i<slots;i++){
            const Byte* src=at(snapshot.data(),i);
            auto& f=*reinterpret_cast<const Frame*>(src);
            if(!c->epoch||!f.count||!valid(f,c->epoch))continue;
            U hits=0;
            auto list=reinterpret_cast<const Mesh*>(src+sizeof(Frame));
            for(U j=0;j<f.count;j++){
                auto& mesh=list[j];
                if(mesh.source!=1||!valid(mesh,f))continue;
                for(auto& ins:map.tiles)if(map.matches(src,mesh,ins)){++hits;break;}
            }
            count=std::max(count,f.terrain);maxMatch=std::max(maxMatch,hits);
        }
        printf("Matched %u/%u mesh draws in the active scene.\n",maxMatch,count);fflush(stdout);
        assert(maxMatch>0);
    }
}
