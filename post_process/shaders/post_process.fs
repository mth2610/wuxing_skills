#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
uniform sampler2D u_bloomTex;
uniform vec2 u_bloomTexel;

// Cấu hình
uniform float u_bloomEnabled;
uniform float u_bloomIntensity;
uniform float u_bloomVeil;

uniform float u_chromaticEnabled;
uniform float u_chromaticStrength;

uniform float u_vignetteEnabled;
uniform float u_vignetteRadius;
uniform float u_vignetteSoftness;

uniform float u_colorGradeEnabled;
uniform float u_contrast;
uniform float u_saturation;
uniform vec3 u_colorTint;

uniform vec3 u_shadowTint;
uniform vec3 u_highlightTint;

uniform float u_tonemapEnabled;
uniform int   u_tonemapMode; // 0 = ACES legacy, 1 = AgX (Sobotka), 2 = ACES 2.0
uniform float u_exposure;

uniform sampler2D u_exposureTex;
uniform float u_autoExposure;
uniform float u_highlightProtection;
uniform float u_gamutCompression;

// ── Colour-grade LUT (Đợt G5) ────────────────────────────────────────────────
#ifndef POSTFX_NO_LUT
uniform sampler2D u_lutTex;
uniform float u_lutEnabled;
uniform float u_lutStrength;  // 0..1 blend toward the graded result
uniform vec2  u_lutParams;    // (1/stripWidth, 1/stripHeight)
uniform float u_lutSize;      // slices per axis (strip is size*size by size)
#endif

// Radial blur (Đợt E1a)
uniform float u_radialBlurEnabled;
uniform vec2  u_radialBlurCenter;   // screen UV [0..1] of the focal point
uniform float u_radialBlurStrength; // sample offset scale (~0.15 = strong)
uniform float u_radialBlurFalloff;  // UV radius where the blur reaches full strength

uniform float u_hueRestore;    // shipping default 0.6 (§12.1); 0 = the old per-channel curve
uniform float u_shoulderView;  // diagnostic, 0 = off
uniform vec2  u_sceneTexel;    // 1 / scene resolution
uniform float u_rcasSharpness; // 0 = off, >0 = 5-tap RCAS sharpening in composite pass
uniform sampler2D u_gtaoTex;   // Depth-sized denoised Ground-Truth AO
uniform float u_gtaoEnabled;
uniform float u_gtaoStrength;
uniform vec3  u_gtaoTint;      // Multi-bounce occlusion tint (0 = legacy neutral black)
uniform float u_writeLumaAlpha; // 1.0 when feeding FXAA ldrTex, 0.0 when writing swapchain directly
uniform int   u_gfxDebugView;

out vec4 finalColor;

const vec3 LUMA_COEFF = vec3(0.2126, 0.7152, 0.0722);

