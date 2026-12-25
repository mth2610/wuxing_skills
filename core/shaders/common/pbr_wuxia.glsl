// ============================================================
// WUXING — Stylized-Realism Wuxia PBR & Dynamic IBL Core (AAA Phase 3)
// Compatible with #version 330 (desktop/Vulkan) and #version 300 es (Android).
// No 'f' float suffixes. All exported symbols use WuxiaPBR_ prefix.
// ============================================================

#ifndef WUXIA_PBR_GLSL
#define WUXIA_PBR_GLSL

const float WUXIA_PI     = 3.14159265359;
const float WUXIA_INV_PI = 0.31830988618;

struct WuxiaMaterial {
    vec3  albedo;
    vec3  normal;
    float roughness;       // Perceptual roughness [0.04..1.0]
    float metallic;        // [0..1]
    float ao;              // Baked / vertex AO [0..1]
    float clearcoat;       // Lacquer, glazed tile, wet stone [0..1]
    float clearcoatRough;  // [0.04..1.0]
    float sheen;           // Silk / velvet / brocade wuxia robes [0..1]
    vec3  sheenColor;
    float aniso;           // [-1..1] silk / brushed steel / hair anisotropy
    vec3  tangent;
    float sssStrength;     // Skin / jade / foliage translucency [0..1]
    vec3  sssColor;
    float sssDistortion;
    float stylizedWrap;    // 0.0 = strict PBR, 0.25..0.45 = soft wuxia skin/cloth wrap
    float rimStrength;     // Artistic heroic backlight rim
    float rimPower;
    vec3  rimColor;
    vec3  emissive;
    float wetness;         // Weather rain/puddle wetness [0..1]
};

WuxiaMaterial WuxiaPBR_DefaultMaterial(vec3 albedo, vec3 normal) {
    WuxiaMaterial m;
    m.albedo         = albedo;
    m.normal         = normal;
    m.roughness      = 0.72;
    m.metallic       = 0.0;
    m.ao             = 1.0;
    m.clearcoat      = 0.0;
    m.clearcoatRough = 0.12;
    m.sheen          = 0.0;
    m.sheenColor     = vec3(0.92, 0.90, 0.86);
    m.aniso          = 0.0;
    m.tangent        = vec3(1.0, 0.0, 0.0);
    m.sssStrength    = 0.0;
    m.sssColor       = vec3(0.95, 0.42, 0.22);
    m.sssDistortion  = 0.35;
    m.stylizedWrap   = 0.0;
    m.rimStrength    = 0.0;
    m.rimPower       = 4.0;
    m.rimColor       = vec3(0.34, 0.46, 0.72);
    m.emissive       = vec3(0.0);
    m.wetness        = 0.0;
    return m;
}

// Kaplanyan / Toksvig geometric specular anti-aliasing from screen-space normal derivatives
float WuxiaPBR_GeometricRoughness(vec3 N, float perceptualRoughness) {
    vec3 dNdx = dFdx(N);
    vec3 dNdy = dFdy(N);
    float variance = min(max(dot(dNdx, dNdx), dot(dNdy, dNdy)), 0.5);
    float r = max(perceptualRoughness, 0.04);
    return clamp(sqrt(r * r + variance * 0.28), 0.04, 1.0);
}

// Physical rain/puddle wetness response: darkens porous dielectrics, drops roughness, adds water coat
void WuxiaPBR_ApplyWetness(inout WuxiaMaterial m, float porosity) {
    float w = clamp(m.wetness, 0.0, 1.0);
    if (w <= 0.001) return;
    float porous = clamp(porosity * (1.0 - m.metallic), 0.0, 1.0);
    m.albedo *= mix(1.0, 0.58, w * porous);
    m.roughness = mix(m.roughness, 0.08, w * 0.82);
    m.clearcoat = max(m.clearcoat, w * 0.75);
    m.clearcoatRough = mix(m.clearcoatRough, 0.06, w);
}

float WuxiaPBR_DistributionGGX(float NdotH, float alpha) {
    float a2 = alpha * alpha;
    float d = (NdotH * a2 - NdotH) * NdotH + 1.0;
    return a2 / max(WUXIA_PI * d * d, 1e-6);
}

