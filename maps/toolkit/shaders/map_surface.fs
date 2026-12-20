#version 330

#if defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_WATER) || defined(MAP_SURFACE_APPROACH) || defined(MAP_SURFACE_REGION)
// Terrain is a receiver only. Keep the sample tight to contact edges with true sin(theta) offset.
#define MAP_SHADOW_NORMAL_OFFSET_TEXELS 0.35
#define MAP_DYNAMIC_SHADOW_RADIUS 1.0
#else
// Architectural roofs/walls use sin(theta) normal offset: 0 on flat sun-facing floors,
// full 1.85-texel offset only on grazing curved tiled eaves to eliminate zebra acne.
#define MAP_SHADOW_NORMAL_OFFSET_TEXELS 1.85
#define MAP_DYNAMIC_SHADOW_RADIUS 1.0
#endif
#define MAP_SHADOW_NEAR_PRIORITY 1
#include "maps/toolkit/shaders/map_shadow.glsl"

#include "environment/shaders/cloud_shadow.glsl"
uniform sampler2D u_cloudNoise;
uniform int u_surfaceDebug;
uniform float u_surfaceNight;
uniform vec3 u_surfaceHaze;
#if defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
uniform vec4 u_lamp;
uniform float u_stoneWeather; // 0 off, <1 fired brick, 1 dressed stone; set per baked bucket / textured prim
#endif
in vec3 surfaceWorld;
in vec2 fragUV;
#ifdef MAP_SURFACE_WATER
#include "maps/toolkit/shaders/map_sky.glsl"
#elif defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_REGION) || defined(MAP_SURFACE_TREE) || defined(MAP_CART_ROAD) || defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
#include "core/shaders/common/noise.glsl"
#endif
#ifdef MAP_SURFACE_TREE
#include "maps/toolkit/shaders/tree_bark.glsl"
#endif
#if defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_WATER)
in vec2 fragSurfaceData;
in vec3 fragLocalPosition;
#endif
#if defined(MAP_SURFACE_REGION) || defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_TREE)
in vec3 terrainNormal;
#endif
#ifdef MAP_SURFACE_WATER
uniform vec3 u_waterEye, u_waterSky, u_waterSun, u_waterToSun;
uniform float u_waterTime;
uniform vec4 u_waterWake;
uniform vec2 u_waterWind;
uniform float u_waterReachSplitY;
#endif
in vec4 fragColor;
in vec3 fragPosition;
in vec4 fragLightSpace;
in vec4 fragStaticLightSpace;

uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform vec3 u_surfaceLightDir;
uniform float u_surfaceShadowStrength;
uniform vec3 u_surfaceSunColor;
uniform vec3 u_surfaceSkyAmbient;
uniform vec3 u_surfaceGroundAmbient;
uniform vec3 u_surfaceUpView;

out vec4 finalColor;

