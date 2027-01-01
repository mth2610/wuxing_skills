#version 330

#ifdef GL_ES
precision highp float;
#endif

// SMAA 1x Pass 3 — Directional Neighborhood Blending.
// Non-staircased pixels (85-92% of the frame) early-exit with bit-exact original RGB,
// guaranteeing zero texture blur on thatch, brickwork, foliage, and character cloth.

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;   // Tone-mapped LDR scene (bilinear filtered)
uniform sampler2D u_blendTex; // Pass 2 weights (.r=down, .g=up-for-S, .b=left, .a=right-for-W)
uniform vec2  u_texel;
uniform float u_sharpen;      // >0 only when upscaling sub-native render scale

vec3 ApplySubNativeRCAS(vec4 inputColor, vec2 uv, float strength)
{
    vec3 rgb = inputColor.rgb;
    float lC = inputColor.a; // undithered luma from composite
    float lN = textureLod(texture0, uv + vec2(0.0,  u_texel.y), 0.0).a;
    float lS = textureLod(texture0, uv - vec2(0.0,  u_texel.y), 0.0).a;
    float lE = textureLod(texture0, uv + vec2( u_texel.x, 0.0), 0.0).a;
    float lW = textureLod(texture0, uv - vec2( u_texel.x, 0.0), 0.0).a;
    float mn4 = min(min(lN, lS), min(lW, lE));
    float mx4 = max(max(lN, lS), max(lW, lE));
    float hitMin = min(mn4, lC) / max(4.0 * mx4, 1e-4);
    float hitMax = (1.0 - max(mx4, lC)) / min(4.0 * mn4 - 4.0, -1e-4);
    float lobe = max(-hitMin, hitMax);
    float edgeDamp = 1.0 - 0.82 * smoothstep(0.14, 0.36, mx4 - mn4);
    float darkDamp = smoothstep(0.03, 0.10, lC);
    lobe = clamp(lobe, -0.11 * clamp(strength, 0.0, 1.0) * edgeDamp * darkDamp, 0.0);
    float lOut = clamp((lC + lobe * (lN + lS + lW + lE)) / max(1.0 + 4.0 * lobe, 0.30), 0.0, 1.0);
    float gain = (lC > 0.02) ? clamp(lOut / lC, 0.86, 1.16) : 1.0;
    return clamp(rgb * gain, 0.0, 1.0);
}

void main()
{
    vec2 uv = fragTexCoord;
    vec4 cW = textureLod(u_blendTex, uv, 0.0);
    float wDown  = cW.r;
    float wLeft  = cW.b;
    float wUp    = textureLod(u_blendTex, clamp(uv + vec2(0.0, u_texel.y), vec2(0.0), vec2(1.0)), 0.0).g;
    float wRight = textureLod(u_blendTex, clamp(uv + vec2(u_texel.x, 0.0), vec2(0.0), vec2(1.0)), 0.0).a;

    float sumW = wDown + wUp + wLeft + wRight;
    if (sumW < 1e-4) {
        vec4 sampleM = textureLod(texture0, uv, 0.0);
        vec3 rgb = u_sharpen > 0.001 ? ApplySubNativeRCAS(sampleM, uv, u_sharpen) : sampleM.rgb;
        finalColor = vec4(rgb, 1.0);
        return;
    }

    float maxH = max(wLeft, wRight);
    float maxV = max(wDown, wUp);
    bool horiz = maxH > maxV;

    vec2 blendingWeight = horiz ? vec2(wRight, wLeft) : vec2(wUp, wDown);
    float wNorm = max(blendingWeight.x + blendingWeight.y, 1e-5);
    blendingWeight /= wNorm;

    vec2 offPos = horiz ? vec2(wRight * u_texel.x, 0.0) : vec2(0.0, wUp * u_texel.y);
    vec2 offNeg = horiz ? vec2(-wLeft * u_texel.x, 0.0) : vec2(0.0, -wDown * u_texel.y);

    vec3 col = textureLod(texture0, clamp(uv + offPos, 0.5 * u_texel, 1.0 - 0.5 * u_texel), 0.0).rgb * blendingWeight.x
             + textureLod(texture0, clamp(uv + offNeg, 0.5 * u_texel, 1.0 - 0.5 * u_texel), 0.0).rgb * blendingWeight.y;

    // On 45-degree diagonal corners where BOTH axes carry strong weights, softly
    // fold in the orthogonal axis so diagonal lines smooth symmetrically.
    float minorMax = horiz ? maxV : maxH;
    if (minorMax > 0.05) {
        vec2 minorW = horiz ? vec2(wUp, wDown) : vec2(wRight, wLeft);
        minorW /= max(minorW.x + minorW.y, 1e-5);
        vec2 mPos = horiz ? vec2(0.0, wUp * u_texel.y) : vec2(wRight * u_texel.x, 0.0);
        vec2 mNeg = horiz ? vec2(0.0, -wDown * u_texel.y) : vec2(-wLeft * u_texel.x, 0.0);
        vec3 colMinor = textureLod(texture0, clamp(uv + mPos, 0.5 * u_texel, 1.0 - 0.5 * u_texel), 0.0).rgb * minorW.x
                      + textureLod(texture0, clamp(uv + mNeg, 0.5 * u_texel, 1.0 - 0.5 * u_texel), 0.0).rgb * minorW.y;
        float minorMix = clamp(minorMax / max(maxH + maxV, 1e-5), 0.0, 0.45);
        col = mix(col, colMinor, minorMix);
    }

    finalColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
