#version 330

#ifdef GL_ES
precision highp float;
#endif

// AAA Phase 2 — Ground-Truth Ambient Occlusion (GTAO) + Bent Normals.
// Reads Thin G-Buffer world normals when available (u_hasGBufferNormals > 0.5)
// and falls back seamlessly to one-sided depth-derivative normal reconstruction.
// Output RGBA8:
//   .r  = scalar visibility [0.25..1.0] (backward-compatible with legacy readers)
//   .gb = Octahedral-encoded world-space Bent Normal [0..1] (for IBL diffuse/specular)
//   .a  = 1.0

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;          // Positive linear view-Z, matching the AO grid
uniform sampler2D u_gbufferNormalRM; // Optional Thin G-Buffer RT0 (.rg = Oct World Normal)
uniform float     u_hasGBufferNormals;
uniform mat4      u_viewMatrix;      // World -> View rotation (upper 3x3)
uniform mat4      u_invViewMatrix;   // View -> World rotation (upper 3x3)
uniform vec2 u_texelSize;
uniform vec2 u_projScale;   // tan(fovY/2) * scene aspect, tan(fovY/2)
uniform float u_radius;
uniform float u_contactRadius;
uniform float u_bias;
uniform float u_maxSteps;

const float PI = 3.14159265359;
const float HALF_PI = 1.57079632679;

bool ValidDepth(float z)
{
    return z > 0.01 && z < 220.0;
}

vec2 SnapUV(vec2 uv)
{
    vec2 pixel = floor(uv / u_texelSize) + 0.5;
    return clamp(pixel * u_texelSize, 0.5 * u_texelSize,
                 1.0 - 0.5 * u_texelSize);
}

vec3 GtaoOctDecode(vec2 e)
{
    vec2 f = e * 2.0 - 1.0;
    vec3 n = vec3(f.x, f.y, 1.0 - abs(f.x) - abs(f.y));
    float t = max(-n.z, 0.0);
    n.x += (n.x >= 0.0) ? -t : t;
    n.y += (n.y >= 0.0) ? -t : t;
    return normalize(n);
}

vec2 GtaoOctEncode(vec3 n)
{
    float l1 = abs(n.x) + abs(n.y) + abs(n.z);
    vec2 p = n.xy / max(l1, 1e-6);
    if (n.z < 0.0) {
        vec2 sgn = vec2(p.x >= 0.0 ? 1.0 : -1.0, p.y >= 0.0 ? 1.0 : -1.0);
        p = (1.0 - abs(p.yx)) * sgn;
    }
    return p * 0.5 + 0.5;
}

vec3 ReconstructViewPos(vec2 uv, float z)
{
    return vec3((uv * 2.0 - 1.0) * u_projScale * z, -z);
}

vec3 ReconstructViewNormal(vec2 uv, vec3 p, float z, vec3 viewDir,
                           out float zl, out float zr, out float zd, out float zu)
{
    vec2 l = SnapUV(uv - vec2(u_texelSize.x, 0.0));
    vec2 r = SnapUV(uv + vec2(u_texelSize.x, 0.0));
    vec2 d = SnapUV(uv - vec2(0.0, u_texelSize.y));
    vec2 u = SnapUV(uv + vec2(0.0, u_texelSize.y));
    zl = textureLod(texture0, l, 0.0).r;
    zr = textureLod(texture0, r, 0.0).r;
    zd = textureLod(texture0, d, 0.0).r;
    zu = textureLod(texture0, u, 0.0).r;
    float el = (l.x < uv.x && ValidDepth(zl)) ? abs(zl - z) : 1e20;
    float er = (r.x > uv.x && ValidDepth(zr)) ? abs(zr - z) : 1e20;
    float ed = (d.y < uv.y && ValidDepth(zd)) ? abs(zd - z) : 1e20;
    float eu = (u.y > uv.y && ValidDepth(zu)) ? abs(zu - z) : 1e20;
    if (min(el, er) >= 1e19 || min(ed, eu) >= 1e19) return viewDir;
    vec3 dx = er < el ? ReconstructViewPos(r, zr) - p : p - ReconstructViewPos(l, zl);
    vec3 dy = eu < ed ? ReconstructViewPos(u, zu) - p : p - ReconstructViewPos(d, zd);
    dx *= inversesqrt(max(dot(dx, dx), 1e-20));
    dy *= inversesqrt(max(dot(dy, dy), 1e-20));
    vec3 n = cross(dx, dy);
    float n2 = dot(n, n);
    if (!(n2 > 1e-6)) return viewDir;
    n *= inversesqrt(n2);
    return dot(n, viewDir) < 0.0 ? -n : n;
}

