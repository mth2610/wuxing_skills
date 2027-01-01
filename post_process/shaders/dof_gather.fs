#version 330

// AAA Phase 7 — Physical Thin-Lens Golden-Angle Bokeh Depth of Field Gather.

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
uniform sampler2D u_linearDepthTex;
uniform vec2 u_texelSize;
uniform vec4 u_dofParams; // x=focusDist(m), y=focalLen(m), z=cocScale, w=maxBlurPx

out vec4 finalColor;

float ComputeCoC(float z) {
    float focus = u_dofParams.x;
    float fLen  = u_dofParams.y;
    float scale = u_dofParams.z;
    float coc = abs(z - focus) * fLen / max(z * max(focus - fLen, 0.05), 0.01);
    return clamp(coc * scale, 0.0, u_dofParams.w);
}

void main() {
    vec2 uv = fragTexCoord;
    vec4 centerCol = texture(texture0, uv);
    float centerZ  = texture(u_linearDepthTex, uv).r;
    float centerCoC = (centerZ > 0.05 && !isinf(centerZ)) ? ComputeCoC(centerZ) : 0.0;

    if (centerCoC < 0.35) {
        finalColor = centerCol;
        return;
    }

    vec3 accum = centerCol.rgb;
    float wSum = 1.0;
    // Golden-angle unit disk. Prefixes are rescaled to cover the same radius.
    const vec2 disk[16] = vec2[16](
        vec2(-0.184342220, 0.168872574),
        vec2(0.030909662, -0.352199649),
        vec2(0.263461755, 0.343639206),
        vec2(-0.492356743, -0.087090976),
        vec2(0.471673549, -0.300040102),
        vec2(-0.158974521, 0.591377292),
        vec2(-0.304861340, -0.586991962),
        vec2(0.664200458, 0.242564944),
        vec2(-0.693259168, 0.286167305),
        vec2(0.335079682, -0.716045813),
        vec2(0.248153069, 0.791151095),
        vec2(-0.749294886, -0.434231705),
        vec2(0.880363646, -0.193545475),
        vec2(-0.537984322, 0.765227332),
        vec2(-0.124429936, -0.960217262),
        vec2(0.764648993, 0.644446986));
    int taps = centerCoC <= 1.5 ? 4 : (centerCoC <= 3.5 ? 8 : 16);
    float scale = taps == 4 ? 2.0 : (taps == 8 ? 1.414213562 : 1.0);
    vec2 footprint = u_texelSize * (centerCoC * scale);
    vec2 edge = 0.5 * u_texelSize;
    for (int i = 0; i < 16; ++i) {
        if (i >= taps) break;
        vec2 suv = clamp(uv + disk[i] * footprint, edge, 1.0 - edge);
        float sz = textureLod(u_linearDepthTex, suv, 0.0).r;
        if (!(sz > 0.05) || isinf(sz)) continue;
        float sCoC = (sz < centerZ - 0.15) ? ComputeCoC(sz) : 0.0;
        // Prevent sharp foreground edges from leaking onto blurred background
        float bgWeight = (sz >= centerZ - 0.15) ? 1.0 : clamp(sCoC / max(centerCoC, 0.5), 0.0, 1.0);
        if (bgWeight <= 0.001) continue;
        vec3 col = textureLod(texture0, suv, 0.0).rgb;
        // Subtle bokeh highlight energy preservation
        float luma = dot(col, vec3(0.2126, 0.7152, 0.0722));
        float bokehW = bgWeight * (1.0 + smoothstep(1.2, 4.0, luma) * 0.45);
        accum += col * bokehW;
        wSum += bokehW;
    }

    finalColor = vec4(mix(centerCol.rgb, accum / wSum, smoothstep(0.35, 0.75, centerCoC)), centerCol.a);
}
