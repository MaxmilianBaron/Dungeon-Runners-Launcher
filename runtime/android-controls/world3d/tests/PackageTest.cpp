#include "../device/Package.hpp"
#include <cassert>
using namespace world3d;
int main(int argc,char** argv){
    Package p;
    std::vector<Byte> blob;
    assert(!p.open(nullptr)&&!p.open("wrong"));
    assert(!p.load(0,512,blob));
    assert(argc==2&&p.open(argv[1]));
    U material=p.find(Package::Materials,"ElmForest_Floor");
    assert(material!=0 && material==p.find(Package::Materials,"elmforest_floor"));
    assert(p.find(Package::Materials,Package::hash("eLMforeST_fLOoR"))==material);
    assert(!p.load(material,12,blob));
    assert(p.load(material,65536,blob));
    assert(Package::view(blob).find("VertexBlend3")!=Package::Text::npos);
    assert(!p.load(material-1,65536,blob));
    U zone=p.find(Package::Layouts,"Tutorial");
    assert(zone&&p.load(zone,1024*1024,blob));
    std::printf("Read %zu bytes of layout and indexed %zu models, %zu materials, %zu images.\n",blob.size(),
       p.table[Package::Models].size(),p.table[Package::Materials].size(),p.table[Package::Images].size());
    p.directory[zone+4]^=1;
    assert(!p.load(zone,1024*1024,blob));
    p.close();assert(!p.load(zone,1024*1024,blob));
    assert(!p.catalog());
}