float SearchHorizon(vec2 uv, vec2 offset, vec3 p, vec3 n, vec3 v,
                    float invR2, float bias, float baseCos, float horizon)
{
    vec2 q = uv + offset;
    if (any(lessThan(q, vec2(0.0))) || any(greaterThanEqual(q, vec2(1.0)))) return horizon;
    q = SnapUV(q);
    float z = textureLod(texture0, q, 0.0).r;
    if (!ValidDepth(z)) return horizon;
    vec3 delta = ReconstructViewPos(q, z) - p;
    float d2 = dot(delta, delta);
    if (!(d2 > 1e-8 && d2 * invR2 < 1.0)) return horizon;
    float invD = inversesqrt(d2);
    if (dot(delta, n) * invD <= bias) return horizon;
    float falloff = 1.0 - d2 * invR2;
    if (u_contactRadius > u_radius) {
        float contact = max(1.0 - d2 / (u_contactRadius * u_contactRadius), 0.0);
        falloff = max(falloff, contact * 0.88);
    }
    float candidate = clamp(dot(delta, v) * invD - bias, -1.0, 1.0);
    return max(horizon, mix(baseCos, candidate, falloff));
}

float ArcIntegralExact(float h, float cosN, float sinN, float cos2hMinusN)
{
    return 0.25 * (cosN + 2.0 * h * sinN - cos2hMinusN);
}