#ifdef MAP_SURFACE_WATER
vec3 MapSurfaceRiver(vec3 base, float shadow)
{
    vec2 p = fragUV;
    vec2 pDx = dFdx(p), pDy = dFdy(p);
    float pxW = max(length(pDx), length(pDy));
    vec3 view = normalize(u_waterEye - fragLocalPosition);
    float depth = max(0.0, fragSurfaceData.x);
    float shoal = 1.0 - smoothstep(0.025, 0.95, depth);
    // Support both bank-slope tangents and angular tangents across elevation reaches.
    vec2 tangent = vec2(fragSurfaceData.y, 1.0);
    if (fragLocalPosition.y < u_waterReachSplitY)
        tangent = vec2(cos(fragSurfaceData.y), sin(fragSurfaceData.y));
    tangent = normalize(tangent);
    vec2 across = vec2(tangent.y, -tangent.x);
    float t = u_waterTime;
    // Advect in a fixed frame so bends and long reaches keep uniform wave scale.
    mat2 turn = mat2(0.80, -0.60, 0.60, 0.80);
    vec2 flow = p - vec2(0.0, 0.72 * t);
    float broad = vnoise(flow * vec2(0.52, 0.32));
    vec2 chop = (p - u_waterWind * 0.12 - vec2(0.16, 0.43) * t) * vec2(1.4, 2.9);
    float shortWave = (pxW < 0.45) ? vnoise(turn * chop) : 0.5;
    float breakup = (pxW < 0.85) ? fbm2(turn * flow * 0.78 + vec2(13.8, 7.6)) : 0.4375;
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
    // Project distant tree line onto the reflected horizon, independent of small ripples.
    // Exact early-out: canopy <= 0.875 so 0.14*canopy <= 0.1225; when reflectedRay.y >= 0.35, bank == 0.
    float canopy = 0.0;
    float bank = 0.0;
    if (reflectedRay.y < 0.35) {
        vec2 horizon = p * 0.025 + reflectedRay.xz * 4.5;
        vec2 hp = horizon * 3.0;
        canopy = 0.500 * vnoise(hp) + 0.250 * vnoise(WUXING_FBM_ROT * hp * 2.0) + 0.0625;
        bank = 1.0 - smoothstep(-0.10, 0.22, reflectedRay.y - 0.14 * canopy);
    }
    vec3 sky = MapSkyRadianceLunar(reflectedRay, u_waterToSun, u_surfaceSkyAmbient,
                                  u_waterSky, u_waterSun, u_surfaceNight, 0.0);
    vec3 reflected = mix(sky, base * vec3(0.39, 0.57, 0.42) * (0.72 + canopy), bank);

    vec3 ray = refract(-view, n, 0.75);
    float travel = depth / max(-ray.y, 0.45);
    vec3 transmission = exp(-vec3(1.58, 0.90, 0.76) * travel);
    float sand = 0.0;
    if (resolved.y > 0.005 && (transmission.r + transmission.g + transmission.b) > 0.02) {
        vec2 bedXZ = (p + ray.xz * travel) * 2.6;
        sand = (0.500 * vnoise(bedXZ) + 0.250 * vnoise(WUXING_FBM_ROT * bedXZ * 2.0) + 0.0625) - 0.4375;
    }
    vec3 bed = base * vec3(1.20, 1.02, 0.78) * (1.0 + sand * 0.46 * resolved.y);
    vec3 body = mix(base * vec3(0.52, 0.78, 0.85), bed, transmission);
    body *= mix(0.50, 1.0, shadow) * (0.94 + 0.12 * broad);
    float glint = pow(clamp(dot(reflectedRay, u_waterToSun), 0.0, 1.0), 84.0);
    return mix(body, reflected, fresnel) + u_waterSun * (glint * 0.78 * shadow);
}
#endif

#if defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_REGION) || defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE) || defined(MAP_SURFACE_TREE) || defined(MAP_CART_ROAD)
#include "maps/toolkit/shaders/terrain_relief.glsl"
#endif
#if defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
// Same world-space weathering field as prop_lit rocks (no new sampler: see maps/docs/LANDMINES.md cloud-sampler trap).
#include "maps/toolkit/shaders/rock_weathering.glsl"
#endif

#if defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_REGION)
float MapSurfaceFbm2Oct(vec2 p)
{
    float v = 0.500 * vnoise(p);
    p = WUXING_FBM_ROT * p * 2.0;
    v += 0.250 * vnoise(p);
    return v + 0.0625;
}

// Shared hillside relief keeps near grid and regional tiles seamless at their border.
// Fades subpixel brush/fine octaves to their exact analytical mean as world footprint grows.
vec3 MapSurfaceHillsideLod(vec2 p, float pxSize, out float relief)
{
    vec2 q = mat2(0.80, -0.60, 0.60, 0.80) * p;
    float stand = (pxSize < 4.5) ? fbm2(q * 0.053) : MapSurfaceFbm2Oct(q * 0.053);
    float brushVis = 1.0 - smoothstep(0.9, 2.2, pxSize);
    float brush = 0.4375;
    if (brushVis > 0.001) {
        vec2 bp = q * 0.38 + stand * 2.0;
        float bRaw = (pxSize < 0.45) ? fbm2(bp) : MapSurfaceFbm2Oct(bp);
        brush = mix(0.4375, bRaw, brushVis);
    }
    float clump = smoothstep(0.30, 0.64, stand * 0.68 + brush * 0.32);
    relief = stand * 1.20 + brush * 0.30;
    return mix(vec3(1.11, 1.06, 0.97), vec3(0.65, 0.81, 0.76), clump)
         * (0.86 + 0.38 * brush);
}

vec3 MapSurfaceHillside(vec2 p, out float relief)
{
    return MapSurfaceHillsideLod(p, 0.0, relief);
}
#endif

#ifdef MAP_SURFACE_TERRAIN
#include "maps/toolkit/shaders/meadow_palette.glsl"

