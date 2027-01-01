#version 330

// FXAA 3.11 Quality (3x3 neighborhood, edge-endpoint search, subpixel AA)
// with edge-protected Contrast-Adaptive Sharpening on tone-mapped LDR output.

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;
uniform vec2 u_texel;       // 1/width, 1/height of texture0
uniform float u_sharpen;    // Luma unsharp mask strength (0 = off)

float fxaaLuma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }

// Zero-extra-tap perceptual AMD FidelityFX RCAS (hue-preserving, ring-free).
vec3 ApplyLumaRCAS(vec3 rgb, float lC, float lN, float lS, float lW, float lE, float strength)
{
    if (strength <= 0.001) return rgb;
    float mn4 = min(min(lN, lS), min(lW, lE));
    float mx4 = max(max(lN, lS), max(lW, lE));
    float hitMin = min(mn4, lC) / max(4.0 * mx4, 1e-4);
    float hitMax = (1.0 - max(mx4, lC)) / min(4.0 * mn4 - 4.0, -1e-4);
    float lobe = max(-hitMin, hitMax);
    float edgeDamp = 1.0 - 0.86 * smoothstep(0.12, 0.36, mx4 - mn4);
    float darkDamp = smoothstep(0.03, 0.10, lC);
    lobe = clamp(lobe, -0.105 * clamp(strength, 0.0, 1.0) * edgeDamp * darkDamp, 0.0);
    float lOut = clamp((lC + lobe * (lN + lS + lW + lE)) / max(1.0 + 4.0 * lobe, 0.30), 0.0, 1.0);
    float gain = (lC > 0.02) ? clamp(lOut / lC, 0.86, 1.15) : 1.0;
    return clamp(rgb * gain, 0.0, 1.0);
}

