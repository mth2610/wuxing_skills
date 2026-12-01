#version 330
#include "maps/toolkit/shaders/map_sky.glsl"

in vec4 v_flowUVs;
in vec3 v_viewVec;
in vec3 v_normal;

uniform vec3 u_skyAmbient, u_hazeColor;
uniform int u_cloudBankEnabled;
uniform float u_nightFactor;

uniform sampler2D texture0;
uniform vec4 colDiffuse;

uniform vec3 lightDir;
uniform vec4 lightColor;
uniform vec4 ambientColor;

out vec4 finalColor;

const vec3 CLOUD_DARK  = vec3(0.56, 0.62, 0.72); // Soft twilight-slate shadow in cloud valleys
const vec3 CLOUD_LIGHT = vec3(0.96, 0.96, 0.98); // Natural white-cream droplet scattering crest

void main()
{
    // [VULKAN / SPIR-V FIX]: Tính toàn bộ đạo hàm không gian màn hình (dFdx/dFdy) trong luồng đồng nhất
    // (uniform control flow) TRƯỚC mọi lệnh rẽ nhánh để tránh lỗi mipmap trên Vulkan.
    vec2 uvDx1 = dFdx(v_flowUVs.xy);
    vec2 uvDy1 = dFdy(v_flowUVs.xy);
    vec2 uvDx2 = dFdx(v_flowUVs.zw);
    vec2 uvDy2 = dFdy(v_flowUVs.zw);
    // Detail fades when one pixel covers a significant fraction of its tile.
    // Use the actual second octave footprint; avoid divergent derivatives.
    vec2 detailFootprint = abs(uvDx2) + abs(uvDy2);

    float distSq = max(dot(v_viewVec, v_viewVec), 1e-8);
    float invDist = inversesqrt(distSq);
    float dist = distSq * invDist;
    vec3 viewDir = v_viewVec * invDist;

    float lLenSq = dot(lightDir, lightDir);
    vec3 L = (lLenSq > 1e-8) ? (-lightDir * inversesqrt(lLenSq)) : vec3(0.0, 1.0, 0.0);

    vec3 actAmbient = (ambientColor.a == 0.0) ? vec3(0.4) : ambientColor.rgb;
    vec3 actLight   = (lightColor.a == 0.0) ? vec3(1.0) : lightColor.rgb;
    float zenithDamp = 1.0 / (1.0 + max(L.y - 0.38, 0.0) * 0.75);
    vec3 cloudSunLight = actLight * zenithDamp;

    // Bầu trời nền tại chân trời — normalize viewDir trước khi clamp Y (sửa nadir singularity)
    // và truyền actLight chưa bị zenithDamp để khớp 100% với sky_dome tại đường chân trời.
    vec3 skyRay = vec3(viewDir.x, max(viewDir.y, 0.08), viewDir.z);
    vec3 sky = MapSkyRadianceEx(skyRay, L, u_skyAmbient, u_hazeColor, actLight, u_nightFactor);

    // Chân trời hòa nhập 100% vào ánh sáng vòm trời xa ở dist >= 540m
    float horizon = smoothstep(130.0, 540.0, dist);
    vec3 outColor = sky;

    // [TỐI ƯU BĂNG THÔNG TEXTURE]: Khi horizon >= 0.999 (dist >= 540m), mây đã hòa 100% vào bầu trời
    // Skip both textureGrad reads and cloud lighting in this distant region.
    if (horizon < 0.999) {
        float distWeight = 1.0 - smoothstep(45.0, 290.0, dist);
        float grazingWeight = smoothstep(0.03, 0.30, abs(viewDir.y));
        float detailFade = 1.0 - smoothstep(0.08, 0.30, max(detailFootprint.x, detailFootprint.y));
        float octaveWeight = distWeight * grazingWeight * detailFade;

        float n2 = (octaveWeight > 0.001) ? textureGrad(texture0, v_flowUVs.zw, uvDx2, uvDy2).r : 0.5;
        vec2 warpedFlow1 = v_flowUVs.xy + (n2 - 0.5) * (0.062 * octaveWeight);
        float n1 = textureGrad(texture0, warpedFlow1, uvDx1, uvDy1).r;

        // Zero-tap procedural 3rd micro-billow modulation for crisp AAA puff silhouettes
        float microBillow = 0.5 + 0.5 * sin(warpedFlow1.x * 18.849556 + cos(warpedFlow1.y * 15.707963));
        float density = mix(n1, n1 * 0.58 + n2 * 0.34 + microBillow * 0.08, octaveWeight);

        // Reject pixels that are entirely sky before evaluating normals/light.
        // Density and edge fade are unchanged; only detail LOD is new.
        float edgeFade = (u_cloudBankEnabled == 0) ? smoothstep(0.40, 0.52, density) : 1.0;
        if (edgeFade > 0.0) {
            // Soft billow normal, zero extra texture taps.
            float nSq = dot(v_normal, v_normal);
            vec3 baseN = nSq > 1e-8 ? v_normal * inversesqrt(nSq) : vec3(0.0, 1.0, 0.0);
            vec3 N;
            if (octaveWeight > 0.001) {
                vec2 billowWarp = sin(warpedFlow1 * 6.2831853) * 0.32;
                vec3 billowNormal = vec3(-billowWarp.x, 1.0, -billowWarp.y);
                billowNormal *= inversesqrt(dot(billowNormal, billowNormal));
                vec3 mixedN = mix(baseN, billowNormal, 0.42 * octaveWeight);
                N = mixedN * inversesqrt(max(dot(mixedN, mixedN), 1e-8));
            } else {
                N = baseN;
            }

            float edge = smoothstep(0.26, 0.78, density);
            float verticalAO = clamp(N.y * 0.42 + 0.58, 0.36, 1.0);
            // Beer-Powder double-scattering approximation (rational, zero exp() ALU)
            float dScaled = density * 2.8;
            float powderEffect = 1.0 - 1.0 / (1.0 + dScaled + 0.52 * dScaled * dScaled);
            float beerTrans = 1.0 / (1.0 + density * 1.15);
            float cloudShading = clamp(edge * verticalAO * mix(0.80, 1.18, powderEffect * (0.55 + 0.45 * beerTrans)), 0.0, 1.0);
            float nightMix = max(clamp(u_nightFactor, 0.0, 1.0), 1.0 - smoothstep(-0.10, 0.08, L.y));
            vec3 cloudDarkTint = mix(CLOUD_DARK, vec3(0.08, 0.12, 0.24), nightMix);
            vec3 cloudLightTint = mix(CLOUD_LIGHT, vec3(0.62, 0.74, 0.96), nightMix);
            vec3 cloudBase = mix(cloudDarkTint, cloudLightTint, cloudShading);

            float NdotL = max((dot(N, L) + 0.38) * 0.72, 0.0);

            float VdotL = max(dot(viewDir, L), 0.0);
            float v2 = VdotL * VdotL;
            float silverLining = (v2 * v2) * (1.0 - edge * 0.42) * (0.72 * (1.0 - 0.75 * nightMix));

            vec3 totalLight = actAmbient * 0.82 + cloudSunLight * (NdotL * 0.84 + silverLining);

            if (nightMix > 0.001) {
                vec3 moonRaw = (u_nightFactor > 0.5)
                    ? vec3(L.x, max(L.y, 0.30), L.z)
                    : vec3(-L.x, max(-L.y, 0.35), -L.z);
                vec3 moonDir = moonRaw * inversesqrt(max(dot(moonRaw, moonRaw), 1e-8));
                float moonNdotL = max((dot(N, moonDir) + 0.32) * 0.74, 0.0);
                float moonVdotL = max(dot(viewDir, moonDir), 0.0);
                float m2 = moonVdotL * moonVdotL;
                float moonSilver = (m2 * m2 * moonVdotL) * 0.48;
                vec3 moonLight = vec3(0.55, 0.70, 0.98) * (moonNdotL * 0.42 + moonSilver);
                totalLight += moonLight * nightMix;
            }

            vec3 cloudColor = cloudBase * totalLight * colDiffuse.rgb;
            float finalSkyBlend = mix(1.0, horizon, edgeFade);
            outColor = mix(cloudColor, sky, finalSkyBlend);
        }
    }

    // Khử sọc chuyển sắc 8-bit tại vùng chân trời biển mây bằng nhiễu IGN
    float ign = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    outColor = max(outColor + (ign - 0.5) * (1.0 / 255.0), vec3(0.0));

    finalColor = vec4(outColor, 1.0);
}
