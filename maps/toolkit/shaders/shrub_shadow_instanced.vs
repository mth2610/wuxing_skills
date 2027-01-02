#version 330
#include "maps/toolkit/shaders/nature_wind_impact.glsl"
#include "maps/toolkit/shaders/nature_wind_field.glsl"
#include "maps/toolkit/shaders/seismic_displacement.glsl"

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec4 vertexColor;

uniform mat4 mvp;
uniform vec3 u_worldOffset;
uniform float u_time;
uniform float u_windStrength;
uniform sampler2D u_interactionMap;
uniform vec2 u_interactionCenter;
uniform float u_interactionWorldSize;
uniform float u_interactionMaxBend;
uniform int u_interactionEnabled;
uniform sampler2D u_shrubInstanceTex;
uniform int u_instanceBaseOffset;

out vec2 fragTexCoord;

vec4 FetchShrubTexel(int texelIdx)
{
    return texelFetch(u_shrubInstanceTex, ivec2(texelIdx & 511, texelIdx >> 9), 0);
}

void main()
{
    int base = (gl_InstanceID + u_instanceBaseOffset) * 2;
    vec4 t0 = FetchShrubTexel(base);
    vec4 t1 = FetchShrubTexel(base + 1);

    vec3 instPos = t0.xyz + u_worldOffset;
    float rotRad = t0.w;
    float scaleXZ = t1.x;
    float scaleY = t1.y;

    float packedState = max(t1.z, 0.0);
    uint stateInt = uint(floor(packedState));
    float scorch = float((stateInt >> 8u) & 15u) * (1.0 / 15.0);
    float phase  = fract(packedState);

    float c = cos(rotRad);
    float s = sin(rotRad);
    vec3 lp = vec3(vertexPosition.x * scaleXZ, vertexPosition.y * scaleY, vertexPosition.z * scaleXZ);
    vec3 world = vec3(
        instPos.x + lp.x * c + lp.z * s,
        instPos.y + lp.y,
        instPos.z - lp.x * s + lp.z * c
    );

    float compliance = vertexColor.a;
    if (compliance > 0.001) {
        float hNorm = clamp(vertexTexCoord.x, 0.0, 1.0);
        float maxAllowedBend = min(max(u_interactionMaxBend * 0.72, 0.04), max(scaleY * 0.45, 0.18));
        vec2 windBend = NatureVegetationWindBend(
            instPos, vec2(phase, hNorm), u_time, u_windStrength * compliance * (1.0 - scorch * 0.5), maxAllowedBend);
        windBend += NatureDominantWindImpact(instPos) * (0.75 * compliance);

        if (u_interactionEnabled != 0 && u_interactionWorldSize > 0.0001) {
            vec2 uvOffset = (instPos.xz - u_interactionCenter) / u_interactionWorldSize;
            float maxAxis = max(abs(uvOffset.x), abs(uvOffset.y));
            if (maxAxis < 0.5) {
                vec2 interactionUV = uvOffset + 0.5;
                vec3 sampleValue = textureLod(u_interactionMap, interactionUV, 0.0).rgb;
                vec2 pushDirection = sampleValue.rg * 2.0 - 1.0;
                float edgeFeather = clamp((0.50 - maxAxis) * 12.5, 0.0, 1.0);
                edgeFeather *= edgeFeather * (3.0 - 2.0 * edgeFeather);
                windBend += pushDirection * (sampleValue.b * edgeFeather * maxAllowedBend * compliance);
            }
        }

        float bendSq = dot(windBend, windBend);
        if (bendSq > maxAllowedBend * maxAllowedBend) {
            windBend *= maxAllowedBend * inversesqrt(bendSq);
            bendSq = maxAllowedBend * maxAllowedBend;
        }

        float flutter = sin(mod(u_time * 4.5, 6283.185307) + phase * 6.2831853 + lp.x * 3.1 + lp.z * 2.7) *
                        (0.014 * min(u_windStrength, 0.25) + 0.004) * compliance;
        float bendFactor = hNorm * (0.35 + 0.65 * hNorm);
        world.xz += windBend * bendFactor + vec2(flutter, flutter * 0.7);
        world.y  -= bendSq * (0.14 * bendFactor);
    }

    // Shrubs translate rigidly at their root; no slope is needed for depth.
    world.y += EvaluateSeismicHeight(instPos.xz);

    fragTexCoord = vertexTexCoord;
    gl_Position = mvp * vec4(world, 1.0);
}
