#version 300 es
precision highp float;
in vec2 uv;
uniform sampler2D gui;
layout(location=0) out mediump vec4 color;
void main(){color=texture(gui,uv);}
