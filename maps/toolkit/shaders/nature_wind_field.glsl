uniform vec3 u_windBaseVelocity;
uniform float u_windGustAmplitude;
uniform float u_windNoiseScale;
uniform float u_windNoiseSpeed;
uniform int u_windFieldDetail;
// x = response lag, y = transverse flutter gain,
// z = flutter frequency, w = local/compliance response scale.
uniform vec4 u_natureWindResponse;
uniform sampler2D u_windCacheMap;
uniform vec4 u_windCacheRegion;
uniform float u_windCacheScale;
uniform vec2 u_windCacheTimeRange;
uniform int u_windCacheEnabled;

vec3 NatureWindHash3(vec3 p)
{
    p = fract(p * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.xxy + p.yxx) * p.zyx) * 2.0 - 1.0;
}

float NatureWindNoiseScalar3D(vec3 p)
{
    vec3 lattice = floor(p);
    vec3 f = p - lattice;
    // Quintic Hermite interpolation (C2 continuous) for smoother wind acceleration
    vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    vec3 f1 = f - 1.0;

    float n000 = dot(NatureWindHash3(lattice), f);
    float n100 = dot(NatureWindHash3(lattice + vec3(1.0, 0.0, 0.0)), vec3(f1.x, f.y,  f.z));
    float n010 = dot(NatureWindHash3(lattice + vec3(0.0, 1.0, 0.0)), vec3(f.x,  f1.y, f.z));
    float n110 = dot(NatureWindHash3(lattice + vec3(1.0, 1.0, 0.0)), vec3(f1.x, f1.y, f.z));
    float n001 = dot(NatureWindHash3(lattice + vec3(0.0, 0.0, 1.0)), vec3(f.x,  f.y,  f1.z));
    float n101 = dot(NatureWindHash3(lattice + vec3(1.0, 0.0, 1.0)), vec3(f1.x, f.y,  f1.z));
    float n011 = dot(NatureWindHash3(lattice + vec3(0.0, 1.0, 1.0)), vec3(f.x,  f1.y, f1.z));
    float n111 = dot(NatureWindHash3(lattice + vec3(1.0, 1.0, 1.0)), f1);

    // Vectorized trilinear reduction
    vec4 nx = mix(vec4(n000, n010, n001, n011), vec4(n100, n110, n101, n111), u.x);
    vec2 nxy = mix(nx.xz, nx.yw, u.y);
    return mix(nxy.x, nxy.y, u.z);
}

// SIMD 4-corner 2D smooth value noise in [-1, 1] for distant vegetation & tree fallback
// (1 vec4 hash instead of 16 scalar 3D gradient hashes per vertex).
float NatureWindNoise2D(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = p - i;
    vec2 u = f * f * (3.0 - 2.0 * f);
    vec4 c = vec4(i.x, i.y, i.x + 1.0, i.y + 1.0);
    vec4 hx = fract(c.xzxz * 0.1031);
    vec4 hy = fract(c.yyww * 0.1031);
    vec4 hz = hx;
    vec4 d = hx * (hy + 33.33) + hy * (hz + 33.33) + hz * (hx + 33.33);
    hx += d;
    hy += d;
    hz += d;
    vec4 h = fract((hx + hy) * hz);
    return (mix(mix(h.x, h.y, u.x), mix(h.z, h.w, u.x), u.y) * 2.0 - 1.0) * 0.72;
}

