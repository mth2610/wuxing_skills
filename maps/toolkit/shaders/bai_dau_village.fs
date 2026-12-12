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
#define MAP_SHADOW_NEAR_PRIORITY 1
#include "maps/toolkit/shaders/map_shadow.glsl"

#include "environment/shaders/cloud_shadow.glsl"
uniform sampler2D u_cloudNoise;
uniform int u_villageDebug;
uniform float u_villageNight;
uniform vec3 u_villageHaze;
#ifdef BAI_DAU_BATCH
uniform vec4 u_lamp;
#endif
in vec3 villageWorld;
in vec2 fragUV;
#if defined(BAI_DAU_TERRAIN) || defined(BAI_DAU_WATER)
#include "core/shaders/common/noise.glsl"
in vec2 fragSurfaceData;
in vec3 fragLocalPosition;
#endif
#if defined(BAI_DAU_REGION) || defined(BAI_DAU_TERRAIN)
in vec3 terrainNormal;
#endif
#ifdef BAI_DAU_WATER
uniform vec3 u_waterEye, u_waterSky, u_waterSun, u_waterToSun;
uniform float u_waterTime;
uniform vec4 u_waterWake;
uniform vec2 u_waterWind;
#endif
in vec4 fragColor;
in vec3 fragPosition;
in vec4 fragLightSpace;
in vec4 fragStaticLightSpace;

uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform vec3 u_villageLightDir;
uniform float u_villageShadowStrength;
uniform vec3 u_villageSunColor;
uniform vec3 u_villageSkyAmbient;
uniform vec3 u_villageGroundAmbient;
uniform vec3 u_villageUpView;


out vec4 finalColor;

#ifdef BAI_DAU_WATER
vec3 RiverSurface(vec3 base, float shadow)
{
    vec2 p = fragUV;
    vec3 view = normalize(u_waterEye - fragLocalPosition);
    float depth = max(0.0, fragSurfaceData.x);
    float shoal = 1.0 - smoothstep(0.025, 0.95, depth);
    // The two reaches have independent elevations and bank tangents.
    vec2 tangent = vec2(fragSurfaceData.y, 1.0);
    if (fragLocalPosition.y < -4.0) tangent = vec2(cos(fragSurfaceData.y), sin(fragSurfaceData.y));
    tangent = normalize(tangent);
    vec2 across = vec2(tangent.y, -tangent.x);
    float t = u_waterTime;
    // Advect two decorrelated scales. Keep the phase velocity independent
    // of the bank tangent to avoid stretching ripples on long playthroughs.
    mat2 turn = mat2(0.80, -0.60, 0.60, 0.80);
    vec2 flow = vec2(dot(p, across), dot(p, tangent));
    flow.y -= 0.83 * t;
    float broad = vnoise(flow * vec2(0.52, 0.32));
    vec2 chop = (flow - u_waterWind * 0.12) * vec2(1.4, 2.9);
    float shortWave = vnoise(turn * chop);
    float breakup = vnoise(turn * (flow * 0.78) + vec2(13.8, 7.6));
    float a = flow.y * 3.35 + broad * 6.4 + breakup * 3.0;
    float b = dot(flow, vec2(-4.6, 1.8)) + breakup * 6.3 + shortWave * 2.5;
    float c = dot(chop, vec2(5.4, 5.7)) + shortWave * 5.5;
    float fine = 1.0 - smoothstep(0.55, 2.75, fwidth(c));
    float wide = 1.0 - smoothstep(0.64, 3.2, fwidth(a));
    vec2 slope = ((broad - 0.5) * 0.036 * across
                  + cos(a) * (across * 0.009 + tangent * 0.019) * (0.35 + breakup)
                  + cos(b) * (-across * 0.017 + tangent * 0.009) * (1.0 - broad)
                  + cos(c) * vec2(0.018, 0.022) * fine) * (1.0 - 0.68 * shoal) * wide;
    vec2 delta = p - u_waterWake.xy;
    float radius = length(delta);
    float front = radius - u_waterWake.z * 1.65;
    slope += delta / max(radius, 0.04) * cos(22.0 * front) * exp(-17.0 * front * front)
           * (1.0 - smoothstep(0.2, 1.3, u_waterWake.z)) * u_waterWake.w * 0.08;
    vec3 n = normalize(vec3(-slope.x, 1.0, -slope.y));
    vec3 reflectedRay = reflect(-view, n);
    float fresnel = 0.055 + 0.79 * pow(1.0 - clamp(dot(n, view), 0.0, 1.0), 4.0);
    // Low-frequency bank silhouette, softened by surface roughness.
    float canopy = vnoise(p * 0.19 + reflectedRay.xz * 2.7);
    float bank = 1.0 - smoothstep(-0.045, 0.24, reflectedRay.y - 0.12 * canopy);
    vec3 reflected = mix(u_waterSky * (0.80 + reflectedRay.y * 0.13),
                         base * vec3(0.52, 0.66, 0.54), bank);
    float glint = pow(max(dot(normalize(view + u_waterToSun), n), 0.0), 145.0);
    vec3 bed = base * mix(vec3(1.11, 1.02, 0.84), vec3(0.62, 0.83, 0.91),
                          1.0 - exp(-depth * 1.3));
    bed *= 0.91 + 0.15 * broad + (shortWave - 0.5) * (0.07 + 0.25 * shoal) * fine;
    vec3 water = mix(bed * mix(0.55, 1.0, shadow), reflected, fresnel * (1.0 - shoal * 0.62));
    return water + u_waterSun * (glint * 0.92 * shadow);
}
#endif

