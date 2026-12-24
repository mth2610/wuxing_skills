#include "core/shaders/common/noise.glsl"

vec3 MapSkyRadianceLunar(vec3 ray, vec3 sun, vec3 ambient, vec3 haze, vec3 direct,
                        float nightOverride, float moonVisibility)
{
    float rayLenSq = max(dot(ray, ray), 1e-8);
    ray *= inversesqrt(rayLenSq);

    float nightClamped = clamp(nightOverride, 0.0, 1.0);
    float sunDay = smoothstep(-0.12, 0.08, sun.y);
    float daylight = (1.0 - nightClamped) * sunDay;
    float night = 1.0 - daylight;

    float mu = max(ray.y, 0.0);
    float zenithFactor = smoothstep(0.0, 0.65, mu);
    // Analytical Rayleigh + Ozone twilight atmospheric scattering blended with map palette
    float airmass = clamp(1.0 / (mu + 0.085), 1.0, 12.0);
    float twilight = 1.0 - smoothstep(-0.04, 0.32, sun.y);
    vec3 rayleighScatter = vec3(0.24, 0.52, 1.0) * (1.0 - exp(-0.16 * airmass));
    vec3 ozoneTwilight = exp(-vec3(0.18, 0.35, 0.04) * (airmass * twilight * 0.45));
    vec3 horizonColor = (haze * 0.78 + direct * 0.045) * mix(vec3(1.0), ozoneTwilight, 0.55);

    // Morning/evening twilight warmth along the horizon facing the sun
    float horizLenSq = dot(ray.xz, ray.xz);
    float sunHorizLenSq = dot(sun.xz, sun.xz);
    if (horizLenSq > 1e-6 && sunHorizLenSq > 1e-6) {
        float sunAzimuth = dot(ray.xz, sun.xz) * inversesqrt(horizLenSq * sunHorizLenSq);
        vec3 dawnColor = direct * mix(vec3(1.12, 0.72, 0.42), vec3(1.28, 0.56, 0.28), twilight);
        horizonColor = mix(horizonColor, dawnColor, smoothstep(-0.2, 0.85, sunAzimuth) * (1.0 - zenithFactor) * (0.45 + 0.22 * twilight));
    }

    vec3 zenithBase = ambient * vec3(0.35, 0.52, 0.82) + vec3(0.036, 0.048, 0.065);
    vec3 zenithColor = mix(zenithBase, zenithBase * (0.75 + 0.45 * rayleighScatter) * ozoneTwilight, 0.38);
    vec3 daySky = mix(horizonColor, zenithColor, zenithFactor);

    // Deep ethereal night sky (midnight navy at horizon, deep cosmos at zenith)
    vec3 nightHorizon = ambient * vec3(0.08, 0.12, 0.20) + vec3(0.008, 0.012, 0.025);
    vec3 nightZenith  = ambient * vec3(0.02, 0.03, 0.07) + vec3(0.002, 0.004, 0.012);
    vec3 nightSky = mix(nightHorizon, nightZenith, zenithFactor);

    // Night Celestial Features: Stars, Moon & Aurora Borealis (Cực quang)
    vec3 nightAdditions = vec3(0.0);
    if (night > 0.001 && ray.y > 0.02) {
        // 1. Procedural Twinkling Star Field (sin-less ALU hash, evaluated only above horizon haze)
        if (ray.y > 0.06) {
            vec3 starP = ray * 160.0;
            vec3 starId = floor(starP);
            vec3 h3 = fract(starId * vec3(0.1031, 0.1030, 0.0973));
            h3 += dot(h3, h3.yxz + 33.33);
            float starHash = fract((h3.x + h3.y) * h3.z);
            if (starHash > 0.982) {
                vec3 starFd = starP - starId - 0.5;
                float starDistSq = dot(starFd, starFd);
                if (starDistSq < 0.04) {
                    float starDist = starDistSq * inversesqrt(max(starDistSq, 1e-8));
                    float starBrightness = (1.0 - smoothstep(0.0, 0.20, starDist)) * ((starHash - 0.982) * 55.555556);
                    vec3 starTint = mix(vec3(0.85, 0.92, 1.0), vec3(1.0, 0.88, 0.72), fract(starHash * 17.3));
                    nightAdditions += starTint * (starBrightness * 1.8);
                }
            }
        }

        // 2. Moon & Lunar Halo (co-aligned with directional moonlight when nightOverride > 0.5)
        vec3 moonRaw = (nightOverride > 0.5)
            ? vec3(sun.x, max(sun.y, 0.30), sun.z)
            : vec3(-sun.x, max(-sun.y, 0.35), -sun.z);
        float rawMoonDot = dot(ray, moonRaw);
        if (moonVisibility > 0.0 && rawMoonDot > 0.0) {
            float moonLenInv = inversesqrt(max(dot(moonRaw, moonRaw), 1e-8));
            vec3 moonDir = moonRaw * moonLenInv;
            float moonCos = rawMoonDot * moonLenInv;
            if (moonCos > 0.80) {
                float m2 = moonCos * moonCos;
                float m4 = m2 * m2;
                float m16 = m4 * m4;
                float m64 = m16 * m16;

                vec3 moonHalo = vec3(0.36, 0.52, 0.88) * (m16 * 0.12 + m64 * 0.38);
                float moonDisc = smoothstep(0.9987, 0.9992, moonCos);
                if (moonDisc > 0.001) {
                    vec3 refUp = abs(moonDir.y) > 0.99 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
                    vec3 mRight = normalize(cross(refUp, moonDir));
                    vec3 mUp = cross(moonDir, mRight);
                    vec2 mUV = vec2(dot(ray, mRight), dot(ray, mUp)) * 24.0;
                    float maria = sin(mUV.x * 1.7 + 0.6) * cos(mUV.y * 1.4 - 0.3) * 0.5 + 0.5;
                    float craters = sin(mUV.x * 4.2 - mUV.y * 3.1) * 0.5 + 0.5;
                    float lunarAlbedo = mix(0.76, 1.06, maria * 0.7 + craters * 0.3);
                    nightAdditions += vec3(0.88, 0.94, 1.0) * (moonDisc * 4.2 * lunarAlbedo * moonVisibility);
                }
                nightAdditions += moonHalo * moonVisibility;
            }
        }

        // 3. Soft Moonlit Night Wisps & Subtle Milky Way Veil (organic, non-grid)
        float wispMask = smoothstep(0.05, 0.32, ray.y) * (1.0 - smoothstep(0.38, 0.90, ray.y));
        if (wispMask > 0.0) {
            float invRayY = 1.0 / max(ray.y, 0.10);
            vec2 nUV = ray.xz * invRayY * 0.35;
            float w1 = sin(nUV.x * 2.3 + cos(nUV.y * 1.9 + 0.7)) * 0.5 + 0.5;
            float w2 = cos(nUV.y * 3.1 - sin(nUV.x * 2.7 - 0.4)) * 0.5 + 0.5;
            float wisp = smoothstep(0.32, 0.85, w1 * 0.6 + w2 * 0.4);
            vec3 wispTint = mix(vec3(0.06, 0.11, 0.24), vec3(0.18, 0.28, 0.48), w2);
            nightAdditions += wispTint * (wisp * wispMask * 0.22);
        }
    }

    // Day Sun & Solar Corona (skip anti-solar hemisphere where dot(ray, sun) <= 0)
    vec3 sunRadiance = vec3(0.0);
    if (daylight > 0.0001) {
        float cosine = dot(ray, sun);
        if (cosine > 0.0) {
            cosine = min(cosine, 1.0);
            float c2  = cosine * cosine;
            float c4  = c2 * c2;
            float c8  = c4 * c4;
            float c16 = c8 * c8;

            float disc = smoothstep(0.999983, 0.999995, cosine);
            // Analytical Mie forward-scattering aureole (Henyey-Greenstein g=0.78)
            float gMie = 0.78;
            float mieDen = max(1.0 + gMie * gMie - 2.0 * gMie * cosine, 0.002);
            float miePhase = (1.0 - gMie * gMie) / (4.0 * 3.14159265 * mieDen * sqrt(mieDen));
            float mieGlow = min(miePhase * 0.025, 0.35) * (1.0 - zenithFactor * 0.45);
            float horizonGlow = (1.0 - zenithFactor) * c4 * 0.04;
            float warmHalo = c4 * 0.08 * (1.0 - zenithFactor * 0.5);
            vec3 haloTint = vec3(1.15, 0.95, 0.72);
            sunRadiance = direct * (horizonGlow + c16 * 0.18 + mieGlow + disc * 4.0) + direct * haloTint * warmHalo;
        }

        // Project onto a curved cloud deck. A finite horizon distance keeps
        // the noise footprint bounded, including in grazing water reflections.
        if (mu > 0.012) {
            vec2 p = ray.xz * (1.85 / (mu + sqrt(mu * mu + 0.045)));
            vec2 warp = vec2(fbm2(p * 0.73), fbm2(p * 0.73 + 17.2)) - 0.4375;
            vec2 q = p + 0.58 * warp;
            float mass = fbm2N(q, 5);
            float litSide = fbm2(q + sun.xz * 0.14);
            float cloud = smoothstep(0.40, 0.64, mass) * smoothstep(0.012, 0.14, mu);
            float rim = smoothstep(0.015, 0.20, mass - litSide);
            float forward = pow(max(dot(ray, sun), 0.0), 8.0);
            vec3 shade = mix(haze, ambient, 0.48) * (0.88 - 0.29 * mass);
            vec3 scatter = direct * (0.17 + 0.42 * rim + 0.35 * forward);
#ifdef MAP_SKY_CUMULUS
            // A second, higher layer. Erode the cloud edge at two scales and
            // sample towards the sun to separate silver edges from shaded cores.
            if (u_cumulus > 0.0) {
                float strength = min(u_cumulus, 1.0);
                // Sample angular detail on the unit sphere. Planar projection
                // alone stretches near-horizon edges into horizontal bands.
                vec3 dome = ray * 8.0 + vec3(12.6, 4.1, 8.3);
                float body = fbm3(dome);
                float billow = fbm3(dome * 3.15 + 1.7 * body);
                float cap = 0.28 * mass + 0.72 * body + 0.36 * (billow - 0.51);
                float edge = smoothstep(0.455, 0.585, cap);
                float extinction = smoothstep(0.36, 0.75, fbm3(dome + sun * 0.42) + 0.35 * (cap - 0.45));
                float cirrus = smoothstep(0.53, 0.73, fbm3(dome * vec3(1.5, 4.7, 1.3)));
                float depth = smoothstep(0.014, 0.18, mu);
                vec3 base = mix(ambient, haze, 0.4) * (0.72 + 0.36 * billow);
                vec3 sunlit = direct * (0.19 + 0.54 * (1.0 - extinction) + 0.14 * (1.0 - edge) + 0.4 * forward);
                cloud = mix(cloud, depth * (edge + (1.0 - edge) * cirrus * 0.26), strength);
                daySky = mix(daySky, daySky * vec3(0.62, 0.83, 1.07), depth * strength);
                shade = mix(shade, base, strength);
                scatter = mix(scatter, sunlit, strength);
            }
#endif
            daySky = mix(daySky, shade + scatter, cloud * 0.78);
            sunRadiance *= 1.0 - cloud * 0.73;
        }
    }

    return mix(nightSky + nightAdditions, daySky + sunRadiance, daylight);
}

vec3 MapSkyRadianceEx(vec3 ray, vec3 sun, vec3 ambient, vec3 haze, vec3 direct, float nightOverride)
{
    return MapSkyRadianceLunar(ray, sun, ambient, haze, direct, nightOverride, 1.0);
}

vec3 MapSkyRadiance(vec3 ray, vec3 sun, vec3 ambient, vec3 haze, vec3 direct)
{
    return MapSkyRadianceEx(ray, sun, ambient, haze, direct, 0.0);
}
