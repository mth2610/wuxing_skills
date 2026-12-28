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
uniform mat4 u_lightVP;
uniform mat4 u_staticLightVP;
uniform float u_time;
uniform float u_windStrength;
uniform vec3 u_viewPos;
uniform vec3 u_lightDir;
uniform vec3 u_lightColor;
uniform vec3 u_ambientColor;

#include "maps/toolkit/shaders/colau_wind.glsl"

uniform sampler2D u_coLauInstances;
uniform int u_lodStride;

out vec3 v_color;
out vec2 v_strandUV;
out float v_plumeFade;
flat out float v_isStrand;
out float v_distToCam;
out vec3 v_worldPos;
out vec3 v_normal;
out vec4 v_lightSpace;
out vec4 v_staticLightSpace;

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

    // Packed RGB24 is an exact integer in float32; adding 0.5 corrupts high codes.
    int packedColor = int(max(tex1.w, 0.0));
    vec3 instanceTint = vec3(
        float((packedColor >> 16) & 255) * (1.0 / 255.0),
        float((packedColor >> 8) & 255) * (1.0 / 255.0),
        float(packedColor & 255) * (1.0 / 255.0)
    );
    if (dot(instanceTint, instanceTint) < 0.05)
        instanceTint = vec3(0.89, 0.90, 0.86);

    float u = vertexTexCoord.x;
    float v = vertexTexCoord.y;
    float rd = vertexTexCoord2.x;
    float rad = vertexTexCoord2.y;
    float isStrand = step(0.5, vertexTangent.w);

    // Scale template model coordinates with wide per-stem natural arch variation (upright -> weeping)
    vec3 pModel = vertexPosition * sc;
    float hNorm = clamp(vertexPosition.y / 1.65, 0.0, 1.0);
    float extraArch = (-0.06 + 0.34 * fract(seed * 7.31)) * sc;
    pModel.x += hNorm * hNorm * extraArch;
    pModel.y *= (stemH / 1.65);
    pModel.y -= hNorm * hNorm * max(extraArch, 0.0) * 0.24;

    vec3 localPos = RotY(pModel, cYaw, sYaw);
    float yScale = stemH / 1.65;
    vec3 T = normalize(RotY(vertexTangent.xyz * vec3(1.0, yScale, 1.0), cYaw, sYaw));
    vec3 N = normalize(RotY(vertexNormal * vec3(1.0, 1.0 / yScale, 1.0), cYaw, sYaw));

    vec3 rootWorld = rootLocal + u_worldOffset;
    vec3 worldPos = rootWorld + localPos;

    // Macro wind sway
    float h = clamp(vertexPosition.y / 1.65, 0.0, 1.0);
    vec3 windOffset = CoLauWindOffset(rootWorld, seed, stemH, h, u, rd, sc, isStrand);
    worldPos += windOffset;
    localPos += windOffset;

    // Camera-facing ribbon expansion for strands
    vec3 toCam = u_viewPos - worldPos;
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
        worldPos += expand;
        localPos += expand;
    }

    // --- Lighting (Direct Sun, Wrap Diffuse, Backscatter SSS, Kajiya-Kay Specular) ---
    float lLenSq = dot(u_lightDir, u_lightDir);
    vec3 L = (lLenSq > 1e-8) ? (u_lightDir * inversesqrt(lLenSq)) : vec3(0.0, 1.0, 0.0);

    vec3 SUN = (dot(u_lightColor, u_lightColor) > 0.05) ? u_lightColor : vec3(1.15, 1.05, 0.88);
    vec3 AMB = (dot(u_ambientColor, u_ambientColor) > 0.05) ? u_ambientColor : vec3(0.32, 0.42, 0.36);

    vec3 ambShade = mix(AMB * 0.65, AMB * 1.15, clamp(N.y * 0.5 + 0.5, 0.0, 1.0));
    float ndl = dot(N, L);
    float wrap = clamp(ndl * 0.5 + 0.5, 0.0, 1.0);
    wrap *= wrap;

    float alFactor = 1.0;
    vec3 litColor;

    if (isStrand > 0.5) {
        // Backscattering SSS (translucent fiber glow when backlit)
        float forwardDot = clamp(dot(-V, L) * 0.5 + 0.5, 0.0, 1.0);
        float backScatter = forwardDot * forwardDot * forwardDot * forwardDot;

        // Kajiya-Kay fiber specular
        vec3 halfSum = L + V;
        vec3 H = halfSum * inversesqrt(max(dot(halfSum, halfSum), 1e-8));
        float th = dot(T, H);
        float specBase = max(1.0 - th * th, 0.0);
        float spec2 = specBase * specBase;
        float spec4 = spec2 * spec2;
        float spec8 = spec4 * spec4;
        float spec = spec8 * spec8;

        // Albedo: warm reed-collar core -> meso-varied straw/buff/ivory/silver plume -> delicate sunlit tip
        vec3 stemCore = vec3(0.58, 0.52, 0.34);
        vec3 alb = mix(stemCore, instanceTint, smoothstep(0.0, 0.34, u));
        alb = mix(alb, vec3(0.96, 0.94, 0.89), smoothstep(0.46, 1.0, u) * 0.34);
        alb *= (0.88 + 0.22 * rd);

        // Soft airy volumetric AO (prevents dark murky smudge at plume collar)
        float pu = clamp((vertexPosition.y - 0.95) / 0.70, 0.0, 1.0);
        float ao = mix(0.62, 1.0, smoothstep(0.0, 0.82, rad)) * mix(0.74, 1.0, smoothstep(0.0, 0.40, pu));

        litColor = alb * (ambShade * 0.94 + SUN * wrap * 1.08) * ao
            + SUN * alb * backScatter * 1.32 * (0.28 + 0.72 * u) * (0.45 + 0.55 * ao)
            + SUN * spec * 0.40 * (0.35 + 0.65 * u) * ao;
        alFactor = 1.0 - 0.30 * smoothstep(0.74, 1.0, u);
    } else {
        // Distinct olive-bamboo to golden-reed cane stalk so stems anchor plumes cleanly into the grass
        vec3 alb = mix(vec3(0.34, 0.42, 0.19), vec3(0.74, 0.65, 0.39), h);
        litColor = alb * (ambShade * 0.96 + SUN * wrap * 0.96);
        alFactor = 1.0;
    }

    vec3 shadowDelta = worldPos - u_viewPos;
    float shadowDistSq = dot(shadowDelta, shadowDelta);
    float distToCam = sqrt(shadowDistSq);
    v_plumeFade = alFactor * (1.0 - smoothstep(64.0, 84.0, distToCam));
    v_isStrand = isStrand;
    v_color = litColor;
    v_strandUV = vec2(v, u);
    v_distToCam = distToCam;
    v_worldPos = worldPos;
    v_normal = N;

    if (shadowDistSq <= 41.0 * 41.0) {
        vec4 world4 = vec4(worldPos, 1.0);
        v_lightSpace = u_lightVP * world4;
        v_staticLightSpace = u_staticLightVP * world4;
    } else {
        v_lightSpace = vec4(0.0, 0.0, 0.0, -1.0);
        v_staticLightSpace = vec4(0.0, 0.0, 0.0, -1.0);
    }

    gl_Position = mvp * vec4(rootLocal + localPos, 1.0);
}
