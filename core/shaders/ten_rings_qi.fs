#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"

// ============================================================================
// ten_rings_qi.fs — WebGL2 Shang-Chi 4-Layer Luminous Qi System
// ============================================================================
// Direct port of the 4 WebGL2 Ten Rings energy layers into Wuxing's linear HDR
// premultiplied pipeline (single sampler `texture0` = 256x256 seamless atlas:
// R = 5-oct FBM(6,6), G = silk wisps (4,12)+(8,22), BA = 2D curl(4,4)):
//   u_pass == 0 : Layer A — Razor-thin engraving heat rim (Fresnel + dual noise)
//   u_pass == 1 : Layer B — Hollow swept ring-rim aerodynamic silk wake
//   u_pass == 2 : Layer C — Volumetric domain-warped perimeter smoke wisps
//   u_pass == 3 : Layer D — Crisp twinkling micro-embers
// ============================================================================

in vec4 v_color;

uniform sampler2D texture0; // 256x256 seamless FBM + Silk Wisps + 2D Curl atlas

uniform int  u_pass;
uniform vec4 u_phase; // x: t01, y: foldedTime (sec), z: effectiveEnergy, w: bloomBoost
uniform vec3 u_mid;   // uEnergyEdge (Shang-Chi #e87a1a / Wenwu #2374ff)
uniform vec3 u_core;  // uEnergyCore (Shang-Chi #ffcf6b / Wenwu #9ee8ff)
uniform float u_surge;

// Resolve WebGL2 luminous additive energy through Wuxing's linear premultiplied pipeline:
//   - Converts display-calibrated Shang-Chi / Wenwu palette colors to true linear chromaticity
//     so post-process ACES + gamma yields vibrant fiery gold / electric azure (never pale beige).
//   - On dark backgrounds (dst ~ 0), behaves identically to additive (SRC_ALPHA, ONE).
//   - On bright daylight/snow backgrounds, saturated chromatic carrier + VFX_LuminousOpacity
//     keeps golden/azure silk vivid with ZERO black/grey exhaust smoke.
vec4 tr_resolveQi(vec3 colLin, vec3 edgeLin, float alpha, float bloomScale, float carrierScale)
{
    float a = clamp(alpha, 0.0, 1.0);
    if (a <= 0.002) discard;
    float cov = clamp(a * carrierScale, 0.0, 0.56);
    vec3 bodyCol = mix(edgeLin * 0.85, colLin * 0.90, 0.30);
    vec3 emitHDR = colLin * (a * (1.28 + 0.45 * bloomScale));
    return VFX_ResolvePremultiplied(bodyCol, 1.0, cov, emitHDR, 1.0, 1.0);
}

