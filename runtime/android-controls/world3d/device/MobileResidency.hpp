#pragma once
#include "SurfaceBudget.hpp"
#include <array>
namespace world3d {
// Keep GL ownership and the original renderer's release path in C++.
// The staging list lives on the renderer, off the window thread's stack.
struct IdleImage {
    U age,bytes,flags,slot;
};
static_assert(sizeof(IdleImage)==16 && maxImages==4096);
extern "C" U mobile_residency(IdleImage*,U,U,U,U);
struct MobileResidency {
    std::array<IdleImage,maxImages> candidates;
    template<class Table,class Release>
    U retire(const SurfaceBudget& expiry,Table& entries,U clock,Release release){
        if(!expiry.extra)return expiry.retire(entries,clock,release);
        U room=expiry.limit,n=0;
        for(auto& image:entries)if(image.gl){
            U age=clock-image.stamp;
            if(age<=expiry.base){
                room-=std::min(room,image.bytes);
            }else if(image.panelOnly||age>36){
                release(image);
            }else{
                candidates[n++]={age,image.bytes,U(image.returning),U(&image-&entries[0])};
            }
        }
        if(!n)return 0;
        U saved=mobile_residency(candidates.data(),n,room,expiry.extra,expiry.oldest);
        if(saved>room)return expiry.retire(entries,clock,release);
        for(U j=0;j<n;++j)if(!(candidates[j].flags&2u))
            release(entries[candidates[j].slot]);
        return saved;
    }
};
}
#define MOBILE_RESIDENCY MobileResidency
