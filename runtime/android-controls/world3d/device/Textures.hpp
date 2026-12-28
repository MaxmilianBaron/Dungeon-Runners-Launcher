#pragma once
#include "Transport.hpp"
namespace world3d {
// Associate immutable world images with the D3D resource's lifetime. Addresses
// alone are not stable when moving between instances or changing equipment.
static constexpr GUID imageId={0x950eb2a7,0x2032,0x4518,{0xb7,0x14,0x7f,0x1d,0x52,0xa0,0xbe,0x8f}};
struct Textures {
    struct Id {U seed, generation, index;};
    struct Last {IDirect3DBaseTexture9* base;U current,id;};
    Last fast[1024]{};
    U count=0,bytes=0,generation=0,serial=0;
    bool full=false;
    void restart(Pipe& p){
        count=bytes=0;
        full=false;
        if(!++generation)++generation;
        std::memset(fast,0,sizeof(fast));
        store(&p.c->reset,generation);
    }
    U image(Pipe& p, IDirect3DBaseTexture9* base,U number){
        if(!base)return 0;
        Last& cached=fast[(uintptr_t(base)>>4)&1023];
        if(cached.base==base&&cached.current==number)return cached.id;
        cached={base,number,0};
        Id id{};
        DWORD n=sizeof(Id);
        if(SUCCEEDED(base->GetPrivateData(imageId,&id,&n)) && n==sizeof(Id) &&
            id.seed==p.c->seed&&id.generation==generation&&id.index&&id.index<=count)
            return cached.id=id.index;

        if(base->GetType()!=D3DRTYPE_TEXTURE)return 0;
        auto tex=static_cast<IDirect3DTexture9*>(base);
        D3DSURFACE_DESC info{};
        if(FAILED(tex->GetLevelDesc(0,&info))||(info.Usage&D3DUSAGE_RENDERTARGET)||
           !info.Width||!info.Height||info.Width>maxPixels||info.Height>maxPixels)return 0;
        U row=pitch(info.Format,info.Width),height=lines(info.Format,info.Height);
        if(!row)return 0;
        U length=row*height;
        if(length>materialBytes)return 0;
        if(align4(length)>materialBytes-bytes||count+1>=maxImages){full=true;return 0;}
        D3DLOCKED_RECT r{};
        if(FAILED(tex->LockRect(0,&r,nullptr,D3DLOCK_READONLY)))return 0;
        if(!r.pBits||r.Pitch<int(row)||r.Pitch>65536){tex->UnlockRect(0);return 0;}
        Byte* dest=p.data+imageStart+bytes;
        auto* src=static_cast<const Byte*>(r.pBits);
        if(row==U(r.Pitch))std::memcpy(dest,src,length);
        else for(U i=0;i<height;++i)std::memcpy(dest+i*row,src+i*r.Pitch,row);
        tex->UnlockRect(0);
        ++count;
        if(!++serial)++serial;
        auto* table=reinterpret_cast<Image*>(p.data+imageTable);
        table[count]={bytes,length,info.Width,info.Height,row,U(info.Format),serial,generation};
        bytes+=align4(length);
        id={p.c->seed,generation,count};
        base->SetPrivateData(imageId,&id,sizeof(Id),0);
        return cached.id=count;
    }
};
} // namespace world3d
