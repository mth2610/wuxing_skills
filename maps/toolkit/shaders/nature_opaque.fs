#version 330
#ifndef NATURE_NO_VFX_LIGHTS
#include "core/shaders/common/vfx_lights.glsl"
#endif
#include "maps/toolkit/shaders/map_shadow.glsl"
#include "maps/toolkit/shaders/nature_surface.glsl"

in vec3 fragPosition;
in vec3 fragNormal;
in vec4 fragColor; // .rgb = blade color, .a = windSheen
in float fragHeight;
in vec2 fragTexCoord;
in vec4 v_lightSpace;
in vec4 v_staticLightSpace;
in float v_macroPatch;
in float v_fadeAlpha;

uniform float u_grassTipSoftening;

out vec4 finalColor;

void main()
{
    // Lateral blade coordinate is already normalized to [-1..1] across both body and tip.
    float uNorm = clamp(fragTexCoord.x, -1.0, 1.0);

    // Keep skyward Y component positive on curved back-faces so undersides stay softly sky-lit
    vec3 rawN = gl_FrontFacing
        ? fragNormal
        : vec3(-fragNormal.x, max(abs(fragNormal.y), 0.30), -fragNormal.z);
    vec3 baseNormal = rawN * inversesqrt(max(dot(rawN, rawN), 1e-8));

    // Gently soften subpixel tip contrast rather than brightening the narrow tip pixel.
    float tipSoft = clamp(u_grassTipSoftening, 0.0, 1.0) * smoothstep(0.72, 1.0, fragHeight);
    vec3 albedo = fragColor.rgb * colDiffuse.rgb * (1.0 - tipSoft * 0.05);

    vec3 lit = GrassShade(albedo, fragPosition, baseNormal, fragHeight,
                          uNorm, v_lightSpace, v_staticLightSpace, v_macroPatch);

    // Rolling Wind-Wave Crest Shimmer (Bach-Lau-Song.html asymmetric crest light + cool jade trough dip,
    // strictly zero when wind is calm and gated by lit luminance so shadows never glow).
    float windSheen = fragColor.a;
#ifdef NATURE_NO_DEBUG
    if (abs(windSheen) > 0.001) {
#else
    if (abs(windSheen) > 0.001 && (u_gfxDebugView == 0 || u_gfxDebugView == 16 || u_gfxDebugView == 17) && (u_gfxDebugFlags & 2) == 0) {
#endif
        float sunGate = smoothstep(0.04, 0.22, dot(lit, vec3(0.25, 0.60, 0.15)));
        if (windSheen > 0.0) {
            float waveCrest = windSheen * (0.62 + 0.38 * min(windSheen, 1.0)) * sunGate;
            lit = lit * (1.0 + waveCrest * 0.26)
                + u_lightColor * (vec3(0.28, 0.33, 0.16) * (waveCrest * 0.36));
        } else {
            float trough = min(-windSheen, 0.35) * sunGate;
            lit *= mix(vec3(1.0), vec3(0.76, 0.90, 0.94), trough * 1.15);
        }
    }

#ifndef NATURE_NO_DEBUG
    if (u_gfxDebugView == 8) {
        int lod = int(floor(v_fadeAlpha + 0.5)) >> 2;
        lit = (lod == 0) ? vec3(0.15, 0.85, 0.25) : ((lod == 1) ? vec3(0.95, 0.82, 0.15) : vec3(0.92, 0.20, 0.18));
    } else if (u_gfxDebugView == 10) {
        int tier = int(floor(v_fadeAlpha + 0.5)) & 3;
        vec3 tierCol = (tier == 1) ? vec3(0.18, 0.78, 0.92)
                     : ((tier == 2) ? vec3(0.24, 0.82, 0.30)
                     : ((tier == 3) ? vec3(0.96, 0.56, 0.14) : vec3(0.70)));
        lit = tierCol * (0.78 + 0.22 * clamp(v_macroPatch * 0.5 + 0.5, 0.0, 1.0));
    }
#endif

    // Hardware Early-Z preserved: far tufts taper to substrate in VS and thin stochastically in C/Compute.
    finalColor = vec4(lit, 1.0);
}