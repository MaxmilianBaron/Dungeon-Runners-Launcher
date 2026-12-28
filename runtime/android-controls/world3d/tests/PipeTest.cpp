#include "../device/Transport.hpp"
#include "../device/HudStream.hpp"
#include "../device/Pixels.hpp"
#include <cassert>
#include <cstdio>
#include <atomic>
#include <thread>
#include <vector>
using namespace world3d;

static void formats(){
    Byte data[16]{0,248,224,7,0xe4,0xe4,0xe4,0xe4};
    Image im{0,8,4,4,8,bc1,1,1};
    assert(valid(im,8,1)&&!valid(im,7,1)&&!valid(im,8,2));
    U out[16]{};
    assert(decode(im,data,out));
    assert(out[0]==rgba(255,0,0)&&out[1]==rgba(0,255,0));
    assert(out[2]==rgba(170,85,0)&&out[3]==rgba(85,170,0));
    Byte a[16]={0x0f,0x81,0xcf,0xe2,0xfe,0xab,0x23,0x45,0,248,224,7};
    im.bytes=im.pitch=16;im.format=bc2;
    assert(!decode(im,a,out));
    assert(out[0]==rgba(255,0,0)&&out[1]==rgba(255,0,0,0));
    assert((out[2]>>24)==17&&(out[3]>>24)==136);
    a[0]=10;a[1]=80;a[2]=0x88;a[3]=0x0f;
    im.format=bc3;assert(!decode(im,a,out));
    assert((out[0]>>24)==10&&(out[1]>>24)==80&&(out[2]>>24)==0&&(out[3]>>24)==255);
    im.width=2;im.height=3;
    out[6]=0x12345678;
    decode(im,a,out);
    assert(out[6]==0x12345678);
    // Padding selectors outside the visible tail must not turn a solid
    // surface into a cutout, including the final block in a partial row.
    for(U format:{bc1,bc2,bc3})for(U w=1;w<=9;w++)for(U h=1;h<=9;h++){
        const U stride=pitch(format,w);
        Image tail{0,stride*lines(format,h),w,h,stride,format,1,1};
        std::vector<Byte> bytes(tail.bytes,0);
        std::vector<U> rgba8(w*h+2,0xa5303920);
        U length=format==bc1?8:16;
        for(U j=0;j<tail.bytes;j+=length){
            for(U q=0;q<16;++q){
                U x=j%stride/length*4+q%4,y=j/stride*4+q/4;
                bool visible=x<w&&y<h;
                if(format==bc1&&!visible)bytes[j+4+q/4]|=3u<<(2*(q%4));
                if(format==bc2&&visible)bytes[j+q/2]|=15u<<(4*(q%2));
            }
            if(format==bc3)bytes[j]=255;
        }
        assert(decode(tail,bytes.data(),rgba8.data()+1));
        assert(rgba8.front()==0xa5303920&&rgba8.back()==0xa5303920);
        if(format==bc1)bytes[4]|=3;
        if(format==bc2)bytes[0]&=0xf0;
        if(format==bc3)bytes[2]|=1;
        assert(!decode(tail,bytes.data(),rgba8.data()+1));
        assert((rgba8[1]>>24)==0);
    }
    im.width=0xffffffff;
    assert(!valid(im,16,1));
    im={0,4,1,1,4,21,4,1};
    decode(im,a,out);assert(out[0]==rgba(a[2],a[1],a[0],a[3]));
}
static void limits(){
    Frame f{};
    f.epoch=1;f.number=9;f.count=2;f.vertexBytes=128;f.length=payload+128;
    f.generation=1;f.viewWidth=960;f.viewHeight=720;
    Mesh m{};m.start=payload;m.vertices=3;m.triangles=1;m.fvf=0x112;
    assert(valid(f,1)&&valid(m,f));
    m.start+=28;assert(!valid(m,f));
    m.start=0xfffffffe;assert(!valid(m,f));
    f.materials=maxImages;assert(!valid(f,1));
    f.materials=0;f.vertexBytes=capacity;assert(!valid(f,1));
}
static void producerConsumer(){
    std::vector<Byte> bytes(total);
    Pipe prod,read;
    assert(!prod.attach(bytes.data()));
    prod.initialize(bytes.data(),1946);
    assert(read.attach(bytes.data()));
    store(&prod.c->epoch,1);
    Frame f{};f.epoch=1;f.number=1;
    auto* p=prod.beginWrite();assert(p);
    memcpy(p,&f,sizeof(f));prod.publish(f);
    assert(read.latest(1,0)==p);
    assert(!prod.clearImages());
    for(U i=2;i<27;++i){
        auto* next=prod.beginWrite();
        assert(next&&next!=p);
        f.number=i;memcpy(next,&f,sizeof(f));prod.publish(f);
    }
    read.release();
    assert(reinterpret_cast<const Frame*>(read.latest(1,1))->number==26);
    read.release();
    assert(!read.latest(2,0));assert(prod.clearImages());
    std::atomic<bool> complete{false};
    const U count=45000;
    std::thread writer([&]{
        for(U i=27;i<=count;){
            Byte* buf=prod.beginWrite();
            if(!buf)continue;
            f.number=i;
            std::memcpy(buf,&f,sizeof(f));
            std::memset(buf+sizeof(f),int(i&255),4096);
            prod.publish(f);i++;
        }
        complete=true;
    });
    U last=26,sampled=0;
    while(!complete||last!=count)if(auto* raw=read.latest(1,last)){
        auto n=reinterpret_cast<const Frame*>(raw)->number;
        assert(n>last);
        for(U j=0;j<4096;++j)assert(raw[sizeof(f)+j]==Byte(n));
        last=n;sampled++;
        read.release();
    }
    writer.join();
    std::printf("Received %u coherent samples from %u submissions.\n",sampled,count);
}
static void meshLifetime(){
    std::vector<Byte> src(payload+64);
    Frame f{};f.length=U(src.size());
    Byte mesh[54]{};
    assert(sameGeometry(src.data(),f,payload,mesh,54));
    mesh[5]=12;
    assert(!sameGeometry(src.data(),f,payload,mesh,54));
    mesh[5]=0;mesh[53]=1;
    assert(!sameGeometry(src.data(),f,payload,mesh,54));
    mesh[53]=0;
    assert(!sameGeometry(src.data(),f,payload+14,mesh,54));
    assert(!sameGeometry(src.data(),f,0xfffffffc,mesh,54));
}
static void overlay(){
    Frame f{};f.epoch=1;f.number=9;f.count=2;f.vertexBytes=128;f.length=payload+128;
    f.generation=1;f.viewWidth=800;f.viewHeight=600;f.uiCount=1;
    assert(!valid(f,1));
    f.mode=CompositeHud;
    assert(valid(f,1));
    f.uiCount=maxCalls-1;
    assert(!valid(f,1));
    f.uiCount=1;
    assert(panelAt(maxCalls-1)==sizeof(Frame)&&panelAt(0)==payload-sizeof(Panel));
    Panel p{};p.fvf=0x142;p.primitive=6;p.count=4;p.start=payload;p.rightBottom=800|(600<<16);
    assert(validPanel(p,f));
    p.count=0x80000000;
    assert(!validPanel(p,f));
    p.count=4;p.fvf=0x242;
    assert(validPanel(p,f));
    p.start+=4;
    assert(!validPanel(p,f));
    p.start=payload;p.rightBottom=801|(600<<16);
    assert(!validPanel(p,f));
    p.rightBottom=800|(600<<16);p.mask=0xfffffff0;
    assert(!validPanel(p,f));
    {
        Panel map{};
        map.fvf=0x242;map.count=4;map.material=139;map.mask=dynamicId|payload;
        map.orderLayers();map.orderLayers();
        assert(map.material==(dynamicId|payload)&&map.mask==139);
        map.material=139;map.mask=140;map.orderLayers();
        assert(map.material==139&&map.mask==140);
        map.fvf=0x142;map.mask=dynamicId|payload;map.orderLayers();
        assert(map.material==139&&map.mask==(dynamicId|payload));
        map.fvf=0x242;map.count=6;map.orderLayers();
        assert(map.material==139);
        map.count=4;map.material=dynamicId|900;map.orderLayers();
        assert(map.material==(dynamicId|900));
    }
    p.mask=dynamicId|payload;
    assert(validPanel(p,f));
    Image data{payload+sizeof(Image),4,1,1,4,21,1,1},out{};
    std::vector<Byte> src(f.length);
    auto test=[&](){memcpy(src.data()+payload,&data,sizeof(data));return dynamicImage(p.mask,src.data(),f,out);};
    assert(test()&&out.key==1);
    data.key=0;assert(!test());
    data.key=maxDynamic+1;assert(!test());
    data.key=maxDynamic;data.start=0;assert(!test());
    data.start=payload+sizeof(Image);data.bytes=0x80000001;assert(!test());
}
static void viewport(){
    Matrix scale{};
    for(int i=0;i<16;i+=5)scale.a[i]=1;
    Matrix m=scale;
    assert(panelViewport(m,0,0,800,600,800,600)&&!memcmp(&m,&scale,sizeof(m)));
    assert(panelViewport(m,640,12,144,144,800,600));
    auto pixelX=[&](float x){return (m.a[0]*x+m.a[12]+1.f)*400.f;};
    auto pixelY=[&](float y){return (1.f-m.a[5]*y-m.a[13])*300.f;};
    assert(std::abs(pixelX(-1)-640)<.001f&&std::abs(pixelX(1)-784)<.001f);
    assert(std::abs(pixelY(1)-12)<.001f&&std::abs(pixelY(-1)-156)<.001f);
    assert(!panelViewport(m,0,0,0,20,800,600));
    assert(!panelViewport(m,0xffffffff,0,2,2,800,600));
    assert(!panelViewport(m,0,0,800,601,800,600));
}
static void splitPayload(){
    Frame f{};
    f.epoch=1;f.length=payload;f.viewWidth=800;f.viewHeight=600;f.mode=CompositeHud;
    f.generation=400;f.number=42;
    U fixed=frameSpace(f);
    std::vector<Byte> src(capacity);
    U k=reservePixels(f,23+sizeof(Image));
    assert(k==capacity-24-sizeof(Image)&&tailSize(f)==24+sizeof(Image));
    assert(frameSpace(f)==k-payload);
    auto previous=f.mode;
    assert(!reservePixels(f,0xffffffff)&&f.mode==previous);
    // Appending geometry may never overwrite a reserved surface.
    f.length+=512;f.vertexBytes=512;
    Image im{k+U(sizeof(Image)),23,23,1,23,28,2,f.generation},back{};
    std::memcpy(src.data()+k,&im,sizeof(im));
    assert(valid(f,1)&&dynamicImage(k|dynamicId,src.data(),f,back));
    assert(!dynamicImage((k-4)|dynamicId,src.data(),f,back));
    assert(!payloadRange(k,4,f)&&!imageStartValid(payload,f));
    assert(!reservePixels(f,frameSpace(f)+1));
    assert(reservePixels(f,frameSpace(f))==f.length&&!frameSpace(f));
    assert(valid(f,1)&&tailSize(f)==fixed-512&&f.vertexBytes==512);
    f.length+=4;f.vertexBytes+=4;
    assert(!valid(f,1)&&!imageStartValid(k,f));
    Byte a[16*15]{},b[16*15]{};
    auto changed=[&](){return ChangedRows::find(a,b,16,15);};
    assert(!changed().count);
    b[14*16]=1;assert(changed().first==14&&changed().count==1);
    b[7*16]=1;assert(changed().first==7&&changed().count==8);
    b[0]=1;assert(changed().first==0&&changed().count==15);
}
static void atlasRows(){
    for(U format:{20u,21u,22u,23u,24u,25u,26u,28u,30u,32u,33u,50u,51u}){
        constexpr U w=17,h=31;
        const U row=pitch(format,w);
        Image t{64,row*h,w,h,row,format,1,1};
        std::vector<Byte> raw(t.bytes),prior(t.bytes);
        std::vector<U> whole(w*h),partial(w*h);
        for(U i=0;i<t.bytes;++i)raw[i]=Byte(i*31+17);
        for(U frame=0;frame<100;++frame){
            if(frame>1){
                raw[(frame*19%h)*row+row-1]^=Byte(frame);
                if(frame%3==0)raw[(frame*13%h)*row]^=0xff;
            }
            auto range=ChangedRows::find(raw.data(),frame?prior.data():nullptr,row,h);
            assert((frame==1)==(range.count==0));
            if(range.count){
                auto part=range.slice(t);
                U off=part.start-t.start;
                assert(off+part.bytes<=t.bytes);
                decode(part,raw.data()+off,partial.data()+range.first*w);
                std::memcpy(prior.data()+off,raw.data()+off,part.bytes);
            }
            decode(t,raw.data(),whole.data());
            assert(whole==partial&&prior==raw);
        }
    }
}
int main(){
    atlasRows();
    splitPayload();
    viewport();overlay();meshLifetime();formats();limits();producerConsumer();std::puts("OK");}
