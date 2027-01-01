// Shared asymmetric wind-gust wave sampler & arc-length-conserved circular-arc bend.
// Used by grass (meadow_bend.glsl) and co lau (colau_wind.glsl).
// Strictly gated by live Core Wind velocity at every call site (zero motion when wind is zero).
uniform sampler2D u_windWaveMap;
uniform int u_windWaveEnabled;

vec2 MeadowWindWaveDirection()
{
    // The wave travels along the map wind. Blade flutter changes the bend, but
    // rotating world coordinates with it can sweep several metres in one frame.
    vec2 baseWind = u_windBaseVelocity.xz;
    float speedSq = dot(baseWind, baseWind);
    return (speedSq > 1e-8) ? baseWind * inversesqrt(speedSq) : vec2(1.0, 0.0);
}

// Returns (R=stalk pressure, G=delayed tip wave, B=grazing shimmer, A=crosswind eddy).
// Caller only invokes when live wind magnitude is non-zero.
vec4 MeadowSampleGustWave(vec2 worldXZ, float evalTime)
{
    vec2 windDir = MeadowWindWaveDirection();
    float speed = clamp(length(u_windBaseVelocity.xz), 1.8, 7.5);
    float offset = mod(-evalTime * speed + 2.2, 64.0) * (1.0 / 64.0);
    vec2 perp = vec2(-windDir.y, windDir.x);
    vec2 uv = vec2(dot(worldXZ, windDir) * (1.0 / 64.0) + offset,
                   dot(worldXZ, perp) * (1.0 / 48.0));
    return textureLod(u_windWaveMap, uv, 0.0);
}

// 6th-order Taylor approximation of circular-arc projection along a bent stalk.
// Avoids sin/cos per vertex while conserving blade/stem length under strong gusts.
//   yNorm: normalized position along stalk [0..1]
//   angleSq: squared angular deflection (radians^2)
//   outVertScale: vertical height factor in [0..1]
//   outHorizScale: horizontal projection factor per unit bend angle
void MeadowCircularArcFactors(float yNorm, float angleSq, out float outVertScale, out float outHorizScale)
{
    float s = yNorm * (0.88 + 0.12 * yNorm);
    float t2 = angleSq * s * s;
    outVertScale = 1.0 + t2 * (-0.166634 + t2 * (0.008299 - 0.000185 * t2));
    outHorizScale = s * (0.5 + t2 * (-0.041636 + t2 * (0.001369 - 0.000022 * t2)));
}
