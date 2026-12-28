#version 300 es
precision mediump float;
precision highp int;
in highp vec2 tex0;
in highp vec2 tex1;
in vec4 diffuse;
uniform sampler2D icon;
uniform sampler2D stencil;
uniform highp ivec4 combine;
uniform vec4 constantColor;
layout(location=0) out vec4 result;
vec4 selectArg(int id,vec4 texel){
    vec4 c=(id&15)==2?texel:((id&15)==3?constantColor:diffuse);
    if((id&32)!=0)c=c.aaaa;
    return (id&16)!=0?vec4(1.)-c:c;
}
vec4 stage(int op,int pair,vec4 texel){
    vec4 a=selectArg(pair&255,texel);
    vec4 b=selectArg((pair>>8)&255,texel);
    if(op==2)return a;
    if(op==3)return b;
    if(op==5)return 2.*a*b;
    if(op==6)return 4.*a*b;
    if(op==7)return a+b;
    return a*b;
}
void main(){
    vec4 texel=texture(icon,tex0);
    vec3 rgb=stage(combine.x,combine.z,texel).rgb;
    float alpha=stage(combine.y,combine.w,texel).a;
    alpha*=texture(stencil,tex1).a;
    result=clamp(vec4(rgb,alpha),0.,1.);
}
