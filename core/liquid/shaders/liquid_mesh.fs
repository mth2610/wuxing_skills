#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec3 v_worldPos;
in vec3 v_worldNormal;
in vec4 v_data;      // r = foam (or uvScaleU/10 for kind 7), g = kind/15, b = fade, a = coverage/weight
in vec4 v_sheetData; // For kind 7: x=ageRatio, y=stock, z=fingerL, w=1

uniform sampler2D texture0;     // Scene color snapshot supplied by the draw batch
uniform sampler2D u_waveTex;    // 256x256 tileable 6-octave wave normal/height/hash map
uniform vec2 u_invRes;          // 1.0 / sceneTargetResolution
uniform int u_hasSceneSnap;     // 1 when scene snapshot is valid for refraction
uniform vec3 u_deepColor;
uniform vec3 u_shallowColor;
uniform vec3 u_foamColor;
uniform vec3 u_sunColor;
uniform vec3 u_skyAmbient;
uniform float u_nightFactor;
uniform vec3 u_camRight;
uniform vec3 u_camUp;
uniform vec4 u_matParams;       // x=transmission(0..1), y=roughness, z=ior, w=emission

float LmFresnelSchlick(float ndv, float f0)
{
    float t = clamp(1.0 - ndv, 0.0, 1.0);
    float t2 = t * t;
    return f0 + (1.0 - f0) * (t2 * t2 * t);
}

float LmNormalVariance(vec3 N)
{
    vec3 dNdx = dFdx(N);
    vec3 dNdy = dFdy(N);
    float variance = 0.16 * (dot(dNdx, dNdx) + dot(dNdy, dNdy));
    return min(2.0 * variance, 0.25);
}

float LmFilteredRoughness(float kernelR, float perceptualRoughness)
{
    float a = perceptualRoughness * perceptualRoughness;
    return sqrt(sqrt(clamp(a * a + kernelR, 0.0, 1.0)));
}

// Physically based GGX microfacet specular BRDF (cancelled 4*ndl*ndv visibility)
float LmGGXSpecular(vec3 N, vec3 V, vec3 L, float roughness, float f0)
{
    float ndl = max(dot(N, L), 0.0);
    float ndv = max(dot(N, V), 0.0);
    if (ndl <= 0.0001 || ndv <= 0.0001) return 0.0;
    vec3 H = normalize(V + L);
    float ndh = max(dot(N, H), 0.0);
    float vdh = max(dot(V, H), 0.0);
    float a = roughness * roughness;
    float a2 = a * a;
    float denom = ndh * ndh * (a2 - 1.0) + 1.0;
    float D = a2 / max(3.14159265 * denom * denom, 0.00002);
    float k = (roughness + 1.0);
    k = k * k * 0.125;
    float vis = 0.25 / max((ndv * (1.0 - k) + k) * (ndl * (1.0 - k) + k), 0.0002);
    float F = LmFresnelSchlick(vdh, f0);
    return min(D * vis * F, 10.0);
}

