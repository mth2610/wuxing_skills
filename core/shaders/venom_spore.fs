#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

uniform vec3 u_shadowColor;
uniform vec3 u_bodyColor;
uniform vec3 u_glowColor;
uniform vec4 u_motion; // t01, ageSec, swirlSpeed, erode01
uniform vec4 u_params; // density, emissionGain, seed, emissionPass

void main()
{
    // Unpack lobe index from U (each lobe occupies [idx*2.0 .. idx*2.0 + 1.0])
    float lobeIdx = floor((fragTexCoord.x + 0.25) * 0.5);
    vec2 localUv = vec2(fragTexCoord.x - lobeIdx * 2.0, fragTexCoord.y);
    vec2 p = (localUv - 0.5) * 2.0;
    float r2 = dot(p, p);
    if (r2 >= 1.0) discard;
    float r = sqrt(r2);

    float t = clamp(u_motion.x, 0.0, 1.0);
    float ageSec = u_motion.y;
    float swirlSpeed = u_motion.z;
    float erode = clamp(u_motion.w, 0.0, 1.0);

    float densityMul = clamp(u_params.x, 0.1, 2.2);
    float emissionGain = max(u_params.y, 0.0);
    float seed = u_params.z + lobeIdx * 3.71;
    int emissionPass = int(u_params.w + 0.5);

    // Per-lobe rotation + 2-stage curl-like domain warp for volumetric toxic billow
    float rot = (lobeIdx * 1.17 + ageSec * swirlSpeed * (0.45 + 0.12 * mod(lobeIdx, 3.0)));
    float cR = cos(rot), sR = sin(rot);
    vec2 pr = vec2(p.x * cR - p.y * sR, p.x * sR + p.y * cR);

    vec2 uv = pr * 1.45 + vec2(seed, seed * 0.63);
    vec2 q = vec2(fbm2(uv * 1.35 + vec2(0.0, -ageSec * 0.45)),
                  fbm2(uv * 1.35 + vec2(4.7, ageSec * 0.35)));
    float cloudA = fbm2(uv * 1.85 + (q - 0.5) * 0.85 - vec2(0.0, ageSec * 0.55));
    float cloudB = fbm2(uv * 3.25 + (q - 0.5) * 0.65 + vec2(2.3, ageSec * 0.40));

    // Smooth Gaussian radial falloff warped by billowing cloud edges (zero quad clipping)
    float radialMask = exp(-r2 * 2.75) * (1.0 - smoothstep(0.68, 0.99, r));
    float billow = smoothstep(0.24, 0.78, cloudA * 0.64 + cloudB * 0.36);

    // Analytic pseudo-3D sphere normal shading for true puff volume & Mie backlit rim
    vec3 nSphere = normalize(vec3(p.x, p.y, sqrt(max(1.0 - r2, 0.02))) + vec3((q - 0.5) * 0.45, 0.0));
    float topLight = clamp(dot(nSphere, normalize(vec3(0.35, 0.80, 0.48))) * 0.5 + 0.5, 0.0, 1.0);
    float rim = pow(clamp(1.0 - nSphere.z, 0.0, 1.0), 2.1);

    // Smooth birth -> expand -> organic erosion dissolve
    float fadeIn = smoothstep(0.0, 0.14, t);
    float fadeOut = 1.0 - smoothstep(0.60, 1.0, t);
    float erodeMask = smoothstep(erode * 0.92 - 0.14, erode * 0.92 + 0.22, cloudB * 0.55 + (1.0 - r) * 0.55);
    float life = fadeIn * fadeOut * mix(1.0, erodeMask, erode);
    if (life < 0.004) discard;

    // Concentrated internal toxic spore filaments & backlit bioluminescent rim
    float sporeRidge = pow(clamp(1.0 - abs(cloudB * 2.0 - 1.0), 0.0, 1.0), 4.2);
    float sporeSpark = smoothstep(0.68, 0.92, fbm2(pr * 5.8 + vec2(seed * 1.3, -ageSec * 1.6)));

    if (emissionPass != 0) {
        if (emissionGain <= 0.001) discard;
        float glowMask = (sporeRidge * 0.85 + rim * billow * 0.52 + sporeSpark * 1.15)
                       * radialMask * life * densityMul;
        if (glowMask < 0.004) discard;
        vec3 hotCol = mix(u_bodyColor, u_glowColor, clamp(sporeSpark * 0.9 + sporeRidge * 0.75 + rim * 0.45, 0.0, 1.0));
        vec3 glow = VFX_TonemapSafeEmission(hotCol, emissionGain, glowMask);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 1.0, 0.0, glow, 1.0, 1.0);
        return;
    }

    // BODY pass: dense abyssal-jade vapor carrier that darkens bright daylight/snow
    float bodyCov = clamp((billow * 0.88 + 0.18) * radialMask * life * densityMul * 0.84, 0.0, 0.90);
    if (bodyCov < 0.004) discard;
    vec3 bodyCol = mix(u_shadowColor, u_bodyColor, clamp(topLight * 0.55 + cloudA * 0.30, 0.0, 1.0));
    bodyCol = mix(bodyCol, u_shadowColor * 0.65, clamp((1.0 - topLight) * 0.55, 0.0, 1.0));
    finalColor = VFX_ResolveBody(bodyCol, 1.0, bodyCov);
}
