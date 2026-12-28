#include <cassert>
#include <vector>
#include <cstdio>
#include <algorithm>
#include <string>
#include <cstring>
#include "../device/Stream.hpp"
using namespace world3d;
struct AAssetManager {};
struct AAsset { Byte data[72]{}; size_t pos=0; } file;
static void* AAssetManager_openDir(AAssetManager*,const char*){return nullptr;}
static const char* AAssetDir_getNextFileName(void*){return nullptr;}
static void AAssetDir_close(void*){}
static AAsset* AAssetManager_open(AAssetManager*,const char*,int){file.pos=0;return &file;}
static int AAsset_getLength(AAsset*){return sizeof file.data;}
static int AAsset_read(AAsset* a,void* dest,size_t size){
    assert(a->pos+size<=sizeof a->data);
    std::memcpy(dest,a->data+a->pos,size);a->pos+=size;return int(size);
}
static void AAsset_close(AAsset*){}
static void __android_log_print(int,...){}
static void glCompressedTexImage2D(int,...){}
static void glTexParameteri(int,...){}
enum { AASSET_MODE_STREAMING,ANDROID_LOG_INFO,GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL };
static U crc32(U c,const Byte* data,U size){
    c=~c;
    while(size--){
        c^=*data++;
        for(int i=0;i<8;i++)c=(c>>1)^((0u-(c&1u))&0xedb88320u);
    }
    return ~c;
}
#include "../device/TerrainBlocks.hpp"
int main(){
    AAssetManager manager;
    TerrainBlocks blocks;
    blocks.enabled=true;blocks.assets=&manager;blocks.offsets.insert(72);
    Byte raw[8]{};
    Image input{16,8,2,2,8,bc1,23,9},original=input;
    original.width=original.height=4;
    U header[]={72,4,4,crc32(0,raw,8),48,crc32(0,file.data+24,48)};
    std::memcpy(file.data,header,sizeof header);
    assert(blocks.verify(5,input,72,original,raw)==48);
    U offset=0;
    for(unsigned i=0;i<sizeof input;i++){
        Image wrong=input;
        reinterpret_cast<Byte*>(&wrong)[i]^=1;
        assert(!blocks.restore(5,wrong,offset)&&!offset);
    }
    Image current=input;
    assert(blocks.restore(5,current,offset)==48&&offset==72);
    assert(!std::memcmp(&current,&original,sizeof current));
    blocks.enabled=false;
    assert(!blocks.restore(5,input,offset));
    blocks.enabled=true;
    for(unsigned i=0;i<sizeof file.data;i++){
        blocks.offsets.insert(72);
        assert(blocks.verify(5,input,72,original,raw)==48);
        file.data[i]^=1;
        offset=0;
        assert(!blocks.restore(5,input,offset)&&!offset);
        assert(!blocks.offsets.count(72));
        file.data[i]^=1;
    }
    puts("Verified reload, 32 descriptor mutations, disabled path and 72 corruptions passed");
}