// Parameterized terrain mask uniforms (configured per-world in C; zero-span disables optional features).
uniform vec4 u_surfaceBounds;   // (minX, minZ, invSpanX, invSpanZ)
uniform vec4 u_streamWave;      // (centerZ, ampZ, phaseX, freqX)
uniform vec4 u_streamRange;     // (xIn0, xIn1, xOut0, xOut1); xOut1 <= xIn0 disables stream
uniform vec4 u_paddyRect;       // (minX, maxX, minZ, maxZ); maxX <= minX disables field
uniform vec4 u_paddyGrid;       // (furrowOriginX, furrowFreq, dikeOriginZ, dikePitch)
uniform vec4 u_paddyGridNS;     // (dikeOriginX, dikePitchX, 0, 0); pitch <= 0.01 disables N-S dike mask
uniform vec4 u_clayGradient;    // (zStart, zEnd, 0, 0)
uniform vec3 u_clayColorA;
uniform vec3 u_clayColorB;

float MapSurfaceStreamMask(vec2 p)
{
    if (u_streamRange.w <= u_streamRange.x) return 0.0;
    float center = u_streamWave.x + u_streamWave.y * sin((p.x + u_streamWave.z) * u_streamWave.w);
    return (1.0 - smoothstep(0.6, 3.1, abs(p.y - center)))
         * smoothstep(u_streamRange.x, u_streamRange.y, p.x)
         * (1.0 - smoothstep(u_streamRange.z, u_streamRange.w, p.x));
}

#include "maps/toolkit/shaders/terrain_surface.glsl"
#ifdef TERRAIN_EARTH_TEXTURE
uniform sampler2D u_earthGrain;
#endif
#endif

