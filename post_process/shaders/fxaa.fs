#version 330

// FXAA 3.11 Quality (3x3 neighborhood, edge-endpoint search, subpixel AA)
// with edge-protected Contrast-Adaptive Sharpening on tone-mapped LDR output.

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;
uniform vec2 u_texel;       // 1/width, 1/height of texture0
uniform float u_sharpen;    // Luma unsharp mask strength (0 = off)

float fxaaLuma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }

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
        if (u_sharpen > 0.001) {
            float cardAvg = (lN + lS + lW + lE) * 0.25;
            float casHeadroom = clamp(sqrt(min(lMin, 1.0 - lMax) / max(lMax, 1e-4)), 0.0, 1.0);
            float sharpDelta = clamp(lM - cardAvg, -0.025, 0.025) * (2.5 * u_sharpen * casHeadroom);
            finalColor = vec4(clamp(rgbM + sharpDelta, 0.0, 1.0), 1.0);
        } else {
            finalColor = vec4(rgbM, 1.0);
        }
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

    // Crisp FXAA 3.11 subpixel filter (0.35 cap): tames 1px isolated sparkles without
    // blurring interior surface textures across the frame (true edges still use full pixelOffset).
    float lAvg3x3 = (2.0 * (lNS + lWE) + lCornersN + lCornersS) * (1.0 / 12.0);
    float subpixA = clamp(abs(lAvg3x3 - lM) / max(range, 1e-4), 0.0, 1.0);
    float subpixB = (-2.0 * subpixA + 3.0) * subpixA * subpixA;
    float subpixOffset = subpixB * subpixB * 0.35;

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
    float gradScaled = 0.25 * max(grad1, grad2);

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

    // 5. Compute subpixel perpendicular blend offset from endpoint distance
    float dst1 = isHorz ? (uv.x - uv1.x) : (uv.y - uv1.y);
    float dst2 = isHorz ? (uv2.x - uv.x) : (uv2.y - uv.y);
    bool isDir1 = dst1 < dst2;
    float dstFinal = min(dst1, dst2);
    float edgeThickness = max(dst1 + dst2, 1e-6);

    bool isMltAvg = lM < lumaLocalAvg;
    bool correctVar = ((isDir1 ? lumaEnd1 : lumaEnd2) < 0.0) != isMltAvg;
    float pixelOffset = correctVar ? max(0.0, 0.5 - dstFinal / edgeThickness) : 0.0;
    float finalOffset = max(pixelOffset, subpixOffset);

    vec2 finalUv = uv;
    if (isHorz) finalUv.y += finalOffset * stepLen;
    else        finalUv.x += finalOffset * stepLen;

    vec3 aa = textureLod(texture0, finalUv, 0.0).rgb;

    // 6. Edge- and subpixel-protected CAS micro-sharpening: never re-sharpen
    // anti-aliased silhouette edges or thin subpixel tips.
    if (u_sharpen > 0.001) {
        float lMin3 = min(lMin, min(min(lNW, lNE), min(lSW, lSE)));
        float lMax3 = max(lMax, max(max(lNW, lNE), max(lSW, lSE)));
        float casHeadroom = clamp(sqrt(min(lMin3, 1.0 - lMax3) / max(lMax3, 1e-4)), 0.0, 1.0);
        float edgeSuppress = (1.0 - smoothstep(0.06, 0.22, range)) * (1.0 - clamp(finalOffset * 2.0, 0.0, 1.0));
        float sharpDelta = clamp(fxaaLuma(aa) - lAvg3x3, -0.025, 0.025) * (2.5 * u_sharpen * casHeadroom * edgeSuppress);
        aa = clamp(aa + sharpDelta, 0.0, 1.0);
    }

    finalColor = vec4(aa, 1.0);
}
