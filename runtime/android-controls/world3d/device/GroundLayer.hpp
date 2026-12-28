#pragma once
#include "Landscape.hpp"
#include "Border.hpp"
#include "Gles.hpp"

namespace world3d {
// The old view frustum does not contain the left and right rails of a phone.
// Supply the missing ground from the player's installed map. A different area,
// a changed tile transform, or a missing texture immediately selects live data.
struct GroundLayer {
    struct Paint {GLuint grass=0,stone=0,soil=0;};
    struct Draw {U tile;bool supplied;U side=0;};
    Package package;
    Landscape map;
    GLuint vb=0;
    bool complete=false,parsed=false;
    U* progress=nullptr;
    void mark(U stage)const{if(progress)store(progress,stage);}
    U matched=0,extra=0,textureBytes=0,generated=0,drawCalls=0;
    struct Texture {GLuint handle=0;U bytes=0,stamp=0;bool core=false,opaque=false,masked=false;};
    std::unordered_map<U,Texture> images;
    struct Bound {U offset;GLuint gl;bool opaque;};
    std::vector<Bound> active;
    struct Seen {U tile,image;};
    std::vector<Seen> witnessed;
    std::array<Byte,128> selected{};
    U borrowed=0;
    std::vector<Paint> brushes;
    std::vector<Draw> visible,sides;
    // Clip supplementary stone floors and walls to the margins outside the
    // original viewport, preserving its depth, shading and interaction area.
    float halfView=1;
    U sideTiles=0,outlineVersion=0;
    struct Outline { Border corners; unsigned mask=0; Byte live=0; };
    std::vector<Outline> outlines;
    Matrix priorView{};
    float priorSpan=0;
    int width=0,height=0,clipLeft=0,clipBottom=0,clipRight=0,clipTop=0;
    void viewport(int w,int h,int left,int bottom,int right,int top){
        width=w;height=h;
        clipLeft=left;clipBottom=bottom;clipRight=right;clipTop=top;
    }
    std::vector<Byte> replaced;
    void release(){
        for(auto& entry:images)glDeleteTextures(1,&entry.second.handle);
        images.clear();brushes.clear();active.clear();
        glDeleteBuffers(1,&vb);vb=0;
        textureBytes=0;
    }
    void reset(){
        release();
        map.clear();
        outlines.clear();priorSpan=0;outlineVersion=0;
        visible.clear();replaced.clear();
        complete=parsed=false;matched=extra=generated=0;
    }
    GLuint texture(U row,ImageCache& cache,bool core=false,bool solid=false){
        if(!row)return 0;
        if(!core){
            const U location=package.location(row);
            for(const auto& item:active)if(item.offset==location){
                if(solid&&!item.opaque)return 0;
                ++borrowed;
                return item.gl;
            }
        }
        auto& state=images[row];
        if(solid&&state.masked)return 0;
        state.stamp=cache.clock;
        state.core|=core;
        auto& handle=state.handle;
        if(handle)return !solid||state.opaque?handle:0;
        auto& bytes=map.data;
        mark(4);
        if(!package.load(row,2*MiB,bytes)||bytes.size()<128)return 0;
        auto header=bytes.data();
        if(value32(header)!=0x20534444||value32(header+4)!=124||value32(header+76)!=32)return 0;
        Image t{};
        t.width=value32(header+16);t.height=value32(header+12);t.format=value32(header+84);
        if(!block(t.format)||!t.width||!t.height||t.width>maxPixels||t.height>maxPixels)return 0;
        t.pitch=pitch(t.format,t.width);
        t.bytes=t.pitch*lines(t.format,t.height);
        U cost=t.width*t.height*4u*4u/3u;
        if(t.bytes>bytes.size()-128||cost>16*MiB)return 0;
        cache.rgba8.resize(t.width*t.height,cache.clock);
        mark(5);
        state.opaque=decode(t,header+128,cache.rgba8.data());
        if(solid&&!state.opaque){state.masked=true;return 0;}
        while(textureBytes+cost>16*MiB){
            Texture* victim=nullptr;
            for(auto& pair:images){
                auto& item=pair.second;
                if(item.core||!item.handle||item.stamp==cache.clock)continue;
                if(!victim||U(cache.clock-item.stamp)>U(cache.clock-victim->stamp))victim=&item;
            }
            if(!victim)return 0;
            glDeleteTextures(1,&victim->handle);
            textureBytes-=victim->bytes;
            *victim={};
        }
        mark(6);
        handle=texture2D(t.width,t.height,cache.rgba8.data());
        mark(7);
        glGenerateMipmap(GL_TEXTURE_2D);
        mark(8);
        if(glGetError()!=GL_NO_ERROR){glDeleteTextures(1,&handle);handle=0;}
        else {textureBytes+=cost;state.bytes=cost;}
        return handle;
    }
    // Only the scene worker owns the package cursor and the unpacked
    // terrain. Idle work stops before touching any GL resources or the
    // exchange buffer. A map that has never been observed is never loaded.
    bool pending(U key)const{
        return !parsed&&!complete&&key&&map.zone==key&&package.file;
    }
    void readAhead(){
        if(!complete&&!parsed)parsed=map.step(package,2);
    }
    bool ready(U key,ImageCache& cache,U effort){
        if(!package.file||!key)return false;
        if(map.zone!=key){
            reset();
            if(!map.begin(package,key)){complete=true;return false;}
            generated=map.generated;
        }
        if(complete)return vb!=0;
        mark(2);
        if(!parsed)parsed=map.step(package,effort);
        if(!parsed)return false;
        mark(3);
        complete=true;
        map.pending.clear();
        std::vector<Byte>().swap(map.modelData);
        if(map.bytes.empty()||map.rooms.failed||
           (map.generated?map.rooms.samples.empty():map.tiles.empty()))return false;
        glActiveTexture(GL_TEXTURE0);
        brushes.resize(map.paint.size());
        // Never displace a required ground texture to load a side tile.
        for(size_t i=0;i<map.paint.size();++i){
            const auto& material=map.paint[i];
            if(material.plain||map.generated)continue;
            Paint p{texture(material.grass,cache,true),texture(material.stone,cache,true),texture(material.soil,cache,true)};
            if(!p.grass||!p.soil||(material.stone&&!p.stone))p={};
            brushes[i]=p;
        }
        std::vector<Byte>().swap(map.data);
        mark(9);
        glGenBuffers(1,&vb);
        glBindBuffer(GL_ARRAY_BUFFER,vb);
        glBufferData(GL_ARRAY_BUFFER,map.bytes.size(),map.bytes.data(),GL_STATIC_DRAW);
        if(glGetError()!=GL_NO_ERROR){release();return false;}
        return true;
    }
    void prepare(U key,const Byte* src,const Mesh* meshes,U count,const Matrix& vp,ImageCache& cache,MeshPool arena={},U effort=4,U generation=0){
        matched=extra=sideTiles=0;
        visible.clear();sides.clear();witnessed.clear();
        replaced.assign(count,0);
        mark(1);
        if(!ready(key,cache,effort))return;
        mark(10);
        if(map.generated)map.locate(src,meshes,count,arena,generation);
        bool fresh=outlines.size()!=map.tiles.size()||outlineVersion!=map.rooms.revision;
        if(fresh){
            outlines.resize(map.tiles.size());
            outlineVersion=map.rooms.revision;
            for(size_t j=0;j<map.tiles.size();++j){
                const auto& t=map.tiles[j];
                outlines[j].corners.set(t.model,map.surfaces[t.surface].bounds);
                outlines[j].live=0;
            }
        }
        bool stationary=!fresh&&priorSpan==halfView&&!std::memcmp(&vp,&priorView,sizeof(vp));
        priorView=vp;
        priorSpan=halfView;
        bool reuse=map.generated&&map.repeated&&!fresh;
        Landscape::Anchors anchors;
        std::array<U,256> first{};
        std::array<U,maxCalls> next;
        auto bucket=[](U vertices,U faces){return (vertices*31+faces)&255;};
        if(count>next.size())return;
        if(!reuse||!stationary)for(U j=0;j<count;++j){
            auto& m=meshes[j];
            if(m.source>1)continue;
            auto& head=first[bucket(m.vertices,m.triangles)];
            next[j]=head;head=j+1;
        }
        for(U j=0;j<map.tiles.size();++j){
            auto& t=map.tiles[j];
            auto& chunk=map.surfaces[t.surface];
            const bool edge=map.generated||map.paint[chunk.image].plain;
            if(!edge&&!brushes[chunk.image].grass)continue;
            auto& outline=outlines[j];
            if(!stationary)outline.mask=outline.corners.projectTo(vp,halfView);
            if(!reuse)outline.live=0;
            if(!outline.mask)continue;
            bool present=reuse&&outline.live==1;
            if(present)++matched;
            if(!reuse||!outline.live)for(U link=first[bucket(chunk.count,chunk.triangles)];link;link=next[link-1]){
                U k=link-1;
                if(replaced[k]||!map.matches(src,meshes[k],t,arena))continue;
                if(t.optional){
                    if(!map.corresponding(src,meshes[k],t.surface,arena,true))continue;
                    witnessed.push_back({j,meshes[k].material});
                }
                present=true;
                ++matched;
                if(edge)break;
                replaced[k]=1;
            }
            outline.live=present?1:2;
            if(present)anchors.observe(t.model);
            if(edge){
                if(present||!t.canExtend()||halfView>=1.f)continue;
                bool left=(outline.mask&Border::left)!=0;
                bool right=(outline.mask&Border::right)!=0;
                if(!left&&!right)continue;
                if(left)sides.push_back({j,false,1});
                if(right)sides.push_back({j,false,2});
                ++sideTiles;
            }else visible.push_back({j,present});
            if(!present)++extra;
        }
        // Never paint a guessed layout during a transition or when the
        // directory is newer than the running client.
        if(!anchors.confirmed){
            visible.clear();sides.clear();witnessed.clear();
            std::fill(replaced.begin(),replaced.end(),0);
            matched=extra=sideTiles=0;
            return;
        }
    }
    bool hasReceivers()const{
        // Non-blended floors are only rail extensions, appended after the
        // main landscape. They retain the original depth comparison.
        return vb&&!visible.empty()&&visible.front().side==0;
    }
    void prepareEdges(ImageCache& cache,U count){
        borrowed=0;
        // Image ids are resolved after culling. Only a package identity
        // sampled on this frame can authorize a randomly selected floor.
        for(auto hit:witnessed){
            auto& tile=map.tiles[hit.tile];
            const auto& paint=map.paint[map.surfaces[tile.surface].image];
            U row=paint.plain?paint.soil:paint.grass;
            U offset=0;
            if(hit.image&&hit.image<=count){
                const auto& image=cache.entries[hit.image];
                if(image.stamp==cache.clock&&image.gl)offset=image.packageOffset;
            }
            tile.observe(offset,package.location(row));
        }
        if(sides.empty())return;
        // ImageCache stamped the complete visible set before this pass.
        // Never keep a borrowed handle in the owning cache or reuse it on
        // a subsequent frame, even when the previous image is still live.
        active.clear();
        for(U i=1;i<=count;++i){
            const auto& entry=cache.entries[i];
            if(entry.stamp==cache.clock&&entry.gl&&entry.packageOffset)
                active.push_back({entry.packageOffset,entry.gl,entry.opaque});
        }
        glActiveTexture(GL_TEXTURE0);
        selected.fill(0);
        auto missing=[&](Draw d){
            auto& chunk=map.surfaces[map.tiles[d.tile].surface];
            if(chunk.image>=selected.size())return true;
            auto& image=brushes[chunk.image];
            if(!selected[chunk.image]){
                selected[chunk.image]=1;
                const auto& m=map.paint[chunk.image];
                GLuint grass=texture(m.grass,cache,false,m.checkOpacity);
                image={grass,texture(m.stone,cache),m.soil==m.grass?grass:texture(m.soil,cache)};
                if(!image.soil||!image.grass||(m.stone&&!image.stone))image={};
            }
            return !image.grass;
        };
        sides.erase(std::remove_if(sides.begin(),sides.end(),missing),sides.end());
        // Count actual new tiles, not the two scissor passes of a wide tile.
        U accepted=0,last=~U(0);
        for(auto& draw:sides)if(draw.tile!=last){++accepted;last=draw.tile;}
        extra=extra-sideTiles+accepted;
        sideTiles=accepted;
        // Only fully opaque supplementary surfaces are eligible. The regular
        // live and vertex-blended passes retain their original ordering.
        std::sort(sides.begin(),sides.end(),[&](Draw a,Draw b){
            if(a.side!=b.side)return a.side<b.side;
            U x=map.tiles[a.tile].surface,y=map.tiles[b.tile].surface;
            return x==y?a.tile<b.tile:x<y;
        });
        visible.insert(visible.end(),sides.begin(),sides.end());
    }
    void draw(ImageCache& cache,GLint model,GLint material,GLint tint,GLint mask,GLint glow,bool instanced=false){
        drawCalls=0;
        if(visible.empty())return;
        glBindBuffer(GL_ARRAY_BUFFER,vb);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,vb);
        glEnable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);glDisable(GL_CULL_FACE);
        for(int i=0;i<4;i++)glEnableVertexAttribArray(i);
        glUniform4f(tint,1.f,1.f,1.f,1.f);
        glUniform1f(mask,0.f);glUniform1f(glow,0.f);
        U last=~U(0);
        std::array<Matrix,32> batch;
        int gap=int(std::max(0.f,1.f-halfView)*.5f*width);
        bool restore=clipLeft||clipBottom||clipTop!=height||clipRight!=width;
        U side=0;
        for(size_t i=0;i<visible.size();){
            const auto part=visible[i++];
            if(part.side!=side){
                int left=part.side==1?0:width-gap;
                int lo=std::max(clipLeft,left),hi=std::min(clipRight,left+gap);
                if(hi<=lo)continue;
                if(!side&&!restore)glEnable(GL_SCISSOR_TEST);
                glScissor(lo,clipBottom,hi-lo,clipTop-clipBottom);
                side=part.side;
            }
            auto& t=map.tiles[part.tile];
            auto& s=map.surfaces[t.surface];
            if(last!=s.image) {
                last=s.image;
                const auto& p=brushes[last];
                glActiveTexture(GL_TEXTURE5);glBindSampler(5,cache.samplers[map.paint[last].clamp?3:0]);
                glBindTexture(GL_TEXTURE_2D,p.soil);
                glActiveTexture(GL_TEXTURE1);glBindSampler(1,cache.samplers[0]);
                glBindTexture(GL_TEXTURE_2D,p.stone?p.stone:cache.white);
                glActiveTexture(GL_TEXTURE0);glBindSampler(0,cache.samplers[map.paint[last].clamp?3:0]);
                glBindTexture(GL_TEXTURE_2D,p.grass);
                glUniform4f(material,0.f,0.f,map.paint[last].plain?0.f:p.stone?4.f:3.f,1.f);
            }
            // Preserve the original draw order. Only consecutive identical
            // surfaces with different placement are safe to coalesce.
            size_t count=1;
            batch[0]=t.model;
            if(instanced){
                while(i<visible.size() && count<batch.size()){
                    const auto& next=map.tiles[visible[i].tile];
                    if(next.surface!=t.surface||visible[i].side!=side)break;
                    batch[count++]=next.model;
                    ++i;
                }
            }
            glUniformMatrix4fv(model,GLsizei(count),GL_FALSE,batch[0].a);
            auto at=[&](U off){return reinterpret_cast<const void*>(uintptr_t(s.offset+off));};
            glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,36,at(0));
            glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,36,at(12));
            glVertexAttribPointer(2,4,GL_UNSIGNED_BYTE,GL_TRUE,36,at(24));
            glVertexAttribPointer(3,2,GL_FLOAT,GL_FALSE,36,at(28));
            ++drawCalls;
            if(instanced)glDrawElementsInstanced(GL_TRIANGLES,GLsizei(s.triangles*3),
                                                GL_UNSIGNED_SHORT,at(s.count*36),GLsizei(count));
            else glDrawElements(GL_TRIANGLES,GLsizei(s.triangles*3),GL_UNSIGNED_SHORT,at(s.count*36));
            cache.submit(drawCalls);
        }
        if(side){
            if(restore)glScissor(clipLeft,clipBottom,clipRight-clipLeft,clipTop-clipBottom);
            else glDisable(GL_SCISSOR_TEST);
        }
    }
};
}