void main()
{
#ifdef MAP_SURFACE_TERRAIN
    vec2 p = fragUV;
    vec2 uv = clamp((p - u_surfaceBounds.xy) * u_surfaceBounds.zw, vec2(0.002), vec2(0.998));
    vec3 masks = texture(texture0, uv).rgb;
    float rooted = masks.b;
    masks.b = MapSurfaceStreamMask(p);
    float grain = texture(texture0, p / vec2(4.8, 3.6)).a - 0.765;
    vec2 axes = vec2(length(dFdx(p)), length(dFdy(p)));
    float footprint = max(axes.x, axes.y);
    float fine = 1.0 - smoothstep(0.08, 0.32, footprint);
    float cover = fbm2(p * 0.13) - 0.5;
    float speckle = (fine > 0.001) ? (vnoise(p * 3.4) - 0.5) : 0.0;
    vec2 bed = TerrainSedimentLod(p, fine > 0.001 || masks.b > 0.001);
    float grains = 1.0 - smoothstep(0.019, 0.069, max(0.25 * footprint, min(axes.x, axes.y)));
    float dirt = 0.0;
#ifdef TERRAIN_EARTH_TEXTURE
    vec2 earthUV = p / 2.4;
    vec2 earthDx = dFdx(earthUV), earthDy = dFdy(earthUV);
    if (grains > 0.0)
        dirt = TerrainGrain(u_earthGrain, earthUV, earthDx, earthDy,
                            smoothstep(0.23, 0.77, bed.x)) * grains;
#endif
    float breakup = 0.33 * cover + 0.20 * speckle * fine + 0.15 * grain
                  + 0.25 * (bed.y - 0.5) * fine + 0.28 * dirt;
    float stream = smoothstep(0.09, 0.84, masks.b + breakup);
    float road = smoothstep(0.10, 0.86, masks.r + breakup);
    float rut = masks.g * smoothstep(0.12, 0.76, bed.x + cover * 0.65) * (1.0 - stream);
    float bank = fragSurfaceData.x;
    float wet = max(bank * (1.0 - smoothstep(-0.25, 0.28, surfaceWorld.y + breakup)),
                    stream * smoothstep(0.12, 0.33, -cover) * 0.48);
    float field = 0.0;
    if (u_paddyRect.y > u_paddyRect.x && u_paddyRect.w > u_paddyRect.z) {
        field = smoothstep(u_paddyRect.x, u_paddyRect.x + 1.7, p.x)
              * (1.0 - smoothstep(u_paddyRect.y - 1.2, u_paddyRect.y, p.x))
              * smoothstep(u_paddyRect.z, u_paddyRect.z + 1.2, p.y)
              * (1.0 - smoothstep(u_paddyRect.w - 2.0, u_paddyRect.w, p.y));
    }
    float parcel = field * (1.0 - road);
    float furrow = 0.5;
    float flooded = 0.0;
    if (field > 0.0001 && u_paddyGrid.w > 0.01) {
        furrow = 0.5 + 0.5 * cos((p.x - u_paddyGrid.x) * u_paddyGrid.y + cover * 1.08 + speckle * 0.36);
        float row = mix(0.5, furrow, fine);
        float pitch = u_paddyGrid.w;
        float ridge = floor((p.y - u_paddyGrid.z + pitch * 0.5) / pitch);
        float dike = abs(p.y - u_paddyGrid.z - ridge * pitch - 0.13 * sin(p.x * 0.53 + ridge));
        // N-S bunds share the same wet/dry edge treatment as E-W ridges so mud
        // darkening stays continuous at parcel corners (geometry covers the crown).
        float dikeNS = 1.0;
        if (u_paddyGridNS.y > 0.01) {
            float pitchX = u_paddyGridNS.y;
            float ridgeX = floor((p.x - u_paddyGridNS.x + pitchX * 0.5) / pitchX);
            float distX = abs(p.x - u_paddyGridNS.x - ridgeX * pitchX - 0.10 * sin(p.y * 0.36 + ridgeX * 2.1));
            dikeNS = smoothstep(0.28, 0.86, distX);
        }
        flooded = parcel * smoothstep(0.28, 0.86, dike) * dikeNS
                * smoothstep(0.18, 0.62, 0.81 - 0.59 * row - cover + 0.48 * (bed.x - 0.5) + 0.12 * speckle * fine);
    }
    wet = max(wet, parcel * 0.32 + flooded * 0.65);
    vec3 soil = fragColor.rgb * (1.0 + grain * 0.68 + cover * 0.31);
    float clayBlend = (u_clayGradient.y > u_clayGradient.x)
        ? smoothstep(u_clayGradient.x, u_clayGradient.y, p.y) : 0.0;
    vec3 clay = mix(u_clayColorA, u_clayColorB, clayBlend);
    clay *= 0.99 + grain * 0.56 + cover * 0.24 + speckle * 0.15 * fine - rut * 0.24;
    soil = mix(soil, clay, road * (1.0 - fragSurfaceData.y));
    float chipDetail = 1.0 - smoothstep(0.024, 0.11, footprint);
    float shoulder = 4.0 * road * (1.0 - road);
    float deposit = smoothstep(0.24, 0.79, bed.x + 0.26 * (bed.y - 0.5) + cover * 0.52);
    float exposure = max(stream, max(road * 0.52, shoulder)) * (1.0 - 0.68 * rut);
    float chips = exposure * (0.18 + 0.82 * deposit);
    vec2 rock = chips * chipDetail > 0.001 ? TerrainGravel(p) : vec2(0.0);
    vec3 gravel = mix(vec3(0.43, 0.37, 0.31), vec3(0.69, 0.61, 0.50), deposit);
    soil = mix(soil, gravel * (1.03 + 0.42 * grain + 0.22 * speckle * fine), stream);
    float earth = max(max(road, stream), max(parcel, (1.0 - rooted) * 0.48));
    float loose = earth * (1.0 - 0.75 * flooded) * (1.0 - 0.48 * rut);
    soil *= 1.0 + chips * chipDetail * rock.x - wet * 0.21;
    soil *= 1.0 + loose * (1.48 * dirt + (bed.y - 0.5) * 0.24 * fine + (bed.x - 0.5) * 0.30);
    soil = mix(soil, soil * vec3(0.91, 0.84, 0.78), rut * wet);
    soil = mix(soil, vec3(0.32, 0.245, 0.155) * (0.94 + 0.14 * bed.x), parcel * 0.56);
    float colony = textureLod(texture0, uv, 2.0).b;
    float eligible = (1.0 - road) * (1.0 - stream) * (1.0 - parcel);
    soil = MeadowGround(soil, MeadowCanopyColor(fragColor.a), rooted, colony,
                        eligible, length(fragPosition));
    float regional = fragSurfaceData.y;
    // Form gradients before branching. Only the blend zone uses hillside noise.
    vec2 hillUV = p * 0.2;
    vec2 hillDx = dFdx(hillUV), hillDy = dFdy(hillUV);
    float hillsideHeight = 0.0;
    float regionMicro = 0.0;
    if (regional > 0.0) {
        vec3 hillside = MapSurfaceHillsideLod(p, footprint, hillsideHeight);
        float hillGrain = textureGrad(texture0, hillUV, hillDx, hillDy).a;
        float regFine = 1.0 - smoothstep(0.08, 0.35, footprint);
        vec3 farSoil = fragColor.rgb * hillside * (1.0 + (hillGrain - 0.765) * 0.80 + cover * 0.16 * regFine);
        soil = mix(soil, farSoil, regional);
        regionMicro = (0.009 * (hillGrain - 0.765) + 0.014 * speckle) * regFine;
    }
    float tracks = -0.032 * rut - 0.009 * road + 0.014 * shoulder
                 + (bed.x - 0.5) * 0.024 * loose;
    float furrows = 0.023 * furrow * field * (1.0 - masks.r);
    float relief = mix(tracks + furrows, hillsideHeight, regional);
    float villageMicro = (0.009 * grain + 0.014 * speckle) * (1.0 - flooded)
                       + loose * (0.013 * dirt + 0.012 * (bed.y - 0.5)) + chips * rock.y;
    float micro = mix(villageMicro, regionMicro, regional);
    vec4 color = vec4(soil * colDiffuse.rgb, 1.0);
#elif defined(MAP_SURFACE_WATER)
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb, fragColor.a * colDiffuse.a);
#elif defined(MAP_SURFACE_REGION)
    vec2 regP = surfaceWorld.xz;
    vec2 grainUV = fragUV * 1.08;
    vec2 grainDx = dFdx(grainUV), grainDy = dFdy(grainUV);
    vec2 grainWidth = abs(grainDx) + abs(grainDy);
    float detail = (1.0 - smoothstep(0.30, 1.40, max(grainWidth.x, grainWidth.y))) * 0.80;
    float grain = (detail > 0.001) ? textureGrad(texture0, grainUV, grainDx, grainDy).a : 0.765;
    float pxSize = max(length(dFdx(regP)), length(dFdy(regP)));
    float regFine = 1.0 - smoothstep(0.08, 0.35, pxSize);
    float regCover = (regFine > 0.001) ? (fbm2(regP * 0.13) - 0.5) : 0.0;
    float regSpeckle = (regFine > 0.001) ? (vnoise(regP * 3.4) - 0.5) : 0.0;
    float relief;
    vec3 hillside = MapSurfaceHillsideLod(regP, pxSize, relief);
    float regMicro = (0.009 * (grain - 0.765) + 0.014 * regSpeckle) * regFine;
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb * hillside *
                      (1.0 + (grain - 0.765) * detail + regCover * 0.16 * regFine), 1.0);
