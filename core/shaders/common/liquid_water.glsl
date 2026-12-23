// Shared SSF and SWE water optics. Requires noise.glsl. All directions are
// world-space, pointing away from the surface. Column length is in metres.
#define LIQUID_SPECULAR_AA_VARIANCE 0.15
#define LIQUID_SPECULAR_AA_THRESHOLD 0.25

float IorToF0(float ior) {
    float r = (ior - 1.0) / (ior + 1.0);
    return r * r;
}

vec3 FresnelSchlick(float ndv, vec3 f0) {
    float t = clamp(1.0 - ndv, 0.0, 1.0);
    float t2 = t * t;
    return f0 + (vec3(1.0) - f0) * (t2 * t2 * t);
}

/* Quality-tiered procedural wave slope in world space.
 * Skewed 3D->2D coordinates prevent vertical stretching on orbs and splash walls,
 * and proper 1/eps derivative scaling ensures physically meaningful ripple angles. */
vec3 WaterMultiOctaveWaves(vec3 worldPosition, int qualityTier, float time) {
    vec2 p = worldPosition.xz + worldPosition.y * vec2(0.37, -0.41);
    if (qualityTier <= 1) {
        vec2 uv = p * 1.65 + vec2(time * 1.20, -time * 0.85);
        float h = vnoise(uv);
        return vec3(h - vnoise(uv + vec2(0.12, 0.0)), 0.0,
                    h - vnoise(uv + vec2(0.0, 0.12))) * 6.0;
    }

    const float eps = 0.05;
    const float invEps = 20.0;
    vec2 uv1 = p * 1.65 + vec2(time * 1.20, -time * 0.85);
    float h0 = fbm2(uv1);
    float hx = fbm2(uv1 + vec2(eps * 1.65, 0.0));
    float hz = fbm2(uv1 + vec2(0.0, eps * 1.65));

    if (qualityTier >= 3) {
        vec2 uv2 = p * 3.40 + vec2(-time * 0.95, time * 1.35);
        h0 += 0.45 * fbm2(uv2);
        hx += 0.45 * fbm2(uv2 + vec2(eps * 3.40, 0.0));
        hz += 0.45 * fbm2(uv2 + vec2(0.0, eps * 3.40));
    }

    vec2 dh = vec2(hx - h0, hz - h0) * (invEps * 0.42);
    return vec3(-dh.x, 0.0, -dh.y);
}

float NormalFilteredRoughness(vec3 N, float perceptualRoughness) {
    vec3 dNdx = dFdx(N);
    vec3 dNdy = dFdy(N);
    float variance = LIQUID_SPECULAR_AA_VARIANCE * (dot(dNdx, dNdx) + dot(dNdy, dNdy));
    float kernelRoughness = min(2.0 * variance, LIQUID_SPECULAR_AA_THRESHOLD);
    float alpha = perceptualRoughness * perceptualRoughness;
    float squareAlpha = clamp(alpha * alpha + kernelRoughness, 0.0, 1.0);
    return sqrt(sqrt(squareAlpha));
}

float BlinnExponentScale(float perceptualRoughness, float filteredRoughness) {
    float alpha = perceptualRoughness * perceptualRoughness;
    float filteredAlpha = filteredRoughness * filteredRoughness;
    return clamp((alpha * alpha) / max(filteredAlpha * filteredAlpha, 1e-8), 0.02, 1.0);
}

/* GGX microfacet specular BRDF with algebraically cancelled 4*ndl*ndv visibility term
 * to eliminate grazing-angle 0/0 spikes and clamping artifacts. */
vec3 WaterSpecularBRDF(vec3 N, vec3 V, vec3 L, float roughness, vec3 f0) {
    float ndl = max(dot(N, L), 0.0);
    float ndv = max(dot(N, V), 0.0);
    if (ndl <= 0.0 || ndv <= 0.0) return vec3(0.0);
    vec3 H = (V + L) * inversesqrt(max(dot(V + L, V + L), 1e-6));
    float ndh = max(dot(N, H), 0.0);
    float vdh = max(dot(V, H), 0.0);
    float a = roughness * roughness;
    float a2 = a * a;
    float denom = ndh * ndh * (a2 - 1.0) + 1.0;
    float D = a2 / max(3.14159265 * denom * denom, 1e-5);
    float k = (roughness + 1.0);
    k = k * k * 0.125;
    float vis = 0.25 / max((ndv * (1.0 - k) + k) * (ndl * (1.0 - k) + k), 1e-4);
    vec3 F = FresnelSchlick(vdh, f0);
    return min(D * vis * F, vec3(8.0));
}

vec3 LiquidWaterNormal(vec3 worldNormal, vec3 worldPosition, float time, int tier, float waveGain) {
    vec3 waveSlope = WaterMultiOctaveWaves(worldPosition, tier, time);
    waveSlope -= worldNormal * dot(waveSlope, worldNormal);
    return normalize(worldNormal + waveSlope * waveGain);
}

// Project Snell deflection into scene texels. V and N are in view space.
vec2 LiquidRefractOffset(vec3 V, vec3 N, float materialIor, float opticalPath, vec2 texel) {
    vec3 incident = -V;
    vec3 refractedDirection = refract(incident, N, 1.0 / materialIor);
    vec2 incidentSlope = incident.xy / max(abs(incident.z), 0.25);
    vec2 refractedSlope = refractedDirection.xy / max(abs(refractedDirection.z), 0.25);
    return (refractedSlope - incidentSlope) * clamp(opticalPath * 100.0, 0.35, 13.0) * texel;
}

