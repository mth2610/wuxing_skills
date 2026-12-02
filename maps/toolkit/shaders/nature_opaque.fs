#version 330
#include "core/shaders/common/vfx_lights.glsl"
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

    // Dynamic Wind-Wave Glint & Sheen (tapered before the tip to prevent subpixel sparkle)
    float windSheen = fragColor.a;
    if (windSheen > 0.001) {
        float archMask = smoothstep(0.14, 0.46, fragHeight) * (1.0 - smoothstep(0.68, 0.90, fragHeight));
        lit = lit * (1.0 + windSheen * 0.06 * archMask) + u_lightColor * (vec3(0.22, 0.215, 0.17) * (windSheen * archMask));
    }

    // Hardware Early-Z preserved: far tufts taper to substrate in VS and thin stochastically in C/Compute.
    finalColor = vec4(lit, 1.0);
}