#elif defined(MAP_SURFACE_TREE)
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb, 1.0);
    vec2 barkDx = dFdx(fragUV), barkDy = dFdy(fragUV);
    vec2 footprint = abs(barkDx) + abs(barkDy);
    bool blade = fragUV.x >= 0.0;
    float height = 0.0;
    if (blade) {
        float side = abs(fragUV.x - 0.5);
        color.rgb *= 1.08 - side * 0.29;
        float nearLeaf = 1.0 - smoothstep(0.025, 0.13, max(footprint.x, footprint.y));
        if (nearLeaf > 0.0) {
            float t = fragUV.y;
            float rib = 1.0 - smoothstep(0.005, 0.025, side);
            float v = (t - side * (0.34 + 0.39 * side)) * 8.0;
            float vein = (1.0 - smoothstep(0.012, 0.105, abs(fract(v + 0.5) - 0.5)))
                       * (1.0 - smoothstep(0.12, 0.43, side));
            float ribs = (rib * 0.36 + vein * 0.19) * nearLeaf;
            color.rgb += fragColor.rgb * colDiffuse.rgb * ribs * vec3(1.13, 1.0, 0.53);
            height = ribs * 0.004;
        }
    }
#elif defined(MAP_SURFACE_APPROACH)
    vec3 soil = texture(texture0, fragUV).rgb;
    float grain = dot(soil, vec3(0.2126, 0.7152, 0.0722));
#ifdef MAP_CART_ROAD
    // Follow the lane around bends. World-space grit stays round even at joins.
    vec2 p = surfaceWorld.xz;
    float pixel = max(length(dFdx(p)), length(dFdy(p)));
    float fine = 1.0 - smoothstep(0.025, 0.095, pixel);
    float wear = 1.0 - smoothstep(0.14, 0.48, pixel);
    float patchiness = fbm2(p * 0.61);
    float drift = vnoise(vec2(fragUV.y * 0.43, 3.2)) - 0.5;
    float side = abs(fragUV.x + drift * 0.30);
    float tread = abs(side - 0.47 - (patchiness - 0.45) * 0.065);
    float rut = (1.0 - smoothstep(0.025, 0.135, tread)) * wear;
    float edge = smoothstep(0.85, 1.60, side + (patchiness - 0.45) * 0.50);
    float grit = vnoise(p * 9.0) - 0.5;
    float chip = smoothstep(0.21, 0.40, grit) * fine * (0.42 + edge);
    float damp = smoothstep(0.35, 0.74, patchiness) * (0.25 + 0.75 * rut);
    vec3 earth = fragColor.rgb * (0.83 + 0.36 * grain + 0.38 * (patchiness - 0.45));
    earth *= 1.0 - 0.19 * rut - 0.22 * damp + 0.23 * grit * fine;
    earth = mix(earth, vec3(0.34, 0.345, 0.17), edge * 0.65);
    earth = mix(earth, vec3(0.69, 0.62, 0.49), min(1.0, chip * 0.74));
    float roadHeight = -0.027 * rut + 0.035 * patchiness + 0.012 * chip + 0.009 * grit * fine;
    vec4 color = vec4(earth * colDiffuse.rgb, fragColor.a * colDiffuse.a * (1.0 - edge * 0.38));
