#version 330

#if defined(BAI_DAU_TERRAIN) || defined(BAI_DAU_WATER) || defined(BAI_DAU_APPROACH) || defined(BAI_DAU_REGION)
// Terrain is a receiver only. Keep the sample close to the roots of short blades.
#define MAP_SHADOW_NORMAL_OFFSET_TEXELS 0.18
#define MAP_DYNAMIC_SHADOW_RADIUS 0.66
#define VILLAGE_LIGHT_BIAS_TEXELS 0.12
#else
#define MAP_SHADOW_NORMAL_OFFSET_TEXELS 1.85
#define MAP_DYNAMIC_SHADOW_RADIUS 0.85
#define VILLAGE_LIGHT_BIAS_TEXELS 0.85
#endif
#include "maps/toolkit/shaders/map_shadow.glsl"

in vec2 fragUV;
#if defined(BAI_DAU_TERRAIN) || defined(BAI_DAU_WATER)
#include "core/shaders/common/noise.glsl"
in vec2 fragSurfaceData;
in vec3 fragLocalPosition;
#endif
#ifdef BAI_DAU_TERRAIN
uniform sampler2D terrainSoil;
#endif
#ifdef BAI_DAU_WATER
uniform vec3 u_waterEye, u_waterSky, u_waterSun, u_waterToSun;
uniform float u_waterTime;
#endif
in vec4 fragColor;
in vec3 fragPosition;
in vec4 fragLightSpace;
in vec4 fragStaticLightSpace;

uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform vec3 u_villageLightDir;
uniform float u_villageShadowStrength;

out vec4 finalColor;

#ifdef BAI_DAU_WATER
vec3 RiverSurface(vec3 base, float shadow)
{
    vec2 p = fragUV;
    // Detune the crossing wave trains and let the current carry the short
    // capillary pattern downstream. Limit high frequencies at wide zoom.
    float t = u_waterTime;
    float ripple = vnoise(p * vec2(0.62, 0.20) - vec2(0.0, t * 0.23));
    float a = dot(p, vec2(1.47, 2.31)) - t * 1.43 + ripple * 1.8;
    float b = dot(p, vec2(-3.59, 1.08)) - t * 1.77;
    float c = dot(p, vec2(8.17, 2.73)) - t * 3.2 + ripple * 2.1;
    float fine = 1.0 - smoothstep(0.40, 2.2, fwidth(c));
    vec2 slope = cos(a) * vec2(0.029, 0.044) + cos(b) * vec2(-0.027, 0.008)
               + cos(c) * vec2(0.016, 0.007) * fine;
    vec3 normal = normalize(vec3(-slope.x, 1.0, -slope.y));
    vec3 view = normalize(u_waterEye - fragLocalPosition);
    float facing = clamp(dot(normal, view), 0.0, 1.0);
    float fresnel = 0.035 + 0.61 * pow(1.0 - facing, 4.0);
    float depth = fragSurfaceData.x;
    float shoal = 1.0 - smoothstep(0.05, 0.85, depth);
    vec3 reflected = u_waterSky * (0.63 + 0.12 * ripple);
    vec3 halfVector = normalize(view + u_waterToSun);
    float glint = pow(max(dot(halfVector, normal), 0.0), 86.0) * 0.48;
    vec3 color = mix(base * (0.90 + 0.12 * ripple), reflected, fresnel * (1.0 - 0.45 * shoal));
    color += u_waterSun * glint * shadow;
    return color;
}
#endif

void main()
{
#ifdef BAI_DAU_TERRAIN
    vec2 p = fragUV;
    float cover = fbm2(p * 0.105);
    float speckles = vnoise(p * 1.25);
    float breakup = (cover - 0.5) * 0.32 + (speckles - 0.5) * 0.16;
    float soil = smoothstep(0.23, 0.73, fragSurfaceData.x + breakup);
    float wet = clamp(fragSurfaceData.y + breakup * 0.45, 0.0, 1.0);
    vec3 turf = texture(texture0, p / 3.8).rgb;
    vec3 earthSample = texture(terrainSoil, p / 3.1).rgb;
    float earthGrain = dot(earthSample, vec3(0.2126, 0.7152, 0.0722));
    vec3 dryEarth = vec3(0.79 + earthGrain * 0.43) + vec3(0.034, 0.002, -0.041);
    vec3 material = mix(turf * mix(vec3(0.80, 0.84, 0.73), vec3(1.09, 1.04, 0.97), cover),
                        dryEarth, soil);
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb * material * (1.0 - wet * 0.28), 1.0);
#elif defined(BAI_DAU_WATER)
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb, 1.0);
#elif defined(BAI_DAU_REGION)
    vec2 grainUV = fragUV * 1.08;
    vec2 grainWidth = fwidth(grainUV);
    float detail = (1.0 - smoothstep(0.30, 1.40, max(grainWidth.x, grainWidth.y))) * 0.80;
    float grain = texture(texture0, grainUV).r;
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb * (1.0 + (grain - 0.90) * detail), 1.0);
#elif defined(BAI_DAU_APPROACH)
    vec3 soil = texture(texture0, fragUV).rgb;
    float grain = dot(soil, vec3(0.2126, 0.7152, 0.0722));
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb * (0.80 + 0.46 * grain),
                      fragColor.a * colDiffuse.a);
#else
    vec4 color = texture(texture0, fragUV) * fragColor * colDiffuse;
#endif
    // Derivatives work for both the terrain mesh and immediate-mode kit
    // pieces, including parts without authored normals in the batch.
    vec3 normal = cross(dFdx(fragPosition), dFdy(fragPosition));
    if (dot(normal, u_villageLightDir) < 0.0) normal = -normal;
    vec4 lightSpace = fragLightSpace;
    // Contact relief sits on the same surface as the caster. Raise the
    // compare point by a fraction of a texel toward the light to keep
    // neighboring PCF taps from re-shadowing the lit face.
    if (u_shadowEnabled > 0.5) {
        float bias = VILLAGE_LIGHT_BIAS_TEXELS * MapShadowWorldTexelSize(u_lightVP, u_shadowTexel);
        vec3 push = normalize(u_villageLightDir) * bias;
        lightSpace.xyz += (u_lightVP * vec4(push, 0.0)).xyz;
    }
    float dynamicCoverage;
    float shadow = MapShadowVisibilityCovLS(lightSpace, fragStaticLightSpace, normal,
                                          u_villageLightDir, dynamicCoverage);
#ifdef BAI_DAU_WATER
    finalColor = vec4(RiverSurface(color.rgb, shadow) * mix(0.71, 1.0, shadow), 1.0);
#else
    finalColor = vec4(color.rgb * mix(1.0 - u_villageShadowStrength, 1.0, shadow), color.a);
#endif
}
