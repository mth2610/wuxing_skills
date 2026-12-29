#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"
#include "core/shaders/common/volumetric_raymarch.glsl"

// ============================================================================
// volumetric_arcane_node.fs — Generalized 3D Raymarched Arcane Vortex Node
// ============================================================================
// Standalone point-anchored 3D volumetric swirling plasma vortex & focal heart
// decoupled from A->B streams so it can serve independently as:
//   - Source casting circle / palm charge origin (EMIT)
//   - Target siphon / absorption seal (ABSORB)
//   - Ground / vertical / tilted formation gate or portal (PORTAL)
//   - Crisp expanding impact detonation glyph (IMPACT)
// Supports BILLBOARD (camera-facing), GROUND (flat XZ), and AXIS (custom 3D
// normal) orientations with linear scene-depth occlusion & bright-bg contrast.
// ============================================================================

in vec3 v_viewPos;

uniform sampler2D texture0;       // 528x528 packed 64^3 seamless RGBA8 3D noise atlas
uniform sampler2D u_sceneTex;     // Pre-VFX scene snapshot or 80x45 background luma
uniform sampler2D u_depthTex;     // Linear view-axis scene depth (R32F)

uniform vec4 u_centerRadius;      // xyz: world center (m), w: outer radius (m)
uniform vec4 u_phaseParams;       // x: animTime (s), y: frameIndex, z: maxSteps, w: spinSign (-1..+1)
uniform vec4 u_styleParams;       // x: exposure, y: smokeDensity, z: turbulence, w: pulseFlash
uniform vec4 u_modeParams;        // x: modeId (0..3), y: lifeGain, z: discThinness, w: ringExpand
uniform vec4 u_envParams;         // x: hasScene, y: targetResX, z: targetResY, w: hasDepth
uniform vec4 u_seedParams;        // xyz: noise phase offset, w: unused

uniform vec3 u_camPos;
uniform vec3 u_camR;
uniform vec3 u_camU;
uniform vec3 u_camF;

uniform vec3 u_nodeR;             // Node local plane +X
uniform vec3 u_nodeU;             // Node local plane +Y
uniform vec3 u_nodeN;             // Node local axis normal +Z (cross(nodeR, nodeU) == nodeN)

uniform vec3 u_colPrimary;        // Primary vortex plasma hue
uniform vec3 u_colSecondary;      // Deep outer vortex / harmonic accent hue
uniform vec3 u_colCore;           // Pinpoint incandescent star heart color
uniform vec3 u_colSmoke;          // Dark absorptive ink/mist carrier albedo

float van_ridge(float dSq, float k)
{
    return 1.0 / (1.0 + k * dSq);
}

