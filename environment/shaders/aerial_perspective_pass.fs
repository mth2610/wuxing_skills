#version 330
#ifdef GL_ES
precision highp float;
#endif

// Unified Sky-Matched Full-Screen Aerial Perspective Pass (JX3 / Hillaire EGSR 2020)
// Runs once over sceneColor using full-res linearized sceneDepth with premultiplied alpha
// (out = L_in + C * T) so terrain, mountains, trees, architecture, and distant rivers share
// identical directional sky-matched scattering and melt seamlessly into the sky dome.

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;      // Linearized scene depth (world meters, view-Z)
uniform sampler2D u_skyViewLut;  // Hillaire Sky-View panoramic LUT (192x108)
uniform sampler2D u_bakedSkyTex; // Active MapSkyDome baked panorama (1024x512)
uniform float     u_hasSkyViewLut;
uniform float     u_hasBakedSky;

uniform mat4      u_invViewProj;
uniform vec3      u_camPos;
uniform vec3      u_viewForward;
uniform float     u_orthographic;
uniform float     u_depthFar;

uniform vec3      u_sunDir;       // Normalized vector TOWARD sun
uniform vec3      u_sunColor;     // Direct sun color * intensity
uniform vec3      u_skyAmbient;   // Sky ambient RGB
uniform vec3      u_hazeColor;    // Map atmosphere haze RGB
uniform vec4      u_atmoParams;   // x: nightFactor, y: densityScale, z: heightFalloff, w: baseAltitude
uniform vec4      u_aerialRange;  // x: startDist, y: farPlane, z: horizonFadeStartFrac, w: mieAnisotropy

void ReconstructAerialRay(vec2 uv, out vec3 origin, out vec3 dir)
{
    vec2 xy = uv * 2.0 - 1.0;
    if (u_orthographic > 0.5) {
        vec4 nearP = u_invViewProj * vec4(xy, -1.0, 1.0);
        dir = u_viewForward;
        origin = nearP.xyz / max(abs(nearP.w), 1e-5);
        origin -= dir * dot(origin - u_camPos, dir);
    } else {
        vec4 farP = u_invViewProj * vec4(xy, 1.0, 1.0);
        origin = u_camPos;
        dir = normalize(farP.xyz / max(abs(farP.w), 1e-5) - origin);
    }
}

// Analytical sky horizon fallback matching MapSkyRadianceLunar (map_sky.glsl),
// omitting starfield/sun-disc so distant ridges never paint dots onto terrain.
vec3 EvalAnalyticalHorizonSky(vec3 ray, vec3 sun, vec3 ambient, vec3 haze, vec3 direct, float nightClamped)
{
    float sunDay = smoothstep(-0.12, 0.08, sun.y);
    float daylight = (1.0 - nightClamped) * sunDay;

    float mu = max(ray.y, 0.0);
    float zenithFactor = smoothstep(0.0, 0.65, mu);
    float airmass = clamp(1.0 / (mu + 0.085), 1.0, 12.0);
    float twilight = 1.0 - smoothstep(-0.04, 0.32, sun.y);
    vec3 rayleighScatter = vec3(0.24, 0.52, 1.0) * (1.0 - exp(-0.16 * airmass));
    vec3 ozoneTwilight = exp(-vec3(0.18, 0.35, 0.04) * (airmass * twilight * 0.45));
    vec3 horizonColor = (haze * 0.78 + direct * 0.045) * mix(vec3(1.0), ozoneTwilight, 0.55);

    float horizLenSq = dot(ray.xz, ray.xz);
    float sunHorizLenSq = dot(sun.xz, sun.xz);
    if (horizLenSq > 1e-6 && sunHorizLenSq > 1e-6) {
        float sunAzimuth = dot(ray.xz, sun.xz) * inversesqrt(horizLenSq * sunHorizLenSq);
        vec3 dawnColor = direct * mix(vec3(1.12, 0.72, 0.42), vec3(1.28, 0.56, 0.28), twilight);
        horizonColor = mix(horizonColor, dawnColor,
                           smoothstep(-0.2, 0.85, sunAzimuth) * (1.0 - zenithFactor) * (0.45 + 0.22 * twilight));
    }

    vec3 zenithBase = ambient * vec3(0.35, 0.52, 0.82) + vec3(0.036, 0.048, 0.065);
    vec3 zenithColor = mix(zenithBase, zenithBase * (0.75 + 0.45 * rayleighScatter) * ozoneTwilight, 0.38);
    vec3 daySky = mix(horizonColor, zenithColor, zenithFactor);

    vec3 nightHorizon = ambient * vec3(0.08, 0.12, 0.20) + vec3(0.008, 0.012, 0.025);
    vec3 nightZenith  = ambient * vec3(0.02, 0.03, 0.07) + vec3(0.002, 0.004, 0.012);
    vec3 nightSky = mix(nightHorizon, nightZenith, zenithFactor);

    return mix(nightSky, daySky, daylight);
}

