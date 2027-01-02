#pragma once
#include "Transport.hpp"
#include "HudStream.hpp"
namespace world3d {
struct WorldCounts { U kept,triangles,roles[4]; };
static_assert(sizeof(Mesh)==112 && offsetof(Mesh,model)==48 && maxCalls==4096);
struct GeometryRange { Byte* data; U base,end,materials,generated,rebased; };
extern "C" U mobile_prepare(Mesh*,U,WorldCounts*,GeometryRange*);
extern "C" U mobile_hud(Panel*,U,const Byte*,U,U,U,U);
static_assert(sizeof(Panel)==112 && offsetof(Panel,flags)==40 && offsetof(Panel,mvp)==48);
#define MOBILE_PREPARE_MATERIALS mobile_hud
extern "C" U mobile_narrow_indices(U*,U,U,U);
extern "C" U mobile_indices(uint16_t*,U,U,U,U);
extern "C" float mobile_cadence(float*,float*,float);
#define MOBILE_CADENCE mobile_cadence
#define MOBILE_INSTANCE_RUNS 1
static_assert(offsetof(Control,instanced)==467*sizeof(U) && offsetof(Control,prepareUs)==61*sizeof(U));
struct MobileStep { float span,distance,tail; };
extern "C" MobileStep mobile_step(float,float,float,float,float);
extern "C" float mobile_remaining(float,float,float);
#define MOBILE_STEP mobile_step
#define MOBILE_REMAINING mobile_remaining
inline bool prepareWorld(Byte* src,Frame& f,Control& c){
    if(!src||!f.count||f.count>maxCalls||f.uiCount>maxCalls-f.count)return false;
    WorldCounts n{};
    auto* list=reinterpret_cast<Mesh*>(src+sizeof(Frame));
    if(f.length<payload||f.length>capacity)return false;
    GeometryRange range{src+payload,payload,f.length,f.materials,0,0};
    if(!mobile_prepare(list,f.count,&n,&range)||!n.kept||n.kept>f.count)return false;
    const U generated=range.generated,rebased=range.rebased;
    if(f.uiCount&&!mobile_hud(reinterpret_cast<Panel*>(src+panelAt(f.uiCount-1)),f.uiCount,
                             src+payload,payload,f.length,f.viewWidth,f.viewHeight))return false;
    f.duplicate=f.count-n.kept;
    f.count=n.kept;
    f.triangles=n.triangles;
    f.props=n.roles[0];f.terrain=n.roles[1];f.actors=n.roles[2];f.effects=n.roles[3];
    f.mode&=~U(NativeWorld|NativeMaterials);
    std::memcpy(src,&f,sizeof(f));
    store(&c.seen,f.count);store(&c.world,f.triangles);store(&c.fallback,f.duplicate);
    store(&c.actorParts,f.actors);store(&c.terrain,f.terrain);store(&c.effect,f.effects);store(&c.prop,f.props);
    store(&c.generatedIndices,generated);store(&c.rebasedIndices,rebased);
    return true;
}
}
#define MOBILE_PREPARE_WORLD prepareWorld