#else
    vec4 color = vec4(fragColor.rgb * colDiffuse.rgb * (0.80 + 0.46 * grain),
                      fragColor.a * colDiffuse.a);
#endif
#else
    vec4 material = texture(texture0, fragUV);
    vec4 color = material * fragColor * colDiffuse;
#endif
    vec3 px = dFdx(fragPosition), py = dFdy(fragPosition);
    vec3 face = cross(px, py);
    float area2 = dot(face, face);
    vec3 normal = area2 > 1e-24 ? face * inversesqrt(area2) : u_surfaceUpView;
    vec3 toCam = normalize(-fragPosition);
#if defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_REGION)
    vec3 litNormal = normalize(terrainNormal);
#elif defined(MAP_SURFACE_TREE)
    vec3 litNormal = normalize(terrainNormal);
    if (dot(litNormal, toCam) < 0.0) litNormal = -litNormal;
    litNormal = TerrainRelief(fragPosition, litNormal, vec2(height, 0.0), 0.0, 0.52);
    float barkRoughness = 1.0;
    if (fragUV.x < -2.5)
        litNormal = TreeBarkSurface(texture0, color.rgb, fragUV, barkDx, barkDy,
                                    px, py, litNormal, barkRoughness);
#else
    vec3 litNormal = dot(normal, toCam) < 0.0 ? -normal : normal;
#endif
#if defined(MAP_SURFACE_TERRAIN)
    litNormal = TerrainRelief(fragPosition, litNormal, vec2(relief, micro), chipDetail * (1.0 - regional), 0.42);
#elif defined(MAP_SURFACE_REGION)
    litNormal = TerrainRelief(fragPosition, litNormal, vec2(relief, regMicro), 0.0, 0.42);
#elif defined(MAP_CART_ROAD)
    litNormal = TerrainRelief(fragPosition, litNormal, vec2(roadHeight, 0.0), 0.0, 0.36);
#elif defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
    float relief = dot(material.rgb, vec3(0.2126, 0.7152, 0.0722)) * 0.034;
    litNormal = TerrainRelief(fragPosition, litNormal, vec2(relief, 0.0), 0.0, 0.32);
#endif
    // Keep geometric receiver normal consistently outward-facing (toward camera / terrain up).
    // Never flip a back-facing roof facet toward the sun (that pushes normal offset INWARD
    // and causes grazing curved-roof zebra acne). Back-facing facets have ndl == 0 and skip
    // shadow sampling altogether.
#if defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_REGION)
    vec3 shadowNormal = normalize(terrainNormal);
#else
    vec3 shadowNormal = dot(normal, toCam) < 0.0 ? -normal : normal;
#endif
    float geomSunDot = dot(shadowNormal, u_surfaceLightDir);
    vec4 lightSpace = fragLightSpace;
    float coverage = 0.0;
#if defined(MAP_SURFACE_TERRAIN) || defined(MAP_SURFACE_REGION)
    float visibility = (geomSunDot > -0.15)
        ? MapShadowVisibilityCovLS(lightSpace, fragStaticLightSpace, shadowNormal,
                                   u_surfaceLightDir, coverage)
        : 0.0;
#elif defined(MAP_SURFACE_TREE)
    vec3 biasNormal = blade && geomSunDot < 0.0 ? -shadowNormal : shadowNormal;
    // Only blades transmit light. Unlit wood has no direct term to shadow.
    float visibility = 0.0;
    if (blade || dot(litNormal, u_surfaceLightDir) > 0.0 || u_surfaceDebug != 0)
        visibility = MapShadowFoliageVisibilityLS(lightSpace, fragStaticLightSpace, biasNormal,
                                                  u_surfaceLightDir, dot(fragPosition, fragPosition));
#elif defined(MAP_SURFACE_WATER)
    float visibility = (geomSunDot > 0.005)
        ? MapShadowFoliageVisibilityLS(lightSpace, fragStaticLightSpace, shadowNormal,
                                       u_surfaceLightDir, dot(fragPosition, fragPosition)) * smoothstep(0.005, 0.075, geomSunDot)
        : 0.0;
