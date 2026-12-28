#pragma once
#include "Stream.hpp"
namespace world3d {
// The drawing thread retains no COM references. Buffer serials are unique
// for a resource's lifetime. Any write changes its revision. Promote only
// after seeing an unchanged indexed range in at least two separate frames.
struct MeshBank {
    struct Range {
        U vb,ib,verticesVersion,indicesVersion;
        U start,first,n,offset,tri,step;
        U hash()const{
            return mix(mix(mix(mix(vb,ib),start),offset),mix(first,n));
        }
        bool operator==(const Range& r)const{
            return vb==r.vb&&ib==r.ib&&verticesVersion==r.verticesVersion&&
                indicesVersion==r.indicesVersion&&start==r.start&&first==r.first&&
                n==r.n&&offset==r.offset&&tri==r.tri&&step==r.step;
        }
    };
    struct Record {Range range; U seen,stored;};
    Record table[2048]{};
    // Distinct resources can contain the very same scenery. Share only
    // immutable, byte-identical data. The sampled key is a lookup hint.
    struct Stored {U start,length;};
    Stored canonical[1024]{};
    U collapsed=0;
    Byte* dst=nullptr;
    U size=0,hits=0,saved=0;
    void reset(Byte* to){
        std::memset(table,0,sizeof(table));
        std::memset(canonical,0,sizeof(canonical));
        dst=to;size=hits=saved=collapsed=0;
    }
    template<class Pack>
    U reuse(const Range& key,U number,U length,Pack pack){
        if(!dst||!number||!key.vb||!key.ib||!key.verticesVersion||!key.indicesVersion||
           !length||(length&3)||length>bankCapacity)return 0;
        U h=key.hash();
        Record* pending=nullptr;
        for(U j=0;j<8;++j){
            Record& rec=table[((h^(h>>16))+j)&2047];
            if(!rec.seen){pending=&rec;break;}
            if(!(rec.range==key)){
                if(!rec.stored && number-rec.seen>=3)pending=&rec;
                continue;
            }
            if(rec.stored){
                ++hits;saved+=length;
                return rec.stored;
            }
            if(rec.seen==number||length>bankCapacity-size||!pack(dst+size))return 0;
            const Byte* data=dst+size;
            U keyOfBytes=length;
            for(U k=0;k<8;++k)keyOfBytes=mix(keyOfBytes,data[(length-1)*k/7]);
            Stored& old=canonical[(keyOfBytes^(keyOfBytes>>16))&1023];
            if(old.length==length&&!std::memcmp(data,dst+old.start,length)){
                rec.stored=capacity+old.start;
                collapsed+=length;
            }else{
                old={size,length};
                rec.stored=capacity+size;
                size+=length;
            }
            return rec.stored;
        }
        if(pending&&length<=bankCapacity-size)*pending={key,number,0};
        return 0;
    }
};
}
