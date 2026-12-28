#pragma once
#include "Pixels.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
#include <zlib.h>

namespace world3d {
#ifdef DR_RUST_PACKAGE
struct PkiRange { U offset,count; };
struct PkiChunk { U checksum,stored,offset,decoded,compressed; };
struct PkiRecord {
    U key,row;
    bool operator<(const PkiRecord& other)const{return key<other.key;}
};
static_assert(sizeof(PkiRange)==8 && sizeof(PkiRecord)==8 && sizeof(PkiChunk)==20);
extern "C" U dr_pki_directory(const Byte*,U,PkiRange*);
extern "C" U dr_pki_fill(const Byte*,U,U,PkiRange,PkiRecord*);
extern "C" U dr_pki_find(const Byte*,U,U,const PkiRecord*,U,U,const Byte*,U);
extern "C" U dr_pki_location(const Byte*,U,U,U);
extern "C" bool dr_pki_chunk(const Byte*,U,U,U,U,U,PkiChunk*);
#endif
// Read-only directory of the locally installed, already validated client.
// Resources stay in their original package. No map data travels with the APK.
struct Package {
    using Text=std::string_view;
#ifdef DR_RUST_PACKAGE
    using Record=PkiRecord;
#else
    struct Record {
        U key,row;
        bool operator<(const Record& r)const{return key<r.key;}
    };
#endif
    static constexpr int Images=2, Models=5, Materials=10, Entities=13, Rooms=14, Layouts=15;
    static constexpr U kinds=21,step=44;
    static Byte lower(Byte c){return c>='A'&&c<='Z'?c+32:c;}
    static U hash(Text text){
        U value=2166136261u;
        for(Byte c:text)value=(value^lower(c))*16777619u;
        return value;
    }
    static bool equal(Text l,Text r){
        if(l.size()!=r.size())return false;
        for(size_t i=0;i<l.size();++i)if(lower(l[i])!=lower(r[i]))return false;
        return true;
    }
    std::array<std::vector<Record>,kinds> table;
    std::vector<Byte> directory;
    FILE* file=nullptr;
    U extent=0,strings=0;
    Package()=default;
    Package(const Package&)=delete;
    Package& operator=(const Package&)=delete;
    ~Package(){close();}
    void close(){
        if(file)std::fclose(file);
        file=nullptr;
        extent=strings=0;
        for(auto& list:table)std::vector<Record>().swap(list);
        std::vector<Byte>().swap(directory);
    }
    Text name(U row)const{
        if(!row||row+step<row||row+step>strings||strings>directory.size())return {};
        U offset=value32(directory.data()+row);
        if(offset>=directory.size()-strings)return {};
        const char* text=reinterpret_cast<const char*>(directory.data()+strings+offset);
        const char* end=static_cast<const char*>(std::memchr(text,0,std::min<size_t>(256,directory.size()-strings-offset)));
        return end?Text(text,end-text):Text{};
    }
    bool catalog(){
#ifdef DR_RUST_PACKAGE
        PkiRange ranges[kinds]{};
        strings=dr_pki_directory(directory.data(),U(directory.size()),ranges);
        if(!strings)return false;
        for(U i:{Images,Models,Materials,Entities,Rooms,Layouts}){
            auto& out=table[i];
            out.resize(ranges[i].count);
            out.resize(dr_pki_fill(directory.data(),U(directory.size()),strings,ranges[i],out.data()));
            std::sort(out.begin(),out.end());
        }
#else
        if(directory.size()<88)return false;
        U total=0;
        for(U i=0;i<kinds;++i) {
            U n=value32(directory.data()+i*4);
            if(n>100000 || total+n>(directory.size()-88)/step)return false;
            total+=n;
        }
        strings=88+total*step;
        if(value32(directory.data()+strings-4)!=directory.size()-strings)return false;
        U row=84;
        for(U i=0;i<kinds;++i) {
            U count=value32(directory.data()+i*4);
            auto& list=table[i];
            if(i!=Images&&i!=Models&&i!=Materials&&i!=Entities&&i!=Rooms&&i!=Layouts){row+=step*count;continue;}
            list.reserve(count);
            for(U j=0;j<count;++j,row+=step){
                Text n=name(row);
                if(n.empty())continue;
                list.push_back({hash(n),row});
            }
            std::sort(list.begin(),list.end());
        }
#endif
        return true;
    }
    bool open(const char* path) {
        close();
        if(!path)return false;
        std::string index(path);
        if(index.size()<4||!equal(Text(index).substr(index.size()-4),".pkg"))return false;
        index.replace(index.size()-4,4,".pki");
        FILE* pki=std::fopen(index.c_str(),"rb");
        if(!pki)return false;
        long len=std::fseek(pki,0,SEEK_END)?-1:std::ftell(pki);
        std::vector<Byte> bytes;
        if(len>24&&len<=2*long(MiB)&&!std::fseek(pki,0,SEEK_SET)){
            bytes.resize(len);
            if(std::fread(bytes.data(),1,bytes.size(),pki)!=bytes.size())bytes.clear();
        }
        std::fclose(pki);
        if(bytes.empty()||value32(bytes.data())!=3||value32(bytes.data()+4)!=1)return false;
        file=std::fopen(path,"rb");
        if(!file)return false;
        Byte tag[16];
        long size=std::fread(tag,1,16,file)==16&&std::memcmp(tag,bytes.data()+8,16)==0&&
                  !std::fseek(file,0,SEEK_END)?std::ftell(file):-1;
        if(size<16||size>2147483647L){close();return false;}
        extent=U(size);
        bool read=false;
        for(U cap=3*MiB;cap<=8*MiB;cap+=5*MiB){
            directory.resize(cap);
            uLongf amount=cap;
            if(uncompress(directory.data(),&amount,bytes.data()+24,uLongf(bytes.size()-24))==Z_OK){
                directory.resize(amount); read=catalog();break;
            }
        }
        if(!read)close();
        return read;
    }
    U find(U kind,U key,Text expected={})const{
        if(kind>=kinds||!file)return 0;
        const auto& list=table[kind];
#ifdef DR_RUST_PACKAGE
        return dr_pki_find(directory.data(),U(directory.size()),strings,list.data(),U(list.size()),key,
                           reinterpret_cast<const Byte*>(expected.data()),U(expected.size()));
#else
        auto first=std::lower_bound(list.begin(),list.end(),Record{key,0});
        U row=0;
        for(;first!=list.end()&&first->key==key;++first){
            if(!expected.empty()&&!equal(expected,name(first->row)))continue;
            if(row)return 0;
            row=first->row;
        }
        return row;
#endif
    }
    U find(U kind,Text key)const{return find(kind,hash(key),key);}
    U location(U row)const{
#ifdef DR_RUST_PACKAGE
        return dr_pki_location(directory.data(),U(directory.size()),strings,row);
#else
        return row>=84&&row<strings&&(row-84)%step==0&&row+step<=strings-4 ?
               value32(directory.data()+row+12):0;
#endif
    }
    struct Chunk {
        U decoded=0,compressed=0,checksum=0;
        std::vector<Byte> bytes;
        bool unpack(std::vector<Byte>& out){
            out.clear();
            if(bytes.empty()||adler32(1,bytes.data(),U(bytes.size()))!=checksum)return false;
            if(!compressed){out.swap(bytes);return true;}
            out.resize(decoded);
            uLongf amount=decoded;
            if(uncompress(out.data(),&amount,bytes.data(),U(bytes.size()))!=Z_OK||amount!=decoded){
                out.clear();return false;
            }
            return true;
        }
    };
    bool read(U row,U limit,Chunk& item){
        item.bytes.clear();
#ifdef DR_RUST_PACKAGE
        PkiChunk info{};
        if(!file||!dr_pki_chunk(directory.data(),U(directory.size()),strings,row,extent,limit,&info)||
           std::fseek(file,long(info.offset),SEEK_SET))return false;
        const U stored=info.stored;
        item.decoded=info.decoded;item.compressed=info.compressed;item.checksum=info.checksum;
#else
        U off=location(row);
        if(!file||off<16||off>=extent)return false;
        auto r=directory.data()+row;
        U stored=value32(r+8),decoded=value32(r+16),compressed=value32(r+20);
        if(stored==0||stored>extent-off||stored>limit||decoded==0||decoded>limit||
           limit>16*MiB||compressed>1||(!compressed&&stored!=decoded)||std::fseek(file,long(off),SEEK_SET))return false;
        item.decoded=decoded;item.compressed=compressed;item.checksum=value32(r+4);
#endif
        item.bytes.resize(stored);
        if(std::fread(item.bytes.data(),1,stored,file)==stored)return true;
        item.bytes.clear();return false;
    }
    bool load(U row,U limit,std::vector<Byte>& out){
        out.clear();
        Chunk item;
        return read(row,limit,item)&&item.unpack(out);
    }
    static Text view(const std::vector<Byte>& bytes){
        return bytes.empty()?Text{}:Text(reinterpret_cast<const char*>(bytes.data()),bytes.size());
    }
};
}
