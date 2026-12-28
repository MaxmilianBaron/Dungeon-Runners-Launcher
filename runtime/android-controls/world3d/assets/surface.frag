#version 300 es
precision mediump float;
in highp vec2 uv;
in highp vec4 sight;
in highp vec3 ground;
in mediump vec2 coverage;
uniform sampler2D soil;
uniform highp sampler2DShadow sunlight;
uniform highp vec3 sunOrigin;
#ifdef TERRAIN_ONLY
uniform bool hasFloorMask;
uniform highp sampler2D floorMask;
#endif
uniform vec3 horizon;
uniform highp vec4 lamps[3];
uniform vec3 radiance[3];
in vec4 light;
in float fog;
uniform sampler2D diffuse;
uniform sampler2D detail;
uniform sampler2D emission;
uniform highp float glow;
#if defined(OPAQUE_ONLY) && !defined(MASK_HALF)
// The instance pass accepts only fully opaque, lit, single-surface props.
const highp vec4 material=vec4(0.,0.,0.,1.);
#else
uniform highp vec4 material;
#endif
uniform highp vec4 exposure;
layout(location=0) out vec4 color;
// The three local lamps are sorted into consecutive slots. Use literal
// subscripts so fragment processors can read them directly as uniforms.
vec3 illuminate(vec3 value,highp vec4 lamp,vec3 glowColor){
    highp vec3 offset=(ground-lamp.xyz)*lamp.w;
    highp float distance2=dot(offset,offset);
    if(distance2>=1.)return value;
    float facing=1.-smoothstep(.12,1.,sqrt(distance2));
    return value+glowColor*(facing*facing);
}
void main(){
#if defined(OPAQUE_ONLY)
    // The light and secondary layer have already been checked on the CPU.
    vec4 pixel=texture(diffuse,uv,-.35);
#ifdef MASK_HALF
    // Preserve the general path's alpha expression and uniform branch.
    // Folding the branch changes rounding at the cutout on some mobile
    // drivers, even for the single-layer materials selected by this pass.
    float alpha=pixel.a*light.a,visible=1.;
    if(material.z>1.5)alpha=1.;
    if(alpha<material.y)discard;
#else
    float alpha=1.,visible=1.;
#endif
#elif defined(TERRAIN_ONLY)
    // Opaque map tiles share exactly the same material and lights. Avoid
    // the cutout, atlas depth fetch and discard paths on the entire floor.
    vec4 pixel=texture(diffuse,uv,-.35);
    // Plain floors use the diffuse map alone, including extra side tiles.
    if(material.z>2.5){
        pixel.rgb=mix(texture(soil,uv,-.35).rgb,pixel.rgb,coverage.x);
        if(material.z>3.5)pixel.rgb=mix(pixel.rgb,texture(detail,uv,-.35).rgb,coverage.y);
    }
    float alpha=1.,visible=1.;
#else
    // Reveal the actor only where an intervening object crosses the line of sight.
    float visible=1.;
    if(sight.w<.98 && sight.z> -3.0){
        highp vec2 delta=sight.xy*gl_FragCoord.w-vec2(0.,.04);
        highp float r=.16+.55*smoothstep(.11,.64,1.-sight.w);
        float fade=smoothstep(.44*r,1.15*r,length(delta));
        // The camera can travel through a dense canopy. Fade nearby leaves
        // over their whole footprint instead of carving a tiny central hole.
        float nearVisibility=smoothstep(.12,.42,sight.w);
        visible=nearVisibility*mix(glow>.5?.065:0.,1.,fade);
        if(visible<.003)discard;
    }
    vec4 pixel=texture(diffuse,uv,-.35);
    float alpha=pixel.a*light.a;
    if(material.z>2.5){
        pixel.rgb=mix(texture(soil,uv,-.35).rgb,pixel.rgb,coverage.x);
        if(material.z>3.5)pixel.rgb=mix(pixel.rgb,texture(detail,uv,-.35).rgb,coverage.y);
        alpha=1.;
    }else if(material.z>1.5){
        pixel.rgb=mix(pixel.rgb,texture(detail,uv,-.35).rgb,light.a);
        alpha=1.;
    }
    if(alpha<material.y)discard;
#endif
    vec3 rgb=pixel.rgb*light.rgb;
    rgb*=material.w;
    // Shape midtones without clipping the blue portals and orange lamps.
    if(material.x<.5){
        float peak=max(pixel.r,max(pixel.g,pixel.b));
        vec3 highlight=pixel.rgb*min(light.rgb,vec3(.928,.954,.988));
        rgb=mix(rgb,highlight,smoothstep(.57,.94,peak));
        rgb+=rgb*(1.-min(vec3(1.),rgb))*exposure.w;
    }
#ifndef OPAQUE_ONLY
    if(material.z>.5){
        highp vec3 local=ground-sunOrigin;
        highp vec2 q=(local.xy+local.z*vec2(.55,-.56))/364.;
        highp float z=.5-local.z/512.-.0035;
        float shade=-1.;
#ifdef TERRAIN_ONLY
        if(hasFloorMask){
            highp vec2 here=local.xy/364.;
            highp vec2 tile=textureLod(floorMask,here+.5,1.16).rg;
            if(max(abs(here.x),abs(here.y))<.49&&tile.g>.035&&abs(tile.g-(z+.0035))<.006)
                shade=tile.r;
        }
#endif
        if(shade<0.){
            float visibility=textureLod(sunlight,vec3(q+.5,z),0.);
            float distanceFade=smoothstep(.35,.50,max(abs(q.x),abs(q.y)));
            shade=(1.-visibility)*(1.-distanceFade);
        }
        rgb*=mix(vec3(1.09,1.07,1.06),vec3(.56,.60,.73),shade);
    }
#endif
    if(material.x<.5){
        if(lamps[0].w>0.){
            rgb=illuminate(rgb,lamps[0],radiance[0]);
            if(lamps[1].w>0.){
                rgb=illuminate(rgb,lamps[1],radiance[1]);
                if(lamps[2].w>0.)rgb=illuminate(rgb,lamps[2],radiance[2]);
            }
        }
    }
#if !defined(TERRAIN_ONLY) && !defined(OPAQUE_ONLY)
    if(glow>.5){
        vec3 lit=texture(emission,uv).rgb;
        rgb+=lit*1.3;
    }
#endif
    // Coverage of an opaque cutout is binary after the alpha test.
    color=vec4(mix(rgb,horizon,fog),alpha*visible);
}
