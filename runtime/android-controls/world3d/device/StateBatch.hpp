#pragma once
#include <cstring>
#include <limits>
// Merge repeated state writes only between draws already consumed by GLES.
// Hold every replaced COM binding until the next real draw or readback. The
// underlying device can retain a different resource until that barrier.
template<class T> struct DelayedBinding {
    T* resource=nullptr;
    bool changed=false;
    DelayedBinding()=default;
    DelayedBinding(const DelayedBinding&)=delete;
    DelayedBinding& operator=(const DelayedBinding&)=delete;
    ~DelayedBinding(){clear();}
    void set(T* value){
        if(value!=resource){
            if(value)value->AddRef();
            if(resource)resource->Release();
            resource=value;
        }
        changed=true;
    }
    void clear(){
        if(resource)resource->Release();
        resource=nullptr;changed=false;
    }
};
// Managed resources retain their system copy. A real guest redraw can
// repopulate the driver after a stall without a zone change. Wait until
// both native passes are stable again before reclaiming redundant copies.
struct Residency {
    unsigned epoch=0,streak=0,redraws=0,last=0;
    bool trimmed=false,reloaded=false;
    bool ready(unsigned area,bool direct,unsigned pressure,unsigned now=0,bool guestWorld=false){
        if(!area||epoch!=area){
            *this={};epoch=area;
        }
        if(!area)return false;
        if(!direct){
            streak=0;
            if(!guestWorld)redraws=0;
            else if(trimmed&&redraws<3&&++redraws==3)reloaded=true;
            return false;
        }
        redraws=0;
        if(streak<5)++streak;
        if(streak!=5||!pressure)return false;
        if(trimmed&&(!reloaded||pressure<2||now-last<30000u))return false;
        trimmed=true;last=now;reloaded=false;
        return true;
    }
};
struct Pending {
    // The device owns these matrices for the entire batch lifetime. A
    // barrier flushes them before a non-batched write or state recording.
    world3d::Bindings& bindings;
    explicit Pending(world3d::Bindings& owner):bindings(owner),rs(owner){}
    DelayedBinding<IDirect3DVertexBuffer9> vertex;
    DelayedBinding<IDirect3DIndexBuffer9> index;
    DelayedBinding<IDirect3DBaseTexture9> layers[2];
    UINT offset=0,stride=0;
    DWORD layout=0;
    HRESULT saveStream(IDirect3DVertexBuffer9* stream,UINT off,UINT step){
        vertex.set(stream);offset=off;stride=step;
        ++writes;dirty=true;return D3D_OK;
    }
    HRESULT saveIndices(IDirect3DIndexBuffer9* buffer){
        index.set(buffer);++writes;dirty=true;return D3D_OK;
    }
    HRESULT saveImage(UINT slot,IDirect3DBaseTexture9* tx){
        if(slot>=2)return D3DERR_INVALIDCALL;
        layers[slot].set(tx);++writes;dirty=true;return D3D_OK;
    }
    HRESULT saveLayout(DWORD fvf){
        layout=fvf;++writes;dirty=true;return D3D_OK;
    }
    void applyLayout(IDirect3DDevice9* real){
        if(layout){real->SetFVF(layout);layout=0;++applied;}
    }
    void applyImage(IDirect3DDevice9* real){
        for(UINT i=0;i<2;++i)if(layers[i].changed){
            real->SetTexture(i,layers[i].resource);
            layers[i].clear();++applied;
        }
    }
    // Separate dirty words keep the application order deterministic and
    // avoid scanning 768 entries at each scene, query or target barrier.
    template<unsigned N> struct Slots {
        DWORD data[N]{};
        DWORD operator[](unsigned k)const{return data[k];}
        void write(unsigned k,DWORD value){data[k]=value;}
    };
    // The device mirror survives flushes. Only pending bits control
    // readback, so an unqueued slot still queries the real device.
    struct RenderSlots {
        world3d::Bindings& owner;
        DWORD operator[](unsigned k)const{return owner.state[k];}
        void write(unsigned k,DWORD value){owner.renderState(k,value);}
    };
    template<unsigned N,class Storage=Slots<N>> struct States {
        Storage values;
        States()=default;
        explicit States(world3d::Bindings& owner):values{owner}{}
        unsigned masks[(N+31)/32]{};
        // A queued write is the authoritative value until its next barrier.
        // Leave the bit set so a subsequent driver draw still receives it.
        bool read(unsigned k,DWORD* out)const{
            if(!out||k>=N||!(masks[k>>5]&(1u<<(k&31))))return false;
            *out=values[k];
            return true;
        }
        // A scalar query observes only its own slot. Keep other writes
        // pending so a later material can still replace them before a draw.
        template<class F> void applyOne(unsigned k,F visitor){
            if(k>=N)return;
            unsigned& word=masks[k>>5];
            const unsigned bit=1u<<(k&31);
            if(!(word&bit))return;
            visitor(k,values[k]);
            word&=~bit;
        }
        void set(unsigned k,DWORD value){
            values.write(k,value);
            masks[k>>5]|=1u<<(k&31);
        }
        template<class F> void apply(F visitor){
            unsigned block=0;
            for(unsigned& word:masks){
                unsigned bits=word;
                while(bits){
                    unsigned k=block+unsigned(__builtin_ctz(bits));
                    visitor(k,values[k]);
                    bits&=bits-1;
                }
                word=0;block+=32;
            }
        }
    };
    // Only draws consumed by the native renderer may be combined. Preserve
    // the most recent value per slot for the next read, state block, or
    // draw that still runs on the original device.
    static constexpr unsigned lightCount=16;
    static constexpr unsigned matrixCount=10;
    D3DMATRIX textureMatrices[matrixCount-2]{};
    D3DMATRIX& matrix(unsigned i){
        if(i==0)return bindings.view;
        if(i==1)return bindings.projection;
        return textureMatrices[i-2];
    }
    D3DLIGHT9 lights[lightCount]{};
    unsigned matrixMask=0,lightMask=0;
    unsigned definedLights=0,delayedDisables=0,mergedLights=0,delayedMask=0;
    unsigned disabledLights=0,skippedDisables=0;
    unsigned externalLights=0,recordedLights=0;
    bool reuseDisables=true;
    void recordLight(DWORD index){
        if(recording&&index<lightCount){
            const unsigned bit=1u<<index;
            recordedLights|=bit;
            disabledLights&=~bit;
        }
    }
    void allowStateBlocks(){
        // State blocks can later apply a light change without using this device wrapper.
        externalLights=(1u<<lightCount)-1;
        disabledLights=0;
    }
    static unsigned matrixSlot(D3DTRANSFORMSTATETYPE t){
        if(t==D3DTS_VIEW)return 0;
        if(t==D3DTS_PROJECTION)return 1;
        if(t>=D3DTS_TEXTURE0&&t<=D3DTS_TEXTURE7)return unsigned(t)-D3DTS_TEXTURE0+2;
        return matrixCount;
    }
    static D3DTRANSFORMSTATETYPE transformKey(unsigned i){
        if(i==0)return D3DTS_VIEW;
        if(i==1)return D3DTS_PROJECTION;
        return D3DTRANSFORMSTATETYPE(D3DTS_TEXTURE0+i-2);
    }
    bool saveTransform(D3DTRANSFORMSTATETYPE t,const D3DMATRIX& value,bool& cameraDirty){
        unsigned i=matrixSlot(t);
        if(i>=matrixCount)return false;
        auto& current=matrix(i);
        if(i>=2||cameraDirty||std::memcmp(&current,&value,sizeof(value))){
            current=value;
            if(i<2)cameraDirty=true;
        }
        matrixMask|=1u<<i;
        dirty=true;++writes;
        return true;
    }
    // D3D9 FLOAT is binary32. Keep -0 and +infinity valid, reject both
    // NaN signs. Avoid three scalar FP comparisons in translated x86 code.
    static DWORD attenuationBits(const float& value){
        static_assert(sizeof(float)==sizeof(DWORD)&&std::numeric_limits<float>::is_iec559);
        DWORD bits;
        std::memcpy(&bits,&value,sizeof bits);
        return bits;
    }
    static bool validAttenuation(const float& value){
        DWORD bits=attenuationBits(value);
        return bits<=0x7f800000u||bits==0x80000000u;
    }
    static bool validLightTerms(const D3DLIGHT9& l){
        if(attenuationBits(l.Attenuation0)<=0x7f800000u&&
           attenuationBits(l.Attenuation1)<=0x7f800000u&&
           attenuationBits(l.Attenuation2)<=0x7f800000u)return true;
        return validAttenuation(l.Attenuation0)&&validAttenuation(l.Attenuation1)&&
               validAttenuation(l.Attenuation2);
    }
    bool saveLight(DWORD i,const D3DLIGHT9* light){
        if(i>=lightCount||!light)return false;
        if(light->Type!=D3DLIGHT_DIRECTIONAL){
            if(light->Type!=D3DLIGHT_POINT&&light->Type!=D3DLIGHT_SPOT)return false;
            if(!validLightTerms(*light))return false;
        }
        if(delayedMask&(1u<<i)){
            ++mergedLights;
            delayedMask&=~(1u<<i);
        }
        lights[i]=*light;lightMask|=1u<<i;
        dirty=true;++writes;
        return true;
    }
    void applyLight(IDirect3DDevice9* real,DWORD i){
        if(i<lightCount&&(lightMask&(1u<<i))){
            if(SUCCEEDED(real->SetLight(i,&lights[i])))definedLights|=1u<<i;
            else definedLights&=~(1u<<i);
            delayedMask&=~(1u<<i);lightMask&=~(1u<<i);++applied;
        }
    }
    HRESULT enableLight(IDirect3DDevice9* real,DWORD i,BOOL on){
        // A disabled, previously defined slot needs no new parameters until
        // its next enable, query or driver draw. Never defer the enable bit.
        const unsigned bit=i<lightCount?1u<<i:0u;
        recordLight(i);
        if(!on&&enabled()&&(definedLights&lightMask&bit)){
            ++delayedDisables;delayedMask|=bit;
        }else applyLight(real,i);
        // Preserve the first driver call and all enables, including active-light limits.
        // Parameter writes above must still be observed even if visibility is unchanged.
        const bool cache=!on&&enabled()&&reuseDisables&&(definedLights&~externalLights&bit);
        if(cache&&(disabledLights&bit)){
            ++skippedDisables;
            return D3D_OK;
        }
        disabledLights&=~bit;
        HRESULT result=real->LightEnable(i,on);
        if(cache&&result==D3D_OK)disabledLights|=bit;
        if(FAILED(result))definedLights&=~bit;
        return result;
    }
    void applyScene(IDirect3DDevice9* real){
        while(matrixMask){
            unsigned i=unsigned(__builtin_ctz(matrixMask));
            real->SetTransform(transformKey(i),&matrix(i));
            matrixMask&=matrixMask-1;++applied;
        }
        while(lightMask)applyLight(real,unsigned(__builtin_ctz(lightMask)));
    }
    States<256,RenderSlots> rs;
    States<8*34> stage;
    States<16*15> sampler;
    // A changed binding (including an explicit unbind) is the authoritative
    // texture until the next barrier. Its COM reference belongs to this batch.
    IDirect3DBaseTexture9* const* drawImage(UINT slot=0)const{
        return slot<2&&layers[slot].changed?&layers[slot].resource:nullptr;
    }
    bool dirty=false,recording=false;
private:
    bool composing=false,canBatch=false;
public:
    // The accepted flag is fixed for the frame. Present flushes the batch
    // before acquiring a new frame and Reset reconstructs Pending.
    void compose(bool accepted){
        composing=accepted;
        if(!accepted)disabledLights=0;
        canBatch=accepted&&!recording;
    }
    void record(bool active){
        // Custom blocks only capture slots touched between Begin and End.
        if(active)recordedLights=0;
        disabledLights=0;
        recording=active;
        canBatch=composing&&!active;
    }
    bool enabled()const{return canBatch;}
    unsigned writes=0,applied=0,groups=0;
    bool transformDirty=false,materialDirty=false;
    D3DMATERIAL9 material{};
    HRESULT saveWorld(const D3DMATRIX& value){
        bindings.world=value;dirty=transformDirty=true;++writes;return D3D_OK;
    }
    HRESULT saveMaterial(const D3DMATERIAL9& value){
        material=value;dirty=materialDirty=true;++writes;return D3D_OK;
    }
    template<unsigned N,class Storage> HRESULT save(States<N,Storage>& s,unsigned k,DWORD value){
        s.set(k,value);dirty=true;++writes;return D3D_OK;
    }
    void flush(IDirect3DDevice9* real){
        compose(false);
        if(!dirty)return;
        ++groups;
        applyLayout(real);
        applyScene(real);
        if(vertex.changed){
            real->SetStreamSource(0,vertex.resource,offset,stride);
            vertex.clear();++applied;
        }
        if(index.changed){
            real->SetIndices(index.resource);
            index.clear();++applied;
        }
        applyImage(real);
        if(transformDirty){real->SetTransform(D3DTS_WORLD,&bindings.world);transformDirty=false;++applied;}
        if(materialDirty){real->SetMaterial(&material);materialDirty=false;++applied;}
        rs.apply([&](unsigned i,DWORD v){
            real->SetRenderState(D3DRENDERSTATETYPE(i),v);++applied;
        });
        stage.apply([&](unsigned i,DWORD v){
            real->SetTextureStageState(i/34,D3DTEXTURESTAGESTATETYPE(i%34),v);++applied;
        });
        sampler.apply([&](unsigned i,DWORD v){
            real->SetSamplerState(i/15,D3DSAMPLERSTATETYPE(i%15),v);++applied;
        });
        dirty=false;
    }
};
