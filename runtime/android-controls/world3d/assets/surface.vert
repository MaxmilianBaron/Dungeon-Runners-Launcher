#version 300 es
precision highp float;
layout(location=0) in vec3 position;
#ifdef INSTANCE_MODELS
layout(location=7) in float objectSlot;
#define MODEL_SLOT (gl_InstanceID+int(objectSlot))
#else
#define MODEL_SLOT gl_InstanceID
#endif
layout(location=1) in vec3 normal;
layout(location=2) in vec4 paint;
layout(location=3) in vec2 uv0;
uniform mat4 viewProjection;
#if defined(TERRAIN_ONLY) || defined(INSTANCE_MODELS)
uniform mat4 transforms[32];
#else
uniform mat4 model;
#endif
#if defined(OPAQUE_ONLY) && !defined(MASK_HALF)
// The instance pass accepts only fully opaque, lit, single-surface props.
const highp vec4 material=vec4(0.,0.,0.,1.);
#else
uniform vec4 material;
#endif
uniform vec4 tint;
uniform vec4 exposure;
uniform vec4 hero;
uniform float cutaway;
uniform vec4 camera;
out highp vec4 sight;
out highp vec3 ground;
out mediump vec2 coverage;
out vec2 uv;
out mediump vec4 light;
out mediump float fog;
void main(){
#if defined(TERRAIN_ONLY) || defined(INSTANCE_MODELS)
    mat4 model=transforms[MODEL_SLOT];
#endif
    vec4 world=model*vec4(position,1.);
    vec3 n=mat3(model)*normal;
    ground=world.xyz;
    vec4 clip=viewProjection*world;
    gl_Position=vec4(clip.xy,clip.z*2.-clip.w,clip.w);
    uv=uv0;
    coverage=paint.rg;
    vec3 ray=hero.xyz-camera.xyz;
    vec3 delta=world.xyz-camera.xyz;
    float along=dot(delta,ray)/max(dot(ray,ray),1.);
    sight=vec4(clip.x*cutaway,clip.y,world.z-hero.z,cutaway>0.?along:2.);
    n*=inversesqrt(max(dot(n,n),.00001));
    float face=max(0.,dot(n,normalize(vec3(-.44,.45,.82))));
    vec3 day=vec3(.71,.71,.75)+vec3(.69,.66,.54)*face;
    vec3 diffuse=paint.bgr;
    vec3 lit=mix(diffuse*day,diffuse,max(0.,material.x));
    if(material.z>.5)lit=material.z>2.5?day:mix(vec3(1.),diffuse,.18)*day;
    light=vec4(lit,paint.a)*tint;
    fog=smoothstep(exposure.x,exposure.y,length(delta))*exposure.z;
}
