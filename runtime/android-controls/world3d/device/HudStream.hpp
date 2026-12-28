#pragma once
#include "Stream.hpp"
namespace world3d {
// The front of the command array holds the world. The tail holds UI in
// submission order, growing backwards so old world frames remain readable.
constexpr U maxDynamic=48;
constexpr U dynamicId=0x80000000u;
constexpr U maxUiVertices=65535;
struct Panel {
    U start,count,primitive,fvf;
    U material,mask,blend,tint;
    U leftTop,rightBottom,flags,combine;
    Matrix mvp;
    // The map quad has moving image coordinates in UV0 and a fixed
    // holdout in UV1. The original client binds the mask first on some
    // backends. Normalize that pair without changing the UV layout.
    void orderLayers(){
        if(fvf==0x242&&count==4&&material&&!(material&dynamicId)&&(mask&dynamicId)){
            U holdout=material;
            material=mask;mask=holdout;
        }
    }
};
static_assert(sizeof(Panel)==sizeof(Mesh));
inline U panelAt(U i){return sizeof(Frame)+(maxCalls-1-i)*sizeof(Panel);}
inline bool payloadRange(U start,U n,const Frame& f){
    return !(start&3)&&start>=payload&&start<=f.length&&n<=f.length-start;
}
inline bool imageStartValid(U offset,const Frame& f){
    const U tail=tailSize(f);
    // Also accept earlier frames whose dynamic surfaces follow their panels.
    if(!tail)return f.length<=capacity&&payloadRange(offset,sizeof(Image),f);
    return !(offset&3u)&&!(tail&3u)&&tail<=capacity&&f.length<=capacity-tail&&
           offset>=capacity-tail&&offset<=capacity-sizeof(Image);
}
struct ChangedRows {
    U first,count;
    Image slice(Image image)const{
        image.start+=first*image.pitch;
        image.height=count;
        image.bytes=count*image.pitch;
        return image;
    }
    static ChangedRows find(const Byte* src,const Byte* prior,U pitch,U height) {
        if(!prior)return {0,height};
        if(!pitch||!height)return {0,0};
        size_t bytes=size_t(pitch)*height;
        if(!std::memcmp(src,prior,bytes))return {0,0};
        U first=0,last=height;
        while(first<last&&!std::memcmp(src+first*pitch,prior+first*pitch,pitch))++first;
        while(last>first&&!std::memcmp(src+(last-1)*pitch,prior+(last-1)*pitch,pitch))--last;
        return {first,last-first};
    }
};
inline bool validPanelImage(U ref,const Frame& f){
    return ref&dynamicId ? imageStartValid(ref&~dynamicId,f) : ref<=f.materials;
}
inline bool validPanel(const Panel& p,const Frame& f){
    if(p.count<3||p.count>maxUiVertices||(p.fvf!=0x142&&p.fvf!=0x242)||
        !(p.primitive==4||p.primitive==5||p.primitive==6)||
        (p.primitive==4&&p.count%3))return false;
    return payloadRange(p.start,p.count*stride(p.fvf),f)&&finite(p.mvp)&&
        validPanelImage(p.material,f)&&validPanelImage(p.mask,f)&&
        (p.leftTop&65535)<=(p.rightBottom&65535)&&(p.leftTop>>16)<=(p.rightBottom>>16)&&
        (p.rightBottom&65535)<=f.viewWidth&&(p.rightBottom>>16)<=f.viewHeight;
}
inline bool dynamicImage(U ref,const Byte* src,const Frame& f,Image& out){
    U offset=ref&~dynamicId;
    if(!(ref&dynamicId)||!imageStartValid(offset,f))return false;
    std::memcpy(&out,src+offset,sizeof(out));
    return out.start==offset+sizeof(out)&&!block(out.format)&&out.key<=maxDynamic&&
        valid(out,tailSize(f)?capacity:f.length,f.generation)&&out.bytes<=2*MiB;
}
// A local D3D viewport is independent of the projection matrix. In particular
// the game draws its circular map and markers with a full-width projection
// inside a small rectangle. Fold that rectangle into clip space before GLES.
inline bool panelViewport(Matrix& m, U x, U y, U w, U h, U frameWidth, U frameHeight){
    if(!w||!h||w>frameWidth||h>frameHeight||x>frameWidth-w||y>frameHeight-h)return false;
    if(w==frameWidth&&h==frameHeight)return true;
    const float sx=float(w)/frameWidth,sy=float(h)/frameHeight;
    const float dx=(2.f*x+w)/frameWidth-1.f,dy=1.f-(2.f*y+h)/frameHeight;
    for(int i=0;i<16;i+=4){
        m.a[i]=sx*m.a[i]+dx*m.a[i+3];
        m.a[i+1]=sy*m.a[i+1]+dy*m.a[i+3];
    }
    return true;
}
inline Matrix combinedMatrix(const Matrix& a,const Matrix& b){
    Matrix c{};
    for(int i=0;i<4;i++)for(int j=0;j<4;j++)for(int k=0;k<4;k++)
        c.a[4*i+j]+=a.a[4*i+k]*b.a[4*k+j];
    return c;
}

// A negotiated panel stores its world matrix inline. Upper primitive bits
// point to one shared camera per run, relative to this frame only. Zero
// retains the original, already projected panel format.
struct PanelCamera {
    Matrix view,projection;
    U x,y,w,h;
};
static_assert(sizeof(PanelCamera)==144 && capacity<(1u<<28));
struct PanelWriter {
    U offset=0;
    PanelCamera last{};
    bool encode(Panel& p,const PanelCamera& camera,Byte* src,Frame& f,U vertexBytes,bool native){
        if(!camera.w||!camera.h||camera.w>f.viewWidth||camera.h>f.viewHeight||
           camera.x>f.viewWidth-camera.w||camera.y>f.viewHeight-camera.h)return false;
        if(native){
            if(!offset||std::memcmp(&camera,&last,sizeof(last))){
                if(frameSpace(f)<sizeof(camera)+vertexBytes)offset=0;
                else{
                    offset=f.length;
                    last=camera;
                    std::memcpy(src+offset,&camera,sizeof(camera));
                    f.length+=sizeof(camera);
                }
            }
            if(offset){
                p.primitive|=offset<<4;
                p.start=f.length;
                return true;
            }
        }
        p.mvp=combinedMatrix(combinedMatrix(p.mvp,camera.view),camera.projection);
        return panelViewport(p.mvp,camera.x,camera.y,camera.w,camera.h,f.viewWidth,f.viewHeight);
    }
};
struct PanelReader {
    U offset=0;
    Matrix world{},result{};
    bool decode(Panel& p,const Byte* src,const Frame& f){
        const U at=p.primitive>>4;
        if(!at)return validPanel(p,f);
        p.primitive&=15;
        if(!validPanel(p,f)||!payloadRange(at,sizeof(PanelCamera),f)||at+sizeof(PanelCamera)>p.start)return false;
        if(at==offset&&!std::memcmp(&p.mvp,&world,sizeof(world))){
            p.mvp=result;
            return true;
        }
        PanelCamera camera;
        std::memcpy(&camera,src+at,sizeof(camera));
        if(!finite(camera.view)||!finite(camera.projection))return false;
        Matrix m=combinedMatrix(combinedMatrix(p.mvp,camera.view),camera.projection);
        if(!panelViewport(m,camera.x,camera.y,camera.w,camera.h,f.viewWidth,f.viewHeight)||!finite(m))return false;
        offset=at;world=p.mvp;result=m;p.mvp=m;
        return true;
    }
};
}