#else
    float visibility = (geomSunDot > 0.005)
        ? MapShadowVisibilityCovLS(lightSpace, fragStaticLightSpace, shadowNormal,
                                   u_surfaceLightDir, coverage) * smoothstep(0.005, 0.075, geomSunDot)
        : 0.0;
#endif
    float cloud = Environment_CloudVisibility(u_cloudNoise, surfaceWorld);
    float shadow = visibility * cloud;
    float ndl = max(dot(litNormal, u_surfaceLightDir), 0.0);
    float up = clamp(dot(litNormal, u_surfaceUpView), -1.0, 1.0);
    vec3 hemi = mix(u_surfaceGroundAmbient, u_surfaceSkyAmbient, up * 0.5 + 0.5);
    vec3 direct = u_surfaceSunColor * u_surfaceShadowStrength;
    vec3 lightMul = hemi * (0.48 + u_surfaceNight * 0.28) + direct * (ndl * shadow * 1.04);
#if defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
    float stoneDebugMoss = 0.0;
    float stoneDebugMineral = 0.0;
#endif
#ifdef MAP_SURFACE_TREE
    if (blade) {
        float cosine = dot(litNormal, u_surfaceLightDir);
        float wrap = max(0.0, (cosine + 0.23) * 0.813);
        float transmission = max(0.0, -cosine) * 0.54;
        float glint = 0.0;
        if (shadow > 0.0 && footprint.x < 0.32) {
            float spec = max(0.0, dot(litNormal, normalize(toCam + u_surfaceLightDir)));
            float s2 = spec * spec, s4 = s2 * s2, s8 = s4 * s4;
            glint = s8 * s8 * s4 * s2 * (1.0 - smoothstep(0.08, 0.32, footprint.x));
        }
        lightMul = mix(hemi, u_surfaceSkyAmbient, 0.43) * (0.70 + u_surfaceNight * 0.17)
                 + direct * shadow * (wrap + vec3(1.15, 1.0, 0.57) * transmission + 0.23 * glint);
    } else {
        lightMul += hemi * 0.14;
    }
#elif defined(MAP_SURFACE_TERRAIN)
    vec3 halfVec = normalize(u_surfaceLightDir + toCam);
    float wetSpec = pow(clamp(dot(litNormal, halfVec), 0.0, 1.0), 38.0) * wet * 0.20;
    lightMul += direct * wetSpec * shadow;
    float grazing = 1.0 - clamp(dot(litNormal, toCam), 0.0, 1.0);
    float sheen = flooded * (0.09 + 0.61 * pow(grazing, 4.0));
    vec3 reflectedSky = u_surfaceHaze * mix(0.77, 0.26, u_surfaceNight);
    float steep = 1.0 - smoothstep(0.42, 0.78, up);
    color.rgb *= mix(vec3(1.0), vec3(1.03, 0.99, 0.91), steep * 0.35);
#elif defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
    float vertical = 1.0 - smoothstep(0.1, 0.65, abs(up));
    float damp = vertical * (1.0 - smoothstep(0.45, 1.25, surfaceWorld.y));
    color.rgb *= mix(vec3(1.0), vec3(0.70, 0.76, 0.77), damp);
    float spec = clamp(dot(litNormal, normalize(u_surfaceLightDir + toCam)), 0.0, 1.0);
    float roof = smoothstep(2.6, 3.2, surfaceWorld.y) * max(up, 0.0);
    lightMul += direct * shadow * mix(0.035 * pow(spec, 9.0), 0.18 * pow(spec, 34.0), roof);
    if (u_stoneWeather > 0.001) {
        // Dressed stone (paving, plinths, well, lantern) shares the rock system's
        // continuous world-space field at the same scale, so moss/mineral patches
        // continue across built stone and adjacent prop_lit boulders. UV grain stays
        // the rock diffuse; only albedo weathering is applied (no normal/roughness here).
        const float weatherScale = 0.62;
        RockWeather stone = RockSampleWeather(surfaceWorld * weatherScale,
                                              dFdx(surfaceWorld) * weatherScale,
                                              dFdy(surfaceWorld) * weatherScale);
        float luma = dot(color.rgb, vec3(0.3333333));
        float mineralMix = smoothstep(0.12, 0.88, stone.mineral * 0.68 + stone.wear * 0.32);
        vec3 weathered = mix(color.rgb, vec3(luma), 0.08) * 0.96
                       * mix(vec3(0.86, 0.83, 0.80), vec3(1.10, 1.06, 1.00), mineralMix);
        float mossPatch = clamp(0.36 * stone.wear + 0.64 * (1.0 - stone.mineral), 0.0, 1.0);
        float mossMask = smoothstep(0.52, 0.82, mossPatch + (0.48 - luma) * 0.45)
                       * clamp(smoothstep(0.45, 0.82, up) * 0.85 + damp * 0.55, 0.0, 1.0);
        vec3 mossTone = mix(vec3(0.15, 0.21, 0.10), vec3(0.24, 0.30, 0.14), mossPatch * 0.7 + luma * 0.3);
        mossTone = mix(mossTone, vec3(0.46, 0.45, 0.24), smoothstep(0.56, 0.88, color.rgb.r) * 0.50);
        weathered = mix(weathered, mossTone, mossMask * 0.55);
        stoneDebugMoss = mossMask;
        stoneDebugMineral = mineralMix;
        color.rgb = mix(color.rgb, weathered, u_stoneWeather);
        lightMul += direct * shadow * pow(spec, 9.0) * 0.06 * u_stoneWeather * damp;
    }