float WuxiaPBR_DistributionGGXAniso(float NdotH, float TdotH, float BdotH, float ax, float ay) {
    float a2 = ax * ay;
    vec3 v = vec3(ay * TdotH, ax * BdotH, a2 * NdotH);
    float v2 = dot(v, v);
    float w2 = a2 / max(v2, 1e-6);
    return a2 * w2 * w2 * WUXIA_INV_PI;
}

// Height-correlated Smith-GGX visibility term V = G / (4 * NdotV * NdotL)
float WuxiaPBR_VisibilitySmithGGX(float NdotV, float NdotL, float alpha) {
    float a2 = alpha * alpha;
    float ggxV = NdotL * sqrt(NdotV * NdotV * (1.0 - a2) + a2);
    float ggxL = NdotV * sqrt(NdotL * NdotL * (1.0 - a2) + a2);
    return 0.5 / max(ggxV + ggxL, 1e-5);
}

vec3 WuxiaPBR_FresnelSchlick(float cosTheta, vec3 F0) {
    float x = clamp(1.0 - cosTheta, 0.0, 1.0);
    float x2 = x * x;
    return F0 + (vec3(1.0) - F0) * (x2 * x2 * x);
}

// Estevez & Kulla (SPI 2017) Charlie sheen NDF for silk / velvet / embroidered wuxia fabric
float WuxiaPBR_CharlieD(float roughness, float NdotH) {
    float invR = 1.0 / max(roughness * roughness, 0.02);
    float sin2H = max(1.0 - NdotH * NdotH, 0.0001);
    return (2.0 + invR) * pow(sin2H, invR * 0.5) / (2.0 * WUXIA_PI);
}

// Jiménez (SIGGRAPH 2016) colored multi-bounce ambient occlusion
vec3 WuxiaPBR_GTAOMultiBounce(float ao, vec3 albedo) {
    vec3 a =  2.0404 * albedo - 0.3324;
    vec3 b = -4.7951 * albedo + 0.6417;
    vec3 c =  2.7552 * albedo + 0.6903;
    return max(vec3(ao), ((ao * a + b) * ao + c) * ao);
}

// Lagarde / de Rousiers (Frostbite) specular micro-occlusion from scalar AO + roughness
float WuxiaPBR_SpecularOcclusion(float NdotV, float ao, float roughness) {
    return clamp(pow(max(NdotV + ao, 0.001), exp2(-16.0 * roughness - 1.0)) - 1.0 + ao, 0.0, 1.0);
}

// Octahedral decode for GTAO bent normals (.gb channels)
vec3 WuxiaPBR_OctDecode(vec2 e) {
    vec2 f = e * 2.0 - 1.0;
    vec3 n = vec3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = max(-n.z, 0.0);
    n.x += (n.x >= 0.0) ? -t : t;
    n.y += (n.y >= 0.0) ? -t : t;
    return normalize(n);
}

// L2 Spherical Harmonics diffuse irradiance evaluation (9 RGB bands)
vec3 WuxiaPBR_EvalSH9(vec3 n, vec4 sh[9]) {
    vec3 res = sh[0].rgb * 0.282095;
    res += sh[1].rgb * (0.488603 * n.y);
    res += sh[2].rgb * (0.488603 * n.z);
    res += sh[3].rgb * (0.488603 * n.x);
    res += sh[4].rgb * (1.092548 * n.x * n.y);
    res += sh[5].rgb * (1.092548 * n.y * n.z);
    res += sh[6].rgb * (0.315392 * (3.0 * n.z * n.z - 1.0));
    res += sh[7].rgb * (1.092548 * n.x * n.z);
    res += sh[8].rgb * (0.546274 * (n.x * n.x - n.y * n.y));
    return max(res, vec3(0.0));
}