vec2 NatureGlobalWindXZ(vec3 worldPosition, float time)
{
    vec3 baseVelocity = u_windBaseVelocity;
    float baseSpeedSq = dot(baseVelocity, baseVelocity);
    if (baseSpeedSq < 1e-8)
        return vec2(0.0);
    if (u_windGustAmplitude <= 0.0001)
        return baseVelocity.xz;

    // Fast height & bounding-box check using fixed 32x32 macro grid half-texel margin (0.5 - 0.5/32 = 0.484375)
    // to avoid per-vertex textureSize() descriptor queries on GPU.
    if (u_windCacheEnabled != 0 && u_windCacheRegion.z > 0.0001) {
        float extraLag = max(0.0, u_natureWindResponse.x - 0.08);
        vec2 sampleXZ = worldPosition.xz - baseVelocity.xz * (extraLag * 0.45);
        vec2 uvOffset = (sampleXZ - u_windCacheRegion.xy) / u_windCacheRegion.z;
        float maxAxis = max(abs(uvOffset.x), abs(uvOffset.y));

        if (maxAxis <= 0.484375) {
            vec4 cached = textureLod(u_windCacheMap, uvOffset + 0.5, 0.0);
            float fraction = clamp((time - u_windCacheTimeRange.x) / max(u_windCacheTimeRange.y, 0.0001), 0.0, 1.0);
            vec2 velocity = mix(cached.rg, cached.ba, fraction);
            return (velocity * 2.0 - 1.0) * u_windCacheScale;
        }
    }

    float baseSpeed = baseSpeedSq * inversesqrt(baseSpeedSq);
    float s = u_windNoiseScale;
    float speed = u_windNoiseSpeed;
    // Giữ ts trong miền float32 chính xác cao khi game chạy nhiều giờ liên tục
    float ts = mod(time * speed, 16384.0);
    vec2 scaledXZ = worldPosition.xz * s;
    float yOff = worldPosition.y * s * 0.35;

    float nx = NatureWindNoise2D(vec2(scaledXZ.x - ts + yOff, scaledXZ.y - ts * 0.7 + 17.3));

    float halfGust = u_windGustAmplitude * 0.5;
    float halfAmp  = halfGust * max(baseSpeed, 2.0);

    if (u_windFieldDetail == 0) {
        vec2 baseXZ = baseVelocity.xz;
        float horizSpeedSq = dot(baseXZ, baseXZ);
        vec2 direction = (horizSpeedSq > 1e-8) ? (baseXZ * inversesqrt(horizSpeedSq)) : vec2(0.0);
        return baseXZ * (1.0 + halfGust * nx) + direction * (nx * halfAmp);
    }

    float nz = NatureWindNoise2D(vec2(scaledXZ.x - ts * 0.6 + 53.9, scaledXZ.y + ts * 0.5 - yOff));

    return vec2(
        baseVelocity.x * (1.0 + halfGust * nx) + nx * halfAmp,
        baseVelocity.z * (1.0 + halfGust * nz) + nz * halfAmp
    );
}

vec2 NatureVegetationWindBend(vec3 worldPosition, vec2 phaseUV,
                              float time, float compliance, float maxBend)
{
    // Avoid cache reads and procedural noise for a fully rigid/disabled blade.
    if (compliance <= 1e-6 || maxBend <= 1e-5)
        return vec2(0.0);
    vec2 velocity = NatureGlobalWindXZ(
        worldPosition, max(0.0, time - u_natureWindResponse.x));
    if (dot(velocity, velocity) <= 1e-8)
        return vec2(0.0);

    // speed * normalize(velocity) == velocity. Both axial and transverse
    // components share that factor, so no per-vertex wind normalization.
    // Spatially coherent ~2.4m cluster wind phase breaks synchronized parallel stripes
    // while keeping both lit and TAA velocity shaders 100% bit-synchronized.
    vec2 clId = floor(worldPosition.xz * 0.42);
    vec2 clP = fract(clId * vec2(0.1031, 0.1030));
    clP += dot(clP, clP.yx + 33.33);
    float clRand = fract((clP.x + clP.y) * clP.x);
    vec2 bend = velocity * (compliance * (0.88 + 0.24 * clRand));
    if (u_natureWindResponse.y != 0.0) {
        float phase = mod(time * u_natureWindResponse.z, 6283.185307)
                    + dot(worldPosition.xz, vec2(0.55, -0.45))
                    + clRand * 3.4557519
                    + dot(phaseUV, vec2(6.2831853, 3.1415926));
        float s1 = sin(phase);
        float c1 = cos(phase);
        float flutterScale = s1 * u_natureWindResponse.y;
        float axialScale = 1.0 + flutterScale * (0.38 + 0.24 * c1);
        float lateralScale = flutterScale * (0.92 + 0.52 * c1);
        vec2 transverse = vec2(-bend.y, bend.x);
        bend = bend * axialScale + transverse * lateralScale;
    }

    // [TỐI ƯU ALU]: Chỉ tính inversesqrt(dispSq) khi độ uốn thực sự vượt ngưỡng kneeStart (70% maxBend)
    float dispSq = dot(bend, bend);
    float kneeStart = maxBend * 0.70;
    if (dispSq > kneeStart * kneeStart) {
        float invDisp = inversesqrt(dispSq);
        float dispLen = dispSq * invDisp;
        float span = max(maxBend - kneeStart, 1e-5);
        float excess = (dispLen - kneeStart) / span;
        float softLen = kneeStart + span * (excess / (1.0 + excess));
        bend *= (softLen * invDisp);
    }
    return bend;
}
