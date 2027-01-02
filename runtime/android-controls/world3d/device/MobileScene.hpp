#pragma once
#include <vector>
#include <cstdint>
extern "C" uint64_t mobile_skin_key(const uint8_t*,uint32_t,uint32_t);
#define MOBILE_SKIN_KEY mobile_skin_key
struct MobilePose {
    float x,y,z;
    uint32_t flags,prior,handle;
    float vx,vy;
    uint32_t history;
};
static_assert(sizeof(MobilePose)==36);
extern "C" uint32_t mobile_scene(const MobilePose*,uint32_t,MobilePose*,uint32_t,uint32_t,uint32_t*);
struct MobileScene {
    std::vector<MobilePose> live,pending;
    uint32_t serial=0;
    void begin(bool continuous){
        if(!continuous)live.clear();
        pending.clear();
    }
    template<class T> void add(const T& t,uint32_t prior){
        if(pending.size()<=512)
            pending.push_back({t.anchor.x,t.anchor.y,t.anchor.z,
                unsigned(t.planted)|unsigned(t.follow)<<1|unsigned(t.together)<<2,prior,0,0,0,0});
    }
    template<class T> void finish(std::vector<T>& tracks,uint32_t span){
        if(!mobile_scene(live.data(),live.size(),pending.data(),pending.size(),span,&serial)){
            live.clear();
            return;
        }
        live.swap(pending);
        for(size_t i=0;i<live.size();++i){
            const auto& p=live[i];
            if(!p.handle)continue;
            if(!p.history)continue;
            auto& t=tracks[i];
            t.velocity={p.vx,p.vy,0.f};t.span=float(span);t.history=p.history;
        }
    }
};
#define MOBILE_SCENE MobileScene
