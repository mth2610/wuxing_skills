#version 330
#include "maps/toolkit/shaders/nature_wind_impact.glsl"
#include "maps/toolkit/shaders/nature_wind_field.glsl"
#include "maps/toolkit/shaders/seismic_displacement.glsl"
#include "maps/toolkit/shaders/grass_blade_state.glsl"

in vec3 vertexPosition;

uniform mat4 mvp;
uniform vec3 u_worldOffset;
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

    // Keep shadow casters synchronized with seismic ground displacement
    float seismicDY = EvaluateSeismicHeight(local.xz + u_worldOffset.xz);
    if (abs(seismicDY) > 1e-5) {
        local.y += seismicDY;
    }

    fragTexCoord = bladeSurfaceUV;
    gl_Position = mvp * vec4(local, 1.0);
}