void main()
{
    vec2 uv = SnapUV(fragTexCoord);
    float z = textureLod(texture0, uv, 0.0).r;
    bool detailed = u_contactRadius > 0.0;
    float endDepth = detailed ? 96.0 : 76.0;
    vec2 defaultBentOct = vec2(0.5, 1.0); // +Y world up
    if (!ValidDepth(z) || z >= endDepth || !(u_radius > 0.0)) {
        finalColor = vec4(1.0, defaultBentOct, 1.0);
        return;
    }
    float distFade = 1.0 - smoothstep(detailed ? 54.0 : 40.0, endDepth, z);
    float radiusPx = min(0.5 * u_radius / max(z * u_projScale.y, 0.0001) / u_texelSize.y,
                         (detailed ? 0.11 : 0.075) / u_texelSize.y);
    float pixelFade = smoothstep(0.75, 2.0, radiusPx);
    if (radiusPx <= 0.75) {
        finalColor = vec4(1.0, defaultBentOct, 1.0);
        return;
    }
    int maxSteps = (u_maxSteps > 0.5) ? int(u_maxSteps + 0.5) : 3;
    int steps = min(maxSteps, radiusPx < 2.5 ? 1 : (radiusPx < 5.0 ? 2 : int(ceil(radiusPx * 0.5))));
    // 2 IGN-rotated slices x 4 steps/dir = 16 taps on Ultra (SIGGRAPH 2016 GTAO shipping preset)
    // paired with bilateral denoise preserves contact grounding at ~3.5x lower bandwidth.
    int slices = maxSteps >= 6 ? 3 : 2;
    vec2 rotation = slices == 2 ? vec2(0.0, 1.0) : vec2(0.5, 0.866025404);
    vec3 p = ReconstructViewPos(uv, z);
    vec3 v = normalize(-p);

    // Prefer exact Thin G-Buffer world normals when available (zero depth-derivative noise)
    vec3 normal = v;
    bool hasGbNormal = false;
    if (u_hasGBufferNormals > 0.5) {
        vec4 gb = textureLod(u_gbufferNormalRM, uv, 0.0);
        if (gb.b > 0.001) {
            vec3 wn = GtaoOctDecode(gb.rg);
            vec3 vn = normalize(mat3(u_viewMatrix) * wn);
            if (dot(vn, v) > -0.15) {
                normal = vn;
                hasGbNormal = true;
            }
        }
    }
    // Suppress false screen-space GTAO speckle on thin 1-2 px grass blades & foliage needles:
    // Real architectural corners (walls, eaves, fences, floor crevices) are CONCAVE (neighbors
    // closer than z, so min(zN - z) <= 0), whereas thin grass blades protrude CONVEXLY out in
    // front of background terrain (both sides farther: min(zl - z, zr - z) > 0.03 m).
    float foliageWeight = 1.0;
    if (!hasGbNormal) {
        // The foliage test uses the same snapped depth cross as the normal.
        float zl, zr, zd, zu;
        normal = ReconstructViewNormal(uv, p, z, v, zl, zr, zd, zu);
        float convexX = min(zl - z, zr - z);
        float convexY = min(zd - z, zu - z);
        float convexSpike = max(convexX, convexY);
        // Also catch terrain pixels nestled right between thin protruding blades (both sides
        // jump sharply closer by 0.04..0.50 m without forming a continuous solid wall plane).
        float concavePinch = min(max(z - zl, 0.0), max(z - zr, 0.0));
        float concavePinchY = min(max(z - zd, 0.0), max(z - zu, 0.0));
        float microValley = max(concavePinch, concavePinchY);
        float thinBlade = smoothstep(0.025, 0.14, convexSpike);
        float bladeGap  = smoothstep(0.035, 0.18, microValley) * (1.0 - smoothstep(0.55, 1.40, microValley));
        foliageWeight = 1.0 - clamp(max(thinBlade, bladeGap * 0.85), 0.0, 1.0) * 0.85;
    }

    float invR2 = 1.0 / max(u_radius * u_radius, 1e-6);
    float bias = clamp(u_bias, 0.0, 0.25);

    float ign = fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(0.06711056, 0.00583715))));
    float jitter = fract(ign * 7.31 + 0.37);
    float a = ign * PI;
    vec2 direction = vec2(cos(a), sin(a));
    float visible = 0.0, unoccluded = 0.0;
    vec3 bentViewAcc = vec3(0.0);

    for (int slice = 0; slice < 4; ++slice) {
        if (slice >= slices) break;
        vec3 axis = vec3(direction * u_texelSize * u_projScale, 0.0);
        axis *= inversesqrt(max(dot(axis, axis), 1e-20));
        vec3 t = normalize(axis - v * dot(axis, v));
        float nv = max(dot(normal, v), 0.0), nt = dot(normal, t);
        float projectedLength = sqrt(nv * nv + nt * nt);
        if (projectedLength > 1e-5) {
            float cosN = nv / projectedLength, sinN = nt / projectedLength;
            float n = atan(sinN, cosN);
            float basePos = -sinN, baseNeg = sinN;
            float hp = basePos, hn = baseNeg;
            for (int st = 0; st < 8; ++st) {
                if (st >= steps) break;
                float f = (float(st) + 0.65 + 0.35 * jitter) / float(steps);
                float r = min(radiusPx, 1.0 + max(radiusPx - 1.0, 0.0) * (radiusPx >= 5.0 ? f * f : f));
                if (detailed && st == 0) r = 1.0;
                vec2 offset = direction * u_texelSize * r;
                hp = SearchHorizon(uv, offset, p, normal, v, invR2, bias, basePos, hp);
                hn = SearchHorizon(uv, -offset, p, normal, v, invR2, bias, baseNeg, hn);
            }
            // If neither horizon moved, the two clamped arc integrals sum to
            // cos(n) + n*sin(n) and their midpoint is n. Reuse the basis.
            if (hp == basePos && hn == baseNeg) {
                float clearVis = cosN + n * sinN;
                visible += projectedLength * clearVis;
                unoccluded += projectedLength;
                bentViewAcc += (v * cosN + t * sinN) * (projectedLength * max(clearVis, 0.05));
            } else {
                float hRawPos = acos(clamp(hp, -1.0, 1.0));
                float hLimitPos = n + HALF_PI;
                float hPos, cos2Pos;
                if (hRawPos < hLimitPos) {
                    hPos = hRawPos;
                    float cp = clamp(hp, -1.0, 1.0);
                    float sp = sqrt(max(1.0 - cp * cp, 0.0));
                    cos2Pos = (2.0 * cp * cp - 1.0) * cosN + (2.0 * cp * sp) * sinN;
                } else {
                    hPos = hLimitPos;
                    cos2Pos = -cosN;
                }
                float hRawNeg = -acos(clamp(hn, -1.0, 1.0));
                float hLimitNeg = n - HALF_PI;
                float hNeg, cos2Neg;
                if (hRawNeg > hLimitNeg) {
                    hNeg = hRawNeg;
                    float cn = clamp(hn, -1.0, 1.0);
                    float sn = sqrt(max(1.0 - cn * cn, 0.0));
                    cos2Neg = (2.0 * cn * cn - 1.0) * cosN - (2.0 * cn * sn) * sinN;
                } else {
                    hNeg = hLimitNeg;
                    cos2Neg = -cosN;
                }
                float sliceVis = ArcIntegralExact(hPos, cosN, sinN, cos2Pos)
                               + ArcIntegralExact(-hNeg, cosN, -sinN, cos2Neg);
                visible += projectedLength * max(sliceVis, 0.0);
                unoccluded += projectedLength;

                // Jiménez (SIGGRAPH 2016) bent normal midpoint direction within unoccluded cone
                float bentAngle = 0.5 * (hPos + hNeg);
                vec3 sliceBent = v * cos(bentAngle) + t * sin(bentAngle);
                bentViewAcc += sliceBent * (projectedLength * max(sliceVis, 0.05));
            }
        }
        direction = vec2(direction.x * rotation.x - direction.y * rotation.y,
                         direction.x * rotation.y + direction.y * rotation.x);
    }

    float rawAO = unoccluded > 1e-5 ? clamp(visible / unoccluded, 0.0, 1.0) : 1.0;
    float ao = mix(1.0, max(rawAO, 0.25), distFade * pixelFade * foliageWeight);

    vec3 bentView = (dot(bentViewAcc, bentViewAcc) > 1e-6) ? normalize(bentViewAcc) : normal;
    bentView = normalize(mix(normal, bentView, distFade * pixelFade));
    vec3 bentWorld = normalize(mat3(u_invViewMatrix) * bentView);
    vec2 bentOct = GtaoOctEncode(bentWorld);

    finalColor = vec4(ao, bentOct.x, bentOct.y, 1.0);
}
