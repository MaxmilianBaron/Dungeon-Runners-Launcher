#pragma once
#include "Stream.hpp"
#include <algorithm>
namespace world3d {
// A range is reusable only after a successful write and unlock. A discard or
// a write outside the known span must never expose an uninitialised gap.
struct BufferWindow {
    U size=0,first=0,last=0,revision=0;
    bool valid(U offset,U length)const{
        return length&&offset<=size&&length<=size-offset;
    }
    bool contains(U offset,U length)const{
        return offset>=first&&offset<last&&length&&length<=last-offset;
    }
    void invalidate(){first=last=0;++revision;}
    void insert(U offset,U length,bool discard){
        if(!valid(offset,length)){invalidate();return;}
        ++revision;
        if(discard||first==last||offset>last||offset+length<first){
            first=offset;last=offset+length;
        }else{
            first=std::min(first,offset);
            last=std::max(last,offset+length);
        }
    }
};
}
