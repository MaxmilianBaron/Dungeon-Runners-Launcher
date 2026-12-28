#pragma once
#include <new>

// A custom D3D9 block can restore lights later, between arbitrary draws.
// Keep the device alive and discard cached disable bits at that boundary.
struct LightBlock final : IDirect3DStateBlock9 {
    IDirect3DStateBlock9* inner;
    IDirect3DDevice9* owner;
    IDirect3DDevice9* driver;
    unsigned mask;
    Pending& pending;
    LONG refs=1;
    LightBlock(IDirect3DStateBlock9* block,IDirect3DDevice9* device,IDirect3DDevice9* real,Pending& p)
        :inner(block),owner(device),driver(real),mask(p.recordedLights),pending(p){owner->AddRef();}
    static void attach(IDirect3DStateBlock9** out,IDirect3DDevice9* device,IDirect3DDevice9* real,Pending& p){
        auto* wrapper=new(std::nothrow) LightBlock(*out,device,real,p);
        if(wrapper)*out=wrapper;
        else p.allowStateBlocks();
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) noexcept override{
        if(!out)return E_POINTER;
        if(id==IID_IUnknown||id==IID_IDirect3DStateBlock9){
            *out=static_cast<IDirect3DStateBlock9*>(this);
            AddRef();
            return S_OK;
        }
        HRESULT hr=inner->QueryInterface(id,out);
        if(SUCCEEDED(hr))pending.allowStateBlocks();
        return hr;
    }
    ULONG STDMETHODCALLTYPE AddRef() noexcept override{return InterlockedIncrement(&refs);}
    ULONG STDMETHODCALLTYPE Release() noexcept override{
        ULONG left=InterlockedDecrement(&refs);
        if(!left){
            inner->Release();
            owner->Release();
            delete this;
        }
        return left;
    }
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** out) noexcept override{
        if(!out)return D3DERR_INVALIDCALL;
        *out=owner;
        owner->AddRef();
        return D3D_OK;
    }
    void syncLights(){
        for(unsigned bits=pending.lightMask&mask;bits;bits&=bits-1)
            pending.applyLight(driver,unsigned(__builtin_ctz(bits)));
    }
    HRESULT STDMETHODCALLTYPE Capture() noexcept override{
        syncLights();
        return inner->Capture();
    }
    HRESULT STDMETHODCALLTYPE Apply() noexcept override{
        syncLights();
        pending.disabledLights&=~mask;
        return inner->Apply();
    }
};
