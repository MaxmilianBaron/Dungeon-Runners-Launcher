#version 300 es
#ifdef SPARK_COPY
precision highp float;
precision highp int;
uniform highp sampler2D sourceDepth;
uniform ivec2 origin;
layout(location=0) out highp uint packedValue;
void main(){
    packedValue=floatBitsToUint(texelFetch(sourceDepth,origin+ivec2(gl_FragCoord.xy),0).r);
}
#else
precision mediump float;
in vec2 local;
flat in vec2 power;
uniform highp float time;
#ifdef LIVE_SPARK
in highp vec4 lookup;
uniform highp usampler2D maskDepth;
uniform highp vec4 window;
uniform highp ivec2 extent;
uniform highp vec3 edge;
#endif
layout(location=0) out vec4 color;
void main(){
#ifdef LIVE_SPARK
    if(lookup.w<=.001)discard;
    highp vec3 clip=lookup.xyz/lookup.w;
    highp ivec2 source=ivec2(floor((clip.xy+1.)*window.xy-window.zw));
    if(any(lessThan(source,ivec2(0)))||any(greaterThanEqual(source,extent)))discard;
    if(clip.z>uintBitsToFloat(texelFetch(maskDepth,source,0).r)+.00000025)discard;
#endif
    float d=dot(local,local);
    float amount;
    if(power.x<.5){
        float r=sqrt(d);
        float a=atan(local.y,abs(local.x)<.0001?.0001:local.x);
        float wave=.022*sin(a*10.+float(time*2.094395))+.018*cos(a*8.-float(time*1.047198));
        float outside=1.-smoothstep(.0,.155,abs(r-.79-wave));
        float inside=1.-smoothstep(.0,.025,abs(r-.65+wave*.3));
        amount=outside*.71+inside*.43+(1.-smoothstep(.45,1.,r))*.34;
    }else{
        float v=max(0.,1.-d);
        amount=v*v;
    }
#ifdef LIVE_SPARK
    highp vec2 rim=.5-.5*abs(clip.xy);
    highp float dim=smoothstep(edge.x-.016,1.,abs(gl_FragCoord.x/window.x-1.))*edge.y;
    dim=max(dim,edge.z*(1.-smoothstep(-.012,.025,min(rim.x,rim.y))));
    amount*=1.-dim;
#endif
    color=vec4(vec3(.022,.82,1.)*(amount*power.y),0.);
}
#endif
