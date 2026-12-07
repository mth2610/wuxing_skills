#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

uniform vec3 u_shadowColor; // Deep abyssal obsidian-jade carrier
uniform vec3 u_bodyColor;   // Rich Five-Venom malachite bone/smoke
uniform vec3 u_glowColor;   // Bioluminescent chartreuse soul-flame
uniform vec4 u_motion;      // t01, ageSec, smokeSpeed, erode01
uniform vec4 u_params;      // density, emissionGain, seed, emissionPass

void main()
{
    float partId = floor((fragTexCoord.x + 0.25) * 0.5);
    vec2 localUv = vec2(fragTexCoord.x - partId * 2.0, fragTexCoord.y);

    float t = clamp(u_motion.x, 0.0, 1.0);
    float ageSec = u_motion.y;
    float smokeSpeed = u_motion.z;
    float erode = clamp(u_motion.w, 0.0, 1.0);

    float densityMul = clamp(u_params.x, 0.15, 2.2);
    float emissionGain = max(u_params.y, 0.0);
    float seed = u_params.z;
    int emissionPass = int(u_params.w + 0.5);

    float fadeIn  = smoothstep(0.0, 0.14, t);
    float fadeOut = 1.0 - smoothstep(0.68, 1.0, t);
    float baseLife = fadeIn * fadeOut;
    if (baseLife < 0.004) discard;

    // --- PART 2: Dual 3D Orbital Eye Soul-Flame Ribbons streaming backward along -Z ---
    if (partId > 1.5) {
        float u = clamp(localUv.x, 0.0, 1.0); // 0 = eye socket pupil, 1 = trailing flame tip
        float v = (localUv.y - 0.5) * 2.0;    // -1..+1 across ribbon width
        float av = abs(v);

        float nFlame = fbm2(vec2(u * 4.8 - ageSec * smokeSpeed * 3.8 + seed, v * 2.4 + seed * 0.7));
        float nDetail = fbm2(vec2(u * 8.5 - ageSec * smokeSpeed * 5.2, v * 4.0 - seed));
        float widthEnv = mix(0.95, 0.18, pow(u, 0.85));
        float crossMask = 1.0 - smoothstep(widthEnv * 0.35, widthEnv, av + (nFlame - 0.5) * 0.35);
        float tipFade = (1.0 - smoothstep(0.55, 1.0, u)) * smoothstep(0.0, 0.06, u + 0.04);
        float pupilHot = exp(-u * u * 34.0) * exp(-v * v * 4.5);
        float flameMask = clamp((crossMask * (0.45 + 0.85 * nDetail) * tipFade + pupilHot * 1.4) * baseLife, 0.0, 1.5);
        if (flameMask < 0.008) discard;

        if (emissionPass != 0) {
            if (emissionGain <= 0.001) discard;
            vec3 flameCol = mix(u_bodyColor, u_glowColor, clamp(0.55 + 0.45 * (1.0 - u) + pupilHot * 0.5, 0.0, 1.0));
            flameCol = mix(flameCol, vec3(0.92, 1.00, 0.86), clamp(pupilHot * 0.78, 0.0, 0.78));
            vec3 glow = VFX_TonemapSafeEmission(flameCol, emissionGain * 1.15, flameMask * densityMul);
            finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
            return;
        }
        float sheathCov = clamp(crossMask * tipFade * (1.0 - pupilHot * 0.7) * baseLife * 0.55 * densityMul, 0.0, 0.72);
        if (sheathCov < 0.006) discard;
        vec3 sheathCol = mix(u_shadowColor, u_bodyColor * 0.85, 1.0 - u);
        finalColor = VFX_ResolveBody(sheathCol, 1.0, sheathCov);
        return;
    }

    // --- PART 0 (3D Cranium & Maxilla) & PART 1 (Hinged 3D Lower Mandible) ---
    // Reconstruct exact skull-local unit coordinates directly from mesh UV (100% view-matrix immune!)
    bool isCranium = (partId < 0.5);
    vec3 sDir;
    if (isCranium) {
        float theta = localUv.x * 6.2831853;
        float phi   = (localUv.y - 0.5) * 3.14159265;
        float cPhi  = cos(phi);
        sDir = vec3(cPhi * sin(theta), sin(phi), cPhi * cos(theta));
    } else {
        float jawAng = (localUv.x - 0.5) * 3.14159265;
        float tubeA  = localUv.y * 6.2831853;
        sDir = normalize(vec3(sin(jawAng) * 0.65, -0.58 + 0.16 * sin(tubeA), 0.25 + 0.72 * cos(jawAng)));
    }

    vec3 Vview = normalize(-fragPosition);
    vec3 Nview = normalize(fragNormal);
    if (!gl_FrontFacing) Nview = -Nview;
    float ndotv = clamp(abs(dot(Nview, Vview)), 0.0, 1.0);
    float fresnel = pow(1.0 - ndotv, 2.15);

    // Billowing poison smoke noise streaming backward along -Z (-aim)
    vec2 smokeUvA = vec2(sDir.x * 2.4 + sDir.z * 0.9, sDir.y * 2.4 - ageSec * smokeSpeed * 0.55) + vec2(seed, seed * 0.61);
    vec2 smokeUvB = vec2(sDir.z * 2.6 + ageSec * smokeSpeed * 1.35, sDir.y * 2.6 + abs(sDir.x) * 1.5) + vec2(seed * 1.3, 3.1);
    float smokeA = fbm2(smokeUvA);
    float smokeB = fbm2(smokeUvB + (smokeA - 0.5) * 0.85);

    // Organic smoke dissolution on the trailing rear tail (sDir.z < -0.35)
    float tailFade = isCranium
        ? smoothstep(-0.98, -0.22, sDir.z + (smokeB - 0.48) * 0.45)
        : 1.0;
    float erodeMask = smoothstep(erode * 0.92 - 0.14, erode * 0.92 + 0.24,
                                 smokeB * 0.52 + clamp((sDir.z + 1.0) * 0.34, 0.0, 0.68));
    float life = baseLife * tailFade * mix(1.0, erodeMask, erode);
    if (life < 0.006) discard;

    // Exact 3D anatomical facial cavities on front (+Z) of cranium
    float ax = abs(sDir.x);
    float eyeHollow = 0.0;
    float eyeRim = 0.0;
    float noseHollow = 0.0;
    float fissures = 0.0;
    float browHighlight = 0.0;
    float toothGap = 0.0;
    float toothRidge = 0.0;

    if (isCranium) {
        // Sunken angry eye orbits matching EvalCraniumLocal (ax ~ 0.38, sy ~ 0.12, sz > 0.45)
        vec2 eDelta = vec2((ax - 0.38) / 0.21, (sDir.y - 0.11) / 0.175);
        float eDist = length(eDelta);
        float frontFace = smoothstep(0.32, 0.58, sDir.z);
        eyeHollow = (1.0 - smoothstep(0.68, 1.02, eDist)) * frontFace;
        eyeRim    = exp(-pow((eDist - 1.05) / 0.18, 2.0)) * frontFace;

        // Inverted-heart nasal cavity (ax < 0.14, sy ~ -0.15, sz > 0.58)
        vec2 nDelta = vec2((ax - 0.03) / 0.115, (sDir.y + 0.16) / 0.155);
        noseHollow = (1.0 - smoothstep(0.62, 1.00, length(nDelta))) * smoothstep(0.50, 0.72, sDir.z);

        // Upper maxilla fangs & tooth grooves (sy in [-0.62..-0.30], sz > 0.42)
        float tZone = smoothstep(-0.66, -0.48, sDir.y) * (1.0 - smoothstep(-0.34, -0.22, sDir.y))
                    * smoothstep(0.36, 0.58, sDir.z) * (1.0 - smoothstep(0.42, 0.58, ax));
        float tWave = 0.5 + 0.5 * cos(ax * 38.0);
        toothGap   = pow(1.0 - tWave, 3.0) * tZone;
        toothRidge = smoothstep(0.52, 0.92, tWave) * tZone;

        // Angry brow ridge & cracked glowing venom fissures across cranium dome
        browHighlight = smoothstep(0.18, 0.32, sDir.y) * (1.0 - smoothstep(0.34, 0.50, sDir.y))
                      * smoothstep(0.32, 0.62, sDir.z);
        float crackField = 1.0 - abs(fbm2(vec2(sDir.x * 4.5, sDir.y * 4.2 + sDir.z * 2.2) + vec2(seed * 1.3, 2.7)) * 2.0 - 1.0);
        fissures = pow(clamp(crackField, 0.0, 1.0), 7.2) * smoothstep(-0.10, 0.32, sDir.y);
    } else {
        // Lower mandible front tooth ridge
        float tZone = smoothstep(0.42, 0.68, sDir.z) * (1.0 - smoothstep(0.36, 0.52, ax));
        float tWave = 0.5 + 0.5 * cos(ax * 40.0);
        toothGap   = pow(1.0 - tWave, 3.0) * tZone;
        toothRidge = smoothstep(0.55, 0.92, tWave) * tZone;
    }

    float cavityMask = clamp(max(eyeHollow, max(noseHollow, toothGap * 0.85)), 0.0, 1.0);
    fissures *= (1.0 - cavityMask);

    // 3D sculpted shading in skull-local space (overhead-front key light)
    float keyLight = clamp(dot(sDir, normalize(vec3(-0.20, 0.74, 0.64))) * 0.5 + 0.5, 0.0, 1.0);

    if (emissionPass != 0) {
        if (emissionGain <= 0.001) discard;
        float socketEmber = eyeHollow * (0.65 + 0.35 * smokeB);
        float glowMask = (socketEmber * 1.20
                        + eyeRim * 0.55
                        + fissures * 0.85
                        + noseHollow * 0.35
                        + fresnel * 0.56 * smoothstep(-0.85, -0.05, sDir.z)
                        + toothRidge * 0.32) * life * densityMul;
        if (glowMask < 0.006) discard;
        float hotness = clamp(socketEmber * 0.95 + fissures * 0.80 + eyeRim * 0.45, 0.0, 1.0);
        vec3 hotCol = mix(u_bodyColor, u_glowColor, clamp(0.42 + 0.58 * hotness, 0.0, 1.0));
        hotCol = mix(hotCol, vec3(0.90, 1.00, 0.84), clamp(socketEmber * 0.45, 0.0, 0.45));
        vec3 glow = VFX_TonemapSafeEmission(hotCol, emissionGain, glowMask);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
        return;
    }

    // BODY pass: dense abyssal obsidian-jade 3D skull with sculpted malachite-jade bone highlights
    float bodyCov = clamp((0.88 + 0.08 * (1.0 - tailFade * 0.25)) * life * densityMul, 0.0, 0.95);
    if (bodyCov < 0.006) discard;

    vec3 plumVoid  = vec3(0.022, 0.010, 0.038);
    vec3 smokeCol  = mix(u_shadowColor * 0.68, u_bodyColor * 0.48, smokeA * 0.7);
    vec3 boneTone  = mix(u_shadowColor * 1.15, u_bodyColor * 1.24,
                         clamp(keyLight * 0.62 + browHighlight * 0.36 + toothRidge * 0.36 - smokeB * 0.16, 0.0, 1.0));
    vec3 bonePale  = mix(u_bodyColor, u_glowColor * 0.76, 0.46);
    boneTone       = mix(boneTone, bonePale, clamp(pow(keyLight, 2.3) * 0.40 + toothRidge * 0.36 + browHighlight * 0.26, 0.0, 0.58));

    float smokeBlend = isCranium ? (1.0 - smoothstep(-0.75, -0.05, sDir.z)) : 0.0;
    vec3 outCol = mix(boneTone, smokeCol, smokeBlend);
    outCol = mix(outCol, plumVoid, cavityMask * 0.95);
    outCol = mix(outCol, u_shadowColor * 0.48, fresnel * 0.48);

    finalColor = VFX_ResolveBody(outCol, 1.0, bodyCov);
}
