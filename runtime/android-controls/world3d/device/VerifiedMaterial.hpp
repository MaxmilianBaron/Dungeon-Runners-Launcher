#pragma once
#include "Stream.hpp"
#include <cstring>

namespace world3d {
// Textures appends immutable descriptors until its next generation.
// Keep metadata only, never pointers into the DDS decompression buffers.
struct VerifiedMaterial {
    Image input{};
    U offset=0,crc=0,width=0,height=0;
    bool matches(const Image& current)const{
        return offset&&current.key&&current.generation&&
               std::memcmp(&input,&current,sizeof(Image))==0;
    }
};
}