void main()
{
#ifdef BAI_DAU_TERRAIN
    vec2 p = fragUV;
    vec2 uv = clamp(p / vec2(290.0, 235.0) + 0.5, vec2(0.002), vec2(0.998));
    vec3 masks = texture(texture0, uv).rgb;
    float grain = texture(texture0, p / vec2(4.8, 3.6)).a - 0.765;
    float fine = 1.0 - smoothstep(0.08, 0.32, max(fwidth(p.x), fwidth(p.y)));
    float cover = fbm2(p * 0.13) - 0.5;
    float speckle = vnoise(p * 3.4) - 0.5;
    float breakup = 0.33 * cover + 0.20 * speckle * fine + 0.15 * grain;
    float stream = smoothstep(0.09, 0.84, masks.b + breakup);
    float road = smoothstep(0.10, 0.86, masks.r + breakup);
    float rut = masks.g * smoothstep(0.18, 0.77, cover + 0.5) * (1.0 - stream);
    float bank = fragSurfaceData.x;
    float wet = max(bank * (1.0 - smoothstep(-0.25, 0.28, villageWorld.y + breakup)),
                    stream * smoothstep(0.12, 0.33, -cover) * 0.48);
    float parcel = smoothstep(75.0, 76.7, p.x) * (1.0 - smoothstep(116.2, 117.4, p.x))
                 * smoothstep(-55.0, -53.8, p.y) * (1.0 - smoothstep(78.0, 80.0, p.y)) * (1.0 - road);
    float furrow = 0.5 + 0.5 * cos((p.x - 76.59) * 6.9046);
    wet = max(wet, parcel * (0.35 + 0.35 * (1.0 - furrow) * fine));
    vec3 soil = fragColor.rgb * (1.0 + grain * 0.68 + cover * 0.31);
    vec3 clay = mix(vec3(0.63, 0.52, 0.385), vec3(0.59, 0.40, 0.30), smoothstep(34.0, 88.0, p.y));
    clay *= 0.99 + grain * 0.56 + cover * 0.24 + speckle * 0.15 * fine - rut * 0.24;
    soil = mix(soil, clay, road * (1.0 - fragSurfaceData.y));
    if (stream > 0.001) {
        // Scatter rounded quartz chips in the dry bed. The rotated cell
        // lattice is jittered and each stone has its own radius and tone.
        vec2 q = mat2(0.80, -0.60, 0.60, 0.80) * p * vec2(8.3, 10.7);
        vec2 base = floor(q - 0.5);
        float stone = 0.0;
        for (int x = 0; x <= 1; ++x) for (int y = 0; y <= 1; ++y) {
            vec2 id = base + vec2(float(x), float(y));
            float size = hash2(id);
            vec2 center = id + 0.18 + 0.64 * vec2(hash2(id + 73.1), hash2(id - 19.7));
            vec2 local = (q - center) / (0.16 + 0.32 * size);
            float disk = 1.0 - smoothstep(0.40, 1.0, dot(local, local));
            stone = max(stone, disk * (0.56 + 0.42 * size + 0.18 * local.x));
        }
        vec3 gravel = mix(vec3(0.53, 0.46, 0.39), vec3(0.88, 0.86, 0.78), mix(0.24, stone, fine));
        soil = mix(soil, gravel * (1.01 + 0.29 * grain + 0.24 * cover + 0.12 * speckle), stream);
    }
    soil *= 1.0 - wet * 0.21 + parcel * fine * (furrow - 0.5) * 0.18;
    vec4 color = vec4(soil * colDiffuse.rgb, 1.0);
#elif defined(BAI_DAU_WATER)
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb, 1.0);
#elif defined(BAI_DAU_REGION)
    vec2 grainUV = fragUV * 1.08;
    vec2 grainWidth = fwidth(grainUV);
    float detail = (1.0 - smoothstep(0.30, 1.40, max(grainWidth.x, grainWidth.y))) * 0.80;
    float grain = texture(texture0, grainUV).a;
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb * (1.0 + (grain - 0.765) * detail), 1.0);
#elif defined(BAI_DAU_APPROACH)
    vec3 soil = texture(texture0, fragUV).rgb;
    float grain = dot(soil, vec3(0.2126, 0.7152, 0.0722));
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb * (0.80 + 0.46 * grain),
                      fragColor.a * colDiffuse.a);
