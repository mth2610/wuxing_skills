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
    float centerCoC = (centerZ > 0.05) ? ComputeCoC(centerZ) : 0.0;

    if (centerCoC < 0.35) {
        finalColor = centerCol;
        return;
    }

    vec3 accum = centerCol.rgb;
    float wSum = 1.0;
    const int TAPS = 16;
    const float GOLDEN_ANGLE = 2.39996323;

    for (int i = 1; i <= TAPS; ++i) {
        float r = sqrt(float(i) / float(TAPS)) * centerCoC;
        float a = float(i) * GOLDEN_ANGLE;
        vec2 off = vec2(cos(a), sin(a)) * r * u_texelSize;
        vec2 suv = clamp(uv + off, vec2(0.001), vec2(0.999));

        float sz = texture(u_linearDepthTex, suv).r;
        float sCoC = (sz > 0.05) ? ComputeCoC(sz) : 0.0;
        // Prevent sharp foreground edges from leaking onto blurred background
        float bgWeight = (sz >= centerZ - 0.15) ? 1.0 : clamp(sCoC / max(centerCoC, 0.5), 0.0, 1.0);
        vec3 col = texture(texture0, suv).rgb;
        // Subtle bokeh highlight energy preservation
        float luma = dot(col, vec3(0.2126, 0.7152, 0.0722));
        float bokehW = bgWeight * (1.0 + smoothstep(1.2, 4.0, luma) * 0.45);
        accum += col * bokehW;
        wSum += bokehW;
    }

    finalColor = vec4(accum / max(wSum, 1e-4), centerCol.a);
}