void main()
{
    float energy = max(0.0, u_phase.z);
    if (energy <= 0.005) discard;
    float t = u_phase.y;
    float bloomScale = clamp(u_phase.w, 0.0, 2.0);
    float surge = clamp(u_surge, 0.0, 1.0);

    // True linear chromaticity for Shang-Chi amber (#e87a1a -> #ffcf6b) & Wenwu azure (#2374ff -> #9ee8ff)
    vec3 edgeLin = pow(max(u_mid,  vec3(0.0)), vec3(1.85));
    vec3 coreLin = pow(max(u_core, vec3(0.0)), vec3(1.35));

    // ------------------------------------------------------------------------
    // Layer A (u_pass == 0): Razor-Thin Engraving Heat Rim
    //   fragTexCoord = (thetaU 0..1, bandV 0..1 across engraved outer channel)
    //   v_color.b    = ring heat 0..1, v_color.a = cast alphaMul
    // ------------------------------------------------------------------------
    if (u_pass == 0) {
        float heat = v_color.b;
        float alphaIn = v_color.a;
        if (alphaIn <= 0.002) discard;

        // Soft vertical falloff across the outer engraved channel
        float bandMask = smoothstep(0.0, 0.18, fragTexCoord.y)
                       * (1.0 - smoothstep(0.82, 1.0, fragTexCoord.y));
        if (bandMask <= 0.002) discard;

        vec3 N = normalize(fragNormal);
        vec3 V = -fragPosition * inversesqrt(max(dot(fragPosition, fragPosition), 1e-6));
        float fresnel = pow(clamp(abs(dot(N, V)), 0.0, 1.0), 1.9);

        vec2 uv1 = vec2(fragTexCoord.x * 4.0 - t * 0.24, fragTexCoord.y * 1.2 - t * 0.15);
        float n1 = texture(texture0, uv1).r;
        float n2 = texture(texture0, vec2(fragTexCoord.x * 7.0 + t * 0.18, fragTexCoord.y * 1.5)).g;
        float shimmer = smoothstep(0.28, 0.90, n1 * 0.55 + n2 * 0.45);

        float alpha = bandMask * fresnel * shimmer * energy * (0.32 + 0.36 * heat + surge * 0.28) * alphaIn;
        vec3 col = mix(edgeLin, coreLin, smoothstep(0.32, 0.92, shimmer));
        finalColor = tr_resolveQi(col, edgeLin, alpha, bloomScale, 0.28);
        return;
    }

    // ------------------------------------------------------------------------
    // Layer B (u_pass == 1): Hollow Swept Ring-Rim Aerodynamic Silk Wake
    //   fragTexCoord = (thetaU 0..1, arcLen in ring-radii units)
    //   v_color      = (r: age 0..1, g: speedMask 0..1, b: heat 0..1, a: alphaMul)
    // ------------------------------------------------------------------------
    if (u_pass == 1) {
        float age       = clamp(v_color.r, 0.0, 1.0);
        float speedMask = clamp(v_color.g, 0.0, 1.0);
        float heat      = clamp(v_color.b, 0.0, 1.0);
        float alphaIn   = clamp(v_color.a, 0.0, 1.0);
        if (speedMask <= 0.002 || alphaIn <= 0.002) discard;

        float thetaU = fragTexCoord.x;
        float arcLen = fragTexCoord.y;

        vec3 N = normalize(fragNormal);
        vec3 V = -fragPosition * inversesqrt(max(dot(fragPosition, fragPosition), 1e-6));
        // Feathered grazing falloff dissolves the geometric cylinder silhouette into sheer silk
        float angleFade = pow(clamp(abs(dot(N, V)), 0.0, 1.0), 1.45);

        // Seamless domain-warped FBM silk scrolling along the swept wake
        vec2 uvBase = vec2(thetaU * 3.0, arcLen * 0.28 - t * 0.42);
        vec4 n1 = texture(texture0, uvBase);
        vec2 curl = (n1.ba * 2.0 - 1.0) * (0.08 + age * 0.18);
        vec4 n2 = texture(texture0, uvBase * vec2(1.5, 1.8) + curl + vec2(0.0, -t * 0.22));

        float silk = n1.r * 0.45 + n2.g * 0.55;

        // Soft head fade-in + long silky tail erosion
        float headFade = smoothstep(0.0, 0.14, age);
        float tailEnv  = pow(max(1.0 - age, 0.0), 2.05);
        float erodeThr = mix(0.24, 0.72, age);
        float wispMask = smoothstep(erodeThr, erodeThr + 0.34, silk);

        float alpha = angleFade * headFade * tailEnv * wispMask * speedMask
                    * energy * (0.36 + 0.18 * heat + surge * 0.22) * alphaIn;
        float wHeat = clamp((1.0 - age * 0.85) * (0.35 + 0.68 * silk) + surge * 0.28, 0.0, 1.0);
        vec3 col = mix(edgeLin, coreLin, smoothstep(0.50, 0.98, wHeat));
        finalColor = tr_resolveQi(col, edgeLin, alpha, bloomScale, 0.34);
        return;
    }

    // ------------------------------------------------------------------------
    // Layer C (u_pass == 2): Volumetric Domain-Warped Perimeter Wisps
    //   fragTexCoord = quad UV 0..1
    //   v_color      = (r: age 0..1, g: seed 0..1, b: unused, a: alphaScale)
    // ------------------------------------------------------------------------
    if (u_pass == 2) {
        float age        = clamp(v_color.r, 0.0, 1.0);
        float seed       = v_color.g;
        float alphaScale = clamp(v_color.a, 0.0, 1.0);
        if (alphaScale <= 0.002) discard;

        vec2 d = (fragTexCoord - 0.5) * 2.0;
        float r2 = dot(d, d);
        if (r2 >= 1.0) discard;

        // Smooth Gaussian radial mask (zero billboard corners)
        float radial = exp(-r2 * 4.2) * (1.0 - r2);

        // Domain-warped seamless silk-smoke erosion
        vec2 uv1 = fragTexCoord * 0.85 + vec2(seed * 3.7, seed * 5.3 - t * 0.14);
        vec4 n1 = texture(texture0, uv1);
        vec2 curl = (n1.ba * 2.0 - 1.0) * 0.16;
        float n2 = texture(texture0, uv1 * 1.45 + curl + vec2(0.0, -t * 0.10)).g;

        float smoke = n1.r * 0.52 + n2 * 0.48;
        float erode = smoothstep(mix(0.22, 0.72, age), mix(0.56, 0.94, age), smoke);

        float lifeFade = smoothstep(0.0, 0.16, age) * pow(max(1.0 - age, 0.0), 1.50);
        float alpha = radial * erode * lifeFade * alphaScale * energy * 0.48;

        float wHeat = clamp((1.0 - age * 0.80) * (0.35 + 0.65 * smoke), 0.0, 1.0);
        vec3 col = mix(edgeLin, coreLin, smoothstep(0.46, 0.96, wHeat));
        finalColor = tr_resolveQi(col, edgeLin, alpha, bloomScale, 0.30);
        return;
    }

    // ------------------------------------------------------------------------
    // Layer D (u_pass == 3): Crisp Twinkling Micro-Embers
    //   fragTexCoord = quad UV 0..1
    //   v_color      = (r: age 0..1, g: seed 0..1, b: brightness 0..1, a: alphaMul)
    // ------------------------------------------------------------------------
    float age    = clamp(v_color.r, 0.0, 1.0);
    float seed   = v_color.g;
    float bright = clamp(v_color.b, 0.0, 1.0);
    float alphaIn = clamp(v_color.a, 0.0, 1.0);
    if (bright <= 0.002 || alphaIn <= 0.002) discard;

    vec2 d = (fragTexCoord - 0.5) * 2.0;
    float r2 = dot(d, d);
    if (r2 >= 1.0) discard;

    float core = exp(-r2 * 7.5);
    float twinkle = 0.72 + 0.28 * sin(t * 16.0 + seed * 62.831853);
    float lifeFade = smoothstep(0.0, 0.12, age) * pow(max(1.0 - age, 0.0), 1.4);

    vec3 col = mix(edgeLin, coreLin, smoothstep(0.45, 0.0, r2));
    float alpha = core * twinkle * lifeFade * bright * energy * 1.15 * alphaIn;
    finalColor = tr_resolveQi(col, edgeLin, alpha, bloomScale, 0.22);
}