void van_sampleVortex(vec3 pLocal, float animT, float spinSign, float smokeMul, float turb,
                      float pulseFlash, float lifeGain, float discThin, float ringExpand,
                      int mode, float energyExtW, float smokeExtW, float brightBg,
                      out vec3 outSmokeLit, out vec3 outEmission, out float outExt)
{
    outSmokeLit = vec3(0.0);
    outEmission = vec3(0.0);
    outExt = 0.0;

    float rSq = dot(pLocal, pLocal);
    if (rSq >= 1.0) return;
    float r = sqrt(rSq);
    float edgeFade = 1.0 - smoothstep(0.62, 1.0, r);
    if (edgeFade <= 0.004) return;

    float rPlane = length(pLocal.xy);
    float zAxis  = pLocal.z;
    float aPlane = atan(pLocal.y, pLocal.x);

    // Counter-swirling 3D spiral domain (Ma-Khi coronaField lifted to arbitrary 3D plane)
    float radialAdv = (mode == 1) ? (-animT * 0.55) : ((mode == 3) ? (animT * 1.15) : (animT * 0.48));
    float twist = aPlane + rPlane * (4.6 * spinSign) - spinSign * animT * 1.85;
    vec3 nCoord = vec3(rPlane * 0.92 * cos(twist), rPlane * 0.92 * sin(twist), zAxis * 0.85 - radialAdv);
    vec4 nc = vr_sampleNoise3DFast(texture0, nCoord + u_seedParams.xyz);

    float bend = ((nc.r - 0.5) * 0.22 + (nc.g - 0.5) * 0.11) * turb;
    float m = rPlane / max(ringExpand, 0.35) + bend;
    float blade = 0.54 + 0.46 * sin(3.0 * twist + 7.0 * m + (nc.b - 0.5) * 4.2);

    float slabEnv = exp(-zAxis * zAxis * discThin);
    float arcs;
    if (mode == 3) {
        // IMPACT: crisp expanding shock-seal ring + secondary inner echo
        arcs = (1.35 * van_ridge((m - 0.58) * (m - 0.58), 420.0)
              + 0.85 * van_ridge((m - 0.36) * (m - 0.36), 310.0)
              + 0.45 * van_ridge((m - 0.74) * (m - 0.74), 260.0)) * (0.48 + 0.65 * blade) * slabEnv;
    } else if (mode == 2) {
        // PORTAL: crisp outer arcane ring + luminous spiral containment halo
        arcs = (0.55 * van_ridge((m - 0.28) * (m - 0.28), 260.0)
              + 0.98 * van_ridge((m - 0.54) * (m - 0.54), 520.0)
              + 0.72 * van_ridge((m - 0.68) * (m - 0.68), 380.0)) * (0.55 + 0.55 * blade) * slabEnv;
    } else {
        // EMIT (0) & ABSORB (1): classic 4-ring Ma-Khi twisted plasma corona
        arcs = (0.72 * van_ridge((m - 0.215) * (m - 0.215), 240.0)
              + 0.98 * van_ridge((m - 0.320) * (m - 0.320), 520.0)
              + 0.54 * van_ridge((m - 0.435) * (m - 0.435), 220.0)
              + 0.42 * van_ridge((m - 0.555) * (m - 0.555), 340.0)) * blade * slabEnv;
    }

    float wisp = (0.20 + 0.44 * blade * nc.a) * exp(-m * m * 8.0) * slabEnv;
    float heartGain = (mode == 2) ? 1.25 : 1.90;
    float heart = exp(-rSq * 46.0) * (heartGain + 1.35 * pulseFlash) * (0.78 + 0.38 * nc.a);
    float softAura = exp(-rSq * 4.8) * (0.22 + 0.18 * pulseFlash) * edgeFade;

    float nodeEnergy = (arcs * 1.65 + wisp * 0.92 + heart * 2.05 + softAura) * edgeFade * lifeGain;

    float nodeSmoke = 0.0;
    if (smokeMul > 0.001) {
        float darkHalo = (exp(-rSq * 4.4) * (0.26 + 0.74 * nc.r) + arcs * 0.34) * edgeFade;
        nodeSmoke = darkHalo * smokeMul * lifeGain * mix(0.32, 1.45, brightBg);
    }

    float ext = nodeEnergy * energyExtW + nodeSmoke * smokeExtW;
    if (ext <= 0.002 && nodeEnergy <= 0.002) return;

    vec3 tintCol = mix(u_colPrimary, u_colSecondary, smoothstep(0.22, 0.72, rPlane));
    if (smokeMul > 0.001 && nodeSmoke > 0.001) {
        outSmokeLit = (u_colSmoke * 0.48 + tintCol * 0.22) * nodeSmoke;
    }

    float hot = clamp(heart * 0.95 + arcs * 0.58 + nodeEnergy * 0.24, 0.0, 1.85);
    vec3 col = mix(tintCol, u_colCore, smoothstep(0.76, 1.42, hot));
    outEmission = col * min(nodeEnergy * 2.20, 4.2);
    outExt = ext;
}