void main()
{
    float fade = clamp(v_data.b, 0.0, 1.0);
    if (fade <= 0.004) discard;

    int kind = int(v_data.g * 15.0 + 0.5);

    // Incandescent amber-gold dragon iris (kind == 3) and wet crystalline fangs (kind == 4)
    if (kind == 3) {
        vec3 eyeGlow = VFX_TonemapSafeEmission(vec3(0.96, 0.72, 0.20), 1.35, 1.0);
        finalColor = VFX_ResolveBody(eyeGlow, 1.0, fade);
        return;
    }
    if (kind == 4) {
        vec3 fang = mix(vec3(0.76, 0.84, 0.88), vec3(0.94, 0.97, 0.99), 0.55);
        finalColor = VFX_ResolveBody(fang, 1.0, fade);
        return;
    }

    // Kind 7: Thuy-Anh Lagrangian Ballistic Water Sheet — screen-space Jacobian thickness (h = dV/dA),
    // drifting material-coordinate rupture holes, beaded rupture rims, and true Snell refraction.
    if (kind == 7) {
        vec3 dx = dFdx(v_worldPos);
        vec3 dy = dFdy(v_worldPos);
        vec2 du = dFdx(fragTexCoord);
        vec2 dv = dFdy(fragTexCoord);
        vec3 area = cross(dx, dy);
        float invArea = inversesqrt(max(dot(area, area), 1.0e-22));
        float ageRatio = v_sheetData.x;
        float stock    = v_sheetData.y;
        float fingerL  = v_sheetData.z;
        float weight   = clamp(v_data.a, 0.0, 1.0);


        // Exact physical film thickness h = dV / dA independent of camera distance or angle
        float thickness = stock * abs(du.x * dv.y - du.y * dv.x) * invArea;
        float mass = thickness / (thickness + 0.0018);

        float uvScaleU = max(v_data.r * 10.0, 1.5);
        vec2 suv = vec2(fragTexCoord.x * uvScaleU, fragTexCoord.y * 1.52) + vec2(0.031, 0.161) * fingerL * 3.0;
        vec4 folds = texture(u_waveTex, suv);
        vec4 veins = texture(u_waveTex, suv * vec2(2.63, 1.33) + (folds.rg - 0.5) * 0.18);
        float noise = folds.b * 0.39 + veins.b * 0.31 + veins.a * 0.30;

        // Rupture in material coordinates — holes open naturally as film stretches thin and drift WITH the liquid
        float holes = noise + 0.125 * mass + 0.072 * fingerL
                    - 0.155 * ageRatio - 0.220 * smoothstep(0.84, 1.44, ageRatio)
                    + 0.144 * (veins.g - 0.5) + 0.080 * (folds.a - 0.5);
        float rim = smoothstep(0.915, 1.0, fragTexCoord.y);
        float support = smoothstep(0.365, 0.475, holes - rim * 0.062)
                      * (1.0 - smoothstep(1.12, 1.52, ageRatio));
        float birthFade = smoothstep(0.0, 0.055, ageRatio);
        float sheetMask = birthFade * support * weight * fade;


        vec3 V = normalize(viewPos - v_worldPos);
        vec3 baseN = area * invArea;
        if (dot(baseN, V) < 0.0) baseN = -baseN;
        vec3 perturb = vec3(folds.r - 0.5, veins.g - 0.5, folds.g - 0.5) * 0.62;
        perturb -= baseN * dot(perturb, baseN);
        vec3 n = normalize(baseN + perturb);
        float kernelR = LmNormalVariance(n);
        if (ageRatio <= 0.001 || weight <= 0.005 || sheetMask <= 0.006) discard;

        float ndv = clamp(dot(n, V), 0.0, 1.0);
        float baseNdv = clamp(dot(baseN, V), 0.0, 1.0);
        vec3 sunDir = (dot(u_lightDir, u_lightDir) > 0.0001)
                    ? normalize(u_lightDir)
                    : normalize(vec3(0.45, 0.82, 0.35));
        float ndl = max(dot(n, sunDir), 0.0);
        float nightBlend = clamp(u_nightFactor, 0.0, 1.0);
        float dayFactor = 1.0 - nightBlend;
        float transmission = clamp(u_matParams.x, 0.0, 1.0);
        float ior = max(u_matParams.z, 1.333);
        float emission = max(u_matParams.w, 0.0);
        float f0 = clamp(((ior - 1.0) / (ior + 1.0)) * ((ior - 1.0) / (ior + 1.0)), 0.0204, 0.72);
        float F = LmFresnelSchlick(ndv, f0);

        vec3 R = reflect(-V, n);
        vec3 skyBase = max(u_skyAmbient, vec3(0.08, 0.11, 0.15));
        vec3 sunBase = max(u_sunColor, vec3(0.22, 0.26, 0.32));
        vec3 skyZenith  = mix(skyBase * vec3(1.15, 1.48, 1.88) + vec3(0.14, 0.28, 0.44) * dayFactor,
                              vec3(0.03, 0.06, 0.13), nightBlend * 0.80);
        vec3 skyHorizon = mix(skyBase * 1.55 + sunBase * 0.48 + vec3(0.18, 0.22, 0.25) * dayFactor,
                              vec3(0.09, 0.15, 0.24), nightBlend * 0.68);
        vec3 groundRefl = mix(skyBase * vec3(0.58, 0.68, 0.66) + u_deepColor * 0.50,
                              u_deepColor * 0.30, nightBlend * 0.62);
        vec3 envRefl = mix(groundRefl, skyHorizon, smoothstep(-0.48, 0.04, R.y));
        envRefl = mix(envRefl, skyZenith, smoothstep(0.02, 0.64, R.y));

        // Optical absorption scales directly with real physical Jacobian mass!
        float optPath = (0.08 + 0.42 * mass) * (0.75 + 0.25 * (1.0 - baseNdv));
        vec3 bodyTint = clamp(mix(u_deepColor, u_shallowColor, 0.68), vec3(0.06), vec3(0.96));
        vec3 sigma = -log(bodyTint) * 0.72 + vec3(0.16);
        vec3 beerThrough = exp(-sigma * optPath);

        vec3 opaqueBody = mix(u_deepColor, u_shallowColor, 0.30 + 0.50 * ndl)
                        * (skyBase * 0.90 + sunBase * (0.35 + 0.70 * ndl) + vec3(0.12) * dayFactor);
        vec3 refractedBg = mix(groundRefl, skyHorizon, 0.40 + 0.35 * R.y) * beerThrough;
        if (u_hasSceneSnap > 0 && transmission > 0.05) {
            vec3 deflect = refract(-V, n, 1.0 / ior) - (-V);
            vec2 camDeflect = vec2(dot(deflect, u_camRight), dot(deflect, u_camUp));
            float refractAmt = (0.016 + 0.026 * mass) * (0.70 + 0.30 * (1.0 - baseNdv));
            vec2 baseUV = gl_FragCoord.xy * u_invRes;
            float sR = textureLod(texture0, clamp(baseUV + camDeflect * (refractAmt * 0.92), vec2(0.002), vec2(0.998)), 0.0).r;
            float sG = textureLod(texture0, clamp(baseUV + camDeflect * refractAmt,          vec2(0.002), vec2(0.998)), 0.0).g;
            float sB = textureLod(texture0, clamp(baseUV + camDeflect * (refractAmt * 1.08), vec2(0.002), vec2(0.998)), 0.0).b;
            float tirBand = smoothstep(0.04, 0.24, baseNdv) * (1.0 - smoothstep(0.24, 0.56, baseNdv));
            vec3 meniscusAtten = mix(vec3(1.0), mix(vec3(0.52, 0.66, 0.74), bodyTint * 1.35, 0.40), tirBand * 0.68);
            refractedBg = min(vec3(sR, sG, sB), vec3(1.65)) * beerThrough * meniscusAtten;
        }
        vec3 baseBody = mix(opaqueBody, refractedBg, transmission);

        // Rupture-hole beaded rim & aerated whitewater web (Thuy-Anh sheetFS)
        float holeEdge = max(rim, 1.0 - smoothstep(0.385, 0.535, holes));
        float lumaFoam = smoothstep(0.56, 0.87, noise + 0.17 * veins.a + 0.14 * holeEdge + 0.03 * (1.0 - ndv));
        float backlight = pow(max(dot(V, -sunDir + n * 0.35), 0.0), 3.5);
        vec3 sss = mix(u_shallowColor, vec3(0.76, 0.90, 0.94), 0.48 * transmission)
                 * (skyBase * 0.38 + sunBase * (0.16 + 0.32 * ndl + 0.36 * backlight))
                 * (0.18 + 0.38 * mass + 0.24 * holeEdge);

        float filtRough = LmFilteredRoughness(kernelR, clamp(u_matParams.y, 0.045, 0.45));
        float specSun = LmGGXSpecular(n, V, sunDir, filtRough, f0);
        float specSheen = LmGGXSpecular(n, V, sunDir, LmFilteredRoughness(kernelR, 0.16), 0.04);

        float reflMix = clamp(0.08 + F * 0.86, 0.0, 0.94);
        vec3 c = mix(baseBody + sss, envRefl, reflMix);
        vec3 foamLit = u_foamColor * (skyBase * 0.94 + sunBase * (0.44 + 0.62 * ndl) + vec3(0.15) * dayFactor);
        c = mix(c, foamLit, clamp(lumaFoam * 0.78 + holeEdge * 0.24, 0.0, 0.84) * (0.28 + 0.72 * transmission));
        c += sunBase * (specSun * 1.18 + specSheen * 0.42 + holeEdge * 0.18 * transmission);
        if (emission > 0.001) {
            c += mix(u_shallowColor, u_foamColor, lumaFoam) * (emission * (0.45 + 0.55 * mass));
        }

        float outAlpha = clamp(sheetMask * min(0.98, mix(0.68, 0.26, transmission) + 0.34 * mass + 0.28 * F + 0.28 * lumaFoam + 0.18 * holeEdge), 0.0, 1.0);
        finalColor = VFX_ResolveBody(min(c, vec3(1.85)), 1.0, outAlpha);
        return;
    }

    vec3 V = normalize(viewPos - v_worldPos);
    vec3 base = normalize(v_worldNormal + vec3(0.00001));
    if (dot(V, base) < 0.0) base = -base;

    vec2 uv = fragTexCoord;
    float t = mod(u_time, 3600.0);
    float flow = t * 0.52;

    // 3-scale organic capillary & macro fluid normal perturbation (restrained natural slopes)
    vec4 wA = texture(u_waveTex, uv * vec2(0.55, 1.15) - vec2(flow * 0.68, 0.06 * t));
    vec4 wB = texture(u_waveTex, uv * vec2(1.45, 3.20) - vec2(flow * 1.25, -0.11 * t) + 0.055 * (wA.rg - 0.5));
    vec4 wM = texture(u_waveTex, v_worldPos.xz * 0.42 + v_worldPos.y * vec2(0.28, -0.34)
                                - vec2(flow * 0.45, 0.16 * t));
    vec3 a = wA.rgb - 0.5;
    vec3 b = wB.rgb - 0.5;
    vec3 m = wM.rgb - 0.5;

    // Soft lacy sheet breakup for torn splash crowns (kind == 6) — feathered edge, no hard polygon spikes
    float sheetAlpha = 1.0;
    if (kind == 6) {
        float lipProgress = clamp(uv.y * 2.45, 0.0, 1.2);
        float erode = lipProgress * 0.72 + a.z * 0.58 + b.z * 0.42 + m.z * 0.30;
        sheetAlpha = 1.0 - smoothstep(0.54, 0.86, erode);

    }

    vec3 wavePerturb = vec3(a.x * 0.36 + b.x * 0.18 + m.x * 0.22,
                            a.y * 0.22 + m.y * 0.20,
                            b.y * 0.26 + m.x * 0.18);
    // Project perturbation tangent to geometric normal so curved silhouettes stay physically coherent
    wavePerturb -= base * dot(wavePerturb, base);
    vec3 n = normalize(base + wavePerturb);
    float kernelR = LmNormalVariance(n);
    if (sheetAlpha <= 0.015) discard;

    float ndv = clamp(dot(n, V), 0.0, 1.0);
    float baseNdv = clamp(dot(base, V), 0.0, 1.0);
    vec3 sunDir = (dot(u_lightDir, u_lightDir) > 0.0001)
                ? normalize(u_lightDir)
                : normalize(vec3(0.45, 0.82, 0.35));
    float ndl = max(dot(n, sunDir), 0.0);
    float nightBlend = clamp(u_nightFactor, 0.0, 1.0);

    float transmission = clamp(u_matParams.x, 0.0, 1.0);
    float baseRough = clamp(u_matParams.y, 0.03, 0.95);
    float ior = max(u_matParams.z, 1.05);
    float emissionGain = max(u_matParams.w, 0.0);

    float r0 = (ior - 1.0) / (ior + 1.0);
    float f0 = r0 * r0;
    float F = LmFresnelSchlick(ndv, f0);

    // Physically calibrated sky/horizon/ground reflection hemisphere matching map water_surface.fs
    vec3 R = reflect(-V, n);
    float dayFactor = 1.0 - nightBlend;
    vec3 skyBase = max(u_skyAmbient, vec3(0.08, 0.11, 0.15));
    vec3 sunBase = max(u_sunColor, vec3(0.22, 0.26, 0.32));
    vec3 skyZenith  = mix(skyBase * vec3(1.15, 1.48, 1.88) + vec3(0.14, 0.28, 0.44) * dayFactor,
                          vec3(0.03, 0.06, 0.13), nightBlend * 0.80);
    vec3 skyHorizon = mix(skyBase * 1.55 + sunBase * 0.48 + vec3(0.18, 0.22, 0.25) * dayFactor,
                          vec3(0.09, 0.15, 0.24), nightBlend * 0.68);
    vec3 groundRefl = mix(skyBase * vec3(0.54, 0.64, 0.62) + u_deepColor * 0.55,
                          u_deepColor * 0.30, nightBlend * 0.62);
    vec3 envRefl = mix(groundRefl, skyHorizon, smoothstep(-0.48, 0.04, R.y));
    envRefl = mix(envRefl, skyZenith, smoothstep(0.02, 0.64, R.y));

    // Crystal-clear thin-water Beer-Lambert absorption (clear over 10-40 cm, rich depth in thick cores)
    float opticalPath = mix(0.12, 0.48, pow(baseNdv, 0.62)) * (1.0 + 0.20 * (a.z + m.z));
    vec3 bodyTint = clamp(mix(u_deepColor, u_shallowColor, 0.68), vec3(0.06), vec3(0.96));
    vec3 sigma = -log(bodyTint) * 0.68 + vec3(0.14);
    vec3 beerThrough = exp(-sigma * opticalPath);

    // True Snell screen-space refraction with subtle RGB chromatic dispersion
    vec3 refractedBg = mix(groundRefl, skyHorizon, 0.40 + 0.35 * R.y) * beerThrough;
    if (u_hasSceneSnap > 0 && transmission > 0.02) {
        vec3 refrDir = refract(-V, n, 1.0 / ior);
        vec3 deflect = refrDir - (-V);
        vec2 camDeflect = vec2(dot(deflect, u_camRight), dot(deflect, u_camUp));
        float refractAmt = (0.022 + 0.026 * (1.0 - baseNdv)) * (0.65 + 0.35 * opticalPath);
        vec2 baseUV = gl_FragCoord.xy * u_invRes;
        vec2 offR = camDeflect * (refractAmt * 0.93);
        vec2 offG = camDeflect * refractAmt;
        vec2 offB = camDeflect * (refractAmt * 1.07);
        float sR = textureLod(texture0, clamp(baseUV + offR, vec2(0.002), vec2(0.998)), 0.0).r;
        float sG = textureLod(texture0, clamp(baseUV + offG, vec2(0.002), vec2(0.998)), 0.0).g;
        float sB = textureLod(texture0, clamp(baseUV + offB, vec2(0.002), vec2(0.998)), 0.0).b;
        vec3 sceneRefract = min(vec3(sR, sG, sB), vec3(1.65));

        // Subtle glass meniscus edge darkening (keeps bright-plate contrast without black-oil look over dark roofs)
        float tirBand = smoothstep(0.05, 0.24, baseNdv) * (1.0 - smoothstep(0.24, 0.54, baseNdv));
        vec3 meniscusAtten = mix(vec3(1.0), mix(vec3(0.56, 0.68, 0.74), bodyTint * 1.35, 0.40), tirBand * 0.65);
        refractedBg = sceneRefract * beerThrough * meniscusAtten;
    }

    // Opaque/viscous diffuse & metallic scatter for non-clear profiles (Mud, Lava, Metal, Poison)
    vec3 diffuseLit = mix(u_deepColor, u_shallowColor, 0.25 + 0.55 * ndl + 0.20 * (a.z + 0.5))
                    * (skyBase * 0.72 + sunBase * (0.24 + 0.76 * ndl));
    vec3 volumeCore = mix(diffuseLit, refractedBg, transmission);

    // Physical sunlit in-water Tyndall / micro-bubble scatter & backlit crest transmission
    float microBubble = wB.a * 0.55 + wM.a * 0.45;
    float turbWave = clamp(0.42 * a.z + 0.38 * b.z + 0.28 * m.z + 0.48, 0.0, 1.0);
    float backlight = pow(max(dot(V, -sunDir + n * 0.35), 0.0), 3.5);
    float thinness = (1.0 - baseNdv) * (0.55 + 0.45 * turbWave);
    vec3 scatterTint = mix(u_shallowColor, vec3(0.76, 0.88, 0.92), 0.48);
    vec3 inScatter = scatterTint * (skyBase * 0.42 + sunBase * (0.14 + 0.28 * ndl))
                   * (0.18 + 0.32 * turbWave + 0.22 * v_data.r) * transmission;
    vec3 sss = u_shallowColor * sunBase * (backlight * 0.42 + 0.08 * ndl) * thinness * transmission + inScatter;

    // Physically based GGX microfacet specular (razor-sharp sun glints + glossy liquid sheen)
    float filtRough = LmFilteredRoughness(kernelR, baseRough);
    float specSun = LmGGXSpecular(n, V, sunDir, filtRough, max(f0, 0.025));
    float specSheen = LmGGXSpecular(n, V, sunDir, LmFilteredRoughness(kernelR, max(baseRough * 2.8, 0.16)), 0.04);
    vec3 skyKeyDir = normalize(vec3(-sunDir.x * 0.35, 0.94, -sunDir.z * 0.35));
    float specSky = LmGGXSpecular(n, V, skyKeyDir, LmFilteredRoughness(kernelR, max(baseRough * 3.0, 0.18)), 0.04);

    // Front + internal back-wall reflection of a 3D curved water volume
    float reflMix = clamp((0.08 * transmission + F * 0.88) * mix(0.95, 0.72, 1.0 - transmission), 0.0, 0.94);
    vec3 c = mix(volumeCore + sss, envRefl, reflMix);
    c += sunBase * (specSun * 1.15 + specSheen * 0.42) + skyHorizon * specSky * 0.55;

    if (emissionGain > 0.001) {
        float hotMask = smoothstep(0.18, 0.78, 0.45 + a.z * 0.55 + b.z * 0.35);
        c += VFX_TonemapSafeEmission(mix(u_deepColor, u_shallowColor, hotMask), emissionGain, 1.0) * hotMask;
    }

    // Organic, physically lit sunlit whitewater froth (broken up by fine bubble noise — never cartoon stripes)
    float foamDrive = v_data.r * 0.74 + turbWave * 0.32 + (1.0 - baseNdv) * 0.12 - (1.0 - microBubble) * 0.20;
    if (kind == 1) {
        foamDrive += 0.08;
    }
    if (kind == 6) {
        foamDrive += smoothstep(0.14, 0.34, uv.y) * 0.28;
    }
    float foamMask = smoothstep(0.44, 0.78, foamDrive) * smoothstep(0.16, 0.70, turbWave + microBubble * 0.38);
    vec3 foamLit = u_foamColor * (skyBase * 0.92 + sunBase * (0.42 + 0.62 * ndl) + vec3(0.14) * dayFactor);
    c = mix(c, foamLit, clamp(foamMask * 0.74, 0.0, 0.78));

    // Dark recessed anatomy (dragon nostril/maw)
    if (kind == 2 || kind == 5) {
        c = u_deepColor * 0.20 + c * ((kind == 2) ? 0.18 : 0.24);
    }

    // Smooth optical edge feathering on thin breaking strands and torn crown rims
    float kindEdge = 1.0;
    if (kind == 1) {
        kindEdge = smoothstep(0.05, 0.38, baseNdv + foamMask * 0.45);
    }
    float coverage = clamp(v_data.a * fade * sheetAlpha * kindEdge, 0.0, 1.0);
    finalColor = VFX_ResolveBody(min(c, vec3(1.55)), 1.0, coverage);
}
