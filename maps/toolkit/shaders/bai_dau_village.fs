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
#ifdef BAI_DAU_WATER
#include "maps/toolkit/shaders/map_sky.glsl"
#elif defined(BAI_DAU_TERRAIN) || defined(BAI_DAU_REGION)
#include "core/shaders/common/noise.glsl"
#endif
#if defined(BAI_DAU_TERRAIN) || defined(BAI_DAU_WATER)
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
    // Advect in a fixed frame. Rotating absolute positions by the bank
    // tangent stretches the wavelength at bends and on the regional river.
    mat2 turn = mat2(0.80, -0.60, 0.60, 0.80);
    vec2 flow = p - vec2(0.0, 0.72 * t);
    float broad = vnoise(flow * vec2(0.52, 0.32));
    vec2 chop = (p - u_waterWind * 0.12 - vec2(0.16, 0.43) * t) * vec2(1.4, 2.9);
    float shortWave = vnoise(turn * chop);
    float breakup = fbm2(turn * flow * 0.78 + vec2(13.8, 7.6));
    float a = flow.y * 3.35 + broad * 6.4 + breakup * 6.0;
    float b = dot(flow, vec2(-4.6, 1.8)) + breakup * 6.3 + shortWave * 2.5;
    float c = dot(chop, vec2(5.4, 5.7)) + shortWave * 5.5;
    vec3 resolved = 1.0 - smoothstep(vec3(0.60), vec3(3.0), fwidth(vec3(a, b, c)));
    vec2 slope = ((broad - 0.5) * 0.043 * across
                  + cos(a) * (across * 0.011 + tangent * 0.027) * (0.35 + breakup) * resolved.x
                  + cos(b) * (-across * 0.023 + tangent * 0.012) * (1.0 - broad) * resolved.y
                  + cos(c) * vec2(0.022, 0.028) * resolved.z) * (1.0 - 0.68 * shoal);
    vec2 delta = p - u_waterWake.xy;
    float radius = length(delta);
    float front = radius - u_waterWake.z * 1.65;
    slope += delta / max(radius, 0.04) * cos(22.0 * front) * exp(-17.0 * front * front)
           * (1.0 - smoothstep(0.2, 1.3, u_waterWake.z)) * u_waterWake.w * 0.08;
    vec3 n = normalize(vec3(-slope.x, 1.0, -slope.y));
    vec3 reflectedRay = reflect(-view, n);
    float grazing = 1.0 - clamp(dot(n, view), 0.0, 1.0);
    float fresnel = 0.022 + 0.978 * pow(grazing, 5.0);
    // Project the far tree line onto the reflected horizon, independent
    // of the small ripples. The dome supplies the same phase and sun azimuth.
    vec2 horizon = p * 0.025 + reflectedRay.xz * 4.5;
    float canopy = fbm2(horizon * 3.0);
    float bank = 1.0 - smoothstep(-0.10, 0.22, reflectedRay.y - 0.14 * canopy);
    vec3 sky = MapSkyRadianceLunar(reflectedRay, u_waterToSun, u_villageSkyAmbient,
                                  u_waterSky, u_waterSun, u_villageNight, 0.0);
    vec3 reflected = mix(sky, base * vec3(0.39, 0.57, 0.42) * (0.72 + canopy), bank);

    // The bed stays still under the passing waves. Use refracted path
    // length for attenuation, including when looking along the bank.
    vec3 ray = refract(-view, n, 0.75);
    float travel = depth / max(-ray.y, 0.45);
    vec2 bedXZ = p + ray.xz * travel;
    float sand = fbm2(bedXZ * 2.6) - 0.4375;
    vec3 bed = base * vec3(1.20, 1.02, 0.78) * (1.0 + sand * 0.46 * resolved.y);
    vec3 transmission = exp(-vec3(1.58, 0.90, 0.76) * travel);
    vec3 body = mix(base * vec3(0.52, 0.78, 0.85), bed, transmission);
    body *= mix(0.50, 1.0, shadow) * (0.94 + 0.12 * broad);
    float glint = pow(clamp(dot(reflectedRay, u_waterToSun), 0.0, 1.0), 84.0);
    return mix(body, reflected, fresnel) + u_waterSun * (glint * 0.78 * shadow);
}
#endif

#if defined(BAI_DAU_TERRAIN) || defined(BAI_DAU_REGION) || defined(BAI_DAU_BATCH)
// Solve for the surface gradient in view space. Keep the geometric normal
// for shadow bias, and limit the slope near silhouettes and degenerate UVs.
vec3 VillageRelief(vec3 n, vec2 heights, float microWeight, float slopeLimit)
{
    vec3 dx = dFdx(fragPosition);
    vec3 dy = dFdy(fragPosition);
    vec3 r1 = cross(dy, n);
    vec3 r2 = cross(n, dx);
    float det = dot(dx, r1);
    vec2 weights = vec2(1.0, microWeight);
    vec3 gradient = (dot(dFdx(heights), weights) * r1 + dot(dFdy(heights), weights) * r2) * sign(det);
    float scale = max(abs(det), 1e-10);
    return normalize(n - gradient / max(scale, length(gradient) / slopeLimit));
}
#endif