#else
    vec4 color = texture(texture0, fragUV) * fragColor * colDiffuse;
#endif
    // Normalize before lighting. Derivative area changes quadratically with
    // resolution and must never scale irradiance or the wet highlight.
    vec3 face = cross(dFdx(fragPosition), dFdy(fragPosition));
    float area2 = dot(face, face);
    vec3 normal = area2 > 1e-24 ? face * inversesqrt(area2) : u_villageUpView;
    vec3 toCam = normalize(-fragPosition);
#if defined(BAI_DAU_TERRAIN) || defined(BAI_DAU_REGION)
    vec3 litNormal = normalize(terrainNormal);
#else
    vec3 litNormal = dot(normal, toCam) < 0.0 ? -normal : normal;
#endif
    if (dot(normal, u_villageLightDir) < 0.0) normal = -normal;
    vec4 lightSpace = fragLightSpace;
    if (u_shadowEnabled > 0.5) {
        float bias = VILLAGE_LIGHT_BIAS_TEXELS * MapShadowWorldTexelSize(u_lightVP, u_shadowTexel);
        lightSpace.xyz += (u_lightVP * vec4(u_villageLightDir * bias, 0.0)).xyz;
    }
    float coverage;
    float visibility = MapShadowVisibilityCovLS(lightSpace, fragStaticLightSpace, normal,
                                                u_villageLightDir, coverage);
    float cloud = Environment_CloudVisibility(u_cloudNoise, villageWorld);
    float shadow = visibility * cloud;
    float ndl = max(dot(litNormal, u_villageLightDir), 0.0);
    float up = clamp(dot(litNormal, u_villageUpView), -1.0, 1.0);
    vec3 hemi = mix(u_villageGroundAmbient, u_villageSkyAmbient, up * 0.5 + 0.5);
    vec3 direct = u_villageSunColor * u_villageShadowStrength;
    vec3 lightMul = hemi * (0.48 + u_villageNight * 0.28) + direct * (ndl * shadow * 1.04);
