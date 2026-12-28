#pragma once
#include "Stream.hpp"
namespace world3d {
inline U load(const U* x){return __atomic_load_n(x,__ATOMIC_ACQUIRE);}
inline void store(U* x,U value){__atomic_store_n(x,value,__ATOMIC_RELEASE);}
inline bool change(U* x,U expected,U value){
    return __atomic_compare_exchange_n(x,&expected,value,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
struct Pipe {
    Byte* data=nullptr;
    Control* c=nullptr;
    U index=slots;
    bool attach(Byte* ptr) {
        auto* page=reinterpret_cast<Control*>(ptr);
        if(!ptr || load(&page->magic)!=signature || page->abi!=version ||
           page->bytes!=total || page->seed==0)return false;
        data=ptr;c=page;return true;
    }
    void initialize(Byte* ptr,U cookie) {
        auto* page=reinterpret_cast<Control*>(ptr);
        std::memset(page,0,sizeof(Control));
        page->abi=version;page->bytes=total;page->seed=cookie?cookie:1;
        store(&page->magic,signature);
        attach(ptr);
    }
    bool readyFor(U epoch) const {
        return c && load(&c->epoch)==epoch && epoch!=0;
    }
    Byte* beginWrite(){
        if(!c||index!=slots)return nullptr;
        for(U i=0;i<slots;i++)if(change(&c->slot[i].state,available,writing)){
            index=i;return at(data,i);
        }
        // If the consumer was paused, supersede an obsolete unclaimed frame.
        U oldest=slots, age=0;
        for(U i=0;i<slots;i++){
            Slot& slot=c->slot[i];
            if(load(&slot.state)!=ready)continue;
            U delta=load(&c->frame)-load(&slot.frame);
            if(oldest==slots||delta>age){oldest=i;age=delta;}
        }
        if(oldest!=slots&&change(&c->slot[oldest].state,ready,writing)){
            index=oldest;return at(data,index);
        }
        return nullptr;
    }
    void publish(const Frame& f){
        Slot& slot=c->slot[index];
        store(&slot.epoch,f.epoch);
        store(&slot.frame,f.number);
        store(&slot.state,ready);
        store(&c->frame,f.number);
        index=slots;
    }
    void release(){
        if(index<slots){store(&c->slot[index].state,available);index=slots;}
    }
    bool clearImages(){
        if(!c)return false;
        for(U i=0;i<slots;i++) {
            if(i==index)continue;
            auto& flag=c->slot[i].state;
            if(load(&flag)!=available&&!change(&flag,ready,available))return false;
        }
        return true;
    }
    const Byte* latest(U epoch,U last){
        if(!readyFor(epoch)||index!=slots)return nullptr;
        U newest=last, pos=slots;
        for(U i=0;i<slots;i++){
            Slot& slot=c->slot[i];
            if(load(&slot.state)!=ready)continue;
            U n=load(&slot.frame);
            if(load(&slot.epoch)==epoch&&(!last||int32_t(n-last)>0)&&
               (pos==slots||int32_t(n-newest)>0)){
                newest=n;pos=i;
            }
        }
        if(pos==slots||!change(&c->slot[pos].state,ready,reading))return nullptr;
        index=pos;
        if(!readyFor(epoch)||load(&c->slot[pos].epoch)!=epoch||
           (last&&int32_t(load(&c->slot[pos].frame)-last)<=0)){
            release();return nullptr;
        }
        return at(data,index);
    }
    const Image* images() const{return reinterpret_cast<const Image*>(data+imageTable);}
    const Byte* pixels() const{return data+imageStart;}
};
} // namespace world3d
