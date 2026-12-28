#pragma once
#include "Stream.hpp"
#include <algorithm>
namespace world3d {
// Decode the original surface to RGBA8 when the GLES driver cannot sample S3TC.
// The source image remains compressed, cached for this area only.
inline U value16(const Byte* s){return U(s[0])|(U(s[1])<<8);}
inline U value32(const Byte* s){return value16(s)|(value16(s+2)<<16);}
inline U rgba(U r,U g,U b,U a=255){return r|(g<<8)|(b<<16)|(a<<24);}
inline U five(U x){x&=31;return (x<<3)|(x>>2);}
inline U six(U x){x&=63;return (x<<2)|(x>>4);}
inline U rgb565(U x){return rgba(five(x>>11),six(x>>5),five(x));}
inline U mixColor(U x,U y,U t,U scale){
    U a=scale-t;
    U r=(((x&255)*a+(y&255)*t)/scale);
    U g=((((x>>8)&255)*a+((y>>8)&255)*t)/scale);
    U b=((((x>>16)&255)*a+((y>>16)&255)*t)/scale);
    return rgba(r,g,b);
}
// Decode full rows without a bounds or format branch per pixel. The small
// mip tail is still clipped to its real width and height. Preserve alpha
// while expanding so opaque textures do not need a second memory pass.
template<U format>
inline bool expandBlocks(const Image& m,const Byte* src,U* target){
    constexpr U step=format==bc1?8:16;
    U solid=~0u;
    for(U y=0;y<m.height;y+=4){
        const Byte* p=src+(y>>2)*m.pitch;
        const U high=std::min(4u,m.height-y);
        for(U x=0;x<m.width;x+=4,p+=step){
            const Byte* colors=p+(step-8);
            U u=value16(colors),v=value16(colors+2),mask=value32(colors+4);
            U table[4]={rgb565(u),rgb565(v),0,0};
            if(format!=bc1||u>v){
                table[2]=mixColor(table[0],table[1],1,3);
                table[3]=mixColor(table[0],table[1],2,3);
            }else table[2]=mixColor(table[0],table[1],1,2);
            U alpha[8]{};
            uint64_t shape=0;
            if constexpr(format==bc3){
                alpha[0]=p[0];alpha[1]=p[1];
                U n=alpha[0]>alpha[1]?7:5;
                alpha[7]=255;
                for(U k=1;k<n;++k)alpha[k+1]=((n-k)*alpha[0]+k*alpha[1])/n;
                for(auto& a:alpha)a<<=24;
                shape=value32(p+2)|(uint64_t(value16(p+6))<<32);
            }
            const U wide=std::min(4u,m.width-x);
            U* line=target+y*m.width+x;
            for(U j=0;j<high;++j){
                U bits=0;
                if constexpr(format==bc2)bits=value16(p+2*j);
                if constexpr(format==bc3){bits=U(shape);shape>>=12;}
                auto color=[&](U i){
                    U pixel=table[(mask>>(2*i))&3];
                    if constexpr(format==bc2)return (pixel&0xffffff)|(((bits>>(4*i))&15)*0x11000000u);
                    if constexpr(format==bc3)return (pixel&0xffffff)|alpha[(bits>>(3*i))&7];
                    return pixel;
                };
                if(wide==4){
                    U a=color(0),b=color(1),c=color(2),d=color(3);
                    solid&=(a&b)&(c&d);
                    line[0]=a;line[1]=b;line[2]=c;line[3]=d;
                }else for(U i=0;i<wide;++i){
                    U v=color(i);
                    solid&=v;line[i]=v;
                }
                mask>>=8;
                if(j+1<high)line+=m.width;
            }
        }
    }
    return (solid>>24)==255;
}
inline bool decode(const Image& m,const Byte* src,U* target){
    if(m.format==bc1)return expandBlocks<bc1>(m,src,target);
    if(m.format==bc2)return expandBlocks<bc2>(m,src,target);
    if(m.format==bc3)return expandBlocks<bc3>(m,src,target);
    U solid=~0u;
    U step=m.pitch/m.width;
    for(U i=0;i<m.width*m.height;++i,src+=step){
        U x=step>=2?value16(src):src[0],v=0;
        switch(m.format){
            case 20:case 22:v=rgba(src[2],src[1],src[0]);break;
            case 21:v=rgba(src[2],src[1],src[0],src[3]);break;
            case 23:v=rgb565(x);break;
            case 24:case 25:v=rgba(five(x>>10),five(x>>5),five(x),m.format==24||x&32768?255:0);break;
            case 26:case 30:v=rgba(((x>>8)&15)*17,((x>>4)&15)*17,(x&15)*17,m.format==30?255:(x>>12)*17);break;
            case 28:v=rgba(255,255,255,x);break;
            case 32:v=value32(src);break;
            case 33:v=value32(src)|0xff000000u;break;
            case 50:v=rgba(x,x,x);break;
            case 51:v=rgba(src[0],src[0],src[0],src[1]);break;
        }
        solid&=v;target[i]=v;
    }
    return (solid>>24)==255;
}
} // namespace world3d
