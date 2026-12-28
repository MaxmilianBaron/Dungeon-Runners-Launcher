#version 300 es
precision highp float;
layout(location=0) in vec3 position;
layout(location=1) in vec4 color;
layout(location=2) in vec2 uv0;
layout(location=3) in vec2 uv1;
uniform mat4 matrix;
uniform vec2 pixel;
out mediump vec4 diffuse;
out vec2 tex0;
out vec2 tex1;
void main(){
    vec4 projected=matrix*vec4(position,1.);
    // The D3D9 raster centre is at the integer coordinate.
    gl_Position=vec4(projected.xy+pixel*projected.w,0.,projected.w);
    diffuse=color.bgra;
    tex0=uv0;tex1=uv1;
}
