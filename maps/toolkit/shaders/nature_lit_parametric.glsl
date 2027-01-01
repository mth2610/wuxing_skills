#include "maps/toolkit/shaders/nature_wind_impact.glsl"
#include "maps/toolkit/shaders/nature_wind_field.glsl"
#include "maps/toolkit/shaders/grass_blade_state.glsl"
#include "maps/toolkit/shaders/seismic_displacement.glsl"

in vec3 vertexPosition;

uniform mat4 mvp;
uniform vec3 u_worldOffset;
uniform mat4 u_lightVP;
uniform mat4 u_staticLightVP;
uniform vec4 u_meadowShadowFade;
uniform float u_time;
uniform float u_windStrength;
uniform vec3 u_viewPos;
uniform sampler2D u_interactionMap;
uniform vec2 u_interactionCenter;
uniform float u_interactionWorldSize;
uniform float u_interactionMaxBend;
uniform int u_interactionEnabled;

out vec3 fragPosition;
out vec3 fragNormal;
out vec4 fragColor; // .rgb = blade color, .a = dynamic wind sheen factor
out float fragHeight;
out vec2 fragTexCoord;
out vec4 v_lightSpace;
out vec4 v_staticLightSpace;
out float v_macroPatch;
out float v_fadeAlpha;

#define NATURE_VISIBLE_TUFT_LOD
#include "maps/toolkit/shaders/meadow_palette.glsl"
#include "maps/toolkit/shaders/meadow_wave.glsl"
#include "maps/toolkit/shaders/nature_parametric.glsl"
#include "maps/toolkit/shaders/meadow_bend.glsl"

void EmitCulledBlade(void)
{
    fragPosition = vec3(0.0);
    fragNormal = vec3(0.0, 1.0, 0.0);
    fragColor = vec4(0.0);
    fragHeight = 0.0;
    fragTexCoord = vec2(0.0);
    v_lightSpace = vec4(0.0, 0.0, 0.0, -1.0);
    v_staticLightSpace = vec4(0.0, 0.0, 0.0, -1.0);
    v_macroPatch = 0.0;
    v_fadeAlpha = 0.0;
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
}

