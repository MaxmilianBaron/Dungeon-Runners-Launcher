#include "../device/StaticModel.hpp"
#include <cassert>
#include <random>
using namespace world3d;
int main(int argc,char** argv){
    Package p;StaticModel m;
    std::vector<Byte> b;
    assert(argc==2&&p.open(argv[1]));
    for(auto key:{"ElmForest_DirtStraight_2","Townston_tier_2","Townston_top_corner"}){
        assert(p.load(p.find(Package::Models,key),8*MiB,b));
        assert(m.parse(b));
        U ground=0;
        for(auto& part:m.parts)if(part.colored&&part.name.substr(0,8)=="Walkable")ground+=U(part.indices.size()/3);
        assert(ground>0);
        std::printf("%s: %u ground triangles, %zu nodes\n",key,ground,m.parts.size());
        for(size_t n=1;n<b.size();n+=1349){
            std::vector<Byte> shortStream(b.begin(),b.begin()+n);
            assert(!m.parse(shortStream));
        }
    }
    auto v=point(m.pose({1,3,7},{0,0,90}),{4,5,6});
    assert(std::abs(v.x+4)<1.e-5f&&std::abs(v.y-7)<1.e-5f&&v.z==13.f);
    std::mt19937 gen(320);
    for(int i=0;i<500;++i){
        std::vector<Byte> trial=b;
        for(int j=0;j<20;++j)trial[gen()%trial.size()]=gen()%256;
        m.parse(trial);
    }
    size_t read=0,statics=0,terrain=0;
    for(auto& model:p.table[Package::Models]){
        if(!p.load(model.row,8*MiB,b))continue;
        ++read;
        if(!m.parse(b))continue;
        ++statics;
        for(auto& part:m.parts)if(part.colored&&part.name.substr(0,8)=="Walkable"){++terrain;break;}
    }
    std::printf("%zu read, %zu fully static, %zu colored terrain.\n",read,statics,terrain);
}
