#include "../device/HudImageIndex.hpp"
#include <cassert>
int main(){
    world3d::HudImageIndex index;
    unsigned char keys[257]{};
    for(unsigned frame=0;frame<4;++frame){
        index.clear();
        assert(!index.find(keys+255));
        for(unsigned i=0;i<256;++i){
            assert(!index.find(keys+i));
            assert(index.insert(keys+i,frame*256+i));
            assert(index.find(keys+i)->id==frame*256+i);
        }
        assert(index.full()&&!index.insert(keys+256,1));
        for(unsigned i=0;i<256;++i){
            const auto* entry=index.find(keys+i);
            assert(entry && entry->id==frame*256+i);
        }
        assert(!index.find(keys+256));
    }
}