#endif
#ifdef MAP_SURFACE_WATER
    finalColor = vec4(MapSurfaceRiver(color.rgb, shadow), 1.0);
#else
    finalColor = vec4(color.rgb * lightMul, color.a);
#ifdef MAP_SURFACE_TREE
    if (barkRoughness < 1.0 && shadow > 0.0)
        finalColor.rgb += direct * shadow * TreeBarkSpecular(litNormal, toCam, u_surfaceLightDir, barkRoughness);
#endif
#ifdef MAP_SURFACE_TERRAIN
    finalColor.rgb = mix(finalColor.rgb, reflectedSky, sheen);
#endif
#endif
#if defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
    if (u_lamp.y > 0.0 && u_surfaceNight > 0.0) {
        vec3 delta = surfaceWorld - u_lamp.xyz;
        delta.x = min(abs(delta.x), abs(surfaceWorld.x - u_lamp.w));
        float d2 = dot(delta, delta);
        float pool = (1.0 - smoothstep(1.0, 10.5, d2)) / (0.38 + d2);
        float wick = 1.0 - smoothstep(0.017, 0.031, d2);
        finalColor.rgb += vec3(1.0, 0.49, 0.16) * u_surfaceNight *
                          (color.rgb * pool * 1.7 + wick * 1.9);
    }
#endif
#if defined(MAP_SURFACE_REGION) || defined(MAP_SURFACE_APPROACH) || defined(MAP_SURFACE_WATER) || defined(MAP_SURFACE_TERRAIN)
    float range = length(fragPosition);
    float air = 1.0 - exp(-max(range - 65.0, 0.0) * 0.00155);
    finalColor.rgb = mix(finalColor.rgb, u_surfaceHaze * 0.70, air * 0.83);
#endif
    if (u_surfaceDebug != 0) {
        float slope = 1.0 - clamp(geomSunDot, 0.0, 1.0);
        if (u_surfaceDebug == 1) finalColor.rgb = color.rgb;
        if (u_surfaceDebug == 2) finalColor.rgb = litNormal * 0.5 + 0.5;
#ifdef MAP_SURFACE_TREE
        if (u_surfaceDebug == 11) finalColor.rgb = vec3(barkRoughness);
#endif
        if (u_surfaceDebug == 3) finalColor.rgb = vec3(ndl);
        if (u_surfaceDebug == 4) finalColor.rgb = hemi;
        if (u_surfaceDebug == 5) finalColor.rgb = vec3(MapDynamicShadowVisibilityCovLS(lightSpace, slope, coverage));
        if (u_surfaceDebug == 6) finalColor.rgb = vec3(MapStaticShadowVisibilityLS(fragStaticLightSpace, slope));
        if (u_surfaceDebug == 7) finalColor.rgb = vec3(cloud);
#ifdef MAP_SURFACE_TERRAIN
        if (u_surfaceDebug == 8) finalColor.rgb = masks;
        if (u_surfaceDebug == 10) finalColor.rgb = vec3(rooted, colony, eligible);
#endif
#if defined(MAP_SURFACE_BATCH) || defined(MAP_SURFACE_VILLAGE)
        if (u_surfaceDebug == 12) finalColor.rgb = mix(vec3(stoneDebugMineral), vec3(0.15, 0.35, 0.12), stoneDebugMoss);
#endif
        if (u_surfaceDebug == 9) finalColor.rgb = vec3(visibility);
    }
}
