#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/lighting.glsl"
#include "core/shaders/common/fx.glsl"
#include "core/shaders/common/vfx_composite.glsl"
#include "core/shaders/common/vfx_lights.glsl"
#include "core/shaders/common/soft_particle.glsl"
#include "core/uv/shaders/uv_field.glsl"

// ── TRAIL VOLUME — volumetric swept-tube shading (view-space contract) ──────
//
// Space contract (verified by volume_space_contract_test & rlvk `imm_normal`):
//   fragPosition and fragNormal arrive from trail_volume.vs ALREADY in VIEW
//   space (immediate-mode rlVertex3f/rlNormal3f transform on CPU; no matModel).
//   Therefore:
//     - view vector is `normalize(-fragPosition)` (camera is at view origin)
//     - `u_volSunDirView` and `u_volWorldUpView` are rotated into view space
//     - `VFXLights_Accumulate` already uploads light positions in view space

in vec4 vColor;

uniform sampler2D texture0;
uniform vec4 colDiffuse;

// .x = body weight, .y = depth power, .z = silhouette softness, .w = master density
uniform vec4 u_volMask;
uniform float u_volDebug;
uniform float u_volRim;
uniform float u_volCull;
uniform float u_volNormalSrc;
uniform float u_volErode;       // silhouette edge erosion strength [0..1]
uniform float u_volErodeBand;   // inward erosion band width in b/R [0.05..0.9]
uniform float u_volBloom;       // HDR gain of the emissive core
uniform float u_volEmission;    // radiance scale (0 = pure absorbing body)
uniform float u_volOutput;      // 0 = straight alpha, 1 = premultiplied, 2 = additive

// Per-group material & lighting optics (pushed once per RenderGroup)
// u_volOptics:    .x = blackbody (0..1), .y = litStrength (0..1),
//                 .z = rimScatter (0..1.5), .w = shimmerAmp (0..0.3)
// u_volEnvParams: .x = softFadeDist (m, 0=off), .y = erodeScrollPhase [0..1),
//                 .z = fresnelSpec (water/ice sheen), .w = rimHalo (ink/miasma aura)
uniform vec4 u_volOptics;
uniform vec4 u_volEnvParams;
uniform vec3 u_volSunDirView;
uniform vec3 u_volWorldUpView;
uniform vec3 u_volSunColor;
uniform vec3 u_volSkyAmbient;
uniform vec3 u_volGroundAmbient;