void main()
{
    vec2 uv = fragTexCoord;
    vec4 sampM = textureLod(texture0, uv, 0.0);
    vec3 rgbM  = sampM.rgb;
    float lM   = sampM.a;

    // 1. Cardinal 4-tap neighborhood (N, S, W, E) for fast edge detection
    float lN = textureLod(texture0, uv + vec2( 0.0, -u_texel.y), 0.0).a;
    float lS = textureLod(texture0, uv + vec2( 0.0,  u_texel.y), 0.0).a;
    float lW = textureLod(texture0, uv + vec2(-u_texel.x,  0.0), 0.0).a;
    float lE = textureLod(texture0, uv + vec2( u_texel.x,  0.0), 0.0).a;

    float lMin = min(lM, min(min(lN, lS), min(lW, lE)));
    float lMax = max(lM, max(max(lN, lS), max(lW, lE)));
    float range = lMax - lMin;

    // Early exit on low-contrast & fine texture grain regions so FXAA targets real
    // silhouette staircases instead of smearing brick, thatch, bark, and grass detail.
    if (range < max(lMax * (1.0 / 10.0), 1.0 / 24.0))
    {
        finalColor = vec4(ApplyLumaRCAS(rgbM, lM, lN, lS, lW, lE, u_sharpen), 1.0);
        return;
    }

    // 2. Diagonal corners complete the 3x3 neighborhood for edge orientation & subpixel AA
    vec4 d = u_texel.xyxy * vec4(-1.0, -1.0, 1.0, 1.0);
    float lNW = textureLod(texture0, uv + d.xy, 0.0).a;
    float lNE = textureLod(texture0, uv + d.zy, 0.0).a;
    float lSW = textureLod(texture0, uv + d.xw, 0.0).a;
    float lSE = textureLod(texture0, uv + d.zw, 0.0).a;

    float lNS = lN + lS;
    float lWE = lW + lE;
    float lCornersN = lNW + lNE;
    float lCornersS = lSW + lSE;
    float lCornersW = lNW + lSW;
    float lCornersE = lNE + lSE;

    // Crisp FXAA 3.11 subpixel filter: gate on high-contrast isolated 1px aliasing so
    // moderate-contrast surface textures (thatch, brickwork, bark) stay razor-sharp.
    float lAvg3x3 = (2.0 * (lNS + lWE) + lCornersN + lCornersS) * (1.0 / 12.0);
    float subpixA = clamp(abs(lAvg3x3 - lM) / max(range, 1e-4), 0.0, 1.0);
    float subpixB = (-2.0 * subpixA + 3.0) * subpixA * subpixA;
    float subpixGate = smoothstep(0.16, 0.36, range);
    float subpixOffset = subpixB * subpixB * 0.18 * subpixGate;

    // 3. Classify edge orientation (horizontal vs vertical)
    float edgeHorz = abs(-2.0 * lW + lCornersW) + abs(-2.0 * lM + lNS) * 2.0 + abs(-2.0 * lE + lCornersE);
    float edgeVert = abs(-2.0 * lN + lCornersN) + abs(-2.0 * lM + lWE) * 2.0 + abs(-2.0 * lS + lCornersS);
    bool isHorz = edgeHorz >= edgeVert;

    // Choose the steeper gradient side across the edge
    float luma1 = isHorz ? lN : lW;
    float luma2 = isHorz ? lS : lE;
    float grad1 = abs(luma1 - lM);
    float grad2 = abs(luma2 - lM);
    bool is1Steeper = grad1 >= grad2;
    float maxGrad = max(grad1, grad2);
    float minGrad = min(grad1, grad2);
    float gradScaled = 0.25 * maxGrad;

    float stepLen = isHorz ? u_texel.y : u_texel.x;
    float lumaLocalAvg;
    if (is1Steeper) {
        stepLen = -stepLen;
        lumaLocalAvg = 0.5 * (luma1 + lM);
    } else {
        lumaLocalAvg = 0.5 * (luma2 + lM);
    }

    // 4. Shift onto the edge boundary and trace both endpoints (up to ~16 texels each way)
    vec2 uvEdge = uv;
    if (isHorz) uvEdge.y += stepLen * 0.5;
    else        uvEdge.x += stepLen * 0.5;

    vec2 edgeStep = isHorz ? vec2(u_texel.x, 0.0) : vec2(0.0, u_texel.y);
    vec2 uv1 = uvEdge - edgeStep;
    vec2 uv2 = uvEdge + edgeStep;

    float lumaEnd1 = textureLod(texture0, uv1, 0.0).a - lumaLocalAvg;
    float lumaEnd2 = textureLod(texture0, uv2, 0.0).a - lumaLocalAvg;
    bool done1 = abs(lumaEnd1) >= gradScaled;
    bool done2 = abs(lumaEnd2) >= gradScaled;

    // Accelerated quality search steps (FXAA 3.11 Quality)
    const float kSteps[7] = float[7](1.5, 2.0, 2.0, 2.0, 2.0, 4.0, 8.0);
    for (int i = 0; i < 7; ++i) {
        if (done1 && done2) break;
        float s = kSteps[i];
        if (!done1) {
            uv1 -= edgeStep * s;
            lumaEnd1 = textureLod(texture0, uv1, 0.0).a - lumaLocalAvg;
            done1 = abs(lumaEnd1) >= gradScaled;
        }
        if (!done2) {
            uv2 += edgeStep * s;
            lumaEnd2 = textureLod(texture0, uv2, 0.0).a - lumaLocalAvg;
            done2 = abs(lumaEnd2) >= gradScaled;
        }
    }

    // 5. Compute subpixel perpendicular blend offset from endpoint distance.
    // Protect fine symmetric interior texture ridges (straw fibers, brick mortar) from
    // smear while giving true step silhouettes and long diagonal edges full FXAA smoothing.
    float dst1 = isHorz ? (uv.x - uv1.x) : (uv.y - uv1.y);
    float dst2 = isHorz ? (uv2.x - uv.x) : (uv2.y - uv.y);
    bool isDir1 = dst1 < dst2;
    float dstFinal = min(dst1, dst2);
    float edgeThickness = max(dst1 + dst2, 1e-6);

    float stepAsym = (maxGrad - minGrad) / max(maxGrad, 1e-4);
    float runPx = edgeThickness / max(isHorz ? u_texel.x : u_texel.y, 1e-6);
    float ridgeProtect = clamp(smoothstep(0.16, 0.46, stepAsym)
                             + smoothstep(2.5, 5.5, runPx)
                             + smoothstep(0.24, 0.40, range), 0.15, 1.0);

    bool isMltAvg = lM < lumaLocalAvg;
    bool correctVar = ((isDir1 ? lumaEnd1 : lumaEnd2) < 0.0) != isMltAvg;
    float pixelOffset = correctVar ? max(0.0, 0.5 - dstFinal / edgeThickness) * ridgeProtect : 0.0;
    float finalOffset = max(pixelOffset, subpixOffset);

    vec2 finalUv = uv;
    if (isHorz) finalUv.y += finalOffset * stepLen;
    else        finalUv.x += finalOffset * stepLen;

    vec3 aa = finalOffset > 0.0 ? textureLod(texture0, finalUv, 0.0).rgb : rgbM;

    // 6. Edge-protected perceptual FidelityFX RCAS: restores texture crispness where
    // FXAA did not blend a silhouette, without haloing or re-staircasing smoothed edges.
    if (u_sharpen > 0.001) {
        float aaProtect = 1.0 - clamp(finalOffset * 2.4, 0.0, 1.0);
        aa = ApplyLumaRCAS(aa, fxaaLuma(aa), lN, lS, lW, lE, u_sharpen * aaProtect);
    }

    finalColor = vec4(aa, 1.0);
}
