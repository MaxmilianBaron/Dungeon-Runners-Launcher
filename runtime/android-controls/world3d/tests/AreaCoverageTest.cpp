// Feed only the keys accepted by SceneRouteTest. Unlisted scenes stay unopened.
#include "../device/Landscape.hpp"
#include <cassert>
#include <fstream>
#include <set>
using namespace world3d;
// Exercise cancellation while the worker is preparing a previous area.
// Read the next map in small, irregular slices and compare every surface.
static void same(const Landscape& a,const Landscape& b){
    assert(a.zone==b.zone&&a.generated==b.generated&&a.bytes==b.bytes);
    assert(a.alternatives==b.alternatives&&a.materials==b.materials&&a.paint.size()==b.paint.size());
    assert(a.tiles.size()==b.tiles.size()&&a.surfaces.size()==b.surfaces.size());
    for(size_t i=0;i<a.tiles.size();++i){
        auto &x=a.tiles[i],&y=b.tiles[i];
        assert(x.surface==y.surface&&!std::memcmp(&x.model,&y.model,sizeof(Matrix)));
    }
    for(size_t i=0;i<a.paint.size();++i){
        auto &x=a.paint[i],&y=b.paint[i];
        assert(x.soil==y.soil&&x.grass==y.grass&&x.stone==y.stone&&x.plain==y.plain&&x.clamp==y.clamp&&x.checkOpacity==y.checkOpacity);
    }
    for(size_t i=0;i<a.surfaces.size();++i){
        auto &x=a.surfaces[i],&y=b.surfaces[i];
        assert(x.image==y.image&&x.offset==y.offset&&x.count==y.count&&x.triangles==y.triangles);
        assert(!std::memcmp(&x.transform,&y.transform,sizeof(Matrix)));
    }
    assert(a.rooms.sources==b.rooms.sources&&a.rooms.failed==b.rooms.failed);
    assert(a.rooms.samples.size()==b.rooms.samples.size());
    for(size_t i=0;i<a.rooms.samples.size();++i){
        auto &x=a.rooms.samples[i],&y=b.rooms.samples[i];
        assert(x.surface==y.surface&&x.next==y.next&&x.templates==y.templates&&x.definite==y.definite);
        assert(!std::memcmp(&x.model,&y.model,sizeof(Matrix)));
    }
}
int main(int argc,char** argv){
    assert(argc==4);
    Package pack;
    assert(pack.open(argv[1]));
    std::ifstream accepted(argv[2]);
    std::ofstream report(argv[3]);
    assert(accepted.good()&&report.good());
    report<<"key,hub,loaded,generated,objects,models,layers,blended,stone,bytes,steps,templates,candidates,discarded\n";
    U key,hub,n=0,live=0,ready=0,missing=0,barren=0,full=0,anyPlain=0,cap=0;
    std::set<U> seen;
    Landscape partial;
    U transitions=0,interrupted=0;
    bool check=std::getenv("DR_TEST_GROUND_TIMING")!=nullptr;
    while(accepted>>key>>hub){
        assert(key&&hub<=1&&seen.insert(key).second);
        Landscape map;
        bool loaded=map.begin(pack,key);
        U frames=0;
        if(loaded){
            while(!map.step(pack,4)){assert(++frames<300);}
            ++frames;
        }
        assert(map.bytes.size()<=Landscape::limit);
        if(loaded&&check){
            assert(partial.begin(pack,key));
            U ticks=0;
            while(!partial.step(pack,4)){
                assert(++ticks<300);
                U spare=(n*31+ticks*13)%25;
                bool parsed=false;
                while(spare--&&!parsed)parsed=partial.step(pack,2);
                if(parsed)break;
            }
            same(map,partial);++transitions;
            assert(partial.begin(pack,key));
            if(!partial.step(pack,1+key%7))++interrupted;
        }
        U blended=0,plain=0;
        for(const auto& item:map.tiles){
            assert(item.surface<map.surfaces.size());
            const auto& s=map.surfaces[item.surface];
            assert(s.image<map.paint.size());
            assert(s.count && s.triangles && s.offset+s.count*36<=map.bytes.size());
            const auto& m=map.paint[s.image];
            assert(m.grass&&m.soil);
            if(m.plain)++plain;else ++blended;
        }
        n++;if(!loaded)++missing;
        else if(map.generated)++live;
        else if(!blended&&!plain)++barren;
        else ++ready;
        if(map.placed<map.pending.size())++cap;
        if(blended)++full;
        if(plain)++anyPlain;
        report<<key<<","<<hub<<","<<loaded<<","<<map.generated<<","<<map.pending.size()
              <<","<<map.models.size()<<","<<map.paint.size()<<","<<blended<<","<<plain
              <<","<<map.bytes.size()<<","<<frames<<","<<map.rooms.sources.size()<<","<<map.rooms.samples.size()<<","<<map.rooms.failed<<"\n";
    }
    assert(n&&accepted.eof()&&report.good());
    if(check)std::printf("Scheduling: %u equivalent maps, %u partial loads cancelled.\n",transitions,interrupted);
    std::printf("Total %u, generated %u, authored with surfaces %u (blended %u, opaque edges %u), no surfaces %u, no layout %u, capped %u\n",n,live,ready,full,anyPlain,barren,missing,cap);
}
