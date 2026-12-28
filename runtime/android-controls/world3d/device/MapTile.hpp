#pragma once
#include <d3d9.h>

namespace world3d {
// The circular HUD mask uses the second set of UVs. During a transfer
// the game can reuse this configuration for the single-UV map tiles.
// Restore the caller's state after each tile, including a failed draw.
class MapTile {
    IDirect3DDevice9* device=nullptr;
public:
    static bool target(IDirect3DSurface9* surface){
        D3DSURFACE_DESC info{};
        return surface&&SUCCEEDED(surface->GetDesc(&info))&&
               (info.Usage&D3DUSAGE_RENDERTARGET)&&info.Format==D3DFMT_A8R8G8B8&&
               info.Width==512&&info.Height==512;
    }
    MapTile(IDirect3DDevice9* api,bool map,D3DPRIMITIVETYPE kind,UINT count,UINT stride){
        if(!map||kind!=D3DPT_TRIANGLEFAN||count!=2||stride!=24)return;
        DWORD value=0;
        if(FAILED(api->GetFVF(&value))||value!=(D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1)||
           FAILED(api->GetTextureStageState(0,D3DTSS_TEXCOORDINDEX,&value))||value!=1||
           FAILED(api->GetTextureStageState(1,D3DTSS_COLOROP,&value))||value!=D3DTOP_SELECTARG1)return;
        D3DMATRIX projection{};
        if(FAILED(api->GetTransform(D3DTS_PROJECTION,&projection))||projection._44!=1||
           projection._14!=0||projection._24!=0||projection._34!=0)return;
        if(FAILED(api->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,0)))return;
        if(FAILED(api->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE))){
            api->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,1);
            return;
        }
        device=api;
    }
    MapTile(const MapTile&)=delete;
    MapTile& operator=(const MapTile&)=delete;
    ~MapTile(){
        if(device){
            device->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
            device->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,1);
        }
    }
};
}