// Direct light evaluation (Sun or Clustered Point/Spot light)
// brdfDFG = texture(u_brdfLut, vec2(NdotV, roughness)).rgb (optional; pass vec3(0.5, 0.04, 0.2) fallback)
vec3 WuxiaPBR_EvalDirect(WuxiaMaterial m, vec3 V, vec3 L, vec3 radiance, vec3 brdfDFG) {
    vec3 N = m.normal;
    float rawNdotL = dot(N, L);
    float NdotV = max(dot(N, V), 1e-4);

    // Optional stylized wrap diffuse (softens terminator on porcelain skin & silk without losing energy)
    float wrap = clamp(m.stylizedWrap, 0.0, 0.65);
    float diffNdotL = (wrap > 0.001)
                          ? clamp((rawNdotL + wrap) / ((1.0 + wrap) * (1.0 + wrap)), 0.0, 1.0)
                          : max(rawNdotL, 0.0);
    float NdotL = max(rawNdotL, 0.0);

    vec3 result = vec3(0.0);
    vec3 F0 = mix(vec3(0.04), m.albedo, m.metallic);
    float rough = clamp(m.roughness, 0.04, 1.0);
    float alpha = rough * rough;

    if (NdotL > 0.0 || diffNdotL > 0.0) {
        vec3 H = normalize(L + V);
        float NdotH = max(dot(N, H), 0.0);
        float VdotH = max(dot(V, H), 0.0);

        vec3 F = WuxiaPBR_FresnelSchlick(VdotH, F0);
        vec3 kD = (vec3(1.0) - F) * (1.0 - m.metallic);

        // Burley-like retro-reflection grazing lift mixed smoothly with Lambertian base
        float fd90 = 0.5 + 2.0 * VdotH * VdotH * rough;
        float lightScatter = 1.0 + (fd90 - 1.0) * pow(1.0 - max(diffNdotL, 0.0), 5.0);
        float viewScatter  = 1.0 + (fd90 - 1.0) * pow(1.0 - NdotV, 5.0);
        vec3 diffuse = (m.albedo * WUXIA_INV_PI) * mix(lightScatter * viewScatter, 1.0, wrap);

        // Multi-scattering energy compensation (Turquin 2019)
        float ess = clamp(brdfDFG.x + brdfDFG.y, 0.05, 1.0);
        vec3 energyComp = vec3(1.0) + F0 * ((1.0 / ess) - 1.0);

        float D;
        if (abs(m.aniso) > 0.01) {
            float aspect = sqrt(max(1.0 - 0.9 * abs(m.aniso), 0.1));
            float ax = max(0.002, (m.aniso > 0.0) ? (alpha / aspect) : (alpha * aspect));
            float ay = max(0.002, (m.aniso > 0.0) ? (alpha * aspect) : (alpha / aspect));
            vec3 T = normalize(m.tangent - N * dot(N, m.tangent));
            vec3 B = cross(N, T);
            D = WuxiaPBR_DistributionGGXAniso(NdotH, dot(T, H), dot(B, H), ax, ay);
        } else {
            D = WuxiaPBR_DistributionGGX(NdotH, alpha);
        }
        float Vis = WuxiaPBR_VisibilitySmithGGX(NdotV, max(NdotL, 1e-4), alpha);
        vec3 spec = (D * Vis) * F * energyComp * NdotL;

        // Silk / velvet sheen lobe
        vec3 sheenTerm = vec3(0.0);
        if (m.sheen > 0.001 && NdotL > 0.0) {
            float sheenR = max(rough, 0.15);
            float Dsheen = WuxiaPBR_CharlieD(sheenR, NdotH);
            float Vsheen = 1.0 / (4.0 * (NdotL + NdotV - NdotL * NdotV) + 0.001);
            sheenTerm = m.sheenColor * (m.sheen * Dsheen * Vsheen * NdotL);
        }

        // Clearcoat lobe (glazed ceramic tiles, lacquer, rain-wet stone)
        vec3 coatTerm = vec3(0.0);
        float coatAtten = 1.0;
        if (m.clearcoat > 0.001 && NdotL > 0.0) {
            float cAlpha = max(m.clearcoatRough * m.clearcoatRough, 0.002);
            float Dc = WuxiaPBR_DistributionGGX(NdotH, cAlpha);
            float Vc = WuxiaPBR_VisibilitySmithGGX(NdotV, NdotL, cAlpha);
            float Fc = 0.04 + 0.96 * pow(1.0 - VdotH, 5.0);
            coatTerm = vec3(Dc * Vc * Fc * m.clearcoat * NdotL);
            coatAtten = 1.0 - m.clearcoat * Fc;
        }

        result += ((kD * diffuse * diffNdotL + spec + sheenTerm) * coatAtten + coatTerm) * radiance;
    }

    // Thin-tissue Subsurface Scattering (skin ears/fingers, jade, bamboo leaves)
    if (m.sssStrength > 0.001) {
        float distW = (m.sssDistortion > 0.001) ? m.sssDistortion : 0.35;
        vec3 scatterDir = normalize(-L - N * distW);
        float vDotS = pow(clamp(dot(V, scatterDir), 0.0, 1.0), 3.0);
        float edge = pow(1.0 - NdotV, 2.0);
        float back = clamp(dot(-N, L), 0.0, 1.0);
        float sss = (vDotS * (0.20 + 0.80 * edge) + edge * back * 0.75) * m.sssStrength;
        result += mix(m.albedo, m.sssColor, 0.45) * m.sssColor * radiance * sss;
    }

    return result;
}

