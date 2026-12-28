#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"
#include "core/shaders/common/volumetric_raymarch.glsl"

// ============================================================================
// raymarch_shockwave_refract.fs — Full-Resolution Analytic Shockwave Refraction
// ============================================================================
// Zero-raymarch-loop optical heat/pressure lensing at native resolution for all
// 4 Raymarch Shockwave shapes (toroidal ring, spherical dome, Mach cone, dual
// pulse), occluded cleanly against scene linear depth.
// ============================================================================

in vec3 v_viewPos;

uniform sampler2D texture0;       // 528x528 packed 64^3 seamless RGBA8 3D noise atlas
uniform sampler2D u_sceneTex;     // Sample-safe full-scene HDR snapshot
uniform sampler2D u_depthTex;     // Linear view-axis scene depth (R32F)

uniform vec4 u_centerScale;       // xyz: world origin (m), w: scale (m)
uniform vec4 u_refractParams;     // x: phaseT [0..1], y: waveR, z: shockStrength, w: shapeId
uniform vec4 u_boundParams;       // x: outerR, y: ringThick, z: yMin, w: yMax
uniform vec4 u_envParams;         // x: hasScene, y: sceneResX, z: sceneResY, w: hasDepth
uniform vec4 u_seedParams;        // xyz: noise phase offset, w: ringHeight

uniform vec3 u_camPos;
uniform vec3 u_camR;
uniform vec3 u_camU;
uniform vec3 u_camF;

uniform vec3 u_waveR;
uniform vec3 u_waveU;
uniform vec3 u_waveF;

vec2 rsw_r_intersectCylXZ(vec2 ro, vec2 rd, float r)
{
    float a = dot(rd, rd);
    if (a < 1e-7) return (dot(ro, ro) <= r * r) ? vec2(-1e5, 1e5) : vec2(1.0, -1.0);
    float b = dot(ro, rd);
    float c = dot(ro, ro) - r * r;
    float d = b * b - a * c;
    if (d < 0.0) return vec2(1.0, -1.0);
    float sq = sqrt(d);
    float invA = 1.0 / a;
    return vec2((-b - sq) * invA, (-b + sq) * invA);
}

vec2 rsw_r_intersectSlabY(float roY, float rdY, float yMin, float yMax)
{
    if (abs(rdY) < 1e-6) return (roY >= yMin && roY <= yMax) ? vec2(-1e5, 1e5) : vec2(1.0, -1.0);
    float invD = 1.0 / rdY;
    float t0 = (yMin - roY) * invD;
    float t1 = (yMax - roY) * invD;
    return vec2(min(t0, t1), max(t0, t1));
}

