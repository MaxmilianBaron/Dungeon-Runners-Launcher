#version 300 es
#ifdef SPARK_COPY
void main(){
    gl_Position=vec4(vec2((gl_VertexID<<1)&2,gl_VertexID&2)*2.-1.,0.,1.);
}
#else
#ifdef LIVE_SPARK
uniform highp mat3 toScreen;
uniform highp sampler2D correction;
uniform highp vec2 cell;
out highp vec4 lookup;
#endif
precision highp float;
uniform mat4 worldToScreen;
uniform vec3 side;
uniform vec3 vertical;
uniform vec4 position;
uniform float time;
out mediump vec2 local;
flat out mediump vec2 power;
void main(){
    int k=gl_InstanceID;
    vec2 p=vec2(gl_VertexID&1,gl_VertexID>>1)*2.-1.;
    local=p;
    vec3 at=position.xyz;
    if(k==0){
        at.xy+=p*15.2;
        power=vec2(0.,.77);
    }else if(k==1){
        at+=side*p.x*16.+vertical*p.y*8.+vec3(0.,0.,1.4);
        power=vec2(1.,.22);
    }else{
        float i=float(k-2);
        float age=fract(time/3.+i*.273);
        float turn=time*.418879+i*2.4;
        float arc=sin(age*3.141593);
        float radius=10.-6.*age;
        float size=.09+.45*arc;
        at+=vec3(cos(turn)*radius,sin(turn)*radius,age*28.-.35);
        at+=(side*p.x+vertical*(p.y*2.2))*size;
        power=vec2(1.,arc);
    }
    power.y*=position.w;
    vec4 clip=worldToScreen*vec4(at,1.);
#ifdef LIVE_SPARK
    lookup=clip;
    vec2 sampleAt=clip.xy;
    if(cell.x>0.&&clip.w>.001){
        vec2 uv=clip.xy/clip.w*.5+.5;
        vec2 shift=textureLod(correction,uv,0.).rg*(255./127.)-128./127.;
        sampleAt-=shift*cell*(2.*clip.w);
    }
    vec3 displayed=toScreen*vec3(sampleAt,clip.w);
    gl_Position=vec4(displayed.xy,0.,displayed.z);
#else
    gl_Position=vec4(clip.xy,clip.z*2.-clip.w,clip.w);
#endif
}
#endif