#if defined(BAI_DAU_TERRAIN) || defined(BAI_DAU_REGION)
// Keep the near grid and the first regional tile continuous at their seam.
vec3 VillageHillside(vec2 p, out float relief)
{
    vec2 q = mat2(0.80, -0.60, 0.60, 0.80) * p;
    float stand = fbm2(q * 0.053);
    float brush = fbm2(q * 0.38 + stand * 2.0);
    float clump = smoothstep(0.30, 0.64, stand * 0.68 + brush * 0.32);
    relief = stand * 1.20 + brush * 0.30;
    return mix(vec3(1.11, 1.06, 0.97), vec3(0.65, 0.81, 0.76), clump)
         * (0.86 + 0.38 * brush);
}
#endif

#ifdef BAI_DAU_TERRAIN
#include "maps/toolkit/shaders/meadow_palette.glsl"

// Match VillageStreamMask in bai_dau.c without spending a fifth sampler.
float VillageStreamMask(vec2 p)
{
    float center = -47.0 + 2.0 * sin((p.x + 27.0) * 0.13);
    return (1.0 - smoothstep(0.6, 3.1, abs(p.y - center)))
         * smoothstep(-71.0, -58.0, p.x) * (1.0 - smoothstep(-17.0, -12.0, p.x));
}

// An irregular deposit of rounded stones. Return both albedo contrast
// and a dome height in metres, so every chip faces the current sun.
vec2 VillageGravel(vec2 p)
{
    vec2 q = mat2(0.80, -0.60, 0.60, 0.80) * p * 7.8;
    q += vec2(vnoise(p * 2.0), vnoise(p * 2.0 + 28.0)) * 0.56;
    vec2 rock = vec2(0.0);
    for (int x = -1; x <= 1; ++x) for (int y = -1; y <= 1; ++y) {
        vec2 id = floor(q) + vec2(float(x), float(y));
        vec2 center = id + vec2(hash2(id + 73.1), hash2(id - 19.7));
        float size = hash2(id);
        float angle = 6.2831853 * hash2(id + 28.3);
        vec2 axis = vec2(cos(angle), sin(angle));
        vec2 local = (q - center) * mat2(axis, vec2(-axis.y, axis.x));
        local.y *= 1.0 + 0.85 * hash2(id - 31.0);
        local /= 0.10 + 0.55 * size * size;
        float r2 = dot(local, local);
        float dome = max(0.0, 1.0 - r2) * (0.005 + 0.018 * size);
        float mineral = mix(-0.34, 0.56, hash2(id + 8.6));
        if (dome > rock.y)
            rock = vec2(mineral * (1.0 - smoothstep(0.52, 1.0, r2)), dome);
    }
    return rock;
}
#endif