void main()
{
    if (u_envParams.x <= 0.5 || abs(u_refractParams.z) <= 0.001) discard;

    vec2 sceneRes = max(u_envParams.yz, vec2(1.0));
    vec2 sceneUV = gl_FragCoord.xy / sceneRes;
    vec3 camToFrag = u_camR * v_viewPos.x + u_camU * v_viewPos.y - u_camF * v_viewPos.z;
    float camToFragLen = length(camToFrag);
    vec3 rd = camToFrag / max(camToFragLen, 1e-5);

    float scale = max(u_centerScale.w, 0.05);
    float invScale = 1.0 / scale;
    vec3 roLocal = (u_camPos - u_centerScale.xyz) * invScale;

    vec3 roW = vec3(dot(roLocal, u_waveR), dot(roLocal, u_waveU), dot(roLocal, u_waveF));
    vec3 rdW = vec3(dot(rd,      u_waveR), dot(rd,      u_waveU), dot(rd,      u_waveF));

    int shape = int(u_refractParams.w + 0.5);
    float waveR = u_refractParams.y;
    float shockStrength = u_refractParams.z;
    float outerR = u_boundParams.x;
    float ringThick = max(u_boundParams.y, 0.12);
    float yMin = u_boundParams.z;
    float yMax = u_boundParams.w;
    float ringHeight = max(u_seedParams.w, 0.15);

    float tHit = -1.0;
    float chord = 0.0;
    vec3 sp = vec3(0.0);
    vec3 nLocal = vec3(0.0, 1.0, 0.0);
    float bandMask = 0.0;

    if (shape == 1) {
        vec2 hit = vr_intersectSphere(roW, rdW, outerR);
        if (hit.y <= 0.0) discard;
        tHit = max(0.0, hit.x);
        chord = hit.y - tHit;
        sp = roW + rdW * tHit;
        nLocal = normalize(sp);
        float om = 1.0 - abs(dot(nLocal, -rdW));
        bandMask = om * om;
    } else {
        vec2 slab = rsw_r_intersectSlabY(roW.y, rdW.y, yMin, yMax);
        vec2 cyl  = rsw_r_intersectCylXZ(roW.xz, rdW.xz, outerR);
        float t0 = max(0.0, max(slab.x, cyl.x));
        float t1 = min(slab.y, cyl.y);
        if (t1 <= t0) discard;
        // Sample the midpoint of the leading shockwave slab for clean Mach-lip refraction
        tHit = 0.5 * (t0 + t1);
        chord = t1 - t0;
        sp = roW + rdW * tHit;
        float rXZ = length(sp.xz);
        float invRXZ = 1.0 / max(rXZ, 1e-4);
        nLocal = normalize(vec3(sp.x * invRXZ, sp.y * 0.35, sp.z * invRXZ));
        if (shape == 2) {
            // Keep refraction strictly around the tapered outer sonic-ring corridor (clear hollow center)
            float yFrac = clamp((sp.y - yMin) / max(yMax - yMin, 0.35), 0.0, 1.0);
            float targetR = mix(waveR, waveR * 0.56, yFrac);
            float dr = (rXZ - targetR) / (ringThick * 1.05);
            float axialFade = smoothstep(0.0, 0.14, yFrac) * (1.0 - smoothstep(0.84, 1.0, yFrac));
            bandMask = exp(-(dr * dr)) * axialFade;
        } else {
            float targetR = waveR + ringThick * 0.28;
            float dr = (rXZ - targetR) / (ringThick * 0.95);
            float dy = (sp.y - ringHeight * 0.25) / (ringHeight * 1.15);
            bandMask = exp(-(dr * dr + dy * dy * 0.65));
        }
    }

    if (bandMask <= 0.04) discard;

    if (u_envParams.w > 0.5) {
        float sceneZ = textureLod(u_depthTex, sceneUV, 0.0).r;
        if (sceneZ > 0.06 && sceneZ < 450.0) {
            float fragViewZ = max(-v_viewPos.z, 1e-4);
            float tSceneLocal = sceneZ * (camToFragLen / fragViewZ) * invScale;
            if (tHit >= tSceneLocal) discard;
        }
    }

    float t = clamp(u_refractParams.x, 0.0, 1.0);
    vec3 turb = vr_sampleNoise3DFast(texture0, sp * 0.42 - nLocal * (t * 1.65) + u_seedParams.xyz).rgb - 0.5;
    float edgeFade = smoothstep(0.0, 0.18, chord);
    float amp = bandMask * (0.45 + 1.10 * length(turb)) * edgeFade;
    float refractMask = clamp(amp * abs(shockStrength) * 9.5, 0.0, 0.65);
    if (refractMask <= 0.003) discard;

    vec3 nWorld = u_waveR * nLocal.x + u_waveU * nLocal.y + u_waveF * nLocal.z;
    vec3 dRd = (nWorld * 0.52 + turb * 1.15) * amp * shockStrength;
    vec2 uvOff = vec2(dot(dRd, u_camR), dot(dRd, u_camU)) * 0.72;
    vec2 refrUV = clamp(sceneUV + uvOff, vec2(0.002), vec2(0.998));
    vec3 bgRefr = min(textureLod(u_sceneTex, refrUV, 0.0).rgb, vec3(4.0));

    finalColor = VFX_ResolvePremultiplied(bgRefr, 1.0, refractMask, vec3(0.0), 0.0, 0.0);
}
