#pragma once
#include <d3d9.h>
#include "Stream.hpp"

namespace world3d {
struct Mirror;
struct Bindings {
    IDirect3DVertexBuffer9* stream=nullptr;
    IDirect3DIndexBuffer9* indices=nullptr;
    IDirect3DBaseTexture9* texture=nullptr;
    Mirror *vertices=nullptr,*triangles=nullptr;
    U stride=0,streamOffset=0,fvf=0;
    U secondOp=D3DTOP_DISABLE;
    D3DMATRIX world{},view{},projection{};
    DWORD state[256]{},stage[34]{},sampler[15]{};
    // Cache only pipeline state. Matrices, textures, clip and tint are per draw.
    struct Pipeline { U mode,flags,blend,combine; };
    mutable Pipeline packet{~0u,0,0,0};
    void renderState(U key,DWORD value){
        if(state[key]==value)return;
        state[key]=value;
        // Per-panel tint, scissor and other driver-only values do not
        // participate in the cached flags, blend or combine words.
        switch(key){
        case D3DRS_ZENABLE: case D3DRS_ZWRITEENABLE: case D3DRS_LIGHTING:
        case D3DRS_ALPHABLENDENABLE: case D3DRS_ALPHATESTENABLE:
        case D3DRS_ALPHAFUNC: case D3DRS_CULLMODE:
        case D3DRS_SRCBLEND: case D3DRS_DESTBLEND:
            packet.mode=~0u;break;
        }
    }
    void textureStage(U key,DWORD value){
        if(stage[key]==value)return;
        stage[key]=value;
        if(key>=D3DTSS_COLOROP&&key<=D3DTSS_ALPHAARG2)packet.mode=~0u;
    }
    void sampling(U key,DWORD value){
        if(sampler[key]==value)return;
        sampler[key]=value;
        if(key==D3DSAMP_ADDRESSU||key==D3DSAMP_ADDRESSV)packet.mode=~0u;
    }
    const Pipeline& pipeline(U options)const{
        const U mode=options&NativeMaterials;
        if(packet.mode!=mode){
            packet.flags=drawFlags(mode);
            packet.blend=state[D3DRS_SRCBLEND]|(state[D3DRS_DESTBLEND]<<8)|
                (stage[D3DTSS_COLOROP]<<16)|(stage[D3DTSS_ALPHAOP]<<24);
            packet.combine=(stage[D3DTSS_COLORARG1]&255)|((stage[D3DTSS_COLORARG2]&255)<<8)|
                ((stage[D3DTSS_ALPHAARG1]&255)<<16)|((stage[D3DTSS_ALPHAARG2]&255)<<24);
            packet.mode=mode;
        }
        return packet;
    }
    Bindings(){
        state[D3DRS_ZENABLE]=state[D3DRS_ZWRITEENABLE]=state[D3DRS_LIGHTING]=TRUE;
        state[D3DRS_TEXTUREFACTOR]=0xffffffffu;
        state[D3DRS_SRCBLEND]=D3DBLEND_ONE;
        state[D3DRS_DESTBLEND]=D3DBLEND_ZERO;
        state[D3DRS_CULLMODE]=D3DCULL_CCW;
        state[D3DRS_ALPHAFUNC]=D3DCMP_ALWAYS;
        stage[D3DTSS_COLOROP]=D3DTOP_MODULATE;
        stage[D3DTSS_COLORARG1]=D3DTA_TEXTURE;
        stage[D3DTSS_COLORARG2]=D3DTA_CURRENT;
        stage[D3DTSS_ALPHAARG1]=D3DTA_TEXTURE;
        for(int i=0;i<4;i++)world.m[i][i]=view.m[i][i]=projection.m[i][i]=1;
    }
    bool worldSpace()const {return projection._34<-.90f && !(fvf&D3DFVF_XYZRHW);}
    // The Android consumer compiles the fixed-function pipeline once per
    // submitted batch. Source/destination blend and color op travel in blend.
    // Noncanonical driver state keeps the original fully resolved flags.
    U drawFlags(U mode)const{
        (void)mode;
#ifdef WORLD3D_NATIVE_WORLD
        if((mode&NativeMaterials)&&
           !(0xffffff00u&(state[D3DRS_SRCBLEND]|state[D3DRS_DESTBLEND]|stage[D3DTSS_COLOROP]))){
            return 0x80000000u | U(!!state[D3DRS_ALPHABLENDENABLE]) |
                U(!!state[D3DRS_ALPHATESTENABLE])<<1 | U(!!state[D3DRS_ZENABLE])<<2 |
                U(!!state[D3DRS_ZWRITEENABLE])<<3 | U(!!state[D3DRS_LIGHTING])<<4 |
                U(state[D3DRS_ALPHAFUNC]==D3DCMP_ALWAYS)<<5 |
                U(state[D3DRS_CULLMODE]==D3DCULL_CCW)<<6 | U(state[D3DRS_CULLMODE]==D3DCULL_CW)<<7 |
                U(sampler[D3DSAMP_ADDRESSU]==D3DTADDRESS_CLAMP)<<8 |
                U(sampler[D3DSAMP_ADDRESSV]==D3DTADDRESS_CLAMP)<<9 |
                (stage[D3DTSS_COLORARG1]&D3DTA_SELECTMASK)<<10 |
                (stage[D3DTSS_COLORARG2]&D3DTA_SELECTMASK)<<14;
        }
#endif
        return flags();
    }
    U flags()const{
        U v=0;
        if(state[D3DRS_ALPHABLENDENABLE]){
            v|=Blend;
            if(state[D3DRS_DESTBLEND]==D3DBLEND_ONE)v|=Add;
            if(state[D3DRS_DESTBLEND]==D3DBLEND_SRCCOLOR||
               state[D3DRS_SRCBLEND]==D3DBLEND_DESTCOLOR)v|=Multiply;
        }
        if(state[D3DRS_ALPHATESTENABLE] && state[D3DRS_ALPHAFUNC]!=D3DCMP_ALWAYS)v|=Alpha;
        if(!state[D3DRS_ZENABLE])v|=NoDepth;
        if(!state[D3DRS_ZWRITEENABLE])v|=NoWrite;
        if(!state[D3DRS_LIGHTING])v|=Unlit;
        if(state[D3DRS_CULLMODE]==D3DCULL_CW)v|=FrontCull;
        if(state[D3DRS_CULLMODE]==D3DCULL_CCW)v|=BackCull;
        if(sampler[D3DSAMP_ADDRESSU]==D3DTADDRESS_CLAMP)v|=ClampX;
        if(sampler[D3DSAMP_ADDRESSV]==D3DTADDRESS_CLAMP)v|=ClampY;
        if(stage[D3DTSS_COLOROP]==D3DTOP_MODULATE2X)v|=Mod2;
        if(stage[D3DTSS_COLOROP]==D3DTOP_MODULATE4X)v|=Mod4;
        if(stage[D3DTSS_COLOROP]==D3DTOP_ADD)v|=ColorAdd;
        if((stage[D3DTSS_COLORARG1]&D3DTA_SELECTMASK)==D3DTA_TFACTOR||
           (stage[D3DTSS_COLORARG2]&D3DTA_SELECTMASK)==D3DTA_TFACTOR)v|=UseTint;
        return v;
    }
};
} // namespace world3d
