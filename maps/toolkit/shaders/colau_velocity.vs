#version 330
#include "maps/toolkit/shaders/nature_wind_impact.glsl"
#include "maps/toolkit/shaders/nature_wind_field.glsl"
#include "maps/toolkit/shaders/meadow_wave.glsl"

in vec3 vertexPosition; // x = shapeX [-0.5..0.5], y = yNorm [0..1], z = isPlume [0 or 1]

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
out vec2 v_st;
flat out float v_isPlume;
out float v_plumeFade;
out float v_reactive;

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

    float shapeX = vertexPosition.x;
    float yNorm = vertexPosition.y;
    float isPlume = step(0.5, vertexPosition.z);

    vec3 rootWorld = rootLocal + u_worldOffset;
    vec3 toCamRoot = u_viewPos - rootWorld;
    float distToCam = sqrt(max(dot(toCamRoot, toCamRoot), 1e-6));
    float xzLenSq = dot(toCamRoot.xz, toCamRoot.xz);
    vec2 sideXZ = (xzLenSq > 1e-5)
        ? (vec2(toCamRoot.z, -toCamRoot.x) * inversesqrt(xzLenSq))
        : vec2(1.0, 0.0);

    float show = 1.0 - smoothstep(64.0 + 10.0 * seed, 88.0, distToCam);
    // Even an opaque atlas sample cannot pass the fragment cutoff below this fade.
    if (show < 0.42) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    float fullWidth = CoLauRibbonWidth(seed, distToCam, yNorm, isPlume, show);

    CoLauArcState currArc = CoLauEvalArcAt(
        rootLocal, rootWorld, stemH, sc, yaw, seed, shapeX, yNorm, isPlume,
        fullWidth, sideXZ, u_time, u_interactionMap, u_interactionCenter, u_interactionEnabled);
    CoLauArcState prevArc = CoLauEvalArcAt(
        rootLocal, rootWorld, stemH, sc, yaw, seed, shapeX, yNorm, isPlume,
        fullWidth, sideXZ, u_prevTime, u_prevInteractionMap, u_prevInteractionCenter, u_prevInteractionEnabled);

    vec3 currWorld = currArc.pos + u_worldOffset;
    vec3 prevWorld = prevArc.pos + u_worldOffset;

    float hPlume = clamp((yNorm - 0.58) / 0.42, 0.0, 1.0);
    float variant = floor(fract(seed * 32.0) * 4.0);
    v_st = vec2(0.5 + (seed > 0.5 ? shapeX : -shapeX), (0.004 + hPlume * 0.992 + variant) * 0.25);
    v_isPlume = isPlume;
    v_plumeFade = show;
    v_currClip = u_currViewProjNoJitter * vec4(currWorld, 1.0);
    v_prevClip = u_prevViewProjNoJitter * vec4(prevWorld, 1.0);
    v_reactive = clamp(length(currArc.pos - prevArc.pos) * 14.0, 0.0, 0.60);

    vec4 clipPos = mvp * vec4(currArc.pos, 1.0);
    clipPos.z -= 2.5e-5 * clipPos.w;
    gl_Position = clipPos;
}
