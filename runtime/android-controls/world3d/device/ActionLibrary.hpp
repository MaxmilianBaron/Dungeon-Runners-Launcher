#pragma once
#include "ActionSource.hpp"
#include "ActionPool.hpp"
#include <atomic>
#include <pthread.h>
#include <string>

namespace world3d {
// One reader for all controllers, using its own package cursor. Only the
// scene thread can publish a library or evict an unused entry. A pose pair
// borrows its book until both frames have left the scene worker.
class ActionLibrary final : public ActionBook::Source {
    struct Entry {
        ActionBook book;
        bool attempted=false;
    };
    Entry humans[2];
    ActionPool actors;
    struct Request {
        Skin::Family family=Skin::Unspecified;
        ActionPool::Id key;
        ActionBook book;
    } pending;
    Package package;
    std::string source;
    bool running=false;
    pthread_t job{};
    std::atomic<bool> complete{false};
    Entry& get(Skin::Family family){return humans[family==Skin::HumanB];}
    static void* decode(void* arg){
        auto& self=*static_cast<ActionLibrary*>(arg);
        auto& r=self.pending;
        if(self.package.file||self.package.open(self.source.c_str())){
            if(r.key)ActionSource::loadGroup(self.package,r.key.sources,r.book);
            else ActionSource::load(self.package,r.family,r.book);
        }
        self.complete.store(true,std::memory_order_release);
        return nullptr;
    }
    void start(Skin::Family family,ActionPool::Id key={}){
        if(running)return;
        pending.family=family;pending.key=key;
        complete.store(false,std::memory_order_relaxed);
        running=pthread_create(&job,nullptr,decode,this)==0;
    }
    void publish(){
        if(!pending.key){
            auto& target=get(pending.family);
            target.attempted=true;target.book=std::move(pending.book);
            return;
        }
        actors.put(pending.key,std::move(pending.book));
    }
public:
    ActionLibrary()=default;
    ActionLibrary(const ActionLibrary&)=delete;
    ActionLibrary& operator=(const ActionLibrary&)=delete;
    ~ActionLibrary(){if(running)pthread_join(job,nullptr);}
    void open(const char* path){if(path&&source.empty())source=path;}
    void finish(){
        if(!running)return;
        pthread_join(job,nullptr);running=false;
        publish();pending={};
    }
    bool installed()const{return !source.empty();}
    void frame(){
        actors.frame();
        if(running&&complete.load(std::memory_order_acquire))finish();
    }
    const ActionBook* request(Skin::Family family){
        return request(Skin{family,Skin::Main},true);
    }
    const ActionBook* request(const Skin& skin,bool load)override{
        if(source.empty())return nullptr;
        if(skin.human()){
            auto& entry=get(skin.family);
            if(!entry.attempted&&load&&!running)start(skin.family);
            return entry.book.actions.empty()?nullptr:&entry.book;
        }
        ActionPool::Id key;
        if(skin.family==Skin::Actor)
            key=skin.resource?ActionPool::Id(skin.resource):ActionPool::Id(skin.choices);
        if(skin.companion())key=Package::hash(skin.family==Skin::CompanionA?"Bling_Gnome_1":"Bling_Gnome_2");
        if(!key)return nullptr;
        if(auto* existing=actors.find(key))return existing;
        if(!load||running||!actors.canLoad(key))return nullptr;
        start(skin.family,key);
        return nullptr;
    }
};
} // namespace world3d
