#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"
#include "core/shaders/common/volumetric_raymarch.glsl"

// ============================================================================
// volumetric_energy_burst_refract.fs — Full-Resolution Shockwave Refraction
// ============================================================================
// Ultra-lightweight analytic heat-haze shockwave air distortion pass (zero
// raymarch loop: 1 sphere hit + 1 3D noise tap + 1 scene tap). Keeps refracted
// 3D scenery razor-sharp at native resolution while the volumetric plasma
// raymarch runs at half resolution.
// ============================================================================

in vec3 v_viewPos;

uniform sampler2D texture0;       // 528x528 packed 64^3 seamless RGBA8 3D noise atlas
uniform sampler2D u_sceneTex;     // Sample-safe full-scene HDR snapshot
uniform sampler2D u_depthTex;     // Linear view-axis scene depth (R32F)

uniform vec4 u_centerScale;       // xyz: world center (m), w: uniform volume scale (m)
uniform vec4 u_refractParams;     // x: phaseT [0..1], y: shockR, z: shockStrength, w: unused
uniform vec4 u_envParams;         // x: hasScene, y: sceneResX, z: sceneResY, w: hasDepth
uniform vec4 u_seedParams;        // xyz: noise phase offset, w: unused

uniform vec3 u_camPos;
uniform vec3 u_camR;
uniform vec3 u_camU;
uniform vec3 u_camF;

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

    float shockR = u_refractParams.y;
    vec2 hitShock = vr_intersectSphere(roLocal, rd, shockR);
    if (hitShock.y <= 0.0) discard;

    float tHit = max(0.0, hitShock.x);
    if (u_envParams.w > 0.5) {
        float sceneZ = textureLod(u_depthTex, sceneUV, 0.0).r;
        if (sceneZ > 0.06 && sceneZ < 450.0) {
            float fragViewZ = max(-v_viewPos.z, 1e-4);
            float tSceneLocal = sceneZ * (camToFragLen / fragViewZ) * invScale;
            if (tHit >= tSceneLocal) discard;
        }
    }

    float t = clamp(u_refractParams.x, 0.0, 1.0);
    float shockStrength = u_refractParams.z;

    vec3 sp = roLocal + rd * tHit;
    vec3 n = normalize(sp);
    vec3 turb = vr_sampleNoise3D(texture0, sp * 0.38 - n * (t * 1.4) + u_seedParams.xyz).rgb - 0.5;
    float om = 1.0 - abs(dot(n, -rd));
    float grazing = (om * om) * (0.4 + 1.15 * length(turb));
    float edgeFade = smoothstep(0.0, 0.14, hitShock.y - tHit);
    float refractMask = clamp(grazing * abs(shockStrength) * 10.5 * edgeFade, 0.0, 0.72);
    if (refractMask <= 0.003) discard;

    vec3 dRd = (n * 0.48 + turb * 1.25) * grazing * shockStrength;
    vec2 uvOff = vec2(dot(dRd, u_camR), dot(dRd, u_camU)) * 0.75;
    vec2 refrUV = clamp(sceneUV + uvOff, vec2(0.002), vec2(0.998));
    vec3 bgRefr = min(textureLod(u_sceneTex, refrUV, 0.0).rgb, vec3(4.0));

    finalColor = VFX_ResolvePremultiplied(bgRefr, 1.0, refractMask, vec3(0.0), 0.0, 0.0);
}