void main()
{
    // Constant probe debug modes short-circuit above every discard.
    if (u_volDebug > 7.5 && u_volDebug < 8.5) {
        finalColor = vec4(0.502, 0.502, 0.502, 1.0);
        return;
    }
    if (u_volDebug > 8.5 && u_volDebug < 9.5) {
        finalColor = vec4(1.0, 0.0, 0.0, 1.0);
        return;
    }

    vec2 mat = fragTexCoord;
    vec4 flowSample = SurfaceFlow_FieldSample(texture0, texture0, fragTexCoord, mat, u_time);
    float pattern = flowSample.a;

    // Layer 0 carries luminance/relief; layer 1 decorrelates density via MUL.
    vec4 s1 = texture(texture0, SurfaceFlow_FieldLayerUV(fragTexCoord, mat, 0));

    // View vector in view space (camera at origin; never subtract viewPos).
    vec3 V = -fragPosition * inversesqrt(max(dot(fragPosition, fragPosition), 1e-12));

    vec3 Nattr = fragNormal * inversesqrt(max(dot(fragNormal, fragNormal), 1e-12));
    float facing = dot(Nattr, V);
    vec3 N = Nattr;
    if (u_volNormalSrc > 0.5) {
        vec3 geometric = cross(dFdx(fragPosition), dFdy(fragPosition));
        float lengthSquared = dot(geometric, geometric);
        if (lengthSquared > 1e-12) N = geometric * inversesqrt(lengthSquared);
    }
    float d = clamp(abs(dot(N, V)), 0.0, 1.0);

    // Physical optical depth through tube chord with soft outer silhouette rolloff.
    float depth;
    if (u_volOutput > 0.5) {
        depth = pow(d, 1.2);
    } else {
        float body = calcOpticalDepthBody(d, u_volMask.y);
        float rimTerm = calcOpticalDepthRim(d, u_volMask.y);
        float thickBase = combineOpticalDepth(body, rimTerm, u_volMask.x, u_volRim);
        depth = max(thickBase, pow(d, 0.85) * 0.75 + rimTerm * 0.35);
    }
    float rim = smoothstep(0.0, max(u_volMask.z, 0.001), d);
    float edge = depth * rim;

    // Silhouette noise erosion — PURE axial scroll (zero circumferential u-pan,
    // avoiding barber-pole striping) with aspect-matched tiling.
    if (u_volErode > 0.001) {
        float bR = sqrt(max(0.0, 1.0 - d * d));
        float edgeBias = smoothstep(1.0 - max(u_volErodeBand, 0.001), 1.0, bR);
        vec2 nuv = vec2(fragTexCoord.x, fragTexCoord.y * 1.85 - u_volEnvParams.y);
        float n = texture(texture0, nuv).a;
        edge *= EDGE_EROSION_MASK(n, edgeBias, u_volErode);
    }

    float fade = vColor.a * colDiffuse.a;

    // Pre-cull diagnostic views (single branch guard keeps hot path lean).
    if (u_volDebug > 0.5 && u_volDebug < 10.5) {
        if (u_volDebug > 4.5 && u_volDebug < 5.5) {
            finalColor = vec4(N * 0.5 + 0.5, 1.0); return;
        }
        if (u_volDebug > 5.5 && u_volDebug < 6.5) {
            finalColor = vec4(V * 0.5 + 0.5, 1.0); return;
        }
        if (u_volDebug > 9.5 && u_volDebug < 10.5) {
            vec3 band;
            if (!(d >= 0.0)) { finalColor = vec4(1.0, 1.0, 1.0, 1.0); return; }
            if      (d > 0.8) band = vec3(0.20, 0.35, 1.00);
            else if (d > 0.6) band = vec3(0.20, 0.85, 0.30);
            else if (d > 0.4) band = vec3(0.95, 0.90, 0.20);
            else if (d > 0.2) band = vec3(1.00, 0.55, 0.10);
            else              band = vec3(1.00, 0.15, 0.15);
            finalColor = vec4(band, 1.0); return;
        }
        if (u_volDebug > 6.5 && u_volDebug < 7.5) {
            float q7 = clamp(length(fragPosition) / 40.0, 0.0, 1.0);
            finalColor = vec4(q7, q7, q7, 1.0); return;
        }
        float q = (u_volDebug < 1.5) ? edge
                : (u_volDebug < 2.5) ? abs(facing)
                : (u_volDebug < 3.5) ? pattern
                                     : fade;
        finalColor = vec4(q, q, q, 1.0);
        return;
    }

    if (u_volCull > 0.5 && facing < 0.0) discard;

    // Post-cull diagnostic views.
    if (u_volDebug > 10.5) {
        if (u_volDebug < 11.5) {
            finalColor = vec4(N * 0.5 + 0.5, 1.0); return;
        }
        if (u_volDebug < 12.5) {
            vec3 band;
            if (!(d >= 0.0)) { finalColor = vec4(1.0, 1.0, 1.0, 1.0); return; }
            if      (d > 0.8) band = vec3(0.20, 0.35, 1.00);
            else if (d > 0.6) band = vec3(0.20, 0.85, 0.30);
            else if (d > 0.4) band = vec3(0.95, 0.90, 0.20);
            else if (d > 0.2) band = vec3(1.00, 0.55, 0.10);
            else              band = vec3(1.00, 0.15, 0.15);
            finalColor = vec4(band, 1.0); return;
        }
        if (u_volDebug < 13.5) {
            float ds = abs(dot(Nattr, V));
            float bR = sqrt(max(0.0, 1.0 - ds * ds));
            float peakLine = 1.0 - smoothstep(0.0, 0.012, abs(bR - 0.960));
            float g = abs(fract(bR * 5.0) - 0.5) - 0.47;
            float grid = 1.0 - smoothstep(0.0, 0.010, g);
            if (bR < 0.10) grid = 1.0;
            float rimLine = smoothstep(0.975, 1.0, bR);
            vec3 col = vec3(0.06, 0.06, 0.10);
            col = mix(col, vec3(0.35, 0.45, 0.60), grid);
            col = mix(col, vec3(1.0, 1.0, 1.0), peakLine);
            col = mix(col, vec3(1.0, 0.15, 0.15), rimLine);
            finalColor = vec4(col, 1.0); return;
        }
        if (u_volDebug < 14.5) {
            vec3 Ng = normalize(cross(dFdx(fragPosition), dFdy(fragPosition)));
            finalColor = vec4(vec3(abs(dot(Nattr, Ng))), 1.0); return;
        }
        if (u_volDebug < 16.5) {
            float mag = (u_volDebug < 15.5) ? length(viewPos) : length(fragPosition);
            vec3 c;
            if      (mag <  5.0) c = vec3(1.00, 0.15, 0.15);
            else if (mag < 10.0) c = vec3(1.00, 0.55, 0.10);
            else if (mag < 20.0) c = vec3(0.95, 0.90, 0.20);
            else if (mag < 40.0) c = vec3(0.20, 0.85, 0.30);
            else                 c = vec3(0.20, 0.35, 1.00);
            finalColor = vec4(c, 1.0); return;
        }
    }

    // Fire & pure energy keep continuity floor so 2-layer MUL never shreds into holes;
    // smoke/steam/water and hybrid lit ink/miasma carve full wispy pockets.
    float litStrength = clamp(u_volOptics.y, 0.0, 1.0);
    float rimHalo = max(u_volEnvParams.w, 0.0);
    float effPattern = (u_volOutput > 0.5 && litStrength < 0.5 && rimHalo < 0.01)
                           ? mix(0.38, 1.0, sqrt(clamp(pattern, 0.0, 1.0)))
                           : pattern;

    float softFade = (u_volEnvParams.x > 0.001) ? SoftParticle_Factor(u_volEnvParams.x) : 1.0;
    float opticalDepth = max(effPattern * edge * u_volMask.w, 0.0);
    float alpha = (1.0 - exp(-opticalDepth)) * clamp(fade, 0.0, 1.0) * softFade;
    if (u_volDebug < 0.5 && alpha < 0.003) discard;

    // Silky painterly base tone directly from sheet luminance * per-ring color ramp.
    vec3 baseTint = vColor.rgb * colDiffuse.rgb;
    vec3 colour = s1.rgb * baseTint;

    // Gentle velvety 3D lighting (smooth outward normal — zero rocky bump, zero concave bowl).
    vec3 litColour = colour;
    float fresnelSpec = max(u_volEnvParams.z, 0.0);
    // Pure emission below uses the unlit colour. Avoid dynamic lights and
    // specular highlights whose results that branch cannot consume.
    bool needsLighting = u_volOutput <= 0.5 || rimHalo > 0.01;
    if (needsLighting && litStrength > 0.01) {
        vec3 Nlit = N;
        vec3 L = u_volSunDirView;
        float lLen2 = dot(L, L);
        L = (lLen2 > 1e-6) ? (L * inversesqrt(lLen2)) : normalize(vec3(0.45, 0.78, 0.42));
        vec3 WUp = u_volWorldUpView;
        float uLen2 = dot(WUp, WUp);
        WUp = (uLen2 > 1e-6) ? (WUp * inversesqrt(uLen2)) : vec3(0.0, 1.0, 0.0);

        float NdotL = dot(Nlit, L);
        float wrapDiff = 0.64 + 0.36 * clamp(NdotL * 0.5 + 0.5, 0.0, 1.0);
        float hemiY = clamp(dot(Nlit, WUp) * 0.5 + 0.5, 0.0, 1.0);
        vec3 hemiTint = mix(vec3(0.84, 0.87, 0.92), vec3(1.12, 1.11, 1.08), hemiY);
        float backLit = pow(clamp(dot(-V, L) * 0.5 + 0.5, 0.0, 1.0), 2.5);
        float rimScatter = (1.0 - d) * max(u_volOptics.z, 0.0) * (0.20 + 0.30 * backLit);

        vec3 shaded = colour * (wrapDiff * hemiTint + rimScatter);
        shaded += VFXLights_Accumulate(fragPosition, Nlit, colour) * 0.85;
        litColour = mix(colour, shaded, litStrength);
    }

    // Grazing Fresnel liquid sheen & foam rim (Water Torrent)
    if (needsLighting && fresnelSpec > 0.01) {
        vec3 H = normalize(normalize(vec3(0.35, 0.75, 0.55)) + V);
        float spec = pow(clamp(abs(dot(N, H)), 0.0, 1.0), 12.0) * (0.45 + 0.55 * s1.r);
        float foamRim = pow(1.0 - d, 2.2) * smoothstep(0.14, 0.78, pattern);
        vec3 sheenCol = mix(baseTint, vec3(0.95, 0.99, 1.0), 0.76);
        litColour += sheenCol * (spec * 0.72 + foamRim * 0.62) * fresnelSpec;
    }

    if (u_volOutput > 0.5)
    {
        float blackbodyAmt = clamp(u_volOptics.x, 0.0, 1.0);
        float shimmerAmp = clamp(u_volOptics.w, 0.0, 0.35);
        float shimmer = (shimmerAmp > 0.001)
                            ? (1.0 - shimmerAmp + shimmerAmp * sin(u_time * 22.0 + fragTexCoord.y * 28.0))
                            : 1.0;

        vec3 carrierRgb;
        float carrierCov;
        vec3 emission;

        if (rimHalo > 0.01) {
            // Inverted dark-core / luminous calligraphic rim (Taiji Ink-Qi, Venom Wake)
            float edgeGlow = pow(1.0 - d, 1.75) * smoothstep(0.06, 0.62, s1.r)
                             * smoothstep(0.02, 0.75, fade);
            float wispSpark = pow(d, 2.4) * smoothstep(0.55, 0.95, s1.r) * 0.28;
            vec3 rimHue = mix(baseTint * 1.45 + vec3(0.35), vec3(0.96, 0.95, 0.88), 0.55);
            if (blackbodyAmt > 0.01)
                rimHue = mix(rimHue, vec3(0.45, 0.98, 0.42), blackbodyAmt);
            carrierRgb = litColour * 0.55;
            carrierCov = clamp(alpha * 0.88, 0.0, 0.94);
            emission = VFX_TonemapSafeHDR(rimHue * ((edgeGlow * rimHalo + wispSpark) * (0.95 + u_volBloom * 0.35) * alpha));
        } else {
            // Smooth fluid plasma/flame spine + corona (preserves HEAD continuity & glow)
            float spineGlow = depth * smoothstep(0.02, 0.85, fade);
            float coreFilament = pow(d, 4.5) * smoothstep(0.05, 0.90, fade);
            float plasmaTex = 0.45 + 0.55 * s1.r;
            float energyIntensity = spineGlow * plasmaTex * shimmer;

            float bloomFactor = smoothstep(0.18, 0.78, energyIntensity);
            float hdrGain = 0.85 + u_volBloom * bloomFactor * 1.35;

            vec3 coronaTint = colour;
            vec3 coreTint = mix(colour, vec3(1.0, 0.97, 0.90), 0.78);
            if (blackbodyAmt > 0.01) {
                // Smooth incandescent temperature grade (deep ember-orange outer -> gold-white core),
                // zero dark charcoal stains inside the flame.
                float temp = clamp(0.18 + 0.72 * pow(d, 1.25) * (0.40 + 0.60 * s1.r), 0.0, 1.0);
                vec3 bb = calcBlackbodyNormalized(temp);
                coronaTint = mix(colour, bb * (0.50 + 0.65 * s1.r), blackbodyAmt * 0.72);
                coreTint = mix(coreTint, vec3(1.0, 0.90, 0.68), blackbodyAmt * 0.55);
            }

            vec3 coronaGlow = coronaTint * (hdrGain * alpha);
            float whiteHot = smoothstep(0.42, 0.92, coreFilament * (0.65 + 0.35 * s1.r) * shimmer);
            vec3 hotCore = coreTint * (hdrGain * 1.35 * whiteHot * alpha);

            carrierRgb = colour * 0.48;
            carrierCov = clamp(alpha * 0.62, 0.0, 0.82);
            emission = VFX_TonemapSafeHDR(coronaGlow + hotCore);
        }

        finalColor = u_volOutput > 1.5
            ? VFX_ResolveEmission(emission, u_volEmission, 1.0, 1.0)
            : VFX_ResolvePremultiplied(carrierRgb, 1.0, carrierCov, emission, 1.0, u_volEmission);
    }
    else
    {
        finalColor = VFX_ResolveBody(litColour, 1.0, alpha);
    }
}
