#pragma once
#include <dirent.h>
#include "VerifiedMaterial.hpp"
#include <unordered_set>

namespace world3d {
struct TerrainBlocks {
    std::string folder;
    std::unordered_set<U> offsets;
    std::vector<Byte> bytes;
    bool enabled=false;
    U hits=0,reused=0;
    std::vector<VerifiedMaterial> verified;
    AAssetManager* assets=nullptr;
    void open(const char* index,AAssetManager* mgr){
        if(auto* dir=AAssetManager_openDir(mgr,"world3d")){
            while(auto* name=AAssetDir_getNextFileName(dir)){
                unsigned offset=0;
                int end=0;
                if(std::sscanf(name,"terrain-%u.astc%n",&offset,&end)==1&&end&&
                   !name[end]&&offset&&offsets.size()<4096)offsets.insert(offset);
            }
            AAssetDir_close(dir);
        }
        if(!offsets.empty()){
            assets=mgr;
            __android_log_print(ANDROID_LOG_INFO,"WorldDisplay","APK terrain entries %u",unsigned(offsets.size()));
            return;
        }
        if(!index)return;
        folder=std::string(index)+".astc/";
        DIR* dir=opendir(folder.c_str());
        if(!dir)return;
        while(auto* entry=readdir(dir)){
            unsigned offset;
            if(std::sscanf(entry->d_name,"%u",&offset)==1&&offset&&offsets.size()<4096)
                offsets.insert(offset);
        }
        closedir(dir);
    }
    U read(U offset,U width,U height,U expected){
        if(!enabled||!offset||!offsets.count(offset)||!width||!height||
           width>1024||height>1024)return 0;
        U size=0;
        for(U w=width,h=height;;w=std::max(1u,w/2),h=std::max(1u,h/2)){
            size+=16*((w+3)/4)*((h+3)/4);
            if(w==1&&h==1)break;
        }
        const auto name=std::to_string(offset)+".astc";
        U header[6]{};
        bytes.resize(size);
        bool loaded=false;
        if(assets){
            if(auto* a=AAssetManager_open(assets,("world3d/terrain-"+name).c_str(),AASSET_MODE_STREAMING)){
                loaded=AAsset_getLength(a)==off_t(sizeof(header)+size)&&
                    AAsset_read(a,header,sizeof(header))==int(sizeof(header))&&
                    AAsset_read(a,bytes.data(),size)==int(size);
                AAsset_close(a);
            }
        }else if(FILE* file=std::fopen((folder+name).c_str(),"rb")){
            loaded=std::fread(header,sizeof(header),1,file)==1&&
                std::fread(bytes.data(),1,size,file)==size&&std::fgetc(file)==EOF;
            std::fclose(file);
        }
        bool ok=loaded&&header[0]==offset&&header[1]==width&&header[2]==height&&
            header[3]==expected&&header[4]==size&&header[5]==crc32(0,bytes.data(),size);
        if(!ok)offsets.erase(offset);
        return ok?size:0;
    }
    U restore(U slot,Image& image,U& offset){
        if(!enabled||slot>=verified.size())return 0;
        auto& m=verified[slot];
        if(!m.matches(image))return 0;
        U size=read(m.offset,m.width,m.height,m.crc);
        if(!size){m.offset=0;return 0;}
        offset=m.offset;
        image.width=m.width;image.height=m.height;
        image.pitch=pitch(image.format,m.width);
        image.bytes=image.pitch*lines(image.format,m.height);
        if(++reused==1||reused%128==0)
            __android_log_print(ANDROID_LOG_INFO,"WorldDisplay","Verified ASTC reloads %u",reused);
        return size;
    }
    U verify(U slot,const Image& input,U offset,const Image& t,const Byte* raw){
        if(!enabled||!offset||!offsets.count(offset))return 0;
        const U crc=U(crc32(0,raw,t.bytes));
        const U size=read(offset,t.width,t.height,crc);
        if(size&&slot<maxImages){
            if(verified.size()<=slot)verified.resize(slot+1);
            verified[slot]={input,offset,crc,t.width,t.height};
        }
        return size;
    }
    void upload(U w,U h){
        U pos=0;
        for(U level=0;;++level){
            U n=16*((w+3)/4)*((h+3)/4);
            glCompressedTexImage2D(GL_TEXTURE_2D,level,0x93B0,w,h,0,n,bytes.data()+pos);
            pos+=n;
            if(w==1&&h==1){
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,level);
                break;
            }
            w=std::max(1u,w/2);h=std::max(1u,h/2);
        }
    }
};
}
