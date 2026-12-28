#pragma once
#include <GLES3/gl3.h>
#include <android/asset_manager.h>
#include <android/log.h>
#include <vector>
#include <array>
#include <type_traits>
#include <algorithm>
#include <string>
#include "Originals.hpp"
#include "TerrainBlocks.hpp"
#include "GlesFences.hpp"
#include "SurfaceBudget.hpp"
#include "Transport.hpp"
#include "HudStream.hpp"

namespace world3d {
inline void warning(const char* tag, int code){
    __android_log_print(ANDROID_LOG_WARN,"WorldDisplay","%s (%d)",tag,code);
}
inline std::string readSource(AAssetManager* mgr,const char* path){
    std::string code;
    auto* a=AAssetManager_open(mgr,path,AASSET_MODE_BUFFER);
    if(!a)return code;
    auto n=AAsset_getLength(a);
    if(n>0&&n<=65536){
        code.resize(n);
        if(AAsset_read(a,&code[0],n)!=n)code.clear();
    }
    AAsset_close(a);
    return code;
}
inline GLuint shader(AAssetManager* mgr,const char* filename,GLenum kind,const char* preamble=nullptr){
    std::string data=readSource(mgr,filename);
    if(data.empty()){warning("Shader asset missing",kind);return 0;}
    if(preamble){
        auto start=data.find('\n');
        if(start==std::string::npos)return 0;
        data.insert(start+1,preamble);
    }
    GLuint s=glCreateShader(kind);
    const char* ptr=data.c_str();
    glShaderSource(s,1,&ptr,nullptr);glCompileShader(s);
    GLint ok=0;
    glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if(!ok){
        char log[320]={};
        glGetShaderInfoLog(s,sizeof(log),nullptr,log);
        __android_log_print(ANDROID_LOG_WARN,"WorldDisplay","%s %s",filename,log);
        glDeleteShader(s);return 0;
    }
    return s;
}
inline GLuint program(AAssetManager* mgr,const char* vs,const char* fs,const char* preamble=nullptr){
    GLuint v=shader(mgr,vs,GL_VERTEX_SHADER,preamble);
    GLuint f=shader(mgr,fs,GL_FRAGMENT_SHADER,preamble);
    GLuint p=0;
    if(v&&f){
        p=glCreateProgram();glAttachShader(p,v);glAttachShader(p,f);glLinkProgram(p);
        GLint ok=0;
        glGetProgramiv(p,GL_LINK_STATUS,&ok);
        if(!ok){
            char log[320]={};
            glGetProgramInfoLog(p,sizeof(log),nullptr,log);
            __android_log_print(ANDROID_LOG_WARN,"WorldDisplay","Link %s %s",fs,log);
            glDeleteProgram(p);p=0;
        }
    }
    if(v)glDeleteShader(v);
    if(f)glDeleteShader(f);
    return p;
}
inline Matrix multiply(const Matrix& a,const Matrix& b){
    return combinedMatrix(a,b);
}
inline U texture2D(int width,int height,const U* data){
    GLuint t=0;
    glGenTextures(1,&t);
    glBindTexture(GL_TEXTURE_2D,t);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,data);
    return t;
}
// Both sets of colour textures are rendered on the same thread. The window
// compositor never reads depth. Keep exactly one depth allocation per view.
struct Depth {
    GLuint scene=0;
    int w=0,h=0;
    U revision=0;
    void destroy(){
        glDeleteTextures(1,&scene);scene=0;
        w=h=0;
    }
    bool resize(int width,int height){
        if(scene&&w==width&&h==height)return true;
        ++revision;
        if(!scene)glGenTextures(1,&scene);
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D,scene);
        glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,width,height,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D,0);
        glActiveTexture(GL_TEXTURE0);
        if(glGetError()!=GL_NO_ERROR){destroy();return false;}
        w=width;h=height;
        return true;
    }
};
struct Layers {
    uint64_t stamp=0;
    GLuint target=0,tex=0;
    U revision=0;
    int w=0,h=0;
    void destroy(){
        glDeleteFramebuffers(1,&target);glDeleteTextures(1,&tex);
        *this=Layers{};
    }
    bool make(int width,int height,Depth& shared){
        if(!shared.resize(width,height))return false;
        if(w==width&&h==height&&revision==shared.revision&&target&&tex)return true;
        destroy();
        revision=shared.revision;
        glGenFramebuffers(1,&target);
        tex=texture2D(width,height,nullptr);
        if(!target||!tex){destroy();return false;}
        glBindFramebuffer(GL_FRAMEBUFFER,target);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,shared.scene,0);
        if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){
            warning("Missing framebuffer",0);
            destroy();glBindFramebuffer(GL_FRAMEBUFFER,0);return false;
        }
        w=width;h=height;
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        return glGetError()==GL_NO_ERROR;
    }
};
struct ImageCache {
    struct Entry {
        GLuint gl=0,light=0,soil=0;
        U key=0,stamp=0,bytes=0,panelSaving=0,packageOffset=0;
        bool panelOnly=false,opaque=false;
#ifdef MOBILE_RESIDENCY
        bool returning=false;
#endif
        float radiance[3]{};
        // Pick the colour of the brightest parts of the authored emission,
        // keeping unlit regions and small stray texels from dominating it.
        void sampleLight(const std::vector<U>& pixels){
            float sum[3]{};
            size_t step=std::max<size_t>(1,pixels.size()/4096);
            for(size_t n=0;n<pixels.size();n+=step){
                U c=pixels[n];
                float r=c&255,g=(c>>8)&255,b=(c>>16)&255;
                float high=std::max({r,g,b});
                if(high<36)continue;
                float w=high*high;
                sum[0]+=w*r;sum[1]+=w*g;sum[2]+=w*b;
            }
            float norm=std::max({sum[0],sum[1],sum[2],1.f});
            for(int j=0;j<3;j++)radiance[j]=sum[j]/norm;
        }
    };
    Entry entries[maxImages]{};
    GLuint white=0,samplers[4]{};
    DrawWindow window;
    // The short auxiliary passes retain their original completion boundary.
    void submit(U draws)const{
        if(!window.flushGroups||draws%DrawWindow::capacity)return;
        if(window.limitGroups)glFinish();else glFlush();
    }
    U generation=0,clock=0,used=0,reclaimed=0,panelSavings=0;
    UploadScratch<U> rgba8;
    U retained=0,savedKiB=0,reloadedKiB=0,uploadedKiB=0;
    SurfaceBudget expiry=SurfaceBudget::forLevel(0);
#ifdef MOBILE_RESIDENCY
    MOBILE_RESIDENCY residency;
#endif
    std::array<U,maxImages> retiredKey{};
    bool s3tc=false;
    TerrainBlocks terrainBlocks;
    U lastBlockUse=0;
    Originals originals;
    static constexpr U limit=150*MiB;
    void init(){
        const auto* gpu=reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        window.init(gpu);
        const U pixel=0xffffffff;
        white=texture2D(1,1,&pixel);
        glGenSamplers(4,samplers);
        for(int i=0;i<4;++i){
            glSamplerParameteri(samplers[i],GL_TEXTURE_WRAP_S,(i&1)?GL_CLAMP_TO_EDGE:GL_REPEAT);
            glSamplerParameteri(samplers[i],GL_TEXTURE_WRAP_T,(i&2)?GL_CLAMP_TO_EDGE:GL_REPEAT);
            glSamplerParameteri(samplers[i],GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
            glSamplerParameteri(samplers[i],GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        }
        GLint n=0;
        glGetIntegerv(GL_NUM_EXTENSIONS,&n);
        s3tc=false;
        bool astc=false;
        GLint major=0,minor=0;
        glGetIntegerv(GL_MAJOR_VERSION,&major);
        glGetIntegerv(GL_MINOR_VERSION,&minor);
        for(GLint i=0;i<n;++i){
            auto* p=reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS,i));
            if(p&&std::strcmp(p,"GL_EXT_texture_compression_s3tc")==0)s3tc=true;
            if(p&&std::strcmp(p,"GL_KHR_texture_compression_astc_ldr")==0)astc=true;
        }
        terrainBlocks.enabled=astc||major>3||(major==3&&minor>=2);
        __android_log_print(ANDROID_LOG_INFO,"WorldDisplay",
            "Texture support GLES %d.%d ASTC_LDR=%d ETC2=%d S3TC=%d",
            major,minor,astc||major>3||(major==3&&minor>=2),major>=3,s3tc);
    }
    void free(Entry& e){
        if(e.gl){glDeleteTextures(1,&e.gl);glDeleteTextures(1,&e.light);glDeleteTextures(1,&e.soil);used-=e.bytes;panelSavings-=e.panelSaving;e=Entry{};}
    }
    void clear(){
        for(auto& e:entries)free(e);
        used=generation=retained=0;retiredKey.fill(0);terrainBlocks.verified.clear();
    }
    void destroy(){
        window.drain();
        clear();glDeleteTextures(1,&white);glDeleteSamplers(4,samplers);
    }
    void begin(const Frame& f){
        if(f.generation!=generation){clear();generation=f.generation;}
        originals.uploadFrame=++clock;
    }
    void retire(U pressure){
        // Keep a short hand-off window during camera rotation. Active images
        // (including the light linked to a surface) always retain every texel.
        expiry=SurfaceBudget::forLevel(pressure);
        if(!pressure&&clock%4)return;
        auto release=[this](Entry& e){
            if(!e.panelOnly)retiredKey[&e-entries]=e.key;
            reclaimed+=e.bytes/1024;
            free(e);
        };
#ifdef MOBILE_RESIDENCY
        retained=residency.retire(expiry,entries,clock,release);
#else
        retained=expiry.retire(entries,clock,release);
#endif
        // HUD updates must not keep the largest terrain upload buffer alive.
        // Leave enough time for repeated uploads during a turn.
        if(pressure&&clock-lastBlockUse>=120&&terrainBlocks.bytes.capacity()>256u*1024u){
            reclaimed+=U(terrainBlocks.bytes.capacity()/1024);
            std::vector<Byte>().swap(terrainBlocks.bytes);
        }
        reclaimed+=originals.dds.retire(clock,expiry.base);
        reclaimed+=originals.packed.retire(clock,expiry.base);
        reclaimed+=rgba8.retire(clock,expiry.base);
    }
    // The overlay uses only a linear level-zero sampler. Do not retain
    // unused mip levels or emission for HUD-only icons and font atlases.
    // Rebuild a shared image before its first draw in the lit world.
    GLuint get(U i,const Pipe& pipe,const Frame& f,bool panel=false){
        if(!i)return white;
        Image t=pipe.images()[i];
        Entry& e=entries[i];
        if(e.gl&&e.key==t.key&&(panel||!e.panelOnly)){
            if(!panel&&clock-e.stamp>expiry.base+1)savedKiB+=e.bytes/1024;
            e.stamp=clock;return e.gl;
        }
        if(!valid(t,f.imageBytes,f.generation))return 0;
        free(e);
        store(&pipe.c->stage,100+i);
        const Image input=t;
        bool compressed=s3tc&&block(t.format);
        const Byte* raw=nullptr;
        Originals::SurfaceKey surface{};
        originals.matchedOffset=0;
        U packed=panel||compressed?0:terrainBlocks.restore(i,t,originals.matchedOffset);
        if(!packed){
            raw=originals.resolve(pipe.pixels()+t.start,t,surface);
            if(!panel&&!compressed)
                packed=terrainBlocks.verify(i,input,originals.matchedOffset,t,raw);
        }
        e.packageOffset=panel||compressed?0:originals.matchedOffset;
        if(packed)lastBlockUse=clock;
        const U base=compressed?t.bytes:t.width*t.height*4u;
        U cost=packed?packed:(compressed||panel?base:base*4u/3u);
        while(used+cost>limit){
            Entry* oldest=nullptr;
            for(auto& x:entries)if(x.gl&&x.stamp!=clock&&(!oldest||U(clock-x.stamp)>U(clock-oldest->stamp)))oldest=&x;
            if(!oldest)return 0;
            if(!oldest->panelOnly)retiredKey[oldest-entries]=oldest->key;
            free(*oldest);
        }
        if(packed){
            glGenTextures(1,&e.gl);
            glBindTexture(GL_TEXTURE_2D,e.gl);
            terrainBlocks.upload(t.width,t.height);
            e.opaque=true;
        }else if(compressed){
            glGenTextures(1,&e.gl);
            glBindTexture(GL_TEXTURE_2D,e.gl);
            GLenum fmt=t.format==bc1?0x83f1:t.format==bc2?0x83f2:0x83f3;
            glCompressedTexImage2D(GL_TEXTURE_2D,0,fmt,t.width,t.height,0,t.bytes,raw);
            // ES drivers need precompressed levels, never auto-generate these.
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);
        }else{
            rgba8.resize(t.width*t.height,clock);
            bool solid=decode(t,raw,rgba8.data());
            e.opaque=!panel&&solid;
            e.gl=texture2D(t.width,t.height,rgba8.data());
            if(panel)glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);
            else glGenerateMipmap(GL_TEXTURE_2D);
        }
        auto err=glGetError();
        if(err!=GL_NO_ERROR){
            free(e);
            if(packed){terrainBlocks.enabled=false;return get(i,pipe,f,panel);}
            if(compressed){s3tc=false;return get(i,pipe,f,panel);}
            warning("Texture creation failed",err);return 0;
        }
        if(packed&&++terrainBlocks.hits<=8)
            __android_log_print(ANDROID_LOG_INFO,"WorldDisplay","ASTC world upload %u x %u, %u bytes",t.width,t.height,packed);
        if(panel){
            e.panelOnly=true;
            e.panelSaving=compressed?0:base/3u;
            panelSavings+=e.panelSaving;
        }
        // Resolve related DDS entries before the scratch buffer is recycled.
        // Never keep a reference after evicting its corresponding surface.
        const auto layers=panel?LayerLookup{}:originals.layers(raw,t,surface);
        if(!panel)for(U kind:{2u,0u}){
            Image light{};
            auto pixels=originals.layer(layers.get(kind),light);
            if(!pixels)continue;
            U expanded=light.width*light.height*4u*4u/3u;
            if(used+cost+expanded<=limit){
                rgba8.resize(light.width*light.height,clock);
                decode(light,pixels,rgba8.data());
                GLuint& related=kind?e.soil:e.light;
                related=texture2D(light.width,light.height,rgba8.data());
                glGenerateMipmap(GL_TEXTURE_2D);
                if(glGetError()==GL_NO_ERROR){
                    cost+=expanded;
                    if(!kind){++originals.lit;e.sampleLight(rgba8.buffer);}
                }else{glDeleteTextures(1,&related);related=0;}
            }
        }
        e.bytes=cost;used+=cost;e.key=t.key;e.stamp=clock;
        if(!panel){
            uploadedKiB+=cost/1024;
            if(t.key&&t.key==retiredKey[i]){
                reloadedKiB+=cost/1024;
#ifdef MOBILE_RESIDENCY
                e.returning=true;
#endif
            }
        }
        retiredKey[i]=0;
        return e.gl;
    }
};
} // namespace world3d
