#version 330
#ifdef GL_ES
precision highp float;
#endif
in vec3 skyRay;
uniform vec3 u_sunDirection;
uniform vec3 u_skyAmbient;
uniform vec3 u_hazeColor;
uniform vec3 u_sunColor;
uniform float u_nightFactor;
uniform float u_moonVisibility;
uniform sampler2D u_skyViewLut;
uniform float     u_hasSkyViewLut;
uniform sampler2D u_volCloudTex;
uniform float     u_hasVolCloudTex;
uniform vec2      u_skyScreenInv;
out vec4 finalColor;
uniform float u_cumulus;
#define MAP_SKY_CUMULUS
#include "maps/toolkit/shaders/map_sky.glsl"
void main()
{
    // Chuẩn hóa an toàn u_sunDirection để đảm bảo dot(ray, sun) luôn chính xác tuyệt đối cho đĩa mặt trời
    float sunLenSq = dot(u_sunDirection, u_sunDirection);
    vec3 safeSunDir = (sunLenSq > 1e-8) ? (u_sunDirection * inversesqrt(sunLenSq)) : vec3(0.0, 1.0, 0.0);

    vec3 skyColor = MapSkyRadianceLunar(skyRay, safeSunDir, u_skyAmbient, u_hazeColor,
                                       u_sunColor, u_nightFactor, u_moonVisibility);

    // AAA Phase 6 — Blend Hillaire Physical Sky-View LUT into sky dome (preserving Wuxia moon/stars/aurora)
    if (u_hasSkyViewLut > 0.5) {
        vec3 d = normalize(skyRay);
        float az = atan(d.z, d.x);
        float u = fract(az / 6.2831853 + 0.5);
        float el = asin(clamp(d.y, -1.0, 1.0));
        float vNorm = sqrt(abs(el) / 1.5707963);
        float v = 0.5 + 0.5 * ((el >= 0.0) ? vNorm : -vNorm);
        vec3 physSky = texture(u_skyViewLut, vec2(u, clamp(v, 0.002, 0.998))).rgb;
        float dayBlend = (1.0 - clamp(u_nightFactor, 0.0, 1.0) * 0.65) * 0.52;
        skyColor = mix(skyColor, max(physSky, skyColor * 0.35), dayBlend);
    }

    // AAA Phase 6 — Temporal Volumetric Cloud Layer composite (GFX_ULTRA)
    if (u_hasVolCloudTex > 0.5 && u_skyScreenInv.x > 0.0) {
        vec2 suv = clamp(gl_FragCoord.xy * u_skyScreenInv, vec2(0.002), vec2(0.998));
        vec4 cloud = texture(u_volCloudTex, suv);
        skyColor = skyColor * cloud.a + cloud.rgb;
    }

    // Khử sọc chuyển sắc 8-bit (Color Banding) bằng nhiễu phân phối tam giác (Triangular-PDF IGN Dither)
    float ign0 = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float ign1 = fract(52.9829189 * fract(dot(gl_FragCoord.xy + vec2(17.0, 31.0), vec2(0.06711056, 0.00583715))));
    skyColor = max(skyColor + (ign0 - ign1) * (1.0 / 255.0), vec3(0.0));

    finalColor = vec4(skyColor, 1.0);
}
