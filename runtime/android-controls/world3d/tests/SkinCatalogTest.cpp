#include "../device/SkinCatalog.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>

using namespace world3d;
int main(int argc,char** argv){
    assert(argc==2);
    Package pkg;
    assert(pkg.open(argv[1]));
    SkinIndex index;
    SkinCatalog catalog(index);
    std::vector<Byte> data;
    for(auto name:{"Human_Female_Legs","Human_Female_Torso","Imperial_Male_Base_Pants",
                   "Imperial_Male_Base_Torso","Bling_Gnome_1","Bling_Gnome_2"}){
        auto row=pkg.find(Package::Models,name);
        assert(row&&pkg.load(row,2*MiB,data));
        auto type=catalog.kind(name);
        size_t start=index.list.size();
        bool ok=catalog.read(data,type);
        std::printf("%s %zu sections, %u nodes\n",name,index.list.size()-start,catalog.nodes);
        std::fflush(stdout);
        assert(ok&&index.list.size()>start);
        auto count=std::count_if(index.list.begin()+start,index.list.end(),[&](auto& e){
            return e.skin.family==type.family&&e.skin.slot==(type.companion()?Skin::Main:type.slot);});
        assert(count==1);
        auto base=index.list.size();
        for(size_t size:{size_t(0),size_t(1),size_t(20),data.size()/2,data.size()-1}){
            std::vector<Byte> sample(data.begin(),data.begin()+size);
            assert(!catalog.read(sample,type)&&index.list.size()==base);
        }
    }
    auto began=std::chrono::steady_clock::now();
    catalog.load(pkg);
    auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-began).count();
    int groups[5]{},roots[5]{};
    for(auto& row:index.list){
        ++groups[row.skin.family];if(row.skin.slot==Skin::Main)++roots[row.skin.family];
    }
    std::printf("%zu shapes, %lld ms\n",index.list.size(),(long long)ms);
    for(int i=0;i<5;i++)std::printf("Group %d known %d roots %d\n",i,groups[i],roots[i]);
    assert(roots[1]&&roots[2]&&roots[3]&&roots[4]);
    // The four material sections of this pair of boots are out of
    // order in the file. The renderer submits them as one mesh.
    auto has=[&](U n,U t,Skin::Slot slot){
        return std::any_of(index.list.begin(),index.list.end(),[&](const SkinIndex::Entry& e){
            return e.key.vertices==n&&e.key.indices==t*3&&e.skin.family==Skin::HumanA&&e.skin.slot==slot&&e.skin.count;
        });
    };
    assert(has(716,412,Skin::Boot)&&has(518,225,Skin::Gear));
}
