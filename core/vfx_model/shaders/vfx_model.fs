#version 330

#ifdef GL_ES
precision highp float;
#endif

#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec2  fragTexCoord;
in vec4  fragColor;
in vec3  fragWorldPos;
in vec3  fragWorldNormal;
in vec3  fragLocalPos;
in float fragSpineT;

uniform sampler2D texture0;
uniform sampler2D u_waveTex;    // Procedural 6-octave tileable wave normal/height map (slot 1)
uniform sampler2D u_sceneSnap;  // Scene snapshot for LIQUID_WATER refraction (slot 2)
uniform vec4      colDiffuse;

uniform float u_time;
uniform int   u_style;         // 0 = SOLID_LIT, 1 = QI_SPIRIT, 2 = SOLID_AURA, 3 = LIQUID_WATER
uniform float u_dissolve;      // 0 = fully visible, 1 = dissolved
uniform vec2  u_revealRange;   // x = start (0=head), y = end (1=tail)
uniform float u_opacity;       // base coverage for QI_SPIRIT / LIQUID_WATER
uniform vec3  u_glowColor;
uniform float u_glowIntensity;
uniform vec2  u_invRes;
uniform int   u_hasSceneSnap;
uniform int   u_liquidKind;    // 0=body, 1=foamy crest/mane/horn, 2=dark socket, 3=golden eye, 4=crystal fang/claw, 5=dark maw
uniform float u_nightFactor;

uniform vec3  u_sunToLight;
uniform vec3  u_sunColor;
uniform vec3  u_skyColor;
uniform vec3  u_groundColor;
uniform vec3  u_viewPos;

out vec4 finalColor;