float LiquidFoamPattern(vec3 pos, float time, int tier) {
    vec2 p = pos.xz + pos.y * vec2(0.37, -0.41);
    float coarse = fbm2(p * 3.8 + vec2(time * 1.4, -time));
    float fine = tier >= 1 ? fbm2(p * 8.5 - vec2(time * 2.0, time * 1.3)) : coarse;
    return smoothstep(0.38, 0.74, coarse * 0.65 + fine * 0.35);
}

struct LiquidWaterLight {
    vec3 transmission;   // multiply by the refracted background
    vec3 radiance;       // already weighted by absorption and reflection
    vec3 reflection;     // available for replacement on a screen-space hit
    float fresnel;
    float roughness;
    float lobeScale;
};

LiquidWaterLight LiquidWaterShade(vec3 N, vec3 V, vec3 L, vec3 sun, vec3 sky, vec3 ground,
                                 vec3 body, vec3 glow, vec3 soft, float columnMetres,
                                 float ior, float opacityPerMetre, float roughnessScale) {
    LiquidWaterLight water;
    float ndv = clamp(dot(N, V), 0.0, 1.0);
    float ndl = max(0.0, dot(N, L));
    float grazing = 1.0 - ndv;
    float depth = max(columnMetres, 0.0);
    // Log compression keeps thick curls translucent, without a hard depth plateau.
    float path = log(1.0 + 1.65 * depth / max(ndv, 0.32)) / 1.65;
    float peak = max(max(body.r, body.g), max(body.b, 0.001));
    vec3 tint = clamp(body / peak, vec3(0.12), vec3(1.0));
    vec3 absorption = -log(mix(vec3(1.0), tint, 0.72)) / 0.36
                    + vec3(0.10 + opacityPerMetre);
    vec3 through = exp(-absorption * path);
    vec3 f0 = vec3(IorToF0(ior));
    float volume = smoothstep(0.004, 0.08, depth);
    float edge = grazing * grazing;
    // Preserve a cool sky reflection at near-normal incidence and a bright
    // grazing band. The reflected horizon moves continuously with the normal.
    float facing = 0.02 + f0.x;
    water.fresnel = (facing + 0.72 * edge * edge) * mix(0.20, 1.0, volume);
    water.transmission = through * (1.0 - water.fresnel);

    vec3 ambient = mix(ground, sky, N.y * 0.5 + 0.5);
    vec3 R = reflect(-V, N);
    vec3 skyLight = max(sky * 1.45, soft * 0.85);
    water.reflection = mix(ground * 0.68 + body * 0.12, skyLight, smoothstep(-0.35, 0.78, R.y))
                     + mix(glow, soft, 0.55) * (0.04 + 0.52 * exp(-7.0 * abs(R.y - 0.08)));
    float backlight = max(dot(-V, L), 0.0);
    float loss = 1.0 - dot(through, vec3(0.2126, 0.7152, 0.0722));
    vec3 scatter = body * loss * (0.29 + ambient * 0.37 + sun * (0.08 + 0.27 * ndl));
    scatter += glow * (0.060 + 0.19 * backlight * backlight + 0.12 * grazing * grazing)
             * exp(-path * 0.85) * volume;

    // Light scattered through a thin, backlit crest stays coloured at night.
    float crest = 0.5 + 0.5 * N.y;
    scatter += mix(glow, soft, edge) * (0.025 + 0.18 * crest * crest + 0.22 * edge)
             * volume * exp(-path * 0.60);
    float authoredRoughness = clamp(0.22 * roughnessScale, 0.09, 0.98);
    water.roughness = NormalFilteredRoughness(N, authoredRoughness);
    water.lobeScale = BlinnExponentScale(authoredRoughness, water.roughness);
    vec3 H = (V + L) * inversesqrt(max(dot(V + L, V + L), 1e-6));
    float ndh = clamp(dot(N, H), 0.0, 1.0);
    float broadExponent = 48.0 * water.lobeScale;
    float glintExponent = 180.0 * water.lobeScale;
    float sheen = pow(ndh, broadExponent) * 0.20 * ((broadExponent + 2.0) / 50.0);
    float glint = pow(ndh, glintExponent) * 0.90 * ((glintExponent + 2.0) / 182.0);
    vec3 highlights = sun * ndl * (WaterSpecularBRDF(N, V, L, water.roughness, f0)
                                + soft * sheen + vec3(glint));
    // Keep a thin cool glint distinct from the sun even in shadow.
    vec3 fill = normalize(vec3(-L.x, 0.65, -L.z));
    highlights += glow * 0.18 * pow(max(dot(N, fill), 0.0), 14.0);
    // A broad sky highlight describes the curved side away from direct sun.
    vec3 skyDir = normalize(vec3(-L.x, 0.58, -L.z));
    float skySheen = pow(max(0.0, dot(R, skyDir)), 12.0);
    vec3 wetLight = mix(glow, soft, 0.62) * (0.28 * skySheen + 0.24 * edge);
    water.radiance = mix(scatter, water.reflection, water.fresnel) + (highlights + wetLight) * volume;
    return water;
}
