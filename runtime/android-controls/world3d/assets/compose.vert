#version 300 es
precision highp float;
#ifdef ATLAS_DEPTH
uniform vec4 origin[12];
uniform vec2 offset[12];
flat out highp vec2 delta;
void main(){
    vec2 side=vec2(float(gl_VertexID&1),float(gl_VertexID>>1));
    vec4 box=origin[gl_InstanceID];
    gl_Position=vec4(mix(box.xy,box.zw,side),0.,1.);
    delta=offset[gl_InstanceID];
}
#elif defined(UPRIGHT)
uniform mat3 toScreen[12];
uniform vec4 origin[12];
uniform vec4 windowRect[12];
flat out vec4 crop;
out vec2 at;
out vec2 here;
void main(){
    vec2 side=vec2(float(gl_VertexID&1),float(gl_VertexID>>1));
    vec4 box=origin[gl_InstanceID];
    crop=windowRect[gl_InstanceID];
    vec3 clip=toScreen[gl_InstanceID]*vec3(mix(box.xy,box.zw,side),1.);
    gl_Position=vec4(clip.xy,0.,clip.z);
    at=mix(crop.xy,crop.zw,side);
    here=clip.xy/clip.z;
}
#elif defined(RELIEF_BAKE)
out vec2 at;
void main(){
    vec2 p=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2))*2.-1.;
    at=.5*p+.5;
    gl_Position=vec4(p,0.,1.);
}
#else
out vec3 source;
out float horizontal;
#ifdef RELIEF_GRID
uniform highp sampler2D correction;
uniform highp vec3 cell;
#endif
uniform mat3 warp;
uniform float previous;
void main(){
#ifdef RELIEF_GRID
    vec2 index=vec2(float(gl_VertexID>>1),float(gl_InstanceID+(gl_VertexID&1)));
    vec2 p=2.*index*cell.xy-1.;
#else
    vec2 p=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2))*2.-1.;
#endif
    vec3 q=mix(vec3(p,1.),warp*vec3(p,1.),previous);
    horizontal=p.x;
    source=vec3((q.xy+q.zz)*.5,q.z);
#ifdef RELIEF_GRID
    vec2 uv=source.xy/max(q.z,.001);
    vec2 move=textureLod(correction,uv,0.).rg*(255./127.)-128./127.;
    source.xy+=move*cell.xy*(cell.z*previous*q.z);
#endif
    gl_Position=vec4(p,0.,1.);
}
#endif