// Exact sky_dome.fs horizon radiance match along rayDir.
vec3 SampleMatchedSkyHorizon(vec3 rayDir, vec3 safeSunDir, float night)
{
    // Sample at or slightly above the geometric horizon so downhill views into
    // distant valleys match the sky band directly above the farthest mountain ridge.
    vec3 d = normalize(vec3(rayDir.x, max(rayDir.y, 0.005), rayDir.z));
    float az = atan(d.z, d.x);
    float uAz = fract(az / 6.2831853 + 0.5);

    vec3 skyColor;
    if (u_hasBakedSky > 0.5) {
        float vBake = 0.08 + 0.92 * sqrt(min(d.y, 1.0));
        skyColor = textureLod(u_bakedSkyTex, vec2(uAz, clamp(vBake, 0.002, 0.998)), 0.0).rgb;
    } else {
        skyColor = EvalAnalyticalHorizonSky(d, safeSunDir, u_skyAmbient, u_hazeColor, u_sunColor, night);
    }

    if (u_hasSkyViewLut > 0.5) {
        float el = asin(clamp(d.y, -1.0, 1.0));
        float vNorm = sqrt(abs(el) / 1.5707963);
        float v = 0.5 + 0.5 * ((el >= 0.0) ? vNorm : -vNorm);
        vec3 physSky = textureLod(u_skyViewLut, vec2(uAz, clamp(v, 0.002, 0.998)), 0.0).rgb;
        float dayBlend = (1.0 - night * 0.65) * 0.52;
        skyColor = mix(skyColor, max(physSky, skyColor * 0.35), dayBlend);
    }

    return max(skyColor, vec3(0.0));
}

// Closed-form exponential height integral of exp(-k * max(y, 0)) along [y0..y1].
float AerialHeightIntegral(float y0, float y1, float len, float k)
{
    float lo = min(y0, y1);
    float hi = max(y0, y1);
    if (hi <= 0.0 || k <= 0.0) return len;
    float below = (lo < 0.0) ? clamp(-lo / max(hi - lo, 1e-6), 0.0, 1.0) : 0.0;
    lo = max(lo, 0.0);
    float x = k * (hi - lo);
    float ratio = (x < 0.001) ? (1.0 - x * 0.5 + x * x * 0.1666667) : ((1.0 - exp(-x)) / x);
    return len * (below + (1.0 - below) * exp(-k * lo) * ratio);
}

