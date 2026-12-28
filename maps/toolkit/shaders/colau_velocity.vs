#version 330
#include "maps/toolkit/shaders/nature_wind_impact.glsl"
#include "maps/toolkit/shaders/nature_wind_field.glsl"

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexTangent;
in vec2 vertexTexCoord2;

uniform mat4 mvp;
uniform vec3 u_worldOffset;
uniform mat4 u_currViewProjNoJitter;
uniform mat4 u_prevViewProjNoJitter;
uniform float u_time;
uniform float u_prevTime;
uniform float u_windStrength;
uniform vec3 u_viewPos;

#include "maps/toolkit/shaders/colau_wind.glsl"

uniform sampler2D u_prevInteractionMap;
uniform vec2 u_prevInteractionCenter;
uniform int u_prevInteractionEnabled;
uniform sampler2D u_coLauInstances;
uniform int u_lodStride;

out vec4 v_currClip;
out vec4 v_prevClip;
out vec2 v_strandUV;
out float v_plumeFade;
flat out float v_isStrand;
out float v_reactive;

vec3 RotY(vec3 v, float c, float s)
{
    return vec3(c * v.x + s * v.z, v.y, -s * v.x + c * v.z);
}

void main()
{
    int instanceId = gl_InstanceID * max(u_lodStride, 1);
    int texCol = (instanceId & 255) * 2;
    int texRow = instanceId >> 8;

    vec4 tex0 = texelFetch(u_coLauInstances, ivec2(texCol + 0, texRow), 0);
    vec4 tex1 = texelFetch(u_coLauInstances, ivec2(texCol + 1, texRow), 0);

    vec3 rootLocal = tex0.xyz;
    float seed = tex0.w;
    float stemH = max(tex1.x, 0.72);
    float sc = max(tex1.y, 0.4);
    float yaw = tex1.z;
    float cYaw = cos(yaw);
    float sYaw = sin(yaw);

    float u = vertexTexCoord.x;
    float v = vertexTexCoord.y;
    float rd = vertexTexCoord2.x;
    float isStrand = step(0.5, vertexTangent.w);

    vec3 pModel = vertexPosition * sc;
    float hNorm = clamp(vertexPosition.y / 1.65, 0.0, 1.0);
    float extraArch = (-0.06 + 0.34 * fract(seed * 7.31)) * sc;
    pModel.x += hNorm * hNorm * extraArch;
    pModel.y *= (stemH / 1.65);
    pModel.y -= hNorm * hNorm * max(extraArch, 0.0) * 0.24;

    vec3 baseLocal = RotY(pModel, cYaw, sYaw);
    float yScale = stemH / 1.65;
    vec3 T = normalize(RotY(vertexTangent.xyz * vec3(1.0, yScale, 1.0), cYaw, sYaw));
    vec3 rootWorld = rootLocal + u_worldOffset;

    vec3 currOffset = CoLauWindOffsetAt(rootWorld, seed, stemH, hNorm, u, rd, sc, isStrand,
                                        u_time, u_interactionMap, u_interactionCenter, u_interactionEnabled);
    vec3 prevOffset = CoLauWindOffsetAt(rootWorld, seed, stemH, hNorm, u, rd, sc, isStrand,
                                        u_prevTime, u_prevInteractionMap, u_prevInteractionCenter, u_prevInteractionEnabled);

    vec3 currLocal = baseLocal + currOffset;
    vec3 prevLocal = baseLocal + prevOffset;
    vec3 currWorld = rootWorld + currLocal;
    vec3 prevWorld = rootWorld + prevLocal;

    vec3 toCam = u_viewPos - currWorld;
    float distSq = max(dot(toCam, toCam), 1e-6);
    float invDist = inversesqrt(distSq);
    vec3 V = toCam * invDist;

    if (isStrand > 0.5) {
        vec3 sd = cross(T, V);
        float sdLenSq = dot(sd, sd);
        if (sdLenSq <= 1e-6) {
            vec3 ref = abs(T.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
            sd = cross(T, ref);
            sdLenSq = dot(sd, sd);
        }
        sd *= inversesqrt(max(sdLenSq, 1e-8));
        float strandWidth = 0.015 * sc;
        vec3 expand = sd * (v * strandWidth) * (0.65 + 0.75 * rd) * pow(max(0.0, 1.0 - u * 0.94), 0.68);
        currLocal += expand;
        currWorld += expand;
        prevWorld += expand;
    }

    float distToCam = distSq * invDist;
    float alFactor = isStrand > 0.5 ? (1.0 - 0.30 * smoothstep(0.74, 1.0, u)) : 1.0;
    v_plumeFade = alFactor * (1.0 - smoothstep(64.0, 84.0, distToCam));
    v_isStrand = isStrand;
    v_strandUV = vec2(v, u);
    v_currClip = u_currViewProjNoJitter * vec4(currWorld, 1.0);
    v_prevClip = u_prevViewProjNoJitter * vec4(prevWorld, 1.0);
    v_reactive = clamp(length(currWorld - prevWorld) * 14.0, 0.0, 0.60);

    vec4 clipPos = mvp * vec4(rootLocal + currLocal, 1.0);
    clipPos.z -= 2.5e-5 * clipPos.w;
    gl_Position = clipPos;
}
