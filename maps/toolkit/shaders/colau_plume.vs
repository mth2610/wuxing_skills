#version 330
#include "maps/toolkit/shaders/nature_wind_impact.glsl"
#include "maps/toolkit/shaders/nature_wind_field.glsl"
#include "maps/toolkit/shaders/meadow_wave.glsl"

in vec3 vertexPosition; // x = shapeX [-0.5..0.5], y = yNorm [0..1], z = isPlume [0 or 1]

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
out vec2 v_st;
flat out float v_isPlume;
out float v_plumeFade;
out float v_distToCam;
out vec3 v_worldPos;
out vec3 v_normal;
out vec4 v_lightSpace;
out vec4 v_staticLightSpace;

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

    // Exact 24-bit integer RGB unpack (no +0.5 float rounding drift).
    int packedColor = int(max(tex1.w, 0.0));
    vec3 instanceTint = vec3(
        float((packedColor >> 16) & 255) * (1.0 / 255.0),
        float((packedColor >> 8) & 255) * (1.0 / 255.0),
        float(packedColor & 255) * (1.0 / 255.0)
    );
    if (dot(instanceTint, instanceTint) < 0.05)
        instanceTint = vec3(0.92, 0.90, 0.84);

    float shapeX = vertexPosition.x;
    float yNorm = vertexPosition.y;
    float isPlume = step(0.5, vertexPosition.z);

    vec3 rootWorld = rootLocal + u_worldOffset;
    vec3 toCamRoot = u_viewPos - rootWorld;
    float distSq = dot(toCamRoot, toCamRoot);
    float distToCam = sqrt(max(distSq, 1e-6));

    // Smooth camera-facing horizontal ribbon axis (360-deg stable).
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

    CoLauArcState arc = CoLauEvalArcAt(
        rootLocal, rootWorld, stemH, sc, yaw, seed, shapeX, yNorm, isPlume,
        fullWidth, sideXZ, u_time, u_interactionMap, u_interactionCenter, u_interactionEnabled);

    vec3 worldPos = arc.pos + u_worldOffset;

    // 4-variant silky atlas cell + random horizontal mirror => 8 distinct silhouettes.
    float hPlume = clamp((yNorm - 0.58) / 0.42, 0.0, 1.0);
    float variant = floor(fract(seed * 32.0) * 4.0);
    float uTex = 0.5 + (seed > 0.5 ? shapeX : -shapeX);
    float vTex = (0.004 + hPlume * 0.992 + variant) * 0.25;

    // Soft upward-biased reed normal facing slightly toward camera for smooth volumetric lighting.
    vec3 viewDir = toCamRoot * inversesqrt(max(distSq, 1e-6));
    vec3 N = normalize(mix(vec3(viewDir.x, 0.35, viewDir.z), vec3(0.0, 1.0, 0.0), mix(0.28, 0.58, isPlume)));

    float lLenSq = dot(u_lightDir, u_lightDir);
    vec3 L = (lLenSq > 1e-8) ? (u_lightDir * inversesqrt(lLenSq)) : vec3(0.0, 1.0, 0.0);
    vec3 SUN = (dot(u_lightColor, u_lightColor) > 0.05) ? u_lightColor : vec3(1.15, 1.05, 0.88);
    vec3 AMB = (dot(u_ambientColor, u_ambientColor) > 0.05) ? u_ambientColor : vec3(0.32, 0.42, 0.36);

    // Directional side-lighting across plume width gives flat silk cards true 3D roundness.
    float sideSun = clamp(dot(vec3(sideXZ.x, 0.0, sideXZ.y), L) * (seed > 0.5 ? shapeX : -shapeX) * 2.4, -1.0, 1.0);
    float sideShade = mix(1.0, 0.86 + 0.24 * sideSun, isPlume);

    float wrap = clamp(dot(N, L) * 0.5 + 0.5, 0.0, 1.0);
    float crest = arc.shimmer;
    float seedTone = fract(seed * 88.0);
    float litEnv = (0.60 + 0.16 * wrap + 0.24 * max(crest, -0.15) + 0.14 * seedTone) * sideShade;

    // Olive-jade to warm golden-straw reed cane; shaded buff collar to luminous ivory silk plume.
    vec3 straw = mix(vec3(0.20, 0.31, 0.16), vec3(0.68, 0.60, 0.37), clamp(yNorm * 1.45, 0.0, 1.0));
    straw += vec3(0.18, 0.16, 0.09) * max(crest, 0.0) * yNorm;
    vec3 stemLit = straw * (AMB * 0.90 + SUN * (0.48 + 0.62 * wrap));

    vec3 ivory = mix(vec3(0.76, 0.84, 0.83), vec3(1.12, 1.09, 0.98), 0.25 + 0.75 * wrap);
    vec3 silkBase = mix(ivory, instanceTint * 1.04, 0.40);
    vec3 silkLit = silkBase * (AMB * 0.56 + SUN * (0.62 + 0.52 * wrap)) * litEnv * mix(0.60, 1.14, hPlume);

    v_color = mix(stemLit, silkLit, isPlume);
    v_st = vec2(uTex, vTex);
    v_isPlume = isPlume;
    v_plumeFade = show;
    v_distToCam = distToCam;
    v_worldPos = worldPos;
    v_normal = N;

    if (distSq <= 41.0 * 41.0) {
        vec4 world4 = vec4(worldPos, 1.0);
        v_lightSpace = u_lightVP * world4;
        v_staticLightSpace = u_staticLightVP * world4;
    } else {
        v_lightSpace = vec4(0.0, 0.0, 0.0, -1.0);
        v_staticLightSpace = vec4(0.0, 0.0, 0.0, -1.0);
    }

    gl_Position = mvp * vec4(arc.pos, 1.0);
}