float Peak(vec3 c) { return max(c.r, max(c.g, c.b)); }
#ifdef POSTFX_LEAN
float SafeFloat(float x, float fallback) {
    return (x >= -1e30 && x <= 1e30) ? x : fallback;
}
vec3 SafeHDR(vec3 c) {
    float s = c.r + c.g + c.b;
    return (s >= -1e30 && s <= 1e30) ? clamp(c, vec3(0.0), vec3(65504.0)) : vec3(0.0);
}
#else
float SafeFloat(float x, float fallback) {
    return (isnan(x) || isinf(x)) ? fallback : x;
}
vec3 SafeHDR(vec3 c) {
    // Retain valid channels when a single channel is poisoned. Keep the
    // original composite's artistic HDR ceiling, but only at composition.
    return clamp(vec3(SafeFloat(c.r, 0.0), SafeFloat(c.g, 0.0),
                      SafeFloat(c.b, 0.0)), 0.0, 65504.0);
}
#endif
vec2 SafeUV(vec2 uv, vec2 texel) {
    vec2 halfTexel = clamp(texel * 0.5, vec2(0.0), vec2(0.5));
    return clamp(uv, halfTexel, vec2(1.0) - halfTexel);
}
vec3 SceneSample(vec2 uv) {
    return textureLod(texture0, SafeUV(uv, u_sceneTexel), 0.0).rgb;
}
float Noise(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

#ifndef POSTFX_NO_LUT
vec3 ApplyColorGradeLut(vec3 col) {
    float size = max(u_lutSize, 2.0);
    float maxSlice = size - 1.0;
    vec3 c = clamp(col, 0.0, 1.0);

    float b = c.b * maxSlice;
    float slice0 = floor(b);
    float slice1 = min(slice0 + 1.0, maxSlice);
    float blend = b - slice0;

    float uInTile = 0.5 + c.r * maxSlice;
    float v = (0.5 + c.g * maxSlice) * u_lutParams.y;

    vec3 s0 = texture(u_lutTex, vec2((slice0 * size + uInTile) * u_lutParams.x, v)).rgb;
    vec3 s1 = texture(u_lutTex, vec2((slice1 * size + uInTile) * u_lutParams.x, v)).rgb;
    return mix(s0, s1, blend);
}
#endif

vec3 acesFilmic(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

float acesFilmicScalar(float x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

#ifndef POSTFX_LEAN
// AAA Phase 7 — Troy Sobotka AgX Filmic Tone Mapper (preserves fire/jade/lightning hue!)
vec3 AgX_DefaultContrastApprox(vec3 x) {
    vec3 x2 = x * x;
    vec3 x4 = x2 * x2;
    return + 15.5     * x4 * x2
           - 40.14    * x4 * x
           + 31.96    * x4
           - 6.868    * x2 * x
           + 0.4298   * x2
           + 0.1191   * x
           - 0.00232;
}

vec3 AgX_Tonemap(vec3 val) {
    const mat3 agxMat = mat3(
        0.842479062253094,  0.0423282422610123, 0.0423756549057051,
        0.0784335999999992, 0.878468636469772,  0.0784336,
        0.0792237451477643, 0.0791661274605434, 0.879142973793104
    );
    const mat3 agxMatInv = mat3(
         1.19687900512017,   -0.0528968517574562, -0.0529716355144438,
        -0.0980208811401368,  1.15190312990417,   -0.0980434501171241,
        -0.0990297440797205, -0.0989611768448433,  1.15107367264116
    );
    // Calibrate exposure and display curve for UNORM display-referred swapchain
    // (avoid double-gamma pow(2.2) shadow crush while keeping AgX pastel roll-off).
    vec3 v = max(agxMat * max(val * 1.35, vec3(0.0)), vec3(1e-6));
    v = clamp((log2(v) - (-12.47393)) / (4.026069 - (-12.47393)), 0.0, 1.0);
    v = AgX_DefaultContrastApprox(v);
    v = clamp(agxMatInv * v, 0.0, 1.0);
    return pow(v, vec3(1.72));
}

// AAA Phase 7 — ACES 2.0 Inspired Hue-Preserving Filmic Curve (soft highlight desaturation)
vec3 ACES2_Tonemap(vec3 x) {
    const mat3 rrtMat = mat3(
        0.59719, 0.07600, 0.02840,
        0.35458, 0.90834, 0.13383,
        0.04823, 0.01566, 0.83777
    );
    const mat3 odtMat = mat3(
         1.60475, -0.10208, -0.00327,
        -0.53108,  1.10813, -0.07276,
        -0.07367, -0.00605,  1.07602
    );
    // Stephen Hill RRT+ODT fit outputs linear display light; calibrate mid-grey (1.88x)
    // and display transfer (0.96) for crisp contrast and rich saturation on UNORM swapchain.
    vec3 v = max(rrtMat * max(x * 1.88, vec3(0.0)), vec3(0.0));
    vec3 a = v * (v + 0.0245786) - 0.000090537;
    vec3 b = v * (0.983729 * v + 0.4329510) + 0.238081;
    vec3 mapped = clamp(odtMat * (a / max(b, vec3(1e-5))), 0.0, 1.0);
    return pow(mapped, vec3(0.96));
}
#endif

vec3 toneMapScene(vec3 x) {
    x = max(x, vec3(0.0));
    // Apply highlight roll-off and shadow toe recovery consistently BEFORE
    // selecting the tone curve so ACES, AgX and ACES 2.0 all preserve shadow detail.
    if (u_highlightProtection > 0.0) {
        float p = Peak(x);
        float neutral = smoothstep(0.55, 0.88, min(x.r, min(x.g, x.b)) / max(p, 1e-5));
        float excess = max(p - 1.0, 0.0);
        float rolled = 1.0 + excess / (1.0 + 0.45 * u_highlightProtection * neutral * excess);
        x *= rolled / max(p, 1.0);
        // Subtle shadow-toe recovery without washing out shaded cavities and architectural darks.
        float toeInput = p / 0.10;
        float toe = 0.12 * u_highlightProtection * (1.0 - smoothstep(0.10, 0.30, p))
                  / (1.0 + toeInput * toeInput);
        x *= 1.0 + toe;
    }
#ifndef POSTFX_LEAN
    if (u_tonemapMode == 1) return AgX_Tonemap(x);
    if (u_tonemapMode == 2) return ACES2_Tonemap(x);
#endif
    vec3 perChannel = acesFilmic(x);
    if (u_hueRestore <= 0.0) return perChannel;

    float peak = Peak(x);
    if (peak <= 0.0) return perChannel;

    float baseW = clamp(u_hueRestore, 0.0, 1.0);
    // Keep mid-HDR elemental hue intact on bright/snow scenes while releasing
    // true incandescent cores (peak >= 2.4) toward natural per-channel ACES
    // gold/cyan/cream-white roll-off instead of locking them to one flat hue.
    float hdrLift = smoothstep(1.0, 3.2, peak);
    float coreRoll = smoothstep(2.4, 6.2, peak);
    float w = mix(baseW, max(baseW, 0.58), hdrLift) * (1.0 - 0.65 * coreRoll);
    vec3 hueKept = mix(x / peak, vec3(1.0), smoothstep(2.8, 7.8, peak)) * acesFilmicScalar(peak);
    return mix(perChannel, hueKept, w);
}

#ifndef POSTFX_NO_GAMUT
// Unit-slope join at the knee, asymptotically approaching one.
float SoftLimit(float x, float knee) {
    float excess = max(0.0, x - knee);
    return min(x, knee) + excess * (1.0 - knee) / (1.0 - knee + excess);
}

vec3 CompressGrade(vec3 color) {
    // Split tone and saturation can push individual channels past display
    // white or below black. Fit chroma along one ray through the neutral
    // axis, so a bright wall retains its hue and smooth highlight gradients.
    float y = dot(color, LUMA_COEFF);
    vec3 chroma = color - y;
    float light = SoftLimit(max(y, 0.0), 0.94);
    float extent = max(Peak(chroma) / max(1.0 - light, 1e-5),
                       Peak(-chroma) / max(light, 1e-5));
    float scale = extent > 0.82 ? SoftLimit(extent, 0.82) / extent : 1.0;
    return clamp(vec3(light) + chroma * scale, 0.0, 1.0);
}
#endif

void main() {
    vec2 uv = fragTexCoord;
#ifndef POSTFX_LEAN
    // Debug view: raw GTAO visibility buffer (mode 9) when GTAO is active
    if (u_gfxDebugView == 9 && u_gtaoEnabled > 0.5) {
        float aoDbg = clamp(SafeFloat(textureLod(u_gtaoTex, uv, 0.0).r, 1.0), 0.0, 1.0);
        finalColor = vec4(vec3(aoDbg), 1.0);
        return;
    }
#endif

    vec2 screenCenter = uv - vec2(0.5);
    float screenDistSq = dot(screenCenter, screenCenter);
    float d0 = Noise(gl_FragCoord.xy);

    // 1. Scene fetch. Avoid sharpening pixels that will be smeared by blur.
#ifdef POSTFX_LEAN
    vec3 sceneCol = textureLod(texture0, uv, 0.0).rgb;
#else
    vec3 sceneCol = SceneSample(uv);
#endif
#ifdef POSTFX_LEAN
    const bool chromaOn = false;
    const float smearPixels = 0.0;
#else
    bool chromaOn = u_chromaticEnabled > 0.5 && abs(u_chromaticStrength) > 0.0001;
    vec2 smear = vec2(0.0);
    float blurWeight = 0.0;
    float smearPixels = 0.0;
    if (u_radialBlurEnabled > 0.5 && u_radialBlurStrength > 0.0001) {
        vec2 dir = uv - u_radialBlurCenter;
        float w = smoothstep(0.0, max(u_radialBlurFalloff, 0.001), length(dir));
        vec2 c = u_radialBlurCenter;
        float off = max(max(-c.x, c.x - 1.0), max(-c.y, c.y - 1.0));
        blurWeight = w * (1.0 - smoothstep(0.0, 0.35, off));
        smear = dir * (u_radialBlurStrength * blurWeight);
        float len = length(smear);
        smear *= min(1.0, 0.08 / max(len, 1e-6));
        smearPixels = length(smear / max(u_sceneTexel, vec2(1e-6)));
    }
#endif
    if (u_rcasSharpness > 0.001 && !chromaOn && smearPixels < 1.0) {
        vec3 c = max(sceneCol, vec3(0.0));
        float lc = dot(c, LUMA_COEFF);
        float pc = lc / (0.5 + lc);
        // Gate the 4 neighbor HDR fetches on center perceptual luma before sampling:
        // identical to the pc > 0.03 && max(mx4, pc) < 0.86 condition below, skipping
        // 4 full-res HDR taps on deep shadows, sky highlights, and incandescent cores.
        if (pc > 0.03 && pc < 0.86) {
            vec3 n = max(textureLod(texture0, uv - vec2(0.0, u_sceneTexel.y), 0.0).rgb, vec3(0.0));
            vec3 s = max(textureLod(texture0, uv + vec2(0.0, u_sceneTexel.y), 0.0).rgb, vec3(0.0));
            vec3 e = max(textureLod(texture0, uv + vec2(u_sceneTexel.x, 0.0), 0.0).rgb, vec3(0.0));
            vec3 w = max(textureLod(texture0, uv - vec2(u_sceneTexel.x, 0.0), 0.0).rgb, vec3(0.0));

            // Reversible rational perceptual luma domain T(l) = l / (0.5 + l) — avoids 5 SFU
            // sqrt() calls per pixel while preserving exact RGB hue ratios on HDR input.
            float ln = dot(n, LUMA_COEFF);
            float ls = dot(s, LUMA_COEFF);
            float le = dot(e, LUMA_COEFF);
            float lw = dot(w, LUMA_COEFF);

            float pn = ln / (0.5 + ln);
            float ps = ls / (0.5 + ls);
            float pe = le / (0.5 + le);
            float pw = lw / (0.5 + lw);

            // True AMD FidelityFX RCAS adaptive ring-free lobe (limit = -3/16 = -0.1875).
            // Do NOT clamp to [minN, maxN] — clamping to the 5-tap extrema cancels 100% of
            // sharpening on every local peak/valley (thatch straw, grass blades, brick seams).
            float mn4 = min(min(pn, ps), min(pe, pw));
            float mx4 = max(max(pn, ps), max(pe, pw));
            if (mx4 - mn4 > 0.004 && mx4 < 0.86) {
                float hitMin = min(mn4, pc) / max(4.0 * mx4, 1e-4);
                float hitMax = (1.0 - max(mx4, pc)) / min(4.0 * mn4 - 4.0, -1e-4);
                float lobe = max(-hitMin, hitMax);

                float sharp = clamp(u_rcasSharpness, 0.0, 1.0);
                // Dampen high-frequency micro-contrast (grass blades, fine bamboo) so RCAS sharpens
                // broad architectural/rock edges instead of boosting sub-pixel foliage noise.
                float edgeDamp = 1.0 - 0.90 * smoothstep(0.06, 0.24, mx4 - mn4);
                // Reuse perceptual luma peak (luma 1.35 -> 0.73, luma 3.0 -> 0.857) instead of 5 RGB Peak() calls.
                float hdrDamp = 1.0 - smoothstep(0.73, 0.86, max(mx4, pc));
                float darkDamp = smoothstep(0.03, 0.10, pc);
                lobe = clamp(lobe, -0.095 * sharp * edgeDamp * hdrDamp * darkDamp, 0.0);

                float pOut = clamp((pc + lobe * (pn + ps + pe + pw)) / max(1.0 + 4.0 * lobe, 0.30), 0.0, 0.995);
                float lOut = (0.5 * pOut) / max(1.0 - pOut, 1e-4);
                float gain = (lc > 1e-5) ? clamp(lOut / lc, 0.84, 1.18) : 1.0;
                sceneCol = c * mix(1.0, gain, 1.0 - smoothstep(0.25, 1.0, smearPixels));
            }
        }
    }
#ifndef POSTFX_LEAN
    if (chromaOn) {
        vec2 offset = screenCenter * (u_chromaticStrength * screenDistSq * 0.05);
        sceneCol.r = SceneSample(uv - offset).r;
        sceneCol.b = SceneSample(uv + offset).b;
    }

    // 1b. Adaptive radial blur: 4 total taps for short smears, 8 for long.
    // Continuous weight near zero; retain the original 8-tap long-blur look.
    if (blurWeight > 0.001 && smearPixels > 0.25) {
        int taps = smearPixels <= 4.0 ? 3 : 7;
        vec3 acc = sceneCol;
        float jitter = (d0 - 0.5) * 0.75;
        float invTaps = 1.0 / float(taps);
        for (int i = 1; i <= 7; ++i) {
            if (i > taps) break;
            float t = (float(i) - 0.5 + jitter) * invTaps;
            acc += SceneSample(uv - smear * t);
        }
        sceneCol = mix(sceneCol, acc / float(taps + 1), blurWeight * smoothstep(0.25, 1.0, smearPixels));
    }
#endif
    sceneCol = SafeHDR(sceneCol);

    // 1c. GTAO: ambient-biased multi-bounce occlusion. Keep grounded contact seams on walls,
    // fences, bamboo bases, and feet while moderating attenuation on peak sunlit surfaces.
    if (u_gtaoEnabled > 0.5 && u_gtaoStrength > 0.0001) {
        float ao = clamp(SafeFloat(textureLod(u_gtaoTex, uv, 0.0).r, 1.0), 0.0, 1.0);
        float sceneLuma = dot(sceneCol, LUMA_COEFF);
        float ambientBias = 1.0 - 0.44 * smoothstep(0.26, 0.86, sceneLuma);
        float occ = (1.0 - ao) * clamp(u_gtaoStrength, 0.0, 1.0) * ambientBias;
        vec3 bounceTint = mix(vec3(0.22, 0.24, 0.22), clamp(u_gtaoTint, 0.0, 1.0), 0.72);
        sceneCol *= mix(vec3(1.0), bounceTint, occ);
    }

    // Bright pass and composite must share the same exposure range. Keep
    // legacy [0.1, 10] here until bloom_bright.fs is audited as well.
    float exposure = clamp(SafeFloat(u_exposure, 1.0), 0.0, 16.0);
    bool toneOn = u_tonemapEnabled > 0.5;
    bool bloomOn = u_bloomEnabled > 0.5 && u_bloomIntensity > 0.0001;
    bool gradeOn = u_colorGradeEnabled > 0.5;
    bool shoulderOn = u_shoulderView > 0.5;
    if (u_autoExposure > 0.0 && (toneOn || shoulderOn || (bloomOn && u_bloomVeil > 0.001))) {
        float autoE = SafeFloat(textureLod(u_exposureTex, vec2(0.5), 0.0).r, 1.0);
        if (autoE > 0.0) exposure *= mix(1.0, clamp(autoE, 0.1, 10.0), clamp(u_autoExposure, 0.0, 1.0));
    }
    exposure = clamp(exposure, 0.0, 16.0);

    // 2. Bloom (single hardware-bilinear tap on the already tent-upsampled bloom pyramid)
    if (bloomOn) {
        vec3 bloomAvg = textureLod(u_bloomTex, SafeUV(uv, u_bloomTexel), 0.0).rgb;
        vec3 bloom = min(SafeHDR(bloomAvg), vec3(64.0)) * max(u_bloomIntensity, 0.0);
        float bPeak = max(bloom.r, max(bloom.g, bloom.b));
        if (bPeak > 1e-4 && u_bloomVeil > 0.001) {
            float bMin = min(bloom.r, min(bloom.g, bloom.b));
            float bSat = clamp((bPeak - bMin) / bPeak, 0.0, 1.0);
            float bgLum = dot(max(sceneCol, vec3(0.0)), vec3(0.2126, 0.7152, 0.0722)) * exposure;
            float veil = u_bloomVeil * bSat * smoothstep(0.28, 0.92, bgLum) * (bPeak / (0.38 + bPeak));
            vec3 bTint = bloom / bPeak;
            sceneCol *= mix(vec3(1.0), 0.32 + 0.68 * bTint, clamp(veil, 0.0, 0.62));
        }
        sceneCol = min(sceneCol + bloom, vec3(65504.0));
    }

    // 2b. Preserve RGB ratios at the legacy 64-unit HDR ceiling rather than
    // clipping channels independently. This matters at low manual exposure.
    vec3 exposedScene = vec3(0.0);
    float exposedPeak = 0.0;
    if (toneOn || shoulderOn) {
        float scenePeak = Peak(sceneCol);
        exposedScene = sceneCol * (min(1.0, 64.0 / max(scenePeak, 1e-6)) * exposure);
        if (shoulderOn) exposedPeak = Peak(exposedScene);
    }
    float emissiveProtect = 0.0;
    if (gradeOn && (u_saturation > 1.0 || any(notEqual(u_highlightTint, vec3(1.0))))) {
        vec3 gradeInput = toneOn ? exposedScene : sceneCol;
        float peak = Peak(gradeInput);
        float low = min(gradeInput.r, min(gradeInput.g, gradeInput.b));
        float sat = (peak > 1e-4) ? clamp((peak - low) / peak, 0.0, 1.0) : 0.0;
        emissiveProtect = smoothstep(1.05, 2.2, peak) * smoothstep(0.12, 0.40, sat);
    }
    if (toneOn) sceneCol = toneMapScene(exposedScene);

    // 3. Color Grading
    if (gradeOn) {
        vec3 gradedCol = clamp(sceneCol, 0.0, 1.0);

        vec3 sCurve = gradedCol * gradedCol * (3.0 - 2.0 * gradedCol);
        float sBlend = clamp((u_contrast - 1.0) * 0.55, -0.25, 0.35);
        gradedCol = mix(gradedCol, sCurve, sBlend);
        float linContrast = 1.0 + (u_contrast - 1.0) * 0.45;
        vec3 linearGrade = clamp((gradedCol - vec3(0.5)) * linContrast + vec3(0.5), 0.0, 1.0);
        // Match midpoint slope while fixing black and white. A linear
        // offset here would erase fine dark wood grain before gamut fitting.
#ifdef POSTFX_NO_GAMUT
        gradedCol = linearGrade;
#else
        if (u_gamutCompression > 0.0) {
            vec3 bend = gradedCol * (1.0 - gradedCol) * (gradedCol - 0.5);
            gradedCol = mix(linearGrade, gradedCol + bend * clamp(4.0*(linContrast-1.0),-1.0,1.9),
                            u_gamutCompression);
        } else gradedCol = linearGrade;
#endif

        float luma = dot(gradedCol, LUMA_COEFF);

        float satProtection = 1.0 - 0.32 * smoothstep(0.58, 0.96, luma) * (1.0 - emissiveProtect);
        // Highlight protection is for oversaturation, not desaturation.
        // A zero saturation request must never resurrect emissive chroma.
        float requestedSat = clamp(u_saturation, 0.0, 4.0);
        float effSat = min(requestedSat, 1.0) + max(requestedSat - 1.0, 0.0) * satProtection;
        gradedCol = mix(vec3(luma), gradedCol, effSat);

        vec3 toneTint = mix(u_shadowTint, mix(u_highlightTint, vec3(1.0), emissiveProtect * 0.85), smoothstep(0.0, 1.0, luma));
        gradedCol *= toneTint;
        sceneCol = clamp(gradedCol * u_colorTint, 0.0, 1.0);
#ifndef POSTFX_NO_GAMUT
        if (u_gamutCompression > 0.0)
            sceneCol = mix(sceneCol, CompressGrade(gradedCol * u_colorTint), u_gamutCompression);
#endif
    }

#ifndef POSTFX_NO_LUT
    // 3b. Colour-grade LUT
    if (u_lutEnabled > 0.5 && u_lutStrength > 0.0) {
        vec3 graded = ApplyColorGradeLut(sceneCol);
        sceneCol = mix(sceneCol, graded, clamp(u_lutStrength, 0.0, 1.0));
    }
#endif

    // 4. Vignette
    if (u_vignetteEnabled > 0.5) {
        float len = sqrt(screenDistSq);
        float innerRadius = max(u_vignetteRadius - u_vignetteSoftness, 0.0);
        float darkness = smoothstep(innerRadius, max(u_vignetteRadius, innerRadius + 0.001), len);
        sceneCol *= (1.0 - darkness);
    }

    // Full monochrome must also suppress tint introduced by split-toning/LUT.
    if (gradeOn && u_saturation <= 0.0) sceneCol = vec3(dot(sceneCol, LUMA_COEFF));

#ifndef POSTFX_LEAN
    // Shoulder view diagnostic (intentionally overrides monochrome).
    if (shoulderOn) {
        float peak = exposedPeak;
        float g = dot(sceneCol, vec3(0.2126, 0.7152, 0.0722)) * 0.30;
        if      (peak >= 9.0) sceneCol = vec3(0.0, 0.9, 1.0);
        else if (peak >= 1.0) sceneCol = vec3(1.0, 0.0, 0.8);
        else                  sceneCol = vec3(g);
    }
#endif

    // Tính perceptual luma cho FXAA TRƯỚC khi cộng dither 8-bit để CAS sharpening
    // trong fxaa.fs không khuếch đại hạt nhiễu dither.
    vec3 cleanRgb = clamp(sceneCol * fragColor.rgb, 0.0, 1.0);
    float outLuma = dot(cleanRgb, vec3(0.299, 0.587, 0.114));

    // 5. Stable screen-space dither. Two differently oriented noise fields
    // approximate triangular noise (not a claim of statistically independent RNG).
    float d1 = Noise(vec2(gl_FragCoord.y, -gl_FragCoord.x) + vec2(17.0, 31.0));
    vec3 outRgb = clamp(cleanRgb + vec3((d0 + d1 - 1.0) * (1.0 / 255.0)), 0.0, 1.0);
    finalColor = vec4(outRgb, mix(1.0, outLuma, clamp(u_writeLumaAlpha, 0.0, 1.0)));
}
