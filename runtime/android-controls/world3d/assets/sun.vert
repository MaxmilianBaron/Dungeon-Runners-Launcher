#version 300 es
precision highp float;
#ifdef SUN_RECEIVER
layout(location=0) in vec3 position;
uniform mat4 transforms[32];
uniform vec3 origin;
out vec3 caster;
void main(){
    vec3 local=(transforms[gl_InstanceID]*vec4(position,1.)).xyz-origin;
    gl_Position=vec4(local.xy/182.,0.,1.);
    caster=vec3((local.xy+local.z*vec2(.55,-.56))/364.+.5,.5-local.z/512.);
}
#else
layout(location=0) in vec3 position;
layout(location=3) in vec2 uv0;
uniform mat4 model;
uniform vec3 origin;
out vec2 uv;
void main(){
    vec3 local=(model*vec4(position,1.)).xyz-origin;
    vec2 plane=local.xy+local.z*vec2(.55,-.56);
    gl_Position=vec4(plane/182.,-local.z/256.,1.);
    uv=uv0;
}
#endif
