#pragma once
#include "Gles.hpp"
#include "ChatCrop.hpp"
#include "HudScene.hpp"
#include <memory>

namespace world3d {
// The UI is separate from all world lighting and motion interpolation. It is
// rasterised at physical pixel density once per new original game frame.
struct PanelSurface {
    GLuint target=0,color=0;
    int width=0,height=0;
    void dispose(){
        glDeleteTextures(1,&color);color=0;
        glDeleteFramebuffers(1,&target);target=0;
        width=height=0;
    }
    bool make(int w,int h){
        if(target&&width==w&&height==h)return true;
        dispose();
        if(w<=0||h<=0)return false;
        color=texture2D(w,h,nullptr);
        glGenFramebuffers(1,&target);
        glBindFramebuffer(GL_FRAMEBUFFER,target);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,color,0);
        bool complete=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        if(!complete){dispose();return false;}
        width=w;height=h;
        return true;
    }
};

struct HudTarget : PanelSurface {
    bool visible=false;
    PanelSurface history;
    unsigned idle=0;
    bool enlarged=false;
    uint64_t ticket=0;
    void dispose(){
        PanelSurface::dispose();
        history.dispose();
        ticket=0;
        visible=enlarged=false;
        idle=0;
    }
    void draw(int w,int h,GLuint compose,bool reading=false)const{
        if(!visible)return;
        int left=(w-width)/2,bottom=(h-height)/2;
        glViewport(left,bottom,width,height);
        glUseProgram(compose);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,color);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
        glDrawArrays(GL_TRIANGLES,0,3);
        ChatCrop box;
        if(reading&&box.fit(width,height)){
            int x=left+box.x,y=bottom+box.y,k=box.edge;
            glEnable(GL_SCISSOR_TEST);
            glScissor(x-k,y-k,box.width+2*k,box.height+2*k);
            glClearColor(.62f,.43f,.19f,1.f);glClear(GL_COLOR_BUFFER_BIT);
            glScissor(x,y,box.width,box.height);
            glClearColor(.095f,.071f,.050f,1.f);glClear(GL_COLOR_BUFFER_BIT);
            if(enlarged&&history.color){
                glViewport(x,y,box.width,box.height);
                glBindTexture(GL_TEXTURE_2D,history.color);
            }else{
                // Respond immediately, before the next game frame rerasterises
                // the text and icons at reading size.
                glViewport(x,y-box.shift,box.worldWidth,box.worldHeight);
            }
            glDrawArrays(GL_TRIANGLES,0,3);
            glDisable(GL_SCISSOR_TEST);
            glClearColor(0,0,0,0);
        }
        glDisable(GL_BLEND);
        glViewport(0,0,w,h);
    }
};
struct HudLayer : HudTarget {
    struct Atlas {
        GLuint texture=0;
        U width=0,height=0,format=0;
        U mark=0,source=0;
        uint64_t revision=0;
        std::unique_ptr<Byte[]> prior;
        U saved=0;
    };
    Atlas atlases[maxDynamic]{};
    HudHistory commands;
    std::unique_ptr<Panel[]> panels;
    U panelCapacity=0;
    uint64_t revision=0;
    U issued=0,pixels=0;
    GLuint painter=0,compose=0,iconSampler=0;
    GLint matrix=-1,pixel=-1,blend=-1,tint=-1;
    U serial=0,remembered=0,copied=0,reused=0;
    void release(Atlas& a){
        glDeleteTextures(1,&a.texture);
        remembered-=a.saved;
        a=Atlas{};
    }
    GLuint icon[maxCalls]{},mask[maxCalls]{};
    bool init(AAssetManager* mgr){
        painter=program(mgr,"world3d/panels.vert","world3d/panels.frag");
        compose=program(mgr,"world3d/panels-compose.vert","world3d/panels-compose.frag");
        if(!painter||!compose)return false;
        glUseProgram(painter);
        matrix=glGetUniformLocation(painter,"matrix");
        pixel=glGetUniformLocation(painter,"pixel");
        tint=glGetUniformLocation(painter,"constantColor");
        blend=glGetUniformLocation(painter,"combine");
        glUniform1i(glGetUniformLocation(painter,"icon"),0);
        glUniform1i(glGetUniformLocation(painter,"stencil"),1);
        glUseProgram(compose);
        glUniform1i(glGetUniformLocation(compose,"gui"),0);
        glGenSamplers(1,&iconSampler);
        glSamplerParameteri(iconSampler,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glSamplerParameteri(iconSampler,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glSamplerParameteri(iconSampler,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glSamplerParameteri(iconSampler,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        return glGetError()==GL_NO_ERROR;
    }
    void reset(){
        for(auto& a:atlases)release(a);
        commands.clear();
        panels.reset();panelCapacity=0;
        dispose();
    }
    void destroy(){
        reset();glDeleteProgram(painter);glDeleteProgram(compose);
        glDeleteSamplers(1,&iconSampler);
        painter=compose=iconSampler=0;
    }
    void retire(U pressure){
        for(auto& a:atlases)if(a.texture&&serial-a.mark>(pressure?2u:10u)){
            release(a);
        }
    }
    GLuint get(U ref,const Byte* src,const Frame& f,Pipe& pipe,ImageCache& cache,uint64_t& change){
        if(!(ref&dynamicId)){
            GLuint id=cache.get(ref,pipe,f,true);
            change=id;
            return id;
        }
        Image t{};
        if(!dynamicImage(ref,src,f,t))return 0;
        auto& a=atlases[t.key-1];
        if(a.mark==serial){
            change=a.revision;
            return a.source==t.start?a.texture:0;
        }
        if(!a.texture||a.width!=t.width||a.height!=t.height||a.format!=t.format){
            release(a);
            a.texture=texture2D(t.width,t.height,nullptr);
            a.width=t.width;a.height=t.height;a.format=t.format;
            if(t.format==21||t.format==22){
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_R,GL_BLUE);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_B,GL_RED);
                if(t.format==22)glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_A,GL_ONE);
            }
        }
        glBindTexture(GL_TEXTURE_2D,a.texture);
        const Byte* raw=src+t.start;
        // The text atlas and minimap use mutable textures. The same handle
        // does not imply the same content. Compare exact rows and submit a
        // single range, falling back to the full upload if memory is tight.
        const U row=t.width*4u,n=row*t.height;
        // Store the original tightly packed rows. Width and format are
        // invariant until release(a). GPU byte counters stay in RGBA units.
        ChangedRows changed=ChangedRows::find(raw,a.prior.get(),t.pitch,t.height);
        U bytes=changed.count*row,offset=changed.first*t.pitch;
        if(bytes){
            const Byte* upload=raw+offset;
            if(t.format!=21&&t.format!=22){
                cache.rgba8.resize(t.width*changed.count,cache.clock);
                decode(changed.slice(t),upload,cache.rgba8.data());
                upload=reinterpret_cast<const Byte*>(cache.rgba8.data());
            }
            glTexSubImage2D(GL_TEXTURE_2D,0,0,changed.first,t.width,changed.count,
                            GL_RGBA,GL_UNSIGNED_BYTE,upload);
            if(glGetError()!=GL_NO_ERROR){release(a);return 0;}
            if(!a.prior&&t.bytes<=2*MiB-remembered){
                a.prior.reset(new(std::nothrow) Byte[t.bytes]);
                if(a.prior){remembered+=t.bytes;a.saved=t.bytes;}
            }
            if(a.prior)std::memcpy(a.prior.get()+offset,raw+offset,changed.count*t.pitch);
        }
        if(bytes)a.revision=++revision;
        change=a.revision;
        copied+=bytes;reused+=n-bytes;
        a.mark=serial;a.source=t.start;
        return a.texture;
    }
    static GLenum factor(U k){
        switch(k){
        case 1:return GL_ZERO;
        case 2:return GL_ONE;
        case 3:return GL_SRC_COLOR;
        case 4:return GL_ONE_MINUS_SRC_COLOR;
        case 5:return GL_SRC_ALPHA;
        case 6:return GL_ONE_MINUS_SRC_ALPHA;
        case 7:return GL_DST_ALPHA;
        case 8:return GL_ONE_MINUS_DST_ALPHA;
        case 9:return GL_DST_COLOR;
        case 10:return GL_ONE_MINUS_DST_COLOR;
        default:return GL_ONE;
        }
    }
    bool paint(const Byte* src,const Frame& f,Pipe& pipe,ImageCache& cache,GLuint buffer,int w,int h,bool reading=false){
        copied=reused=issued=pixels=0;enlarged=false;
        const uint64_t previous=visible&&target?ticket:0;
        ticket=0;
        if(!painter||!compose||!f.uiCount||!(f.mode&CompositeHud))return false;
        int rw=std::min(w,int((int64_t(h)*f.viewWidth+f.viewHeight/2)/f.viewHeight));
        int rh=std::min(h,int((int64_t(w)*f.viewHeight+f.viewWidth/2)/f.viewWidth));
        glActiveTexture(GL_TEXTURE0);
        const bool sameSurface=width==rw&&height==rh&&previous;
        if(!make(rw,rh))return false;
        bool retaining=!reading&&commands.begin(sameSurface?previous:0,f,width,height);
        if(!++serial)++serial;
        PanelReader reader;
        if(f.uiCount>maxCalls||f.length>capacity)return false;
        if(f.uiCount>panelCapacity){
            const U size=std::min(maxCalls,(f.uiCount+127u)&~127u);
            panels.reset(new(std::nothrow) Panel[size]);
            panelCapacity=panels?size:0;
            if(!panels)return false;
        }
        for(U j=0;j<f.uiCount;j++){
            Panel& p=panels[j];
            std::memcpy(&p,src+panelAt(j),sizeof(p));
#if defined(MOBILE_PREPARE_WORLD) && !defined(MOBILE_PREPARE_MATERIALS)
            p.orderLayers();
#endif
            if(!reader.decode(p,src,f))return false;
            uint64_t image=0,stencil=0;
            icon[j]=get(p.material,src,f,pipe,cache,image);
            mask[j]=get(p.mask,src,f,pipe,cache,stencil);
            if(!icon[j]||!mask[j])return false;
            if(retaining&&!commands.next->append(commands.prior,p,src+p.start,image,stencil))
                retaining=false;
        }
        const HudRect all{0,0,width,height};
        const HudRect damage=retaining?commands.next->finish(commands.prior):all;
        pixels=damage.area();
        auto stamp=[&](PanelSurface& surface,int width,int height,int shift,HudRect region,bool partial){
            if(region.empty())return;
            glBindFramebuffer(GL_FRAMEBUFFER,surface.target);
            glViewport(0,-shift,width,height);
            glEnable(GL_SCISSOR_TEST);
            glScissor(region.l,height-region.b-shift,region.r-region.l,region.b-region.t);
            glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);
            glUseProgram(painter);
            glBindBuffer(GL_ARRAY_BUFFER,buffer);
            glUniform2f(pixel,1.f/f.viewWidth,-1.f/f.viewHeight);
            glEnableVertexAttribArray(0);glEnableVertexAttribArray(1);glEnableVertexAttribArray(2);
            glBindSampler(0,iconSampler);glBindSampler(1,iconSampler);
            const Panel* prev=nullptr;
            U prior=0,draws=0;
            for(U j=0;j<f.uiCount;j++){
                if(partial&&commands.next->items[j].box.clip(region).empty())continue;
                const auto& p=panels[j];
                if(!prev||prev->leftTop!=p.leftTop||prev->rightBottom!=p.rightBottom){
                    HudRect c=HudRect::scissor(p,f.viewWidth,f.viewHeight,width,height).clip(region);
                    if(c.empty())continue;
                    glScissor(c.l,height-c.b-shift,c.r-c.l,c.b-c.t);
                }
                if(!prev||icon[j]!=icon[prior]){
                    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,icon[j]);
                }
                if(!prev||mask[j]!=mask[prior]){
                    glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,mask[j]);
                }
                if(!prev||p.flags!=prev->flags||p.blend!=prev->blend){
                    if(p.flags&Blend){
                        glEnable(GL_BLEND);
                        glBlendFuncSeparate(factor(p.blend&255),factor((p.blend>>8)&255),
                            GL_ONE,(p.flags&Add)?GL_ONE:GL_ONE_MINUS_SRC_ALPHA);
                    }else glDisable(GL_BLEND);
                }
                if(!prev||!same(p.mvp,prev->mvp))glUniformMatrix4fv(matrix,1,GL_FALSE,p.mvp.a);
                if(!prev||p.blend!=prev->blend||p.combine!=prev->combine)
                    glUniform4i(blend,(p.blend>>16)&255,p.blend>>24,p.combine&65535,p.combine>>16);
                if(!prev||p.tint!=prev->tint)glUniform4f(tint,float((p.tint>>16)&255)/255.f,float((p.tint>>8)&255)/255.f,
                    float(p.tint&255)/255.f,float(p.tint>>24)/255.f);
                U step=stride(p.fvf);
                auto at=[&](U add){return reinterpret_cast<const void*>(uintptr_t(p.start-payload+add));};
                glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,step,at(0));
                glVertexAttribPointer(1,4,GL_UNSIGNED_BYTE,GL_TRUE,step,at(12));
                glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,step,at(16));
                if(p.fvf==0x242){
                    if(!prev||prev->fvf!=p.fvf)glEnableVertexAttribArray(3);
                    glVertexAttribPointer(3,2,GL_FLOAT,GL_FALSE,step,at(24));
                }else if(!prev||prev->fvf!=p.fvf){
                    glDisableVertexAttribArray(3);glVertexAttrib2f(3,0,0);
                }
                U vertices=p.count;
                // Consecutive triangle lists can share one draw only when all
                // pipeline state agrees and there are no gaps in the buffer.
                while(p.primitive==4 && j+1<f.uiCount){
                    const Panel& q=panels[j+1];
                    if(q.primitive!=4||q.fvf!=p.fvf||q.start!=p.start+vertices*step||
                       q.leftTop!=p.leftTop||q.rightBottom!=p.rightBottom||
                       q.flags!=p.flags||q.blend!=p.blend||q.combine!=p.combine||q.tint!=p.tint||
                       icon[j]!=icon[j+1]||mask[j]!=mask[j+1]||!same(q.mvp,p.mvp)||
                       (partial&&commands.next->items[j+1].box.clip(region).empty()))break;
                    vertices+=q.count;
                    ++j;
                }
                glDrawArrays(p.primitive==4?GL_TRIANGLES:p.primitive==5?GL_TRIANGLE_STRIP:GL_TRIANGLE_FAN,0,vertices);
                cache.window.submit(++draws);
                prior=j;prev=&p;
            }
            cache.window.drain();
            issued+=draws;
            glActiveTexture(GL_TEXTURE0);
            glBindSampler(0,0);glBindSampler(1,0);
            for(int i=0;i<4;i++)glDisableVertexAttribArray(i);
            glDisable(GL_SCISSOR_TEST);glDisable(GL_BLEND);
        };
        stamp(*this,width,height,0,damage,pixels!=all.area());
        ChatCrop box;
        if(reading&&f.viewWidth==ChatCrop::baseWidth&&f.viewHeight==ChatCrop::baseHeight&&
           box.fit(width,height)&&history.make(box.width,box.height)){
            // Replay only HUD commands. The small target clips to chat bounds,
            // preserving the glyph atlas and avoiding a framebuffer readback.
            stamp(history,box.worldWidth,box.worldHeight,box.shift,{0,0,box.worldWidth,box.worldHeight},false);
            enlarged=true;
            idle=0;
        }else if(history.color&&++idle>4) history.dispose();
        glBindFramebuffer(GL_FRAMEBUFFER,0);glBindBuffer(GL_ARRAY_BUFFER,0);
        glViewport(0,0,w,h);
        if(glGetError()!=GL_NO_ERROR)return false;
        if(retaining)ticket=commands.commit();
        return true;
    }

};
} // namespace world3d