// Indirect IBL + Ambient-Only GTAO + Bent Normals + SSR + SSGI + Wuxia Rim
vec3 WuxiaPBR_EvalIBL(WuxiaMaterial m, vec3 V, vec3 sunDir, vec3 sunColor,
                      vec3 diffIrradiance, vec3 specEnv, vec3 brdfDFG,
                      float gtaoVis, vec3 ssrColor, float ssrConf, vec3 ssgiBounce) {
    vec3 N = m.normal;
    float NdotV = max(dot(N, V), 1e-4);
    vec3 F0 = mix(vec3(0.04), m.albedo, m.metallic);
    float rough = clamp(m.roughness, 0.04, 1.0);

    // Multi-scattering split-sum FssEss
    vec3 FssEss = F0 * brdfDFG.x + vec3(brdfDFG.y);
    float Ess = clamp(brdfDFG.x + brdfDFG.y, 0.05, 1.0);
    float Ems = 1.0 - Ess;
    vec3 Favg = F0 + (vec3(1.0) - F0) / 21.0;
    vec3 Fms = FssEss * Favg / max(vec3(1.0) - Ems * Favg, vec3(1e-4));
    vec3 kD = (vec3(1.0) - FssEss - Fms * Ems) * (1.0 - m.metallic);

    float combinedAO = clamp(m.ao * gtaoVis, 0.0, 1.0);
    vec3 multiBounceAO = WuxiaPBR_GTAOMultiBounce(combinedAO, m.albedo);
    float specAO = WuxiaPBR_SpecularOcclusion(NdotV, combinedAO, rough);

    // Diffuse indirect: SH Sky IBL + optional 1-bounce SSGI, modulated ONLY here by GTAO
    vec3 indirectDiffuse = kD * m.albedo * (diffIrradiance * multiBounceAO + ssgiBounce);

    // Specular indirect: blend Hi-Z SSR seamlessly into Dynamic Sky/Probe IBL
    vec3 envSpec = mix(specEnv, ssrColor, clamp(ssrConf, 0.0, 1.0));
    vec3 indirectSpec = (FssEss + Fms * Ems) * envSpec * specAO;

    // Silk / velvet ambient sheen
    if (m.sheen > 0.001) {
        indirectSpec += m.sheenColor * (m.sheen * brdfDFG.z) * envSpec * combinedAO;
    }

    // Clearcoat indirect reflection
    if (m.clearcoat > 0.001) {
        float Fc = 0.04 + 0.96 * pow(1.0 - NdotV, 5.0);
        indirectDiffuse *= (1.0 - m.clearcoat * Fc);
        indirectSpec = indirectSpec * (1.0 - m.clearcoat * Fc) + envSpec * (m.clearcoat * Fc * specAO);
    }

    // Stylized Wuxia heroic rim light (sky silhouette + golden-hour backlight kicker)
    vec3 rim = vec3(0.0);
    if (m.rimStrength > 0.001) {
        float fres = pow(1.0 - NdotV, max(m.rimPower, 1.0));
        float backKicker = smoothstep(-0.2, 0.65, dot(N, -sunDir));
        rim = (m.rimColor * (0.40 * fres) + sunColor * (0.55 * fres * backKicker)) * (m.rimStrength * combinedAO);
    }

    return indirectDiffuse + indirectSpec + rim + m.emissive;
}

#endif // WUXIA_PBR_GLSL