void main()
{
#ifdef BAI_DAU_TERRAIN
    vec2 p = fragUV;
    vec2 uv = clamp(p / vec2(290.0, 235.0) + 0.5, vec2(0.002), vec2(0.998));
    vec3 masks = texture(texture0, uv).rgb;
    float rooted = masks.b;
    masks.b = VillageStreamMask(p);
    float grain = texture(texture0, p / vec2(4.8, 3.6)).a - 0.765;
    float footprint = max(fwidth(p.x), fwidth(p.y));
    float fine = 1.0 - smoothstep(0.08, 0.32, footprint);
    float cover = fbm2(p * 0.13) - 0.5;
    float speckle = vnoise(p * 3.4) - 0.5;
    float breakup = 0.33 * cover + 0.20 * speckle * fine + 0.15 * grain;
    float stream = smoothstep(0.09, 0.84, masks.b + breakup);
    float road = smoothstep(0.10, 0.86, masks.r + breakup);
    float rut = masks.g * smoothstep(0.18, 0.77, cover + 0.5) * (1.0 - stream);
    float bank = fragSurfaceData.x;
    float wet = max(bank * (1.0 - smoothstep(-0.25, 0.28, villageWorld.y + breakup)),
                    stream * smoothstep(0.12, 0.33, -cover) * 0.48);
    float field = smoothstep(75.0, 76.7, p.x) * (1.0 - smoothstep(116.2, 117.4, p.x))
                 * smoothstep(-55.0, -53.8, p.y) * (1.0 - smoothstep(78.0, 80.0, p.y));
    float parcel = field * (1.0 - road);
    // Seedlings sit on the crowns at 0.91 m spacing. Vary saturation along
    // the troughs and leave a dry shoulder beside each raised dike.
    float furrow = 0.5 + 0.5 * cos((p.x - 76.595) * 6.9046 + cover * 1.08 + speckle * 0.36);
    float row = mix(0.5, furrow, fine);
    float dike = abs(mod(p.y + 54.0 + 11.1, 22.2) - 11.1);
    float flooded = parcel * smoothstep(0.40, 1.35, dike)
                  * smoothstep(0.24, 0.70, 0.74 - 0.58 * row - cover + 0.21 * speckle * fine);
    wet = max(wet, parcel * 0.32 + flooded * 0.65);
    vec3 soil = fragColor.rgb * (1.0 + grain * 0.68 + cover * 0.31);
    vec3 clay = mix(vec3(0.63, 0.52, 0.385), vec3(0.59, 0.40, 0.30), smoothstep(34.0, 88.0, p.y));
    clay *= 0.99 + grain * 0.56 + cover * 0.24 + speckle * 0.15 * fine - rut * 0.24;
    soil = mix(soil, clay, road * (1.0 - fragSurfaceData.y));
    float chipDetail = 1.0 - smoothstep(0.024, 0.11, footprint);
    float deposit = smoothstep(0.12, 0.76, cover + 0.52 + 0.38 * speckle);
    float chips = max(stream, road * 0.32) * deposit * chipDetail;
    vec2 rock = max(masks.b, masks.r) > 0.001 ? VillageGravel(p) : vec2(0.0);
    vec3 gravel = mix(vec3(0.43, 0.37, 0.31), vec3(0.69, 0.61, 0.50), deposit);
    soil = mix(soil, gravel * (1.03 + 0.42 * grain + 0.22 * speckle * fine), stream);
    soil *= 1.0 + chips * rock.x - wet * 0.21;
    // The same habitat drives the CPU blade palette and the turf below it.
    // Integrate the fine root contact into a broader canopy as blades recede.
    float colony = textureLod(texture0, uv, 2.0).b;
    float distanceFade = smoothstep(12.0, 46.0, length(fragPosition));
    float turf = clamp(rooted * 0.66 + colony * 0.94, 0.0, 1.0)
               * (1.0 - road) * (1.0 - stream) * (1.0 - parcel);
    vec3 canopy = MeadowCanopyColor(fragColor.a);
    vec3 litter = mix(vec3(0.19, 0.235, 0.105), canopy, 0.52);
    vec3 undergrowth = mix(litter, canopy, distanceFade * 0.72);
    undergrowth *= 1.0 + grain * 0.90 + speckle * fine * 0.24 + cover * 0.19;
    soil = mix(soil, undergrowth, turf);
    soil *= 1.0 - 0.20 * rooted * (1.0 - distanceFade);
    float hillsideHeight;
    vec3 hillside = VillageHillside(p, hillsideHeight);
    float regional = fragSurfaceData.y;
    vec3 farSoil = fragColor.rgb * hillside * (1.0 + (texture(texture0, p * 0.2).a - 0.765) * 0.80);
    soil = mix(soil, farSoil, regional);
    // Differentiate each scale before applying its screen-space filter.
    float tracks = -0.037 * masks.g * (1.0 - masks.b);
    float furrows = 0.023 * furrow * field * (1.0 - masks.r);
    float relief = mix(tracks + furrows, hillsideHeight, regional);
    float micro = 0.009 * grain + 0.014 * speckle + max(masks.b, masks.r * 0.32) * deposit * rock.y;
    vec4 color = vec4(soil * colDiffuse.rgb, 1.0);
#elif defined(BAI_DAU_WATER)
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb, 1.0);
#elif defined(BAI_DAU_REGION)
    vec2 grainUV = fragUV * 1.08;
    vec2 grainWidth = fwidth(grainUV);
    float detail = (1.0 - smoothstep(0.30, 1.40, max(grainWidth.x, grainWidth.y))) * 0.80;
    float grain = texture(texture0, grainUV).a;
    float relief;
    vec3 hillside = VillageHillside(villageWorld.xz, relief);
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb * hillside * (1.0 + (grain - 0.765) * detail), 1.0);
#elif defined(BAI_DAU_APPROACH)
    vec3 soil = texture(texture0, fragUV).rgb;
    float grain = dot(soil, vec3(0.2126, 0.7152, 0.0722));
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb * (0.80 + 0.46 * grain),
                      fragColor.a * colDiffuse.a);
#else
    vec4 material = texture(texture0, fragUV);
    vec4 color = material * fragColor * colDiffuse;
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
#if defined(BAI_DAU_TERRAIN)
    litNormal = VillageRelief(litNormal, vec2(relief, micro), chipDetail * (1.0 - regional), 0.42);
#elif defined(BAI_DAU_REGION)
    litNormal = VillageRelief(litNormal, vec2(relief, 0.0), 0.0, 0.42);
#elif defined(BAI_DAU_BATCH)
    float relief = dot(material.rgb, vec3(0.2126, 0.7152, 0.0722)) * 0.034;
    litNormal = VillageRelief(litNormal, vec2(relief, 0.0), 0.0, 0.32);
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
    // A thin film catches skylight at grazing angles, including in shade.
    float grazing = 1.0 - clamp(dot(litNormal, toCam), 0.0, 1.0);
    float sheen = flooded * (0.022 + 0.46 * pow(grazing, 5.0));
    vec3 reflectedSky = u_villageHaze * mix(0.77, 0.26, u_villageNight);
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
#ifdef BAI_DAU_TERRAIN
    finalColor.rgb = mix(finalColor.rgb, reflectedSky, sheen);
#endif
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
        if (u_villageDebug == 10) finalColor.rgb = vec3(rooted, colony, turf);
#endif
        if (u_villageDebug == 9) finalColor.rgb = vec3(visibility);
    }
}
