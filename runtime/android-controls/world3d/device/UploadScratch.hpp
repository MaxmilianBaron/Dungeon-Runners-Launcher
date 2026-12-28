#pragma once
#include <cstdint>
#include <vector>

namespace world3d {
// Scratch data is consumed synchronously. A small upload must not renew
// the lifetime of a previous large allocation, or that of a sibling buffer.
template<class T> struct UploadScratch {
    static constexpr unsigned small=256u*1024u/sizeof(T);
    std::vector<T> buffer;
    uint32_t lastLarge=0;
    void resize(unsigned count,uint32_t frame){
        if(count>small)lastLarge=frame;
        buffer.resize(count);
    }
    T* data(){return buffer.data();}
    unsigned retire(uint32_t frame,unsigned age){
        if(buffer.capacity()<=small||uint32_t(frame-lastLarge)<age)return 0;
        unsigned kib=unsigned(buffer.capacity()*sizeof(T)/1024);
        std::vector<T>().swap(buffer);
        return kib;
    }
};
}