void main()
{
    if (!NatureTuftUsesCurrentLod()) {
        EmitCulledBlade();
        return;
    }

    vec3 bladePosition, bladeNormal;
    vec4 bladeColor;
    vec2 bladeWindUV, bladeSurfaceUV;
    NatureEvaluateBlade(bladePosition, bladeNormal, bladeColor, bladeWindUV, bladeSurfaceUV);

    // Early clip if perimeter fade collapsed the blade completely
    if (bladeColor.a <= 0.0) {
        EmitCulledBlade();
        return;
    }

    vec3 rootLocal = s_cachedClumpTexel.xyz;
    vec3 rootWorld = rootLocal + u_worldOffset;
    vec3 local = bladePosition;
    vec3 world = local + u_worldOffset;
    float h = bladeWindUV.y;
    vec3 bentNormal = bladeNormal;
    float windSheen = 0.0;

    // Skip all wind & state deformation evaluations for stationary root vertices (h == 0)
    if (h > 0.0001) {
        vec3 spineCenter = local - s_cachedSide * (s_cachedHalfWidth * vertexPosition.x);

        vec2 windBend;
        float dispLen, maxAllowedBend, waveShimmer;
        MeadowBend(spineCenter, rootLocal, rootWorld, bladeWindUV, windBend, dispLen, maxAllowedBend, waveShimmer);
        if (vertexPosition.x != 0.0 && u_geometryLod == 0 && dispLen > 0.025) {
            // 3D Gram-Schmidt ribbon orthogonalization only on actively bending hero near blades.
            float dMaskDh = 0.42 + 1.16 * h;
            vec3 rawBentTan = s_cachedTangent + vec3(windBend.x * dMaskDh, -dispLen * 0.40, windBend.y * dMaskDh);
            vec3 bentTangent = rawBentTan * inversesqrt(max(dot(rawBentTan, rawBentTan), 1e-8));
            vec3 bentSide = s_cachedSide - bentTangent * dot(s_cachedSide, bentTangent);
            float bsLenSq = dot(bentSide, bentSide);
            bentSide = (bsLenSq > 1e-5) ? (bentSide * inversesqrt(bsLenSq)) : s_cachedSide;
            vec3 toCamBend = (spineCenter + u_worldOffset) - u_viewPos;
            vec3 viewSideBend = cross(bentTangent, toCamBend);
            float vsbLenSq = dot(viewSideBend, viewSideBend);
            if (vsbLenSq > 1e-5) {
                viewSideBend *= inversesqrt(vsbLenSq);
                if (dot(bentSide, viewSideBend) < 0.0) viewSideBend = -viewSideBend;
                vec3 bentN = cross(bentSide, bentTangent);
                vec3 vDir = toCamBend * inversesqrt(max(dot(toCamBend, toCamBend), 1e-6));
                float edgeOnBend = 1.0 - abs(dot(bentN, vDir));
                float bendAssist = edgeOnBend * edgeOnBend * mix(0.26, 0.56, smoothstep(0.35, 0.92, h));
                vec3 adjSide = mix(bentSide, viewSideBend, bendAssist);
                bentSide = adjSide * inversesqrt(max(dot(adjSide, adjSide), 1e-8));
            }
            local = spineCenter + bentSide * (s_cachedHalfWidth * vertexPosition.x);
        } else {
            local = spineCenter + s_cachedSide * (s_cachedHalfWidth * vertexPosition.x);
        }
        world = local + u_worldOffset;

        bentNormal.xz += windBend * (0.95 * h);
        bentNormal.y  += dispLen * 0.45;

        // Combine asymmetric LUT grazing crest shimmer with local wind deflection energy.
        // Taper extreme tip so sweeping gusts form velvety canopy waves, not subpixel tip sparkles.
        float archSheenMask = smoothstep(0.14, 0.48, h) * (1.0 - smoothstep(0.74, 0.96, h) * 0.55);
        float rootMaskEst = max(h * (0.42 + 0.58 * h), 0.05);
        float gustNorm = clamp(dispLen / max(maxAllowedBend * rootMaskEst, 0.001), 0.0, 1.0);
        windSheen = (waveShimmer * 0.92 + smoothstep(0.10, 0.68, gustNorm) * 0.18) * archSheenMask;
    }

    // Physical seismic ground wave displacement: only perturb normal when wave is active
    vec2 seismicSlope = vec2(0.0);
    float seismicDY = EvaluateSeismicDisplacement(world.xz, seismicSlope);
    if (abs(seismicDY) > 1e-5 || dot(seismicSlope, seismicSlope) > 1e-8) {
        local.y += seismicDY;
        world.y += seismicDY;
        bentNormal = PerturbNormalWithSeismicWave(bentNormal, seismicSlope);
    }

    fragPosition = world;
    vec3 normDir = bentNormal * inversesqrt(max(dot(bentNormal, bentNormal), 1e-8));
    // Smooth canopy normal cohesion starting from 14m prevents midground cross-hatch specular bands
    // and locks far blades onto the terrain's exact lighting gradient before perimeter fade-out.
    float farBlend = clamp((s_cachedDistToCam - 14.0) * (1.0 / 22.0), 0.0, 0.78);
    // Near grass already has a normalized normal; the second normalization
    // and canopy shimmer only contribute when the far blend is nonzero.
    fragNormal = normDir;
    float canopyWave = 1.0;
    if (farBlend > 0.0 || dot(bentNormal, bentNormal) < 1e-8) {
        vec3 mixedNorm = mix(normDir, vec3(0.0, 1.0, 0.0), farBlend);
        fragNormal = mixedNorm * inversesqrt(max(dot(mixedNorm, mixedNorm), 1e-8));
        canopyWave += farBlend * 0.045 * sin(world.x * 0.15 + world.z * 0.11 - u_time * 1.8);
    }
    vec2 macroTrig = sin(vec2(
        rootWorld.x * 0.082 + rootWorld.z * 0.054,
        rootWorld.z * 0.110 - rootWorld.x * 0.048 + 2.7707963));
    fragColor = vec4(bladeColor.rgb * canopyWave, windSheen);
    fragHeight = h;
    fragTexCoord = bladeSurfaceUV;

    // Receiver shading uses Euclidean distance from camera OR active shadow focus.
    // Match FoliageShadowVisibility's 32m cutoff (+1m guard) so zoomed-out views keep
    // tree/building shadows on grass while low-angle horizon views skip distant foliage.
    vec3 shadowViewDelta = world - u_viewPos;
    bool inShadowRange = dot(shadowViewDelta, shadowViewDelta) <= 33.0 * 33.0;
    if (!inShadowRange && u_meadowShadowFade.w > 0.001) {
        vec2 focusDelta = world.xz - u_meadowShadowFade.xy;
        inShadowRange = dot(focusDelta, focusDelta) <= 33.0 * 33.0;
    }
    if (inShadowRange) {
        vec4 world4 = vec4(world, 1.0);
        v_lightSpace = u_lightVP * world4;
        v_staticLightSpace = u_staticLightVP * world4;
    } else {
        v_lightSpace = vec4(0.0, 0.0, 0.0, -1.0);
        v_staticLightSpace = vec4(0.0, 0.0, 0.0, -1.0);
    }

    v_macroPatch = macroTrig.x * 0.55 + macroTrig.y * 0.45;
    v_fadeAlpha = float(u_geometryLod) * 4.0 + float(s_cachedGrassTier);
    gl_Position = mvp * vec4(local, 1.0);
}