void main()
{
    float farPlane = max(u_depthFar, u_aerialRange.y);
    float rawDepth = textureLod(texture0, fragTexCoord, 0.0).r;
    float skyLimit = farPlane * 0.9985;
    if (!(rawDepth > 0.001) || rawDepth >= skyLimit) {
        finalColor = vec4(0.0);
        return;
    }

    vec3 rayOrigin, rayDir;
    ReconstructAerialRay(fragTexCoord, rayOrigin, rayDir);
    float cosView = max(dot(rayDir, u_viewForward), 0.08);
    float rayDist = min(rawDepth / cosView, farPlane);

    float startDist = max(u_aerialRange.x, 20.0);
    if (rayDist <= startDist) {
        finalColor = vec4(0.0);
        return;
    }

    float night = clamp(u_atmoParams.x, 0.0, 1.0);
    float densityScale = max(u_atmoParams.y, 0.0);
    float heightFalloff = max(u_atmoParams.z, 0.001);
    float baseAlt = u_atmoParams.w;

    float sunLenSq = dot(u_sunDir, u_sunDir);
    vec3 safeSunDir = (sunLenSq > 1e-8) ? (u_sunDir * inversesqrt(sunLenSq)) : vec3(0.0, 1.0, 0.0);

    vec3 startPos = rayOrigin + rayDir * startDist;
    vec3 endPos   = rayOrigin + rayDir * rayDist;
    float L = rayDist - startDist;

    // 1. Stratified JX3 valley mist + crisp multi-plane mountain Rayleigh depth
    float hInt = AerialHeightIntegral(startPos.y - baseAlt, endPos.y - baseAlt, L, heightFalloff);
    float valleyDensity = 0.00038 * densityScale;
    float rayleighDensity = mix(0.00027, 0.00036, night) * densityScale;
    float longRangeScale = (farPlane > 1800.0) ? 0.84 : 1.0;
    float tau = (hInt * valleyDensity + L * rayleighDensity) * longRangeScale;

    // Gentle low river-basin mist veil hugging Sông Chu channel while keeping hilltops clearer
    float lowEnd = 1.0 - smoothstep(-6.0, 12.0, endPos.y - baseAlt);
    tau += lowEnd * smoothstep(110.0, 850.0, rayDist) * 0.13 * densityScale;

    // 2. Smooth Horizon Convergence over [horizonFadeStartFrac * farPlane .. 0.988 * farPlane]
    // Guarantees transmittance -> 0 before far clip so distant ridges melt invisibly into sky.
    float fadeStart = farPlane * clamp(u_aerialRange.z, 0.55, 0.90);
    float fadeEnd   = farPlane * 0.988;
    float hConv = smoothstep(fadeStart, fadeEnd, rayDist);
    tau += (hConv * hConv) * 7.0;

    float transmittance = exp(-tau);
    float extinction = clamp(1.0 - transmittance, 0.0, 1.0);
    if (extinction <= 0.0005) {
        finalColor = vec4(0.0);
        return;
    }

    // 3. Exact sky-matched horizon radiance + JX3 jade-indigo mid-plane separation + solar Mie scatter
    vec3 skyHorizon = SampleMatchedSkyHorizon(rayDir, safeSunDir, night);

    float cosTheta = clamp(dot(rayDir, safeSunDir), -1.0, 1.0);
    float sunDay = smoothstep(-0.10, 0.14, safeSunDir.y) * (1.0 - night);

    // Mid-distance mountain planes (250m..3000m) separate in cool jade-indigo opposite sun
    // and warm golden haze toward sun, then lock 100% onto skyHorizon at the far skyline.
    float antiSun = smoothstep(0.40, -0.50, cosTheta);
    float midPlaneWeight = smoothstep(0.06, 0.42, extinction) * (1.0 - smoothstep(0.62, 0.95, extinction));
    vec3 jadeCool = skyHorizon * vec3(0.76, 0.89, 1.02);
    vec3 inScatter = mix(skyHorizon, jadeCool, antiSun * midPlaneWeight * 0.42 * (1.0 - night * 0.45));

    float g = clamp(u_aerialRange.w, 0.45, 0.85);
    float g2 = g * g;
    float denom = max(1.0 + g2 - 2.0 * g * cosTheta, 0.02);
    float hg = (1.0 - g2) / (4.0 * 3.14159265 * denom * sqrt(denom));
    float mieWeight = min(hg * 0.16, 0.45) * sunDay * smoothstep(100.0, 1200.0, rayDist) * (1.0 - hConv);
    vec3 warmScatter = mix(skyHorizon, max(skyHorizon, u_sunColor * 0.65), 0.35);
    inScatter = mix(inScatter, warmScatter, clamp(mieWeight, 0.0, 0.42));

    // Final horizon lock: far mountain silhouette matches sky_dome.fs bit-for-bit.
    inScatter = mix(inScatter, skyHorizon, smoothstep(0.60, 0.96, max(extinction, hConv)));

    // Subtle triangular IGN dither prevents 8-bit banding on smooth mountain fog gradients.
    float ign0 = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float ign1 = fract(52.9829189 * fract(dot(gl_FragCoord.xy + vec2(17.0, 31.0), vec2(0.06711056, 0.00583715))));
    inScatter = max(inScatter + (ign0 - ign1) * (0.5 / 255.0), vec3(0.0));

    // Premultiplied alpha composite: sceneOut = scene * (1 - extinction) + inScatter * extinction
    finalColor = vec4(inScatter * extinction, extinction);
}
