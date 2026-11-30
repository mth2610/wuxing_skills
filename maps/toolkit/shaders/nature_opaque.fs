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
    // Branchless lateral [-1..1] recovery across blade body and tapered tip
    float tipScale = clamp((1.0 - fragHeight) * 4.166667, 0.08, 1.0);
    float uNorm = clamp(fragTexCoord.x / tipScale, -1.0, 1.0);

    // Keep skyward Y component positive on curved back-faces so undersides stay softly sky-lit
    vec3 rawN = gl_FrontFacing
        ? fragNormal
        : vec3(-fragNormal.x, max(abs(fragNormal.y), 0.30), -fragNormal.z);
    vec3 baseNormal = rawN * inversesqrt(max(dot(rawN, rawN), 1e-8));

    float tipSoft = clamp(u_grassTipSoftening, 0.0, 1.0) * smoothstep(0.68, 1.0, fragHeight);
    vec3 albedo = fragColor.rgb * colDiffuse.rgb * (1.0 + tipSoft * 0.03);

    vec3 lit = GrassShade(albedo, fragPosition, baseNormal, fragHeight,
                          uNorm, v_lightSpace, v_staticLightSpace, v_macroPatch);

    // Dynamic Wind-Wave Glint & Sheen (skipped when windSheen == 0)
    float windSheen = fragColor.a;
    if (windSheen > 0.001) {
        float archMask = smoothstep(0.14, 0.46, fragHeight) * (1.0 - smoothstep(0.72, 0.95, fragHeight));
        lit = lit * (1.0 + windSheen * 0.08) + u_lightColor * (vec3(0.2544, 0.2496, 0.1968) * (windSheen * archMask));
    }

    // Hardware Early-Z preserved: far tufts taper to substrate in VS and thin stochastically in C/Compute.
    finalColor = vec4(lit, 1.0);
}