void main() {
    vec4 texel = texture(texture0, fragTexCoord);
    vec3 albedo = texel.rgb * fragColor.rgb * colDiffuse.rgb;

    vec3 N = normalize(fragWorldNormal);
    if (!gl_FrontFacing) N = -N;
    vec3 V = normalize(u_viewPos - fragWorldPos);
    float ndv = clamp(abs(dot(N, V)), 0.0, 1.0);
    float fresnel = pow(1.0 - ndv, 2.6);

    // 3D noise field in local space so dissolve & qi veins stick to the animated body
    float nDissolve = vnoise3(fragLocalPos * 1.45 + vec3(0.0, -u_time * 0.45, 0.0));
    float edgeGlow = 0.0;
    if (u_dissolve > 0.001) {
        if (nDissolve < u_dissolve) discard;
        edgeGlow = 1.0 - smoothstep(u_dissolve, u_dissolve + 0.12, nDissolve);
    }

    // Longitudinal head-to-tail spine reveal/wipe (0 = head, 1 = tail)
    float wipeNoise = (nDissolve - 0.5) * 0.08;
    float sCoord = fragSpineT + wipeNoise;
    if (u_revealRange.x > 0.001) {
        if (sCoord < u_revealRange.x) discard;
        edgeGlow = max(edgeGlow, 1.0 - smoothstep(u_revealRange.x, u_revealRange.x + 0.09, sCoord));
    }
    if (u_revealRange.y < 0.999) {
        if (sCoord > u_revealRange.y) discard;
        edgeGlow = max(edgeGlow, 1.0 - smoothstep(u_revealRange.y - 0.09, u_revealRange.y, sCoord));
    }

    // Half-Lambert stylized lighting
    float ndl = dot(N, normalize(u_sunToLight));
    float halfLambert = ndl * 0.5 + 0.5;
    vec3 hemi = mix(u_groundColor, u_skyColor, N.y * 0.5 + 0.5);
    vec3 lit = albedo * (hemi + u_sunColor * (halfLambert * halfLambert * 0.85));

    // Scrolling qi vein pattern (Mali-safe single-octave vnoise3)
    float veinWave = vnoise3(fragLocalPos * 2.2 + vec3(0.0, -u_time * 1.6, u_time * 0.9));
    float veins = smoothstep(0.62, 0.88, veinWave);

    if (u_style == 3) {
        // LIQUID_WATER: Photorealistic dielectric refractive water anatomy (Snell + dispersion + GGX + Beer-Lambert)
        if (u_liquidKind == 3) {
            vec3 eyeCol = VFX_TonemapSafeEmission(vec3(0.96, 0.72, 0.20), 1.38, 1.0);
            finalColor = VFX_ResolveBody(eyeCol, 1.0, 1.0);
            return;
        }
        if (u_liquidKind == 4) {
            vec3 fangCol = mix(vec3(0.76, 0.84, 0.88), vec3(0.94, 0.97, 0.99), 0.55);
            finalColor = VFX_ResolveBody(fangCol, 1.0, 1.0);
            return;
        }

        float t = mod(u_time, 3600.0);
        float flow = t * 0.56;
        vec2 wuv = vec2(fragSpineT * 4.2, fragTexCoord.y * 1.8 + atan(fragLocalPos.y, fragLocalPos.z) * 0.16);
        vec4 wA = texture(u_waveTex, wuv * vec2(0.52, 1.10) - vec2(flow * 0.68, 0.06 * t));
        vec4 wB = texture(u_waveTex, wuv * vec2(1.40, 3.10) - vec2(flow * 1.24, -0.11 * t) + 0.055 * (wA.rg - 0.5));
        vec4 wM = texture(u_waveTex, fragWorldPos.xz * 0.42 + fragWorldPos.y * vec2(0.28, -0.34)
                                    - vec2(flow * 0.44, 0.16 * t));
        vec3 a = wA.rgb - 0.5;
        vec3 b = wB.rgb - 0.5;
        vec3 m = wM.rgb - 0.5;

        vec3 wavePerturb = vec3(a.x * 0.36 + b.x * 0.18 + m.x * 0.22,
                                a.y * 0.22 + m.y * 0.20,
                                b.y * 0.26 + m.x * 0.18);
        wavePerturb -= N * dot(wavePerturb, N);
        vec3 n = normalize(N + wavePerturb);

        float lNdv = clamp(dot(n, V), 0.0, 1.0);
        float omv = 1.0 - lNdv;
        float omv2 = omv * omv;
        float F = 0.0204 + 0.9796 * (omv2 * omv2 * omv);
        vec3 R = reflect(-V, n);

        vec3 sunDir = normalize(u_sunToLight);
        float lNdl = max(dot(n, sunDir), 0.0);
        float nightBlend = clamp(u_nightFactor, 0.0, 1.0);
        float dayFactor = 1.0 - nightBlend;

        vec3 skyBase = max(u_skyColor, vec3(0.08, 0.11, 0.15));
        vec3 sunBase = max(u_sunColor, vec3(0.22, 0.26, 0.32));
        vec3 deep = vec3(0.06, 0.18, 0.23);
        vec3 shallow = vec3(0.36, 0.58, 0.64);
        vec3 skyZenith  = mix(skyBase * vec3(1.15, 1.48, 1.88) + vec3(0.14, 0.28, 0.44) * dayFactor,
                              vec3(0.03, 0.06, 0.13), nightBlend * 0.80);
        vec3 skyHorizon = mix(skyBase * 1.55 + sunBase * 0.48 + vec3(0.18, 0.22, 0.25) * dayFactor,
                              vec3(0.09, 0.15, 0.24), nightBlend * 0.68);
        vec3 groundRefl = mix(skyBase * vec3(0.54, 0.64, 0.62) + deep * 0.55,
                              deep * 0.30, nightBlend * 0.62);
        vec3 envRefl = mix(groundRefl, skyHorizon, smoothstep(-0.48, 0.04, R.y));
        envRefl = mix(envRefl, skyZenith, smoothstep(0.02, 0.64, R.y));

        float opticalPath = mix(0.14, 0.52, pow(ndv, 0.60)) * (1.0 + 0.20 * (a.z + m.z));
        vec3 bodyTint = mix(deep, shallow, 0.68);
        vec3 sigma = -log(bodyTint) * 0.68 + vec3(0.14);
        vec3 beerThrough = exp(-sigma * opticalPath);

        vec3 refractedBg = mix(groundRefl, skyHorizon, 0.40 + 0.35 * R.y) * beerThrough;
        if (u_hasSceneSnap > 0) {
            vec3 refUp = (abs(V.y) > 0.94) ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
            vec3 camR = normalize(cross(refUp, V));
            vec3 camU = normalize(cross(V, camR));
            vec3 deflect = refract(-V, n, 0.75) - (-V);
            vec2 camDeflect = vec2(dot(deflect, camR), dot(deflect, camU));
            float refractAmt = (0.020 + 0.026 * (1.0 - ndv)) * (0.65 + 0.35 * opticalPath);
            vec2 baseUV = gl_FragCoord.xy * u_invRes;
            float sR = textureLod(u_sceneSnap, clamp(baseUV + camDeflect * (refractAmt * 0.93), vec2(0.002), vec2(0.998)), 0.0).r;
            float sG = textureLod(u_sceneSnap, clamp(baseUV + camDeflect * refractAmt, vec2(0.002), vec2(0.998)), 0.0).g;
            float sB = textureLod(u_sceneSnap, clamp(baseUV + camDeflect * (refractAmt * 1.07), vec2(0.002), vec2(0.998)), 0.0).b;
            vec3 sceneRefract = min(vec3(sR, sG, sB), vec3(1.65));
            float tirBand = smoothstep(0.05, 0.24, ndv) * (1.0 - smoothstep(0.24, 0.54, ndv));
            vec3 meniscusAtten = mix(vec3(1.0), mix(vec3(0.54, 0.66, 0.72), bodyTint * 1.35, 0.40), tirBand * 0.65);
            refractedBg = sceneRefract * beerThrough * meniscusAtten;
        }

        // Physical in-water sunlit Tyndall scatter + backlit subsurface + Tokuyoshi GGX specular
        float microBubble = wB.a * 0.55 + wM.a * 0.45;
        float turbWave = clamp(0.42 * a.z + 0.38 * b.z + 0.28 * m.z + 0.48, 0.0, 1.0);
        float backlight = pow(max(dot(V, -sunDir + n * 0.35), 0.0), 3.5);
        float thinness = (1.0 - ndv) * (0.55 + 0.45 * turbWave);
        vec3 scatterTint = mix(shallow, vec3(0.76, 0.88, 0.92), 0.48);
        vec3 inScatter = scatterTint * (skyBase * 0.42 + sunBase * (0.14 + 0.28 * lNdl))
                       * (0.20 + 0.34 * turbWave);
        vec3 sss = shallow * sunBase * (backlight * 0.42 + 0.08 * lNdl) * thinness + inScatter;

        vec3 dNdx = dFdx(n);
        vec3 dNdy = dFdy(n);
        float normVar = min(0.32 * (dot(dNdx, dNdx) + dot(dNdy, dNdy)), 0.25);
        float rough = sqrt(sqrt(clamp(0.055 * 0.055 * 0.055 * 0.055 + normVar, 0.0001, 1.0)));
        vec3 H = normalize(V + sunDir);
        float ndh = max(dot(n, H), 0.0);
        float vdh = max(dot(V, H), 0.0);
        float ra2 = rough * rough * rough * rough;
        float denom = ndh * ndh * (ra2 - 1.0) + 1.0;
        float D = ra2 / max(3.14159265 * denom * denom, 0.00002);
        float kv = (rough + 1.0); kv = kv * kv * 0.125;
        float vis = 0.25 / max((lNdv * (1.0 - kv) + kv) * (lNdl * (1.0 - kv) + kv), 0.0002);
        float omvH = 1.0 - vdh;
        float FH = 0.025 + 0.975 * (omvH * omvH * omvH * omvH * omvH);
        float specSun = (lNdl > 0.0001) ? min(D * vis * FH, 10.0) : 0.0;
        float specSheen = pow(ndh, 32.0) * 0.28 * (0.30 + 0.70 * F);

        vec3 skyKeyDir = normalize(vec3(-sunDir.x * 0.35, 0.94, -sunDir.z * 0.35));
        float ndhSky = max(dot(n, normalize(V + skyKeyDir)), 0.0);
        float specSky = pow(ndhSky, 28.0) * 0.36 * (0.28 + 0.72 * F);

        vec3 c = mix(refractedBg + sss, envRefl, clamp(0.08 + F * 0.88, 0.0, 0.94));
        c += sunBase * (specSun * 1.15 + specSheen * 0.45) + skyHorizon * specSky;

        // Delicate, physically lit aerated froth on fins, mane, and breaking edges
        float foamDrive = (0.05 + 0.12 * fragSpineT + edgeGlow * 0.38) * 0.76
                        + turbWave * 0.32 + (1.0 - ndv) * 0.12 - (1.0 - microBubble) * 0.20;
        if (u_liquidKind == 1) {
            foamDrive += 0.16;
        }
        float foamMask = smoothstep(0.44, 0.78, foamDrive) * smoothstep(0.16, 0.70, turbWave + microBubble * 0.38);
        vec3 foamLit = vec3(0.91, 0.94, 0.96) * (skyBase * 0.92 + sunBase * (0.42 + 0.62 * lNdl) + vec3(0.14) * dayFactor);
        c = mix(c, foamLit, clamp(foamMask * 0.72, 0.0, 0.76));

        if (u_liquidKind == 2 || u_liquidKind == 5) {
            c = deep * 0.20 + c * ((u_liquidKind == 2) ? 0.18 : 0.24);
        }

        finalColor = VFX_ResolveBody(min(c, vec3(1.55)), 1.0, clamp(u_opacity, 0.82, 1.0));
        return;
    }

    if (u_style == 1) {
        // QI_SPIRIT: Gaseous / Vaporous Celestial Qi Dragon ("Khí Hóa").
        // 3-tier chromatic energy hierarchy matching volumetric raymarch VFX:
        //   Tier 1: Burnished deep-gold vapor body (preserves sculpted colDiffuse + darkens bright bg)
        //   Tier 2: Vivid luminous Imperial Gold silk threads & aura corona (u_glowColor)
        //   Tier 3: Selective warm cream-gold Fresnel crest, pin-point sparkles & dissolve edge
        float faceWeight = gl_FrontFacing ? 1.0 : 0.20;
        float rim        = pow(1.0 - ndv, 2.85);
        float thinRim    = smoothstep(0.14, 0.92, rim);
        float coreRim    = smoothstep(0.52, 0.96, rim + edgeGlow * 0.65);

        // Head stays slightly more coherent for iconic silhouette; tail dissolves into mist
        float headMask   = 1.0 - smoothstep(0.05, 0.24, fragSpineT);
        float tailVapor  = 1.0 - 0.50 * smoothstep(0.62, 1.0, fragSpineT);

        // Longitudinal flowing Qi vapor & thin swirling silk filaments (head -> tail)
        vec3 flowCoord1  = vec3(fragSpineT * 4.6 - u_time * 3.0,
                                fragLocalPos.y * 2.8 + sin(fragSpineT * 7.5 - u_time * 3.4) * 0.40,
                                fragLocalPos.z * 2.8 + cos(fragSpineT * 6.5 - u_time * 2.8) * 0.40);
        float mistField  = vnoise3(flowCoord1);
        float vaporWisp  = smoothstep(0.32, 0.84, mistField);

        vec3 flowCoord2  = vec3(fragSpineT * 9.0 - u_time * 4.8,
                                fragLocalPos.y * 5.2 + mistField * 1.6,
                                fragLocalPos.z * 5.2 - mistField * 1.6);
        float silkField  = vnoise3(flowCoord2);
        // Sharp ridged silk threads with wide transparent gaps between them
        float qiThread   = pow(clamp(1.0 - abs(silkField * 2.0 - 1.0), 0.0, 1.0), 4.6);
        float qiSparkle  = smoothstep(0.89, 0.985, silkField) * (0.40 + 0.60 * vaporWisp);

        // Gaseous hollow density: center is translucent vapor so ground/character
        // shows through while sculpted golden body & rim stay crisp on dark and bright bg.
        float wispMod    = mix(0.28, 1.0, vaporWisp);
        float rimShell   = thinRim * mix(0.45, 1.12, vaporWisp);
        float interior   = (0.08 + 0.36 * qiThread + 0.14 * vaporWisp + 0.20 * headMask) * (1.0 - thinRim);
        float gasDensity = clamp((interior + rimShell * 0.92 + edgeGlow * 0.90) * tailVapor * faceWeight, 0.0, 1.0);

        // Preserve sculpted deep bronze-gold colDiffuse (scales, skin, mane) for chromatic
        // richness on dark plates AND genuine bright-background attenuation (darken%).
        vec3 vaporTint   = mix(colDiffuse.rgb, u_glowColor, 0.24);
        vec3 mysticCore  = vaporTint * (0.38 + 0.45 * qiThread + 0.26 * headMask);
        float coverage   = clamp(u_opacity * gasDensity * 0.72 * texel.a * colDiffuse.a, 0.0, 0.78);

        // Controlled emission budget keeps the dragon commanding as the brightest Hero
        // focal point in molten Imperial Gold, with crisp cream-gold Fresnel crest & sparkles.
        float interiorE  = (0.05 * vaporWisp + 0.48 * qiThread * wispMod + 0.22 * headMask * wispMod) * (1.0 - thinRim);
        float rimE       = rimShell * 1.30 + qiSparkle * 1.55 + edgeGlow * 1.35;
        float energyMask = clamp((interiorE + rimE) * tailVapor * faceWeight, 0.0, 1.85);

        vec3 coronaCol   = mix(vaporTint, u_glowColor, 0.78);
        vec3 hotCol      = mix(u_glowColor, vec3(1.0, 0.96, 0.76), 0.58);
        float hotMix     = clamp(coreRim * coreRim * 0.68 + qiSparkle * 0.85 + edgeGlow * 0.72 + qiThread * qiThread * 0.20, 0.0, 1.0);
        vec3 lineCol     = mix(coronaCol, hotCol, hotMix);
        float qiPulse    = 0.92 + 0.08 * sin(u_time * 3.8 - fragSpineT * 6.0);
        float effGain    = clamp(u_glowIntensity, 0.6, 3.2) * 0.86 * qiPulse;
        vec3 safeGlow    = VFX_TonemapSafeEmission(lineCol, effGain, energyMask);

        vec4 res = VFX_ResolvePremultiplied(mysticCore, 1.0, coverage, safeGlow, 1.0, 1.0);
        res.a = min(res.a, clamp(gasDensity * 0.84 + coreRim * 0.12, 0.0, 0.88));
        finalColor = res;
        return;
    }

    // SOLID_LIT (0) or SOLID_AURA (2)
    vec3 outRgb = lit + u_glowColor * (fresnel * 0.25);
    if (u_style == 2) {
        float auraMask = clamp(fresnel * 0.72 + veins * 0.35 + edgeGlow * 1.2, 0.0, 1.5);
        outRgb += VFX_TonemapSafeEmission(u_glowColor, u_glowIntensity * 0.75, auraMask);
    } else if (edgeGlow > 0.001) {
        outRgb += u_glowColor * (edgeGlow * u_glowIntensity);
    }

    finalColor = vec4(VFX_Finite3(outRgb), 1.0);
}
