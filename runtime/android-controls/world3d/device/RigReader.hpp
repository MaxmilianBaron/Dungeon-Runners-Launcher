#pragma once
#include "Package.hpp"
#include <condition_variable>
#include <mutex>
#include <pthread.h>

namespace world3d {
// Cold catalog scan only. File reads and rig selection stay in package
// order. A single helper can inflate the next model while the current one
// is being decoded. All transfers finish before its slot is reused.
class RigReader {
    static constexpr U limit=6*MiB;
    Package::Chunk pending;
    std::vector<Byte> expanded;
    U row=0;
    bool ok=false,active=false,busy=false,done=false,enabled;
    std::condition_variable signal;
    std::mutex guard;
    pthread_t thread{};
    static void* enter(void* ptr){
        auto& self=*static_cast<RigReader*>(ptr);
        std::unique_lock<std::mutex> lock(self.guard);
        for(;;){
            self.signal.wait(lock,[&]{return self.busy||self.done;});
            if(self.done)return nullptr;
            lock.unlock();
            self.ok=self.pending.unpack(self.expanded);
            lock.lock();
            self.busy=false;
            self.signal.notify_one();
        }
    }
    bool ready(){
        if(active)return true;
        if(!enabled)return false;
        enabled=false;
        active=pthread_create(&thread,nullptr,enter,this)==0;
        return active;
    }
    void schedule(Package& package,U next,U remaining){
        if(!next||!package.location(next))return;
        const Byte* r=package.directory.data()+next;
        const U stored=value32(r+8),decoded=value32(r+16);
        if(value32(r+20)!=1||decoded<64*1024||decoded>limit||stored>limit-decoded||
           std::max(stored,decoded)>remaining||!ready())return;
        // Never keep a previous large allocation as the auxiliary buffer.
        if(pending.bytes.capacity()<stored)std::vector<Byte>().swap(pending.bytes);
        if(!package.read(next,remaining,pending))return;
        std::lock_guard<std::mutex> lock(guard);
        row=next;
        busy=true;
        signal.notify_one();
    }
public:
    explicit RigReader(bool parallel=true):enabled(parallel){}
    ~RigReader(){
        if(!active)return;
        {
            std::lock_guard<std::mutex> lock(guard);
            done=true;
            signal.notify_one();
        }
        pthread_join(thread,nullptr);
    }
    bool load(Package& package,U current,U next,U cap,std::vector<Byte>& out){
        out.clear();
        if(row){
            std::unique_lock<std::mutex> lock(guard);
            signal.wait(lock,[this]{return !busy;});
            U previous=row;
            row=0;
            bool match=previous==current&&pending.decoded<=cap&&pending.bytes.size()<=cap;
            if(match&&ok)out.swap(expanded);
            std::vector<Byte>().swap(expanded);
            if(match)return ok;
        }
        Package::Chunk first;
        if(!package.read(current,cap,first))return false;
        if(first.compressed&&first.decoded>=64*1024)
            schedule(package,next,cap-first.decoded);
        return first.unpack(out);
    }
};
}
