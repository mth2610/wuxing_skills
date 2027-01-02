#version 330
#ifndef DEBRIS_NO_VFX_LIGHTS
#include "core/shaders/common/vfx_lights.glsl"
#endif
// Micro 3 cm leaf/pebble debris uses lightweight bilinear shadows instead of multi-tap PCSS.
#define MAP_SHADOW_FILTER_QUALITY 1
#define MAP_SHADOW_NEAR_PRIORITY 1
#include "maps/toolkit/shaders/map_shadow.glsl"
#include "environment/shaders/cloud_shadow.glsl"
#include "environment/shaders/hemisphere_lighting.glsl"

in vec3 fragPosition;
in vec3 fragNormal;
in vec3 fragColor;
in vec2 fragUV;
in float fragSeat;
flat in int material;
in vec4 v_lightSpace;
in vec4 v_staticLightSpace;
out vec4 finalColor;

uniform vec4 colDiffuse;
uniform vec3 u_viewPos;
uniform vec3 u_lightDir;
uniform vec3 u_lightColor;
uniform vec3 u_ambientColor;
uniform vec3 u_groundBounceTint;
uniform sampler2D u_cloudNoise;
uniform int u_debrisStyle;

float MineralHash(vec2 p)
{
    vec3 q = fract(p.xyx*vec3(0.1031,0.1030,0.0973));
    q += dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}

float MineralNoise(vec2 p)
{
    vec2 a = floor(p), f = fract(p);
    f = f*f*(3.0-2.0*f);
    return mix(mix(MineralHash(a),MineralHash(a+vec2(1,0)),f.x),
               mix(MineralHash(a+vec2(0,1)),MineralHash(a+1.0),f.x),f.y)-0.5;
}

void main()
{
    if (material < 0) {
        float r2 = dot(fragUV,fragUV);
        float strength = material == -2 ? 0.44 : 0.26;
        float coverage = 1.0-smoothstep(0.06,0.97,r2);
        finalColor = vec4(vec3(1.0)-vec3(1.0,0.98,0.91)*strength*coverage*fragSeat,1.0);
        return;
    }
    vec3 n = normalize(fragNormal);
    vec3 v = u_viewPos-fragPosition;
    v *= inversesqrt(max(dot(v,v),1e-6));
    vec3 l = u_lightDir*inversesqrt(max(dot(u_lightDir,u_lightDir),1e-6));
    vec2 p = fragPosition.xz + fragPosition.y*vec2(0.43,-0.61);
    float footprint = max(length(dFdx(p)),length(dFdy(p)));
    float coarse = MineralNoise(p*19.0)*(1.0-smoothstep(0.012,0.05,footprint));
    float fine = MineralNoise(p*146.0)*(1.0-smoothstep(0.002,0.008,footprint));
    float aa = max(fwidth(fragUV.x),0.001);
    vec3 base = fragColor*colDiffuse.rgb;
    float gloss = 0.10;
    float contact = smoothstep(-0.001,0.010,fragSeat);
    if (material == 1) {
        // Mineral faces, river polish, loess, scoria, frosted scree and ore.
        float fleck = smoothstep(0.20,0.43,fine+coarse*0.45);
        base *= 1.0+0.31*coarse+0.34*fine;
        base += vec3(0.072,0.067,0.059)*fleck;
        if (u_debrisStyle == 1) {
            float polish = 1.0-smoothstep(0.003,0.025,fragSeat+coarse*0.008);
            gloss = 0.24+0.35*polish;
            base *= 1.0-0.14*polish;
        } else if (u_debrisStyle == 3) {
            base *= 1.0-0.26*smoothstep(0.21,0.39,-fine);
            gloss = 0.17;
        } else if (u_debrisStyle == 4) {
            float snow = smoothstep(0.62,1.03,n.y+0.39*coarse+0.17*fine);
            base = mix(base,vec3(0.81,0.87,0.90),0.55*snow);
            gloss = mix(0.48,0.12,snow);
        } else if (u_debrisStyle == 5) {
            float seam = smoothstep(0.06,0.29,coarse+0.43*fine);
            base = mix(vec3(0.36,0.33,0.29),base,0.42+0.58*seam);
            gloss = 0.18+0.64*seam;
        }
    } else if (material == 0) {
        float rib = 1.0-smoothstep(0.0,0.044+aa,abs(fragUV.x));
        float vein = abs(fract(fragUV.y*7.0-abs(fragUV.x)*1.25)-0.5);
        float lines = (rib+0.38*(1.0-smoothstep(0.0,0.10,vein)))*(1.0-smoothstep(0.06,0.35,aa));
        base *= 1.0+0.32*coarse+0.27*fine+0.24*lines;
        gloss = 0.14;
    } else if (material == 2) {
        float bark = sin(fragUV.x*56.55+coarse*2.8)*(1.0-smoothstep(0.025,0.12,aa));
        base *= 1.0+0.11*bark+0.27*coarse+0.36*fine;
    } else {
        base *= 1.0+0.47*coarse+0.52*fine;
        gloss = 0.025;
    }
    float dynCov = 0.0;
    float sun = (v_lightSpace.w > 0.0 || v_staticLightSpace.w > 0.0)
        ? MapShadowVisibilityCovLS(v_lightSpace, v_staticLightSpace, n, l, dynCov)
        : 1.0;
    if (sun > 0.001)
        sun *= Environment_CloudVisibility(u_cloudNoise, fragPosition);
    vec3 sky = Environment_HemisphereIrradianceTinted(n,u_ambientColor,u_groundBounceTint);
    vec3 h = v+l;
    h *= inversesqrt(max(dot(h,h),1e-6));
    float diffuse = max(0.0,(dot(n,l)+0.12)/1.12);
    float spec = pow(max(dot(n,h),0.0),mix(9.0,64.0,gloss))*gloss*0.32;
    spec *= 1.0-smoothstep(0.008,0.035,footprint);
    vec3 lit = base*sky + (base*0.82+spec)*diffuse*sun*u_lightColor;
#ifndef DEBRIS_NO_VFX_LIGHTS
    lit += VFXLights_Accumulate(fragPosition,n,base);
#endif
    finalColor = vec4(lit*mix(0.72,1.0,contact),1.0);
}