void main()
{
    vec2 targetRes = max(u_envParams.yz, vec2(1.0));
    bool hasScene = (u_envParams.x > 0.5);
    bool hasDepth = (u_envParams.w > 0.5);

    vec2 sceneUV = gl_FragCoord.xy / targetRes;
    vec3 camToFrag = u_camR * v_viewPos.x + u_camU * v_viewPos.y - u_camF * v_viewPos.z;
    float camToFragLen = length(camToFrag);
    vec3 rdWorld = camToFrag / max(camToFragLen, 1e-5);

    float outerR = max(u_centerRadius.w, 0.10);
    float invR = 1.0 / outerR;
    vec3 roWorld = (u_camPos - u_centerRadius.xyz) * invR;

    // Transform into normalized unit-sphere node frame (XY = rune/vortex plane, Z = node normal)
    vec3 ro = vec3(dot(roWorld, u_nodeR), dot(roWorld, u_nodeU), dot(roWorld, u_nodeN));
    vec3 rd = vec3(dot(rdWorld, u_nodeR), dot(rdWorld, u_nodeU), dot(rdWorld, u_nodeN));

    float tScene = 1e6;
    if (hasDepth) {
        float sceneZ = textureLod(u_depthTex, sceneUV, 0.0).r;
        if (sceneZ > 0.06 && sceneZ < 450.0) {
            float fragViewZ = max(-v_viewPos.z, 1e-4);
            tScene = sceneZ * (camToFragLen / fragViewZ) * invR;
        }
    }

    vec2 sph = vr_intersectSphere(ro, rd, 1.0);
    if (sph.y <= 0.0) discard;
    float tMin = max(0.0, sph.x);
    float tMax = min(sph.y, tScene);
    if (tMax <= tMin) discard;

    vec3 bgOrig = vec3(0.0);
    float brightBg = 0.0;
    if (hasScene) {
        bgOrig = min(textureLod(u_sceneTex, sceneUV, 0.0).rgb, vec3(4.0));
        brightBg = smoothstep(0.24, 0.85, vr_luma(bgOrig));
    }

    float animT      = u_phaseParams.x;
    float frameIdx   = u_phaseParams.y;
    int   steps      = clamp(int(u_phaseParams.z + 0.5), 14, 48);
    float spinSign   = u_phaseParams.w;
    float exposure   = clamp(u_styleParams.x, 0.15, 2.5);
    float smokeMul   = clamp(u_styleParams.y, 0.0, 3.0);
    float turb       = clamp(u_styleParams.z, 0.20, 2.5);
    float pulseFlash = max(u_styleParams.w, 0.0);
    int   mode       = int(u_modeParams.x + 0.5);
    float lifeGain   = clamp(u_modeParams.y, 0.0, 3.0);
    float discThin   = max(u_modeParams.z, 4.0);
    float ringExpand = max(u_modeParams.w, 0.35);

    float energyExtW = mix(0.28, 1.55, brightBg);
    float smokeExtW  = mix(0.36, 2.25, brightBg);

    float dt = max((tMax - tMin) / float(steps), 0.045);
    float jitter = vr_ign(gl_FragCoord.xy, frameIdx);
    float rayT = tMin + dt * jitter;

    vec3 accumSmoke = vec3(0.0);
    vec3 accumEmission = vec3(0.0);
    float transmittance = 1.0;

    for (int i = 0; i < 48; i++) {
        if (i >= steps || rayT >= tMax || transmittance < 0.03) break;
        vec3 pos = ro + rd * rayT;
        vec3 smokeLit;
        vec3 emission;
        float ext;
        van_sampleVortex(pos, animT, spinSign, smokeMul, turb, pulseFlash, lifeGain,
                         discThin, ringExpand, mode, energyExtW, smokeExtW, brightBg,
                         smokeLit, emission, ext);

        if (ext > 0.002 || (emission.r + emission.g + emission.b) > 0.003) {
            float curDt = min(dt, tMax - rayT);
            float safeExt = max(ext, 1e-4);
            float stepTrans = exp(-safeExt * curDt);
            float integ = (safeExt > 0.005) ? ((1.0 - stepTrans) / safeExt) : curDt;
            accumSmoke    += transmittance * smokeLit * integ;
            accumEmission += transmittance * emission * integ;
            transmittance *= stepTrans;
        }
        rayT += dt;
    }

    float coverage = 1.0 - transmittance;
    float emitMax = max(accumEmission.r, max(accumEmission.g, accumEmission.b));
    if (coverage <= 0.002 && emitMax <= 0.002) discard;

    vec3 bodyStraight;
    float outAlpha;
    vec3 emitLin;
    vr_prepareVolumeOutputs(accumSmoke, accumEmission, transmittance,
                            bgOrig, 0.0, exposure, brightBg,
                            bodyStraight, outAlpha, emitLin);
    finalColor = VFX_ResolvePremultiplied(bodyStraight, 1.0, outAlpha, emitLin, 1.0, 1.0);
}
