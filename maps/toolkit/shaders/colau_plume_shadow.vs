#version 330
#include "maps/toolkit/shaders/nature_wind_impact.glsl"
#include "maps/toolkit/shaders/nature_wind_field.glsl"
#include "maps/toolkit/shaders/meadow_wave.glsl"

in vec3 vertexPosition; // x = shapeX [-0.5..0.5], y = yNorm [0..1], z = isPlume [0 or 1]

uniform mat4 mvp;
uniform vec3 u_worldOffset;
uniform float u_time;
uniform float u_windStrength;
uniform vec3 u_lightDir;

#include "maps/toolkit/shaders/colau_wind.glsl"

uniform sampler2D u_coLauInstances;
uniform int u_lodStride;

out vec2 fragTexCoord;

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

    float lLenSq = dot(u_lightDir, u_lightDir);
    vec3 L = (lLenSq > 1e-8) ? (u_lightDir * inversesqrt(lLenSq)) : vec3(0.0, 1.0, 0.0);
    float xzLenSq = dot(L.xz, L.xz);
    vec2 sideXZ = (xzLenSq > 1e-5)
        ? (vec2(L.z, -L.x) * inversesqrt(xzLenSq))
        : vec2(1.0, 0.0);

    // Tapered light-facing reed silhouette (zero-discard in shadow pass).
    float hPlume = clamp((yNorm - 0.58) / 0.42, 0.0, 1.0);
    float plumeEnv = sin(clamp(hPlume, 0.0, 1.0) * 3.14159265) * 0.75 + 0.10;
    float plumeFullW = (0.095 + 0.055 * fract(seed * 31.0)) * plumeEnv;
    float stemFullW = 0.012 * mix(1.0, 0.65, clamp(yNorm / 0.635, 0.0, 1.0));
    float fullWidth = mix(stemFullW, plumeFullW, isPlume);

    CoLauArcState arc = CoLauEvalArcAt(
        rootLocal, rootWorld, stemH, sc, yaw, seed, shapeX, yNorm, isPlume,
        fullWidth, sideXZ, u_time, u_interactionMap, u_interactionCenter, u_interactionEnabled);

    fragTexCoord = vec2(-1.0, yNorm);
    gl_Position = mvp * vec4(arc.pos, 1.0);
}
