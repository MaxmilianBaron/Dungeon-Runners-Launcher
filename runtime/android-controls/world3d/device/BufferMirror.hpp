#pragma once
#include "BufferWindow.hpp"
#include <new>
#include <type_traits>
namespace world3d {
// The mobile D3D9 backend normally has to lock every buffer for every draw.
// Keep a bounded view of bytes that the client itself just wrote. The GPU
// still owns the original resource and can resume drawing at any time.
inline LONG mirroredBytes=0;
inline LONG bufferSerial=0;
constexpr LONG maxMirror=16*MiB;
struct Mirror {
    BufferWindow window;
    Byte* bytes=nullptr;
    const U serial=U(InterlockedIncrement(&bufferSerial));
    U step=0;
    U start=0,length=0,flags=0;
    const Byte* pending=nullptr;
    Mirror(U size,U indexStep):window{size},step(indexStep){}
    Mirror(const Mirror&)=delete;
    ~Mirror(){
        if(bytes){delete[] bytes;InterlockedExchangeAdd(&mirroredBytes,-LONG(window.size));}
    }
    const Byte* at(U offset,U n)const{
        return bytes&&!pending&&window.contains(offset,n)?bytes+offset:nullptr;
    }
    void begin(UINT offset,UINT n,const void* ptr,DWORD bits){
        if(pending){pending=nullptr;window.invalidate();return;}
        if(bits&D3DLOCK_READONLY)return;
        if(!n&&offset<window.size)n=window.size-offset;
        if(!ptr||!window.valid(offset,n)){window.invalidate();return;}
        if(!bytes){
            LONG size=LONG(window.size);
            if(InterlockedExchangeAdd(&mirroredBytes,size)<=maxMirror-size)
                bytes=new(std::nothrow) Byte[window.size];
            if(!bytes){InterlockedExchangeAdd(&mirroredBytes,-size);return;}
        }
        pending=static_cast<const Byte*>(ptr);start=offset;length=n;flags=bits;
    }
    void write(){
        if(!pending)return;
        std::memcpy(bytes+start,pending,length);
        window.insert(start,length,(flags&D3DLOCK_DISCARD)!=0);
        pending=nullptr;
    }
};
// A private IUnknown tracks the resource's actual lifetime, including references
// owned by a state block or an active binding. It never AddRefs the buffer.
static constexpr GUID lifetimeId={0x5d0b20b5,0xa6ec,0x423e,{0x93,0x08,0x0b,0x23,0xa3,0xff,0xbe,0x51}};
static constexpr GUID localId={0x31a82bb6,0x8bbc,0x47d7,{0x93,0x58,0xb3,0x81,0xa3,0x63,0x20,0x09}};
template<class Interface,class Desc> struct Buffer final:Interface {
    struct Lifetime final:IUnknown {
        LONG refs=1;
        Buffer* owner;
        explicit Lifetime(Buffer* object):owner(object){}
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out)noexcept override{
            if(!out)return E_POINTER;
            *out=nullptr;
            if(id!=IID_IUnknown)return E_NOINTERFACE;
            *out=this;AddRef();return S_OK;
        }
        ULONG STDMETHODCALLTYPE AddRef()noexcept override{return InterlockedIncrement(&refs);}
        ULONG STDMETHODCALLTYPE Release()noexcept override{
            LONG n=InterlockedDecrement(&refs);
            if(!n)delete owner;
            return n;
        }
    };
    Interface* real;
    Mirror data;
    Lifetime lifetime;
    Buffer(Interface* resource,U size,U step):real(resource),data(size,step),lifetime(this){}
    static void attach(Interface** out,U size,U step){
        if(!out||!*out||!size||size>2*MiB)return;
        auto* b=new(std::nothrow) Buffer(*out,size,step);
        if(!b)return;
        IUnknown* tag=&b->lifetime;
        if(SUCCEEDED(b->real->SetPrivateData(lifetimeId,tag,sizeof(tag),D3DSPD_IUNKNOWN))) *out=b;
        tag->Release();
    }
    static Buffer* find(Interface* b){
        if(!b)return nullptr;
        Buffer* owner=nullptr;DWORD sz=sizeof(owner);
        if(SUCCEEDED(b->GetPrivateData(localId,&owner,&sz))&&sz==sizeof(owner))return owner;
        return nullptr;
    }
    static void restore(Interface** resource){
        if(!resource||!*resource)return;
        Lifetime* tag=nullptr;DWORD n=sizeof(tag);
        if(SUCCEEDED((*resource)->GetPrivateData(lifetimeId,&tag,&n))&&tag){
            *resource=tag->owner;
            tag->Release();
        }
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out)noexcept override{
        if(!out)return E_POINTER;
        const auto& interfaceId=std::is_same_v<Interface,IDirect3DVertexBuffer9>
            ?IID_IDirect3DVertexBuffer9:IID_IDirect3DIndexBuffer9;
        if(id==IID_IUnknown||id==interfaceId||id==IID_IDirect3DResource9){
            *out=static_cast<Interface*>(this);AddRef();return S_OK;
        }
        return real->QueryInterface(id,out);
    }
    ULONG STDMETHODCALLTYPE AddRef()noexcept override{return real->AddRef();}
    ULONG STDMETHODCALLTYPE Release()noexcept override{return real->Release();}
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** device)noexcept override{return real->GetDevice(device);}
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID id,const void* p,DWORD n,DWORD f)noexcept override{
        if(id==lifetimeId||id==localId)return D3DERR_INVALIDCALL;
        return real->SetPrivateData(id,p,n,f);
    }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID id,void* p,DWORD* n)noexcept override{
        if(id==lifetimeId)return D3DERR_NOTFOUND;
        if(id==localId){
            if(!n||!p||*n!=sizeof(void*))return D3DERR_INVALIDCALL;
            *static_cast<Buffer**>(p)=this;return S_OK;
        }
        return real->GetPrivateData(id,p,n);
    }
    HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID id)noexcept override{
        if(id==lifetimeId||id==localId)return D3DERR_NOTFOUND;
        return real->FreePrivateData(id);
    }
    DWORD STDMETHODCALLTYPE SetPriority(DWORD n)noexcept override{return real->SetPriority(n);}
    DWORD STDMETHODCALLTYPE GetPriority()noexcept override{return real->GetPriority();}
    void STDMETHODCALLTYPE PreLoad()noexcept override{real->PreLoad();}
    D3DRESOURCETYPE STDMETHODCALLTYPE GetType()noexcept override{return real->GetType();}
    HRESULT STDMETHODCALLTYPE GetDesc(Desc* d)noexcept override{return real->GetDesc(d);}
    HRESULT STDMETHODCALLTYPE Lock(UINT off,UINT n,void** p,DWORD flags)noexcept override{
        HRESULT hr=real->Lock(off,n,p,flags);
        if(SUCCEEDED(hr))data.begin(off,n,p?*p:nullptr,flags);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE Unlock()noexcept override{
        data.write();
        HRESULT hr=real->Unlock();
        if(FAILED(hr))data.window.invalidate();
        return hr;
    }
};
using VertexBuffer=Buffer<IDirect3DVertexBuffer9,D3DVERTEXBUFFER_DESC>;
using IndexBuffer=Buffer<IDirect3DIndexBuffer9,D3DINDEXBUFFER_DESC>;
} // namespace world3d
