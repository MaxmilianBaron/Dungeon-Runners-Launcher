#version 300 es
precision highp float;
#ifdef ATLAS_DEPTH
flat in highp vec2 delta;
uniform highp sampler2D depthAtlas;
void main(){
    gl_FragDepth=texelFetch(depthAtlas,ivec2(gl_FragCoord.xy+delta),0).r;
}
#elif defined(UPRIGHT)
in vec2 at;
in vec2 here;
uniform vec3 rail;
uniform sampler2D base;
flat in highp vec4 crop;
layout(location=0) out mediump vec4 color;
void main(){
    // Keep both taps of the linear sampler inside the viewport during rotation.
    vec2 inset=.5/vec2(textureSize(base,0));
    vec4 pixel=texture(base,clamp(at,crop.xy+inset,crop.zw-inset));
    float shade=smoothstep(rail.x-.016,1.,abs(here.x));
    float edge=1.-smoothstep(-.012,.025,.5-.5*max(abs(here.x),abs(here.y)));
    color=vec4(mix(pixel.rgb,vec3(.052,.037,.026)*pixel.a,max(shade*rail.y,edge*rail.z)),pixel.a);
}
#elif defined(RELIEF_BAKE)
in vec2 at;
uniform highp sampler2D depthMap;
uniform mat4 back;
uniform mat3 plane;
uniform vec2 density;
layout(location=0) out mediump vec4 color;
void main(){
    float depth=textureLod(depthMap,at,0.).r;
    vec4 old=back*vec4(at*2.-1.,depth-1.,1.);
    vec3 sampleAt=plane*old.xyw;
    vec2 shift=vec2(0.);
    if(depth>0.&&depth<1.&&old.w>.05&&sampleAt.z>.05){
        shift=(at-(sampleAt.xy/sampleAt.z*.5+.5))*density;
        shift/=max(1.,length(shift));
    }
    color=vec4((shift*127.+128.)/255.,0.,1.);
}
#else
in vec3 source;
in float horizontal;
uniform vec3 rail;
uniform sampler2D base;
layout(location=0) out mediump vec4 color;
void main(){
    vec2 sampleAt=source.xy/max(.001,source.z);
    vec3 surface=texture(base,sampleAt).rgb;
    // Keep the entire playable area. The rails are outside the guest's
    // frustum, so give the thumb controls a backing where no tile was sent.
    float shade=smoothstep(rail.x-.016,1.,abs(horizontal));
    vec2 boundary=min(sampleAt,1.-sampleAt);
    float edge=1.-smoothstep(-.012,.025,min(boundary.x,boundary.y));
    shade=max(shade*rail.y,edge*rail.z);
    // Keep an out-of-frame reprojection from drawing a bright clamp line.
    shade=max(shade,.85*(1.-smoothstep(-.012,0.,min(boundary.x,boundary.y))));
    color=vec4(mix(surface,vec3(.052,.037,.026),shade),1.);
}
#endif
