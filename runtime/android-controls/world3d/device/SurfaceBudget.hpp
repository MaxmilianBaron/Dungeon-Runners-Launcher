#pragma once
#include "Stream.hpp"
#include <algorithm>
#include <array>

namespace world3d {
// The short window covers the current visible set. A turn and a return can
// last longer than that window. Let a bounded number of recent world images
// survive only while they fit below the pressure-dependent byte ceiling.
struct SurfaceBudget {
    U base,oldest,limit,extra;
    static constexpr U maximum=22;
    static SurfaceBudget forLevel(U pressure){
        if(pressure>=2)return {2,10,122u*MiB,6u*MiB};
        if(pressure)return {7,16,132u*MiB,10u*MiB};
        return {22,22,150u*MiB,0};
    }
    template<typename Table,typename Release>
    U retire(Table& entries,U clock,Release release)const{
        std::array<U,maximum+1> cost{};
        U active=0,held=0;
        for(auto& image:entries)if(image.gl){
            U age=clock-image.stamp;
            if(age<=base)active+=image.bytes;
            else if(age>oldest||image.panelOnly)release(image);
            else cost[age]+=image.bytes;
        }
        const U budget=active<limit?std::min(limit-active,extra):0;
        U cutoff=base;
        while(cutoff<oldest&&cost[cutoff+1]<=budget-held)
            held+=cost[++cutoff];
        if(cutoff<oldest){
            // One large texture must not evict its entire age group. Spend
            // the remaining bytes on individual surfaces in age order.
            std::array<U,maximum+1> allowance{};
            U spare=budget-held;
            for(U age=cutoff+1;age<=oldest&&spare;++age){
                if(!cost[age])continue;
                U keep=cost[age];
                if(keep>spare){
                    keep=0;
                    for(const auto& image:entries)
                        if(image.gl&&clock-image.stamp==age&&image.bytes<=spare-keep)
                            keep+=image.bytes;
                }
                allowance[age]=keep;
                spare-=keep;
            }
            for(auto& image:entries)if(image.gl&&clock-image.stamp>cutoff){
                U& left=allowance[clock-image.stamp];
                if(image.bytes>left)release(image);
                else{left-=image.bytes;held+=image.bytes;}
            }
        }
        return held;
    }
};
}
