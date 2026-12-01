#version 330
#include "maps/toolkit/shaders/nature_wind_impact.glsl"
#include "maps/toolkit/shaders/nature_wind_field.glsl"
#include "maps/toolkit/shaders/seismic_displacement.glsl"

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
        float rootMask = h * (0.42 + 0.58 * h);
        float maxAllowedBend = max(u_interactionMaxBend * u_natureWindResponse.w, 0.001);

        vec2 windBend = NatureVegetationWindBend(
            rootWorld, bladeWindUV, u_time, u_windStrength, maxAllowedBend);
        windBend += NatureDominantWindImpact(rootWorld) * u_natureWindResponse.w;

        if (u_interactionEnabled != 0 && u_interactionWorldSize > 0.0001) {
            vec2 uvOffset = (rootWorld.xz - u_interactionCenter) / u_interactionWorldSize;
            float maxAxis = max(abs(uvOffset.x), abs(uvOffset.y));
            if (maxAxis < 0.5) {
                vec2 interactionUV = uvOffset + 0.5;
                vec3 sampleValue = textureLod(u_interactionMap, interactionUV, 0.0).rgb;
                vec2 pushDirection = sampleValue.rg * 2.0 - 1.0;
                float edgeFeather = clamp((0.50 - maxAxis) * 12.5, 0.0, 1.0);
                edgeFeather *= edgeFeather * (3.0 - 2.0 * edgeFeather);
                windBend += pushDirection * (sampleValue.b * edgeFeather * maxAllowedBend);
            }
        }

        float rawBendSq = dot(windBend, windBend);
        float rawBendLen = 0.0;
        if (rawBendSq > maxAllowedBend * maxAllowedBend) {
            // Clamp using squared length; no sqrt + separate division.
            windBend *= maxAllowedBend * inversesqrt(rawBendSq);
            rawBendLen = maxAllowedBend;
        } else if (rawBendSq > 1e-10) {
            rawBendLen = sqrt(rawBendSq);
        }

        float dispLen = rawBendLen * rootMask;
        local.xz += windBend * rootMask;
        local.y  -= dispLen * 0.18 * h;
    }

    // Keep shadow casters synchronized with seismic ground displacement
    float seismicDY = EvaluateSeismicHeight(local.xz + u_worldOffset.xz);
    if (abs(seismicDY) > 1e-5) {
        local.y += seismicDY;
    }

    fragTexCoord = bladeSurfaceUV;
    gl_Position = mvp * vec4(local, 1.0);
}
