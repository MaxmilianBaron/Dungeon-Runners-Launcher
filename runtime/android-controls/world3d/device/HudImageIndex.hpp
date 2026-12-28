#pragma once
#include <cstdint>
#include <cstring>

namespace world3d {
// Borrowed identities, valid only during one HUD capture. Index zero ends
// a chain, independently of the payload (which may itself be zero).
struct HudImageIndex {
    struct Entry { const void* texture; std::uint32_t id; std::uint16_t next; };
    Entry entries[256]{};
    std::uint16_t heads[128]{};
    unsigned count=0,last=0;
    static unsigned bucket(const void* texture){
        const auto key=reinterpret_cast<std::uintptr_t>(texture);
        return ((key>>4)^(key>>11))&127;
    }
    void clear(){
        std::memset(heads,0,sizeof heads);
        count=last=0;
    }
    bool full()const{return count==256;}
    const Entry* find(const void* texture){
        if(last&&entries[last-1].texture==texture)return &entries[last-1];
        for(unsigned i=heads[bucket(texture)];i;i=entries[i-1].next)
            if(entries[i-1].texture==texture){last=i;return &entries[i-1];}
        return nullptr;
    }
    bool insert(const void* texture,std::uint32_t id){
        if(full())return false;
        auto& head=heads[bucket(texture)];
        entries[count]={texture,id,head};
        last=head=static_cast<std::uint16_t>(++count);
        return true;
    }
};
}
