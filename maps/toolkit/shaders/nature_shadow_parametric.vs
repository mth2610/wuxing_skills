#version 330
#include "maps/toolkit/shaders/nature_wind_impact.glsl"
#include "maps/toolkit/shaders/nature_wind_field.glsl"
#include "maps/toolkit/shaders/seismic_displacement.glsl"
#include "maps/toolkit/shaders/grass_blade_state.glsl"

in vec3 vertexPosition;

uniform mat4 mvp;
uniform vec3 u_worldOffset;
uniform vec4 u_shadowFade; // (focusX, focusZ, fadeStart, fadeEnd); fadeEnd <= 0 disables fade
uniform float u_time;
uniform float u_windStrength;
uniform sampler2D u_interactionMap;
uniform vec2 u_interactionCenter;
uniform float u_interactionWorldSize;
uniform float u_interactionMaxBend;
uniform int u_interactionEnabled;

out vec2 fragTexCoord;

#define NATURE_BLADE_POSITION_ONLY
#include "maps/toolkit/shaders/nature_parametric.glsl"
#include "maps/toolkit/shaders/meadow_bend.glsl"

void main()
{
    float shadowScale = 1.0;
    if (u_shadowFade.w > 0.0) {
        // Early 1-fetch radial fade & secondary-blade culling BEFORE reading Bezier
        // control points or evaluating wind/seismic deformation.
        int localBlade = int(floor(vertexPosition.z));
        int blade0 = NatureBladeId(0);
        int columns = NatureBladeColumns();
        vec4 clump = texelFetch(u_bladeParameters,
            ivec2((blade0 & 255) * columns + columns - 1, blade0 >> 8), 0);
        s_cachedClumpTexel = clump;
        s_hasCachedClumpTexel = true;

        vec2 fadeDelta = (clump.xyz + u_worldOffset).xz - u_shadowFade.xy;
        float distFocus = sqrt(dot(fadeDelta, fadeDelta));
        float fStart = u_shadowFade.z;
        float fEnd = u_shadowFade.w;
        if (localBlade > 0) {
            fStart *= 0.82;
            fEnd = mix(u_shadowFade.z, u_shadowFade.w, 0.45);
        }
        shadowScale = 1.0 - smoothstep(fStart, fEnd, distFocus);
        if (shadowScale <= 0.04) {
            fragTexCoord = vec2(0.0);
            gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
            return;
        }
    }

    vec3 bladePosition, bladeNormal;
    vec4 bladeColor;
    vec2 bladeWindUV, bladeSurfaceUV;
    NatureEvaluateBlade(bladePosition, bladeNormal, bladeColor, bladeWindUV, bladeSurfaceUV);

    vec3 rootLocal = s_cachedClumpTexel.xyz;
    vec3 rootWorld = rootLocal + u_worldOffset;
    vec3 local = bladePosition;
    float h = bladeWindUV.y;

    // Skip wind & interaction lookups for stationary root vertices (h == 0)
    if (h > 0.0001) {
        vec3 spineCenter = local - s_cachedSide * (s_cachedHalfWidth * vertexPosition.x);
        vec2 windBend;
        float dispLen, maxAllowedBend;
        MeadowBend(spineCenter, rootLocal, rootWorld, bladeWindUV, windBend, dispLen, maxAllowedBend);
        local = spineCenter + s_cachedSide * (s_cachedHalfWidth * vertexPosition.x);
    }

    if (shadowScale < 0.999) {
        local = mix(rootLocal, local, shadowScale);
    }

    // Keep shadow casters synchronized with seismic ground displacement
    float seismicDY = EvaluateSeismicHeight(local.xz + u_worldOffset.xz);
    if (abs(seismicDY) > 1e-5) {
        local.y += seismicDY;
    }

    fragTexCoord = bladeSurfaceUV;
    gl_Position = mvp * vec4(local, 1.0);
}