#ifdef BAI_DAU_TERRAIN
    vec3 halfVec = normalize(u_villageLightDir + toCam);
    float wetSpec = pow(clamp(dot(litNormal, halfVec), 0.0, 1.0), 38.0) * wet * 0.20;
    lightMul += direct * wetSpec * shadow;
    float steep = 1.0 - smoothstep(0.42, 0.78, up);
    color.rgb *= mix(vec3(1.0), vec3(1.03, 0.99, 0.91), steep * 0.35);
#elif defined(BAI_DAU_BATCH)
    // Weathering on upright surfaces, coolest at the damp base of a wall.
    float vertical = 1.0 - smoothstep(0.1, 0.65, abs(up));
    float damp = vertical * (1.0 - smoothstep(0.45, 1.25, villageWorld.y));
    color.rgb *= mix(vec3(1.0), vec3(0.70, 0.76, 0.77), damp);
    float spec = clamp(dot(litNormal, normalize(u_villageLightDir + toCam)), 0.0, 1.0);
    float roof = smoothstep(2.6, 3.2, villageWorld.y) * max(up, 0.0);
    lightMul += direct * shadow * mix(0.035 * pow(spec, 9.0), 0.18 * pow(spec, 34.0), roof);
#endif
#ifdef BAI_DAU_WATER
    finalColor = vec4(RiverSurface(color.rgb, shadow), 1.0);
#else
    finalColor = vec4(color.rgb * lightMul, color.a);
#endif
#ifdef BAI_DAU_BATCH
    if (u_lamp.y > 0.0 && u_villageNight > 0.0) {
        vec3 delta = villageWorld - u_lamp.xyz;
        delta.x = min(abs(delta.x), abs(villageWorld.x - u_lamp.w));
        float d2 = dot(delta, delta);
        float pool = (1.0 - smoothstep(1.0, 10.5, d2)) / (0.38 + d2);
        float wick = 1.0 - smoothstep(0.017, 0.031, d2);
        finalColor.rgb += vec3(1.0, 0.49, 0.16) * u_villageNight *
                          (color.rgb * pool * 1.7 + wick * 1.9);
    }
#endif
#if defined(BAI_DAU_REGION) || defined(BAI_DAU_APPROACH) || defined(BAI_DAU_WATER) || defined(BAI_DAU_TERRAIN)
    // Extinction above the ground fog separates successive ridge lines.
    float range = length(fragPosition);
    float air = 1.0 - exp(-max(range - 65.0, 0.0) * 0.00155);
    finalColor.rgb = mix(finalColor.rgb, u_villageHaze * 0.70, air * 0.83);
#endif
    if (u_villageDebug != 0) {
        float slope = 1.0 - clamp(dot(normal, u_villageLightDir), 0.0, 1.0);
        if (u_villageDebug == 1) finalColor.rgb = color.rgb;
        if (u_villageDebug == 2) finalColor.rgb = litNormal * 0.5 + 0.5;
        if (u_villageDebug == 3) finalColor.rgb = vec3(ndl);
        if (u_villageDebug == 4) finalColor.rgb = hemi;
        if (u_villageDebug == 5) finalColor.rgb = vec3(MapDynamicShadowVisibilityCovLS(lightSpace, slope, coverage));
        if (u_villageDebug == 6) finalColor.rgb = vec3(MapStaticShadowVisibilityLS(fragStaticLightSpace, slope));
        if (u_villageDebug == 7) finalColor.rgb = vec3(cloud);
#ifdef BAI_DAU_TERRAIN
        if (u_villageDebug == 8) finalColor.rgb = masks;
#endif
        if (u_villageDebug == 9) finalColor.rgb = vec3(visibility);
    }
}
