#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"
#include "core/shaders/common/volumetric_raymarch.glsl"

// ============================================================================
// volumetric_qi_transfer_overlay.fs — Crisp Arcane Sigils, Flares & 3D Motes
// ============================================================================
// Renders the procedurally baked 512x512 crisp sigil/star/flare atlas in true
// 3D with linear scene-depth occlusion and bright-background optical contrast.
// ============================================================================

in vec4  v_color;
in float v_viewZ;

uniform sampler2D texture0;       // 512x512 procedural RGBA8 sigil/star/glow atlas
uniform sampler2D u_sceneTex;     // Pre-VFX scene snapshot or 80x45 background luma
uniform sampler2D u_depthTex;     // Linear view-axis scene depth (R32F)

uniform vec4 u_envParams;         // x: hasScene, y: sceneResX, z: sceneResY, w: hasDepth
uniform vec4 u_overlayParams;     // x: exposure, y: hdrBoost, z: brightCarrier, w: unused
uniform vec3 u_colSmoke;          // Dark ink carrier for bright-daylight readability

void main()
{
    vec4 tex = texture(texture0, fragTexCoord);
    float mask = tex.a * v_color.a;
    if (mask <= 0.004) discard;

    vec2 sceneRes = max(u_envParams.yz, vec2(1.0));
    vec2 sceneUV = gl_FragCoord.xy / sceneRes;

    // Exact linear scene depth occlusion with soft 0.14m contact feather
    float depthFade = 1.0;
    if (u_envParams.w > 0.5) {
        float sceneZ = textureLod(u_depthTex, sceneUV, 0.0).r;
        if (sceneZ > 0.06 && sceneZ < 450.0) {
            float dz = sceneZ - v_viewZ;
            if (dz <= -0.06) discard;
            depthFade = smoothstep(-0.06, 0.12, dz);
        }
    }

    float m = mask * depthFade;
    if (m <= 0.004) discard;

    float brightBg = 0.0;
    if (u_envParams.x > 0.5) {
        vec3 bg = min(textureLod(u_sceneTex, sceneUV, 0.0).rgb, vec3(4.0));
        brightBg = smoothstep(0.24, 0.85, vr_luma(bg));
    }

    float exposure = clamp(u_overlayParams.x, 0.2, 2.5);
    float hdrBoost = max(u_overlayParams.y, 0.5);

    // Rich dark chromatic backing on bright daylight/snow so arcane sigil lines & star glints stay razor sharp
    float carrierAlpha = clamp(m * mix(0.06, 0.72 * u_overlayParams.z, brightBg), 0.0, 0.85);
    vec3 bodyCol = mix(u_colSmoke * 0.65, v_color.rgb * 0.42, 0.55);

    vec3 emitRaw = v_color.rgb * (m * hdrBoost * exposure * mix(1.0, 1.15, brightBg));
    vec3 emitLin = vr_shapeEmissionHDR(emitRaw, 1.0, brightBg);

    finalColor = VFX_ResolvePremultiplied(bodyCol, 1.0, carrierAlpha, emitLin, 1.0, 1.0);
}
