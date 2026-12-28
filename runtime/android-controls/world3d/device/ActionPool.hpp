#pragma once
#include "ActionBook.hpp"

namespace world3d {
// The scene worker is the sole owner of these entries. The old and current
// pose may both point at an entry, so wait two complete frames before reuse.
// Keep identifiers and costs for the last attempts, not the package bytes.
class ActionPool {
public:
    // Compare the entire resource group, including order. A hash collision
    // must not redirect an actor to a library with a different skeleton.
    struct Id {
        Skin::Sources sources{};
        Id(U single=0):sources{single}{}
        Id(const Skin::Sources& group):sources(group){}
        explicit operator bool()const{return sources[0]!=0;}
        bool operator==(const Id& other)const{return sources==other.sources;}
    };
private:
    struct Entry {
        ActionBook book;
        Id key;U stamp=0;
    };
    struct Cost {
        Id key;
        size_t bytes=0;
    };
    std::array<Entry,6> actors;
    std::array<Cost,96> costs{};
    static constexpr size_t budget=6u*1024*1024;
    U stamp=1,next=0;
    bool pinned(const Entry& e)const{return e.key&&stamp-e.stamp<=2;}
    bool room(size_t size)const{
        if(!size||size>budget)return false;
        bool free=false;
        for(auto& e:actors){
            if(pinned(e))size+=e.book.bytes();
            else free=true;
        }
        return free&&size<=budget;
    }
    void remember(Id key,size_t size){
        for(auto& c:costs)if(c.key==key){c.bytes=size;return;}
        costs[next++%costs.size()]={key,size};
    }
public:
    void frame(){++stamp;}
    const ActionBook* find(Id key){
        if(key)for(auto& e:actors)if(e.key==key){
            e.stamp=stamp;return &e.book;
        }
        return nullptr;
    }
    bool canLoad(Id key)const{
        if(!key)return false;
        for(auto& e:actors)if(e.key==key)return false;
        for(auto& c:costs)if(c.key==key)return room(c.bytes);
        return room(1);
    }
    bool put(Id key,ActionBook&& data){
        if(!key||find(key))return false;
        size_t size=data.actions.empty()?0:data.bytes();
        remember(key,size);
        // Space may have vanished while the reader was working. Do not
        // discard any existing book if this insertion cannot succeed.
        if(!room(size))return false;
        Entry* slot=nullptr;
        for(auto& e:actors){
            if(!e.key){slot=&e;continue;}
            size+=e.book.bytes();
        }
        while(!slot||size>budget){
            Entry* oldest=nullptr;
            for(auto& e:actors)if(e.key&&!pinned(e)&&
                (!oldest||stamp-e.stamp>stamp-oldest->stamp))oldest=&e;
            if(!oldest)return false;
            size-=oldest->book.bytes();
            *oldest={};slot=oldest;
        }
        *slot={std::move(data),key,stamp};
        return true;
    }
};
} // namespace world3d
