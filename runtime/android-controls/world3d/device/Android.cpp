#include <jni.h>
#include <android/asset_manager_jni.h>
#include "FramePump.hpp"
#include "RigCache.hpp"
using namespace world3d;
#define JNI_FN(name) Java_com_termux_x11_WorldEngine_##name
extern "C" JNIEXPORT jint JNICALL JNI_FN(length)(JNIEnv*,jclass){return total;}
extern "C" JNIEXPORT jboolean JNICALL JNI_FN(prepare)(JNIEnv* env,jclass,jobject buffer,jint seed){
    if(!buffer||env->GetDirectBufferCapacity(buffer)!=total)return false;
    Byte* data=static_cast<Byte*>(env->GetDirectBufferAddress(buffer));
    if(!data)return false;
    Pipe temp;
    temp.initialize(data,U(seed));
    return true;
}
extern "C" JNIEXPORT void JNICALL JNI_FN(setZone)(JNIEnv* env,jclass,jobject buffer,jint active,jint options,jint surfaceKey){
    Pipe pipe;
    if(!buffer||env->GetDirectBufferCapacity(buffer)!=total||
       !pipe.attach(static_cast<Byte*>(env->GetDirectBufferAddress(buffer))))return;
    if(U(active)!=load(&pipe.c->epoch)){store(&pipe.c->accept,0);store(&pipe.c->uiAccepted,0);}
    store(&pipe.c->mapKey,active?U(surfaceKey):0u);
    U requested=U(options)|((U(options)&CompositeHud)?NativePanelTransform:0u);
#ifdef MOBILE_PREPARE_MATERIALS
    if(requested&GeometryWorld)requested|=NativeMaterials;
#endif
    store(&pipe.c->options,requested);
    store(&pipe.c->epoch,U(active));
}
extern "C" JNIEXPORT void JNICALL JNI_FN(setPressure)(JNIEnv* env,jclass,jobject buffer,jint pressure){
    Pipe pipe;
    if(!buffer||env->GetDirectBufferCapacity(buffer)!=total||
       !pipe.attach(static_cast<Byte*>(env->GetDirectBufferAddress(buffer))))return;
    store(&pipe.c->pressure,U(std::clamp(int(pressure),0,2)));
}
// Run on the session preparation thread. Reopening the graphics surface
// only needs a validated list of numeric signatures, not the model files.
extern "C" JNIEXPORT jint JNICALL JNI_FN(prepareActors)(JNIEnv* env,jclass,jstring path,jstring cache){
    if(!path||!cache)return 0;
    const char* source=env->GetStringUTFChars(path,nullptr);
    if(!source)return 0;
    const char* file=env->GetStringUTFChars(cache,nullptr);
    Package pkg;
    int result=0;
    if(file&&pkg.open(source)){
        SkinIndex index;
        if(RigCache::load(file,pkg,index))result=1;
        else {
            ActorCatalog(index).load(pkg);
            if(RigCache::write(file,pkg,index))result=2;
        }
    }
    if(file)env->ReleaseStringUTFChars(cache,file);
    env->ReleaseStringUTFChars(path,source);
    return result;
}
extern "C" JNIEXPORT jlong JNICALL JNI_FN(create)(JNIEnv* env,jclass,jobject buffer,jobject assets,jstring index,jstring originals){
    if(!buffer||env->GetDirectBufferCapacity(buffer)!=total)return 0;
    Byte* data=static_cast<Byte*>(env->GetDirectBufferAddress(buffer));
    AAssetManager* mgr=AAssetManager_fromJava(env,assets);
    if(!data||!mgr)return 0;
    FramePump* d=new(std::nothrow) FramePump();
    if(!d)return 0;
    const char* file=index?env->GetStringUTFChars(index,nullptr):nullptr;
    const char* packagePath=file&&originals?env->GetStringUTFChars(originals,nullptr):nullptr;
    d->display.cache.originals.init(file,packagePath);
    d->display.cache.terrainBlocks.open(file,mgr);
    if(file&&packagePath&&d->display.land.package.open(packagePath)){
        auto& pkg=d->display.land.package;
        auto& skins=d->display.plan.skins;
        // The on-disk index is an optimization, not a different set of
        // characters. A cold or obsolete cache must produce the same poses.
        if(!RigCache::load((std::string(file)+".actors").c_str(),pkg,skins))
            ActorCatalog(skins).load(pkg);
    }
    if(packagePath)env->ReleaseStringUTFChars(originals,packagePath);
    if(file)env->ReleaseStringUTFChars(index,file);
    if(env->ExceptionCheck()||!d->init(data,mgr)){delete d;return 0;}
    return jlong(reinterpret_cast<uintptr_t>(d));
}
extern "C" JNIEXPORT void JNICALL JNI_FN(size)(JNIEnv*,jclass,jlong id,jint width,jint height){
    if(id)reinterpret_cast<FramePump*>(id)->resize(width,height);
}
extern "C" JNIEXPORT void JNICALL JNI_FN(reader)(JNIEnv*,jclass,jlong id,jboolean active){
    if(id)reinterpret_cast<FramePump*>(id)->display.reading.store(active!=JNI_FALSE,std::memory_order_relaxed);
}
extern "C" JNIEXPORT jint JNICALL JNI_FN(render)(JNIEnv*,jclass,jlong id){
    if(!id)return 0;
    return reinterpret_cast<FramePump*>(id)->tick();
}
extern "C" JNIEXPORT jboolean JNICALL JNI_FN(needsFrame)(JNIEnv*,jclass,jlong id){
    return id&&reinterpret_cast<FramePump*>(id)->needsFrame()?JNI_TRUE:JNI_FALSE;
}
extern "C" JNIEXPORT void JNICALL JNI_FN(destroy)(JNIEnv*,jclass,jlong id,jboolean resources){
    auto* p=reinterpret_cast<FramePump*>(id);
    if(!p)return;
    p->close(resources);
    delete p;
}
#include <android/bitmap.h>
extern "C" JNIEXPORT jint JNICALL JNI_FN(hud)(JNIEnv* env,jclass,jobject bmp){
    AndroidBitmapInfo info{};
    if(AndroidBitmap_getInfo(env,bmp,&info)!=0||info.format!=ANDROID_BITMAP_FORMAT_RGBA_8888||
       info.width<32||info.height<32||info.width>8192||info.height>8192)return -1;
    void* ptr=nullptr;
    if(AndroidBitmap_lockPixels(env,bmp,&ptr)!=0||!ptr)return -1;
    using namespace world3d;
    U step=info.stride/4,w=info.width,h=info.height;
    auto* p=static_cast<U*>(ptr);
    U n=0,samples=0;
    for(U y=h/5;y<3*h/4;y+=7)for(U x=w/8;x<w*7/8;x+=7){
        samples++;
        if(p[y*step+x]&0xffffff)++n;
    }
    // Reject a full Windows frame in the transparent HUD layer.
    if(n*100>samples*94){
        AndroidBitmap_unlockPixels(env,bmp);
        return -1;
    }
    bool panel=n*100>samples*14;
    for(U y=0;y<h;y++){
        U* row=p+y*step;
        bool bottom=y>h*923/1000;
        bool chat=y>h*635/1000&&y<h*88/100;
        for(U x=0;x<w;x++){
            U rgb=row[x]&0xffffff;
            if(rgb){row[x]=rgb|0xff000000u;continue;}
            if(panel){row[x]=0x55000000u;continue;}
            if((bottom&&x>w/4&&x<w*3/4)||(chat&&x<w/2))row[x]=0x54000000u;
            else row[x]=0;
        }
    }
    AndroidBitmap_unlockPixels(env,bmp);
    return panel?1:0;
}
