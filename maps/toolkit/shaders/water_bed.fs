#version 330
#include "maps/toolkit/shaders/map_shadow.glsl"

in vec3 fragPosition;
in vec2 fragTexCoord;
in vec3 fragNormal;
in vec4 fragColor;

uniform sampler2D texture0;         // Bed diffuse texture; radial lake uses surrounding earth
uniform sampler2D u_causticTex;     // Dual-layer caustics texture

uniform sampler2D u_waveFieldTex;   // Wake/SWE field (RG = slope, B = height), slot 4
uniform vec4 u_bedWaveBounds;       // xy = field centre XZ, zw = 1/half-extent; z <= 0 disables
uniform float u_refractionStrength; // Bed lookup bend, in metres per (slope * metre of depth)

uniform float u_time;
uniform int u_bankPass;             // Bank alpha carries wet-to-dry position, not opacity
uniform float u_waterHeight;        // Absolute world Y of the water surface
uniform vec3 u_lightDir;
uniform vec3 u_lightColor;
uniform vec3 u_ambientColor;
uniform vec3 u_viewPos;

uniform float u_causticsStrength;
uniform float u_causticsScale;
uniform vec3 u_absorption;          // Beer-Lambert beta_e(R, G, B)
uniform vec3 u_deepColor;
uniform vec3 u_shallowColor;

out vec4 finalColor;

