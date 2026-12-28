#version 300 es
#ifdef SUN_RECEIVER
precision highp float;
in vec3 caster;
uniform highp sampler2D heights;
layout(location=0) out vec2 result;
void main(){
    float top=texture(heights,caster.xy).r;
    vec2 d=abs(caster.xy-.5);
    float cover=smoothstep(.88,7.04,(caster.z-top)*512.);
    result=vec2(cover*(1.-smoothstep(.35,.50,max(d.x,d.y))),caster.z);
}
#else
precision mediump float;
in highp vec2 uv;
uniform sampler2D diffuse;
void main(){
    if(texture(diffuse,uv).a<.45)discard;
}
#endif
