#include "maps/toolkit/shaders/nature_wind_impact.glsl"
#include "maps/toolkit/shaders/nature_wind_field.glsl"
#include "maps/toolkit/shaders/grass_blade_state.glsl"
#include "maps/toolkit/shaders/seismic_displacement.glsl"

in vec3 vertexPosition;

uniform mat4 mvp;
uniform vec3 u_worldOffset;
uniform mat4 u_currViewProjNoJitter;
uniform mat4 u_prevViewProjNoJitter;
uniform float u_time;
uniform float u_prevTime;
uniform float u_windStrength;
uniform vec3 u_viewPos;
uniform sampler2D u_interactionMap;
uniform vec2 u_interactionCenter;
uniform float u_interactionWorldSize;
uniform float u_interactionMaxBend;
uniform int u_interactionEnabled;
uniform sampler2D u_prevInteractionMap;
uniform vec2 u_prevInteractionCenter;
uniform int u_prevInteractionEnabled;

out vec4 v_currClip;
out vec4 v_prevClip;
out float v_reactive;

#define NATURE_VISIBLE_TUFT_LOD
#define NATURE_BLADE_VELOCITY_ONLY
#include "maps/toolkit/shaders/meadow_palette.glsl"
#include "maps/toolkit/shaders/meadow_wave.glsl"
#include "maps/toolkit/shaders/nature_parametric.glsl"
#include "maps/toolkit/shaders/meadow_bend.glsl"

vec3 ExpandRibbonForBend(vec3 spineCenter, vec2 windBend, float dispLen, float h)
{
    // Ribbon tips are at the center of the spine for both motion samples.
    if (vertexPosition.x == 0.0) return spineCenter;
    if (u_geometryLod == 0 && dispLen > 0.025) {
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
        return spineCenter + bentSide * (s_cachedHalfWidth * vertexPosition.x);
    }
    return spineCenter + s_cachedSide * (s_cachedHalfWidth * vertexPosition.x);
}

void main()
{
    if (!NatureTuftUsesCurrentLod()) {
        v_currClip = vec4(0.0, 0.0, 0.0, 1.0);
        v_prevClip = vec4(0.0, 0.0, 0.0, 1.0);
        v_reactive = 0.0;
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    vec3 bladePosition, bladeNormal;
    vec4 bladeColor;
    vec2 bladeWindUV, bladeSurfaceUV;
    NatureEvaluateBlade(bladePosition, bladeNormal, bladeColor, bladeWindUV, bladeSurfaceUV);
    if (bladeColor.a <= 0.0) {
        v_currClip = vec4(0.0, 0.0, 0.0, 1.0);
        v_prevClip = vec4(0.0, 0.0, 0.0, 1.0);
        v_reactive = 0.0;
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    vec3 rootLocal = s_cachedClumpTexel.xyz;
    vec3 rootWorld = rootLocal + u_worldOffset;
    vec3 currLocal = bladePosition;
    vec3 prevLocal = bladePosition;
    float h = bladeWindUV.y;

    if (h > 0.0001) {
        vec3 baseSpine = bladePosition - s_cachedSide * (s_cachedHalfWidth * vertexPosition.x);

        vec3 currSpine = baseSpine;
        vec2 currBend;
        float currDisp, currMax, currShim;
        MeadowBendAt(currSpine, rootLocal, rootWorld, bladeWindUV,
                     u_time, u_interactionMap, u_interactionCenter, u_interactionEnabled,
                     currBend, currDisp, currMax, currShim);
        currLocal = ExpandRibbonForBend(currSpine, currBend, currDisp, h);

        vec3 prevSpine = baseSpine;
        vec2 prevBend;
        float prevDisp, prevMax, prevShim;
        MeadowBendAt(prevSpine, rootLocal, rootWorld, bladeWindUV,
                     u_prevTime, u_prevInteractionMap, u_prevInteractionCenter, u_prevInteractionEnabled,
                     prevBend, prevDisp, prevMax, prevShim);
        // Frame-to-frame ribbon cross-section twist is sub-millimeter; reuse curr ribbon offset
        // to eliminate a second Gram-Schmidt + camera-assist orthonormalization per vertex.
        prevLocal = prevSpine + (currLocal - currSpine);
    }

    vec3 currWorld = currLocal + u_worldOffset;
    vec3 prevWorld = prevLocal + u_worldOffset;

    float seismicDY = EvaluateSeismicHeight(currWorld.xz);
    if (abs(seismicDY) > 1e-5) {
        currLocal.y += seismicDY;
        currWorld.y += seismicDY;
        prevWorld.y += seismicDY;
    }

    v_currClip = u_currViewProjNoJitter * vec4(currWorld, 1.0);
    v_prevClip = u_prevViewProjNoJitter * vec4(prevWorld, 1.0);
    // Stationary roots produce reactive=0 and zero motion when camera is static; swaying tips
    // carry exact screen-space motion plus a mild reactive hint for TAA disocclusion stability.
    v_reactive = clamp(length(currWorld - prevWorld) * 16.0, 0.0, 0.55);

    vec4 clipPos = mvp * vec4(currLocal, 1.0);
    clipPos.z -= 2.5e-5 * clipPos.w;
    gl_Position = clipPos;
}