void main()
{
    // Compute screen-space derivatives in uniform control flow before any discard/branch
    vec2 xzDx = dFdx(fragPosition.xz);
    vec2 xzDy = dFdy(fragPosition.xz);

    float bankCoverage = smoothstep(0.0, 0.42, fragColor.a);
    if (u_bankPass > 0 && bankCoverage < 0.002)
        discard;

    vec3 toCam = u_viewPos - fragPosition;
    float distSq = dot(toCam, toCam);

    // Physical water column depth directly above this bed fragment
    float waterDepth = max(0.0, u_waterHeight - fragPosition.y) * fragColor.a;

    // ── Refraction: the bed is seen through the moving surface, so bend the albedo lookup by the
    // surface slope scaled by the water column (same idea as the WebGL river's screen-space bend).
    vec2 refrSlope = vec2(0.0);
    float refrFade = smoothstep(0.02, 0.12, waterDepth) * (1.0 - smoothstep(400.0, 900.0, distSq));
    if (refrFade > 0.001 && u_refractionStrength > 0.0) {
        float rt = mod(u_time, 3600.0) * 0.72;
        float rs = u_causticsScale * 0.34;
        vec2 ruv = fragPosition.xz * rs + fract(vec2(rt * 0.038, rt * 0.024));
        vec2 rd = xzDx * rs; vec2 re = xzDy * rs;
        float h0 = textureGrad(u_causticTex, ruv, rd, re).r;
        float hx = textureGrad(u_causticTex, ruv + vec2(0.02, 0.0), rd, re).r;
        float hz = textureGrad(u_causticTex, ruv + vec2(0.0, 0.02), rd, re).r;
        refrSlope = (vec2(hx, hz) - h0) * 4.0;
        if (u_bedWaveBounds.z > 0.0) {
            vec2 rel = (fragPosition.xz - u_bedWaveBounds.xy) * u_bedWaveBounds.zw;
            vec2 wuv = rel * 0.5 + 0.5;
            vec2 edge = smoothstep(vec2(0.68), vec2(0.92), abs(rel));
            float gridFade = (1.0 - edge.x) * (1.0 - edge.y);
            vec2 dev = textureGrad(u_waveFieldTex, wuv, xzDx * (u_bedWaveBounds.zw * 0.5),
                                   xzDy * (u_bedWaveBounds.zw * 0.5)).rg - vec2(128.0 / 255.0);
            refrSlope += dev * (2.0 * gridFade * smoothstep(0.0025, 0.016, length(dev)));
        }
        refrSlope = clamp(refrSlope, vec2(-0.6), vec2(0.6));
    }
    vec2 bedXZ = fragPosition.xz + refrSlope * (waterDepth * u_refractionStrength * refrFade);

    vec2 uvBase = bedXZ * 0.45;
    vec3 soil = textureGrad(texture0, uvBase, xzDx * 0.45, xzDy * 0.45).rgb;
    vec3 bedAlbedo = soil;
    if (distSq < 784.0) {
        float grainFade = 1.0 - smoothstep(400.0, 784.0, distSq);
        vec3 grain = textureGrad(texture0, bedXZ * 2.60, xzDx * 2.60, xzDy * 2.60).rgb;
        bedAlbedo = mix(soil, grain, 0.24 * grainFade);
    }
    bedAlbedo *= (0.48 + fragColor.rgb * 1.05);

    // Skip moisture fetch on completely dry outer bank pixels (wetness == 0 when waterDepth == 0)
    if (waterDepth > 0.0001) {
        float soilMoisture = textureGrad(texture0, bedXZ * 0.85, xzDx * 0.85, xzDy * 0.85).r;
        float wetness = smoothstep(0.0, 0.10 + (soilMoisture - 0.5) * 0.075, waterDepth);
        bedAlbedo *= mix(1.0, 0.70 + soilMoisture * 0.12, wetness);
    }

    vec3 N = fragNormal * inversesqrt(max(dot(fragNormal, fragNormal), 1e-8));
    float lLenSq = dot(u_lightDir, u_lightDir);
    vec3 L = (lLenSq > 1e-8) ? (u_lightDir * inversesqrt(lLenSq)) : vec3(0.0, 1.0, 0.0);

    // Only fetch 2 caustic layers inside the visible depth band (0.01m .. 1.35m)
    float causticFade = smoothstep(0.01, 0.06, waterDepth) * (1.0 - smoothstep(0.72, 1.35, waterDepth));
    vec3 causticLight = vec3(0.0);
    if (causticFade * u_causticsStrength > 0.001 && distSq < 1600.0) {
        float t = mod(u_time, 3600.0) * 0.72;
        float scale0 = u_causticsScale * 0.34;
        float scale1 = u_causticsScale * 0.48;
        vec2 uv0 = fragPosition.xz * scale0 + fract(vec2(t * 0.038, t * 0.024));
        vec2 uv1 = fragPosition.xz * scale1 + fract(vec2(-t * 0.029, t * 0.043));
        float c0 = textureGrad(u_causticTex, uv0, xzDx * scale0, xzDy * scale0).r;
        float c1 = textureGrad(u_causticTex, uv1, xzDx * scale1, xzDy * scale1).r;

        float ridge = smoothstep(0.32, 0.78, min(c0, c1));
        float causticWave = ridge * sqrt(ridge);
        causticLight = u_lightColor * (causticWave * (u_causticsStrength * 0.82) * causticFade * max(L.y, 0.25));
    }

    float bedShadowVis = 1.0;
    if ((u_shadowEnabled > 0.5 || u_staticShadowEnabled > 0.5) && distSq < 25600.0) {
        vec4 dynLS = (u_shadowEnabled > 0.5) ? (u_lightVP * vec4(fragPosition, 1.0)) : vec4(0.0);
        vec4 statLS = (u_staticShadowEnabled > 0.5) ? (u_staticLightVP * vec4(fragPosition, 1.0)) : vec4(0.0);
        bedShadowVis = MapShadowFoliageVisibilityLS(dynLS, statLS, N, L, distSq);
    }

    float NdotL = max(dot(N, L), 0.0);
    vec3 litBed = bedAlbedo * (u_lightColor * (NdotL * 0.90 * bedShadowVis) +
                               causticLight * bedShadowVis +
                               u_ambientColor * mix(0.68, 0.95, bedShadowVis));

    vec3 finalRgb = litBed;
    if (waterDepth > 0.0001) {
        vec3 V = toCam * inversesqrt(max(distSq, 1e-8));
        float cosV = max(V.y, 0.25);
        float opticalPath = waterDepth * (1.0 + 1.0 / cosV);
        vec3 transmittance = exp(-max(u_absorption, vec3(0.0)) * opticalPath);
        vec3 scatterTint = mix(u_shallowColor * 0.65 + u_deepColor * 0.35, u_deepColor, clamp(waterDepth * 0.90, 0.0, 1.0));
        vec3 waterScatter = scatterTint * (vec3(1.0) - transmittance) * (0.50 + 0.50 * u_ambientColor);
        finalRgb = litBed * transmittance + waterScatter;
    }

    finalColor = vec4(finalRgb, u_bankPass > 0 ? bankCoverage : 1.0);
}