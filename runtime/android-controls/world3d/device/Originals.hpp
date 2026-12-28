#pragma once
#include "Pixels.hpp"
#include "UploadScratch.hpp"
#include "LayerLookup.hpp"
#include <algorithm>
#include <vector>
#include <cstdio>
#include <string>
#include <zlib.h>

namespace world3d {
// The compatibility client keeps only its working level. Resolve the matching
// source DDS directly from the installed package, never from a network service.
struct Originals {
    struct Location {
        U crc,adler,offset,stored,decoded,flags,checksum;
        bool operator<(const Location& b)const{
            return crc<b.crc||(crc==b.crc&&adler<b.adler);
        }
    };
    static_assert(sizeof(Location)==28);
    std::vector<Location> table;
    std::vector<Illumination> lights;
    U matchedOffset=0,lit=0;
    UploadScratch<Byte> packed,dds;
    U uploadFrame=0;
    FILE* package=nullptr;
    U promoted=0,ambiguous=0,lookups=0;
    Originals()=default;
    Originals(const Originals&)=delete;
    ~Originals(){if(package)std::fclose(package);}
    bool init(const char* index,const char* data){
        if(!index||!data||package)return false;
        FILE* map=std::fopen(index,"rb");
        if(!map)return false;
        long len=-1;
        if(!std::fseek(map,0,SEEK_END))len=std::ftell(map);
        bool read=false;
        if(len>0&&len<=4*long(MiB)&&len%sizeof(Location)==0&&!std::fseek(map,0,SEEK_SET)){
            table.resize(len/sizeof(Location));
            read=std::fread(table.data(),sizeof(Location),table.size(),map)==table.size();
        }
        std::fclose(map);
        if(!read){table.clear();return false;}
        package=std::fopen(data,"rb");
        if(!package){table.clear();return false;}
        std::sort(table.begin(),table.end());
        std::string extra=std::string(index)+".lights";
        if(auto* info=std::fopen(extra.c_str(),"rb")){
            if(!std::fseek(info,0,SEEK_END)){
                long bytes=std::ftell(info);
                if(bytes>0&&bytes<=long(MiB)&&bytes%sizeof(Illumination)==0&&
                   !std::fseek(info,0,SEEK_SET)){
                    lights.resize(bytes/sizeof(Illumination));
                    if(std::fread(lights.data(),sizeof(Illumination),lights.size(),info)!=lights.size()) lights.clear();
                }
            }
            std::fclose(info);
        }
        return true;
    }
    const Byte* source(const Location& r){
        if(!r.stored||r.stored>2*MiB||r.decoded>2*MiB||r.decoded<128||
           r.offset<16||r.offset>0x7fffffffu-r.stored||r.flags>1||
           std::fseek(package,long(r.offset),SEEK_SET))return nullptr;
        packed.resize(r.stored,uploadFrame);
        if(std::fread(packed.data(),1,r.stored,package)!=r.stored||
           adler32(1,packed.data(),r.stored)!=r.checksum)return nullptr;
        const Byte* d=packed.data();
        if(r.flags){
            dds.resize(r.decoded,uploadFrame);
            uLongf n=r.decoded;
            if(uncompress(dds.data(),&n,d,r.stored)!=Z_OK||n!=r.decoded)return nullptr;
            d=dds.data();
        }else if(r.stored!=r.decoded)return nullptr;
        if(value32(d)!=0x20534444||value32(d+4)!=124||value32(d+76)!=32)return nullptr;
        return d;
    }
    struct SurfaceKey { U crc=0,adler=0; bool ready=false; };
    LayerLookup layers(const Byte* base,const Image& img,SurfaceKey key)const{
        if(lights.empty()||!block(img.format)||!package)return {};
        if(!matchedOffset&&!key.ready){
            if(!base)return {};
            key={U(crc32(0,base,img.bytes)),U(adler32(1,base,img.bytes)),true};
        }
        return LayerLookup::find(lights,matchedOffset,key.crc,key.adler);
    }
    const Byte* layer(const Illumination* selected,Image& result) {
        if(!selected)return nullptr;
        const auto& q=*selected;
        const Byte* d=source({0,0,q.light,q.stored,q.decoded,q.flags&1u,q.checksum});
        if(!d)return nullptr;
        result.width=value32(d+16); result.height=value32(d+12); result.format=value32(d+84);
        if(!block(result.format)||!result.width||!result.height||
           result.width>maxPixels||result.height>maxPixels)return nullptr;
        result.pitch=pitch(result.format,result.width);
        result.bytes=result.pitch*lines(result.format,result.height);
        return result.bytes<=q.decoded-128 ? d+128 : nullptr;
    }
    const Byte* resolve(const Byte* src,Image& m) {
        SurfaceKey unused;
        return resolve(src,m,unused);
    }
    const Byte* resolve(const Byte* src,Image& m,SurfaceKey& surface) {
        matchedOffset=0;
        surface={};
        if(!package||!block(m.format)||m.width>128||m.height>128)return src;
        Location key{U(crc32(0,src,m.bytes)),U(adler32(1,src,m.bytes)),0,0,0,0,0};
        surface={key.crc,key.adler,true};
        ++lookups;
        auto at=std::lower_bound(table.begin(),table.end(),key);
        if(at==table.end()||key<*at)return src;
        const Location& r=*at;
        // A shared mip cannot distinguish two different original assets.
        // Never pick a different weapon, costume or glyph by hash alone.
        for(auto it=at+1;it!=table.end()&&!(key<*it);++it)
            if(r.stored!=it->stored||r.checksum!=it->checksum){++ambiguous;return src;}
        const Byte* d=source(r);
        if(!d||value32(d+84)!=m.format)return src;
        U fullW=value32(d+16),fullH=value32(d+12),levels=value32(d+28);
        if(!fullW||!fullH||fullW>maxPixels||fullH>maxPixels||levels>16)return src;
        U w=fullW,h=fullH,offset=128;
        for(U j=0;j<levels;++j) {
            U bytes=pitch(m.format,w)*lines(m.format,h);
            if(bytes>r.decoded-offset)return src;
            if(w==m.width&&h==m.height){
                if(bytes!=m.bytes||std::memcmp(src,d+offset,bytes)!=0)return src;
                m.width=fullW;m.height=fullH;m.pitch=pitch(m.format,fullW);
                m.bytes=m.pitch*lines(m.format,fullH);
                matchedOffset=r.offset;++promoted;
                return d+128;
            }
            w=std::max(1u,w/2);h=std::max(1u,h/2);offset+=bytes;
        }
        return src;
    }
};
} // namespace world3d
