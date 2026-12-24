#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"

// ── VFX_ComposeRuneCircle — Cổ Ấn Vạn Pháp (WebGL2 Analytic SDF Edition) ────
// Upgraded from the dual-1024 CPU raster sheet to the WebGL2 6-band analytic
// SDF architecture with single tileable Voronoi+FBM+grain noise (texture0):
//   - 6 counter-rotating concentric bands (core seal, inner script, 5-fold/
//     variant sacred motif, diamond chain, great rune ring, 120-tick rim).
//   - All 6 Wuxing variants keep distinct sacred geometry at infinite sharpness
//     (zero bake VRAM, zero 8-bit SDF banding, automatic fwidth AA).
//   - Erosion / wobble / patina / pitting + Voronoi cracks + carved stone slab
//     mode with bevel-lip lighting, recessed seams, and rune bounce light.
//   - Organic core->rim percolation summon (pre-warm coals + molten ignite
//     front) and rim->core radial-weighted dissolve (blazing burn edge).
//   - Tilted 3D holographic lifted aura + 3-kind velocity-aligned HDR sparks.
//   - Separate BODY (BLEND_ALPHA) & EMISSION (BLEND_ALPHA_PREMULTIPLY) passes
//     for high contrast on both dark night arenas and bright daylight scenery.

in vec4 fragColor;

uniform sampler2D texture0;     // 512x512 seamless: R=fbmA, G=fbmB, B=voronoiEdge, A=grain
uniform vec4 u_colHot;          // linear hot core RGB
uniform vec4 u_colMid;          // linear saturated elemental mid RGB
uniform vec4 u_colDeep;         // linear deep ember/shadow RGB
uniform vec4 u_elemParams;      // x: flicker, y: waveSpeed, z: buoyancy, w: haloScale
uniform vec4 u_life;            // x: timeWrapped, y: spin, z: reveal (0..1), w: dissolve (0..1)
uniform vec4 u_surface;         // x: erosion, y: cracks, z: stone, w: glowGain
uniform vec4 u_mode;            // x: passMode (0=BODY,1=EMIT), y: layerMode (0=disc,2=sparks), z: variant, w: maxBandR
uniform vec4 u_view;            // x: quadExt, y: tiltNorm (0..1), z: parallaxLiftH, w: outerFade
uniform vec4 u_camLocal;        // xyz: camera position in seal local frame / radius, w: 1.0

const float RC_TAU        = 6.28318530718;
const float RC_HALF_PI    = 1.57079632679;
const float RC_NOISE_SIZE = 512.0;

mat2 rc_rot(float a)
{
    float c = cos(a);
    float s = sin(a);
    return mat2(c, s, -s, c);
}

float rc_lodFor(float px, float scale)
{
    return max(log2(max(px * scale * RC_NOISE_SIZE, 1e-4)), 0.0);
}

float rc_bandSpin(int b)
{
    if (b == 0) return -0.22;
    if (b == 1) return  0.14;
    if (b == 2) return -0.045;
    if (b == 3) return  0.10;
    if (b == 4) return -0.075;
    return 0.035;
}

vec2 rc_bandBounds(int b)
{
    if (b == 0) return vec2(0.000, 0.255);
    if (b == 1) return vec2(0.255, 0.392);
    if (b == 2) return vec2(0.392, 0.736);
    if (b == 3) return vec2(0.736, 0.776);
    if (b == 4) return vec2(0.776, 0.935);
    return vec2(0.935, 1.055);
}

int rc_bandIndex(float r)
{
    if (r < 0.255) return 0;
    if (r < 0.392) return 1;
    if (r < 0.736) return 2;
    if (r < 0.776) return 3;
    if (r < 0.935) return 4;
    return 5;
}

// Reuses shared VFX_EmissiveFilmicHDR from vfx_composite.glsl (kept under
// rc_webToEngineHdr so existing call sites stay concise).
vec3 rc_webToEngineHdr(vec3 webLin, float hdrBoost)
{
    return VFX_EmissiveFilmicHDR(webLin, 1.0 / 1.50, hdrBoost);
}

// Keep sRGB/linear pigments saturated across bright daylight ACES compression.
vec3 rc_vividPigment(vec3 c, float power, float gain)
{
    return pow(max(c, vec3(0.0)), vec3(power)) * gain;
}

// Physical blackbody heat ramp (deep -> saturated mid -> hot highlight -> core peak).
vec3 physicalHeatRamp(float h, vec3 cDeep, vec3 cMid, vec3 cCore)
{
    vec3 col = mix(vec3(0.0), cDeep, smoothstep(0.02, 0.26, h));
    col = mix(col, cMid, smoothstep(0.24, 0.66, h));
    vec3 hotGold = mix(cMid * 1.45, cCore, 0.42);
    col = mix(col, hotGold, smoothstep(0.64, 0.88, h));
    col = mix(col, cCore * 1.45, smoothstep(0.88, 1.26, h));
    return col;
}

float rc_sdSeg(vec2 p, vec2 a, vec2 b)
{
    vec2 pa = p - a;
    vec2 ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-8), 0.0, 1.0);
    return length(pa - ba * h);
}

uint rc_pcg(uint v)
{
    uint s = v * 747796405u + 2891336453u;
    uint w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    return (w >> 22u) ^ w;
}

float rc_rnd(inout uint s)
{
    s = rc_pcg(s);
    return float(s >> 8u) * (1.0 / 16777216.0);
}

void rc_add(inout vec2 acc, float d, float gain)
{
    if (d < acc.x) acc = vec2(d, gain);
}

float rc_runeAngular(vec2 p, vec2 hs, uint seed)
{
    uint s = seed;
    float stem = (floor(rc_rnd(s) * 3.0) - 1.0) * 0.5;
    float d = rc_sdSeg(p, vec2(stem, -1.0) * hs, vec2(stem, 1.0) * hs);
    for (int i = 0; i < 3; i++)
    {
        float y0 = (floor(rc_rnd(s) * 5.0) - 2.0) * 0.5;
        float side = rc_rnd(s) < 0.5 ? -1.0 : 1.0;
        if (stem < -0.1) side = 1.0;
        if (stem > 0.1) side = -1.0;
        float x1 = clamp(stem + side * (0.7 + 0.6 * rc_rnd(s)), -1.0, 1.0);
        float y1 = clamp(y0 + (floor(rc_rnd(s) * 3.0) - 1.0) * 0.55, -1.0, 1.0);
        vec2 b = vec2(x1, y1) * hs;
        d = min(d, rc_sdSeg(p, vec2(stem, y0) * hs, b));
        if (rc_rnd(s) < 0.28)
        {
            d = min(d, rc_sdSeg(p, b, vec2(x1, y1 > 0.0 ? y1 - 0.6 : y1 + 0.6) * hs));
        }
    }
    if (rc_rnd(s) < 0.4)
    {
        vec2 c = vec2(stem > 0.1 ? -0.8 : 0.85, (rc_rnd(s) - 0.5) * 1.5) * hs;
        d = min(d, length(p - c) - hs.x * 0.14);
    }
    return d;
}

float rc_runeSeal(vec2 p, float size, uint seed)
{
    uint s = seed;
    float d = 1e3;
    for (int i = 0; i < 3; i++)
    {
        float y = 0.8 - float(i) * 0.62;
        float w = 0.3 + 0.6 * rc_rnd(s);
        d = min(d, rc_sdSeg(p, vec2(-w, y) * size, vec2(w, y) * size));
        if (rc_rnd(s) < 0.55)
        {
            float x = rc_rnd(s) < 0.5 ? -w : w;
            d = min(d, rc_sdSeg(p, vec2(x, y) * size, vec2(x, y - 0.42) * size));
        }
    }
    float x0 = (floor(rc_rnd(s) * 3.0) - 1.0) * 0.28;
    d = min(d, rc_sdSeg(p, vec2(x0, 1.05) * size, vec2(x0, -1.0) * size));
    d = min(d, rc_sdSeg(p, vec2(x0, -0.45) * size, vec2(x0 - 0.65, -1.0) * size));
    if (rc_rnd(s) < 0.6)
    {
        d = min(d, rc_sdSeg(p, vec2(x0, -0.45) * size, vec2(x0 + 0.65, -1.0) * size));
    }
    return d;
}

// Regular N-gon signed distance approximation (for octagon / hexagram edges).
float rc_sdPolygonOutline(vec2 p, float radius, int sides, float rotOff)
{
    float stepA = RC_TAU / float(sides);
    float d = 1e3;
    for (int i = 0; i < 8; i++)
    {
        if (i >= sides) break;
        float a0 = rotOff + float(i) * stepA;
        float a1 = rotOff + float(i + 1) * stepA;
        d = min(d, rc_sdSeg(p, vec2(cos(a0), sin(a0)) * radius,
                               vec2(cos(a1), sin(a1)) * radius));
    }
    return d;
}

// Band 0: Core Sacred Geometry (r < 0.255)
vec2 rc_bandCore(vec2 q, float r, float a, int variant)
{
    vec2 acc = vec2(1e3, 0.0);
    rc_add(acc, abs(r - 0.236) - 0.0014, 0.6);
    rc_add(acc, abs(r - 0.214) - 0.0042, 1.0);

    if (variant == 1)
    {
        // BAT QUAI: Taiji circle + S-divider + Yin/Yang eyes
        rc_add(acc, abs(r - 0.148) - 0.0036, 1.1);
        if (r < 0.148)
        {
            float dTop = abs(length(q - vec2(0.0,  0.074)) - 0.074);
            float dBot = abs(length(q - vec2(0.0, -0.074)) - 0.074);
            float sCurve = min(max(dTop, -q.x), max(dBot, q.x));
            rc_add(acc, sCurve - 0.0030, 1.05);
            rc_add(acc, abs(length(q - vec2(0.0,  0.074)) - 0.020) - 0.0028, 1.2);
            rc_add(acc, length(q - vec2(0.0, -0.074)) - 0.020, 1.15);
        }
        float k = floor(a / RC_TAU * 8.0 + 0.5) * RC_TAU / 8.0;
        rc_add(acc, length(q - 0.184 * vec2(cos(k), sin(k))) - 0.0054, 1.0);
        return acc;
    }

    if (variant == 2)
    {
        // TRU TIEN: 4-point sword compass star + dual diamond core
        float dStar = abs(rc_sdPolygonOutline(q, 0.155, 4, 0.0)) - 0.0028;
        float dStar2 = abs(rc_sdPolygonOutline(q, 0.155, 4, RC_HALF_PI * 0.5)) - 0.0024;
        rc_add(acc, dStar, 1.05);
        rc_add(acc, dStar2, 0.90);
        rc_add(acc, rc_sdSeg(q, vec2(-0.205, 0.0), vec2(0.205, 0.0)) - 0.0018, 0.72);
        rc_add(acc, rc_sdSeg(q, vec2(0.0, -0.205), vec2(0.0, 0.205)) - 0.0018, 0.72);
        if (r < 0.072)
        {
            acc = vec2(1e3, 0.0);
            rc_add(acc, abs(r - 0.064) - 0.0034, 1.15);
            rc_add(acc, rc_runeSeal(q, 0.031, 317u) - 0.0036, 1.35);
        }
        return acc;
    }

    if (variant == 4)
    {
        // U MINH: Twin hexagram triangles in core
        float triA = -1e3;
        float triB = -1e3;
        for (int i = 0; i < 3; i++)
        {
            float an = -RC_HALF_PI + float(i) * RC_TAU / 3.0;
            triA = max(triA, dot(q, vec2(cos(an), sin(an))) - 0.095);
            float bn = RC_HALF_PI + float(i) * RC_TAU / 3.0;
            triB = max(triB, dot(q, vec2(cos(bn), sin(bn))) - 0.095);
        }
        rc_add(acc, abs(triA) - 0.0028, 0.95);
        rc_add(acc, abs(triB) - 0.0028, 0.95);
        float k = floor(a / RC_TAU * 6.0 + 0.5) * RC_TAU / 6.0;
        rc_add(acc, length(q - 0.175 * vec2(cos(k), sin(k))) - 0.0058, 1.1);
        if (r < 0.072)
        {
            acc = vec2(1e3, 0.0);
            rc_add(acc, abs(r - 0.064) - 0.0034, 1.15);
            rc_add(acc, rc_runeSeal(q, 0.030, 523u) - 0.0036, 1.35);
        }
        return acc;
    }

    if (variant == 5)
    {
        // TINH TU: Eccentric astrolabe orbit + crosshair + star seal
        rc_add(acc, abs(length(q - vec2(0.028, -0.020)) - 0.142) - 0.0026, 0.95);
        rc_add(acc, abs(length(q - vec2(-0.024, 0.022)) - 0.118) - 0.0018, 0.72);
        float k = floor(a / RC_TAU * 7.0 + 0.5) * RC_TAU / 7.0;
        rc_add(acc, length(q - 0.178 * vec2(cos(k), sin(k))) - 0.0062, 1.15);
        if (r < 0.072)
        {
            acc = vec2(1e3, 0.0);
            rc_add(acc, abs(r - 0.064) - 0.0034, 1.15);
            rc_add(acc, rc_runeSeal(q, 0.030, 631u) - 0.0036, 1.35);
        }
        return acc;
    }

    // PHAN THIEN (0, exact WebGL2 HTML) & HUYET SAT (3, inverted triangle)
    float baseAng = (variant == 3) ? RC_HALF_PI : -RC_HALF_PI;
    float tri = -1e3;
    for (int i = 0; i < 3; i++)
    {
        float an = baseAng + float(i) * RC_TAU / 3.0;
        vec2 n = vec2(cos(an), sin(an));
        tri = max(tri, dot(q, n) - 0.105);
        vec2 c = -n * 0.078;
        rc_add(acc, max(abs(length(q - c) - 0.122) - 0.0018, r - 0.205), 0.65);
    }
    rc_add(acc, abs(tri) - 0.0030, 0.95);
    float k = floor(a / RC_TAU * 6.0 + 0.5) * RC_TAU / 6.0;
    rc_add(acc, length(q - 0.17 * vec2(cos(k), sin(k))) - 0.0062, 1.1);
    if (r < 0.072)
    {
        acc = vec2(1e3, 0.0);
        rc_add(acc, abs(r - 0.064) - 0.0036, 1.15);
        uint s = (variant == 3) ? 421u : 911u;
        rc_add(acc, rc_runeSeal(q, 0.031, s) - 0.0038, 1.35);
    }
    return acc;
}

// Band 1: Inner Script / Trigrams / Sawtooth / Mirror Arcs (0.255..0.392)
vec2 rc_bandInner(vec2 q, float r, float a, int variant)
{
    vec2 acc = vec2(1e3, 0.0);
    rc_add(acc, abs(r - 0.379) - 0.0030, 1.0);
    rc_add(acc, abs(r - 0.364) - 0.0010, 0.5);
    rc_add(acc, abs(r - 0.272) - 0.0040, 1.0);

    if (variant == 1)
    {
        // BAT QUAI: 8 authentic 3-bar Bagua trigrams
        const float N = 8.0;
        float cell = floor(a / RC_TAU * N);
        int idx = int(mod(cell, N));
        vec2 lp = vec2((a - (cell + 0.5) * RC_TAU / N) * r, r - 0.320);
        for (int b = 0; b < 3; b++)
        {
            float ly = (float(b) - 1.0) * 0.017;
            int bit = (idx >> b) & 1;
            if (bit == 1)
            {
                rc_add(acc, rc_sdSeg(lp, vec2(-0.044, ly), vec2(0.044, ly)) - 0.0038, 1.2);
            }
            else
            {
                rc_add(acc, rc_sdSeg(lp, vec2(-0.044, ly), vec2(-0.009, ly)) - 0.0038, 1.2);
                rc_add(acc, rc_sdSeg(lp, vec2( 0.009, ly), vec2( 0.044, ly)) - 0.0038, 1.2);
            }
        }
        float ks = floor(a / RC_TAU * N + 0.5);
        vec2 ls = vec2((a - ks * RC_TAU / N) * r, r - 0.320);
        rc_add(acc, abs(abs(ls.x) * 1.25 + abs(ls.y) - 0.022) - 0.0024, 1.15);
        return acc;
    }

    if (variant == 3)
    {
        // HUYET SAT: Sawtooth ring around inner rail
        float saw = abs(fract(a * 36.0 / RC_TAU) - 0.5) * 0.036;
        rc_add(acc, abs(r - (0.352 + saw)) - 0.0018, 0.85);
    }
    else if (variant == 4)
    {
        // U MINH: 12 scalloped jade mirror arcs along r=0.355
        float u = (fract(a * 12.0 / RC_TAU) - 0.5) * 0.175;
        float arcR = 0.350 + 0.014 * (1.0 - clamp(u * u * 130.0, 0.0, 1.0));
        rc_add(acc, abs(r - arcR) - 0.0020, 0.90);
    }

    const float N = 24.0;
    float cell = floor(a / RC_TAU * N);
    float idx = mod(cell, N);
    vec2 lp = vec2((a - (cell + 0.5) * RC_TAU / N) * r, r - 0.319);
    if (mod(idx, 6.0) == 0.0)
    {
        rc_add(acc, abs(abs(lp.x) * 1.3 + abs(lp.y) - 0.024) - 0.0026, 1.2);
        rc_add(acc, length(lp) - 0.006, 1.2);
    }
    else
    {
        uint seedBase = 101u + uint(variant) * 97u;
        rc_add(acc, rc_runeAngular(lp, vec2(0.0185, 0.027), uint(idx) * 31u + seedBase) - 0.0028, 1.1);
    }
    return acc;
}

// Band 2: Great Sacred Array (0.392..0.736)
vec2 rc_bandFive(vec2 q, float r, float a, int variant)
{
    vec2 acc = vec2(1e3, 0.0);
    const float R = 0.650;
    rc_add(acc, abs(r - 0.718) - 0.0030, 0.85);
    rc_add(acc, abs(r - R) - 0.0016, 0.6);
    rc_add(acc, abs(r - 0.404) - 0.0014, 0.55);
    float dash = (abs(fract(a * 45.0 / RC_TAU) - 0.5) - 0.28) * r * RC_TAU / 45.0;
    rc_add(acc, max(abs(r - 0.700) - 0.0050, dash), 0.55);

    if (variant == 1)
    {
        // BAT QUAI: Double rotated octagon + 8 vertex seals
        const float STEP = RC_TAU / 8.0;
        rc_add(acc, abs(rc_sdPolygonOutline(q, 0.650, 8, 0.0)) - 0.0032, 0.95);
        rc_add(acc, abs(rc_sdPolygonOutline(q, 0.650, 8, STEP * 0.5)) - 0.0026, 0.85);
        rc_add(acc, abs(rc_sdPolygonOutline(q, 0.515, 8, 0.0)) - 0.0018, 0.65);

        float k = floor(a / STEP + 0.5);
        float ak = k * STEP;
        vec2 lp = rc_rot(RC_HALF_PI - ak) * q - vec2(0.0, R);
        float md = length(lp);
        if (md < 0.078)
        {
            acc = vec2(1e3, 0.0);
            rc_add(acc, abs(md - 0.072) - 0.0038, 1.2);
            rc_add(acc, abs(md - 0.059) - 0.0012, 0.6);
            rc_add(acc, rc_runeSeal(lp, 0.029, uint(mod(k, 8.0)) * 53u + 211u) - 0.0034, 1.35);
        }
        return acc;
    }

    if (variant == 2)
    {
        // TRU TIEN: 8 geometric flying sword blades + 8 guard seals
        const float STEP = RC_TAU / 8.0;
        rc_add(acc, abs(r - 0.515) - 0.0020, 0.65);
        float k = floor(a / STEP + 0.5);
        float ak = k * STEP;
        vec2 lp = rc_rot(RC_HALF_PI - ak) * q;
        // Blade tip at y=0.712, edges flare at y=0.510, guard at y=0.478, hilt to y=0.415
        float dL = rc_sdSeg(lp, vec2(0.0, 0.712), vec2(-0.022, 0.505));
        float dR = rc_sdSeg(lp, vec2(0.0, 0.712), vec2( 0.022, 0.505));
        float dBL = rc_sdSeg(lp, vec2(-0.022, 0.505), vec2(-0.015, 0.455));
        float dBR = rc_sdSeg(lp, vec2( 0.022, 0.505), vec2( 0.015, 0.455));
        float dSpine = rc_sdSeg(lp, vec2(0.0, 0.706), vec2(0.0, 0.418));
        float dGuard = rc_sdSeg(lp, vec2(-0.044, 0.472), vec2(0.044, 0.472));
        rc_add(acc, min(min(dL, dR), min(dBL, dBR)) - 0.0028, 1.10);
        rc_add(acc, dSpine - 0.0022, 1.25);
        rc_add(acc, dGuard - 0.0032, 1.15);
        vec2 sc = lp - vec2(0.0, 0.422);
        rc_add(acc, abs(length(sc) - 0.018) - 0.0020, 1.0);

        float km = floor(a / STEP);
        float am = (km + 0.5) * STEP;
        vec2 lm = rc_rot(RC_HALF_PI - am) * q - vec2(0.0, 0.585);
        if (length(lm) < 0.064)
        {
            acc = vec2(1e3, 0.0);
            rc_add(acc, abs(length(lm) - 0.056) - 0.0024, 0.95);
            rc_add(acc, rc_runeAngular(lm, vec2(0.020, 0.030), uint(mod(km, 8.0)) * 23u + 317u) - 0.0028, 1.15);
        }
        return acc;
    }

    if (variant == 4)
    {
        // U MINH: 6-pointed Hexagram + 6 vertex seals + 6 mid-point medallions
        const float STEP = RC_TAU / 6.0;
        for (int s = 0; s < 2; s++)
        {
            float baseA = (s == 0) ? RC_HALF_PI : -RC_HALF_PI;
            float tri = -1e3;
            for (int i = 0; i < 3; i++)
            {
                float an = baseA + float(i) * RC_TAU / 3.0;
                vec2 n = vec2(cos(an), sin(an));
                tri = max(tri, dot(q, n) - R * 0.50);
            }
            rc_add(acc, max(abs(abs(tri) - 0.0068) - 0.0016, 0.404 - r), 0.88);
        }
        float km = floor((a - RC_HALF_PI) / STEP);
        float am = RC_HALF_PI + (km + 0.5) * STEP;
        vec2 lm = rc_rot(RC_HALF_PI - am) * q - vec2(0.0, 0.548);
        if (length(lm) < 0.058)
        {
            acc = vec2(1e3, 0.0);
            rc_add(acc, abs(length(lm) - 0.050) - 0.0022, 0.9);
            rc_add(acc, rc_runeAngular(lm, vec2(0.017, 0.027), uint(mod(km, 6.0)) * 17u + 523u) - 0.0026, 1.1);
        }
        float k = floor((a - RC_HALF_PI) / STEP + 0.5);
        float ak = RC_HALF_PI + k * STEP;
        vec2 lp = rc_rot(RC_HALF_PI - ak) * q - vec2(0.0, R);
        float md = length(lp);
        if (md < 0.080)
        {
            acc = vec2(1e3, 0.0);
            rc_add(acc, abs(md - 0.074) - 0.0040, 1.2);
            rc_add(acc, abs(md - 0.061) - 0.0012, 0.6);
            rc_add(acc, rc_runeSeal(lp, 0.031, uint(mod(k, 6.0)) * 41u + 523u) - 0.0035, 1.35);
        }
        return acc;
    }

    if (variant == 5)
    {
        // TINH TU: 7-pointed Astrolabe + eccentric ecliptic rings + 7 star seals
        const float STEP = RC_TAU / 7.0;
        rc_add(acc, abs(length(q - vec2(0.042, -0.028)) - 0.585) - 0.0024, 0.80);
        rc_add(acc, abs(length(q - vec2(-0.036, 0.034)) - 0.548) - 0.0018, 0.65);
        for (int i = 0; i < 7; i++)
        {
            float a0 = RC_HALF_PI + float(i) * STEP;
            float a1 = RC_HALF_PI + float(i + 3) * STEP;
            rc_add(acc, max(rc_sdSeg(q, vec2(cos(a0), sin(a0)) * R,
                                        vec2(cos(a1), sin(a1)) * R) - 0.0022, 0.404 - r), 0.82);
        }
        float k = floor((a - RC_HALF_PI) / STEP + 0.5);
        float ak = RC_HALF_PI + k * STEP;
        vec2 lp = rc_rot(RC_HALF_PI - ak) * q - vec2(0.0, R);
        float md = length(lp);
        if (md < 0.076)
        {
            acc = vec2(1e3, 0.0);
            rc_add(acc, abs(md - 0.070) - 0.0038, 1.2);
            rc_add(acc, abs(md - 0.056) - 0.0012, 0.65);
            rc_add(acc, rc_runeSeal(lp, 0.028, uint(mod(k, 7.0)) * 37u + 631u) - 0.0034, 1.35);
        }
        return acc;
    }

    // PHAN THIEN (0, exact WebGL2 HTML) & HUYET SAT (3, inverted pentagram + spikes)
    const float STEP = RC_TAU / 5.0;
    float baseA = (variant == 3) ? -RC_HALF_PI : RC_HALF_PI;
    for (int i = 0; i < 5; i++)
    {
        float an = baseA + float(i) * STEP;
        vec2 n = vec2(cos(an), sin(an));
        float u = dot(q, n) - R * 0.309017;
        float v = dot(q, vec2(-n.y, n.x));
        float line = abs(abs(u) - 0.0072) - 0.0017;
        rc_add(acc, max(max(line, abs(v) - R * 0.951), 0.404 - r), 0.85);
    }
    if (variant == 3)
    {
        // HUYET SAT: 10 altar spikes projecting outward toward outer track
        const float S10 = RC_TAU / 10.0;
        float ks = floor((a - baseA) / S10 + 0.5);
        float aks = baseA + ks * S10;
        vec2 ls = rc_rot(RC_HALF_PI - aks) * q;
        float dSpk = min(rc_sdSeg(ls, vec2(0.0, 0.720), vec2(-0.020, 0.640)),
                         rc_sdSeg(ls, vec2(0.0, 0.720), vec2( 0.020, 0.640)));
        rc_add(acc, dSpk - 0.0022, 1.05);
    }
    float km = floor((a - baseA) / STEP);
    float am = baseA + (km + 0.5) * STEP;
    vec2 lm = rc_rot(RC_HALF_PI - am) * q - vec2(0.0, 0.548);
    if (length(lm) < 0.060)
    {
        acc = vec2(1e3, 0.0);
        rc_add(acc, abs(length(lm) - 0.052) - 0.0022, 0.9);
        uint mSeed = uint(mod(km, 5.0)) * 17u + (variant == 3 ? 421u : 401u);
        rc_add(acc, rc_runeAngular(lm, vec2(0.018, 0.028), mSeed) - 0.0027, 1.1);
    }
    float k = floor((a - baseA) / STEP + 0.5);
    float ak = baseA + k * STEP;
    vec2 lp = rc_rot(RC_HALF_PI - ak) * q - vec2(0.0, R);
    float md = length(lp);
    if (md < 0.083)
    {
        acc = vec2(1e3, 0.0);
        rc_add(acc, abs(md - 0.077) - 0.0042, 1.2);
        rc_add(acc, abs(md - 0.064) - 0.0012, 0.6);
        uint vSeed = uint(mod(k, 5.0)) * 53u + (variant == 3 ? 77u : 7u);
        rc_add(acc, rc_runeSeal(lp, 0.033, vSeed) - 0.0037, 1.35);
    }
    return acc;
}

// Band 3: Alternating Diamond & Dot Chain (0.736..0.776)
vec2 rc_bandChain(float r, float a)
{
    vec2 acc = vec2(1e3, 0.0);
    rc_add(acc, abs(r - 0.741) - 0.0013, 0.55);
    const float N = 64.0;
    float k = floor(a / RC_TAU * N + 0.5);
    vec2 lp = vec2((a - k * RC_TAU / N) * r, r - 0.757);
    if (mod(k, 2.0) == 0.0)
        rc_add(acc, (abs(lp.x) * 0.75 + abs(lp.y)) * 0.8 - 0.0075, 0.9);
    else
        rc_add(acc, length(lp) - 0.0030, 0.7);
    return acc;
}

// Band 4: Great Outer Rune Ring (0.776..0.935)
vec2 rc_bandGreat(float r, float a, int variant)
{
    vec2 acc = vec2(1e3, 0.0);
    rc_add(acc, abs(r - 0.926) - 0.0016, 0.6);
    rc_add(acc, abs(r - 0.796) - 0.0038, 1.0);
    rc_add(acc, abs(r - 0.782) - 0.0010, 0.45);
    if (variant == 5)
    {
        // TINH TU: 28 Star Mansions constellation band
        const float N = 28.0;
        float cell = floor(a / RC_TAU * N);
        float idx = mod(cell, N);
        float sr = 0.861 + sin(idx * 2.1) * 0.022;
        vec2 lp = vec2((a - (cell + 0.5) * RC_TAU / N) * r, r - sr);
        rc_add(acc, rc_runeAngular(lp, vec2(0.032, 0.042), uint(idx) * 19u + 631u) - 0.0040, 1.22);
        float ks = floor(a / RC_TAU * N + 0.5);
        float srS = 0.861 + sin(mod(ks, N) * 2.1) * 0.022;
        vec2 ls = vec2((a - ks * RC_TAU / N) * r, r - srS);
        bool major = (mod(ks, 4.0) == 0.0);
        rc_add(acc, length(ls) - (major ? 0.0092 : 0.0052), major ? 1.25 : 0.90);
        if (major) rc_add(acc, abs(length(ls) - 0.020) - 0.0018, 0.95);
        return acc;
    }

    const float N = 32.0;
    float cell = floor(a / RC_TAU * N);
    float idx = mod(cell, N);
    vec2 lp = vec2((a - (cell + 0.5) * RC_TAU / N) * r, r - 0.861);
    uint seedBase = 3u + uint(variant) * 59u;
    rc_add(acc, rc_runeAngular(lp, vec2(0.035, 0.045), uint(idx) * 13u + seedBase) - 0.0044, 1.25);
    float ks = floor(a / RC_TAU * N + 0.5);
    vec2 ls = vec2((a - ks * RC_TAU / N) * r, r - 0.861);
    rc_add(acc, length(ls) - 0.0052, 0.85);
    if (mod(ks, 8.0) == 0.0) rc_add(acc, abs(length(ls) - 0.017) - 0.0018, 0.9);
    return acc;
}

// Band 5: Outer Compass Graduation Rim (0.935..1.055)
vec2 rc_bandRim(float r, float a)
{
    vec2 acc = vec2(1e3, 0.0);
    rc_add(acc, abs(r - 0.991) - 0.0022, 0.8);
    rc_add(acc, abs(r - 0.944) - 0.0060, 1.15);
    const float N = 120.0;
    float k = floor(a / RC_TAU * N + 0.5);
    bool major = mod(k, 5.0) == 0.0;
    vec2 lp = vec2((a - k * RC_TAU / N) * r, r);
    float r0 = major ? 0.954 : 0.964;
    float r1 = major ? 0.985 : 0.978;
    rc_add(acc, rc_sdSeg(lp, vec2(0.0, r0), vec2(0.0, r1)) - (major ? 0.0034 : 0.0016), major ? 1.0 : 0.65);
    return acc;
}

vec2 rc_evalBand(vec2 q, int b, int variant)
{
    float r = length(q);
    float a = (r > 1e-5) ? atan(q.y, q.x) : 0.0;
    if (b == 0) return rc_bandCore(q, r, a, variant);
    if (b == 1) return rc_bandInner(q, r, a, variant);
    if (b == 2) return rc_bandFive(q, r, a, variant);
    if (b == 3) return rc_bandChain(r, a);
    if (b == 4) return rc_bandGreat(r, a, variant);
    if (b == 5) return rc_bandRim(r, a);
    return vec2(0.15, 0.0);
}

float rc_stoneHeight(vec2 q)
{
    return textureLod(texture0, q * 0.9, 0.4).r * 0.55
         + textureLod(texture0, q * 3.3, 0.8).g * 0.20
         + textureLod(texture0, q * 2.1, 0.6).a * 0.07;
}

void main()
{
    float passMode  = u_mode.x;
    float layerMode = u_mode.y;
    int   variant   = int(u_mode.z + 0.5);
    float maxBandR  = u_mode.w;

    float uTime     = u_life.x;
    float uSpin     = u_life.y;
    float uReveal   = u_life.z;
    float uDissolve = u_life.w;

    float uErosion  = u_surface.x;
    float uCracks   = u_surface.y;
    float uStone    = u_surface.z;
    float glowGain  = max(u_surface.w, 0.0);

    float quadExt   = u_view.x;
    float tiltNorm  = u_view.y;
    float liftH     = u_view.z;
    float outerFade = u_view.w;

    vec3 colHot  = u_colHot.rgb;
    vec3 colMid  = u_colMid.rgb;
    vec3 colDeep = u_colDeep.rgb;

    // ── Mode 2: 3-Kind Velocity-Aligned HDR Spark Streaks ───────────────────
    if (layerMode > 1.5)
    {
        vec2 c = fragTexCoord;
        float across = max(1.0 - c.y * c.y, 0.0);
        float along = (1.0 - smoothstep(0.55, 1.0, abs(c.x))) * mix(0.2, 1.0, c.x * 0.5 + 0.5);
        float shape = across * across * along;
        if (shape < 0.002) discard;

        float a01 = fragColor.r;
        float kind = fragColor.g * 2.0;
        float twinkle = fragColor.b;
        float fp = fragColor.a * 2.6 * outerFade;

        vec3 col = mix(colHot * 5.0, colMid * 3.0, smoothstep(0.0, 0.35, a01));
        col = mix(col, colDeep * 1.5, smoothstep(0.45, 1.0, a01));
        if (kind > 1.5) col = colDeep * 1.35 + colMid * 0.25;

        vec3 emitCol = col * shape * twinkle * fp * glowGain;
        float peak = max(emitCol.r, max(emitCol.g, emitCol.b));
        if (peak < 0.003) discard;

        vec3 sparkHdr = rc_webToEngineHdr(emitCol, 2.2);
        finalColor = VFX_ResolvePremultiplied(
            vec3(0.0), 0.0, 0.0,
            VFX_Finite3(sparkHdr), 1.0, 1.0);
        return;
    }

    // Compute screen-space derivative outside non-uniform branches (Mali-safe).
    vec2 p = (fragTexCoord * 2.0 - 1.0) * quadExt;
    float px = clamp(length(fwidth(p)) * 0.65, 0.0004, 0.05);
    float r = length(p);

    float activity = smoothstep(0.0, 0.72, uReveal) * (1.0 - smoothstep(0.45, 1.0, uDissolve)) * outerFade;
    float outerMask = smoothstep(1.28, 0.96, r);
    vec3 wash = colDeep * 0.045 * exp(-r * r * 1.25) * activity * outerMask * (1.0 - 0.88 * uStone);

    if (r >= 1.18)
    {
        if (passMode < 0.5) discard;
        float wp = max(wash.r, max(wash.g, wash.b));
        if (wp < 0.0005) discard;
        vec3 washHdr = rc_webToEngineHdr(wash * glowGain, 0.0);
        finalColor = VFX_ResolvePremultiplied(vec3(0.0), 0.0, 0.0, VFX_Finite3(washHdr), 1.0, 1.0);
        return;
    }

    int b = rc_bandIndex(r);
    vec2 bounds = rc_bandBounds(b);
    mat2 toLocal = rc_rot(-uSpin * rc_bandSpin(b));
    vec2 q = toLocal * p;

    vec4 n0 = textureLod(texture0, q * 0.42 + float(b) * vec2(0.035, 0.062), rc_lodFor(px, 0.42));
    vec4 n1 = textureLod(texture0, q * 4.6, rc_lodFor(px, 4.6));

    // Hand-carved wobble clamped safely inside the active band annulus.
    vec2 qw = q;
    if (uErosion > 0.001 && r < 1.055)
    {
        qw += (n1.rg - 0.5) * 0.014 * uErosion;
        float rw = length(qw);
        float rLo = (b == 0) ? 0.0 : bounds.x + 0.0022;
        float rHi = bounds.y - 0.0022;
        if (rw > 1e-5) qw *= clamp(rw, rLo, rHi) / rw;
    }

    // Analytic SDF + gain evaluation (only active inside maxBandR).
    vec2 sdfGain = (r < maxBandR) ? rc_evalBand(qw, b, variant) : vec2(0.15, 0.0);
    float dBase = sdfGain.x;
    float gain = sdfGain.y;
    dBase -= px * 0.12 * tiltNorm;

    // ── Erosion & Voronoi Cracks ────────────────────────────────────────────
    float wear = n0.r * 0.74 + n1.g * 0.26;
    float th = mix(0.17, 0.57, uErosion);
    float keep = 1.0;
    float d = dBase;
    float mottle = 1.0;
    float pit = 0.0;
    if (uErosion > 0.001)
    {
        keep = smoothstep(th - 0.010, th + 0.022, wear);
        float thinning = smoothstep(th + 0.15, th, wear) * 0.0034;
        d += ((n1.a - 0.5) * 0.0095 + (n0.g - 0.5) * 0.0052 + thinning) * uErosion;
        float patina = textureLod(texture0, q * 1.9 + 0.57, rc_lodFor(px, 1.9)).r;
        mottle = mix(1.0, 0.16 + 1.30 * smoothstep(0.28, 0.76, patina), uErosion);
        pit = smoothstep(0.64, 0.76, textureLod(texture0, q * 2.7 + 0.71, rc_lodFor(px, 2.7)).a) * uErosion;
    }

    float crack = 0.0;
    if (uCracks > 0.001)
    {
        float cellEdge = textureLod(texture0, q * 0.62 + (n1.rg - 0.5) * 0.028, rc_lodFor(px, 0.62)).b;
        float cw = 0.062 * uCracks;
        crack = (1.0 - smoothstep(cw * 0.35, cw + 0.001, cellEdge)) * smoothstep(0.36, 0.56, n0.g);
    }
    float intact = keep * (1.0 - crack) * (1.0 - pit * 0.9);

    // ── Organic Percolation Summon (core -> rim) ────────────────────────────
    float vis = 1.0;
    float preWarm = 0.0;
    float ignite = 0.0;
    if (uReveal < 0.999)
    {
        vec2 nWorld = textureLod(texture0, p * 0.46 + vec2(0.17, -0.23), rc_lodFor(px, 0.46)).rg;
        float orgNoise = nWorld.r * 0.56 + n0.r * 0.24 + n1.g * 0.20;
        float conduct = clamp((gain - 0.55) * 0.14 + clamp(-d * 18.0, 0.0, 0.09), 0.0, 0.16);
        float rNorm = clamp(r / max(maxBandR - 0.015, 0.4), 0.0, 1.0);
        float field = rNorm * 0.58 + orgNoise * 0.44 - conduct;

        float progress = pow(clamp(uReveal, 0.0, 1.0), 0.88);
        float rth = mix(-0.22, 1.18, progress);
        float diff = rth - field;

        float startEnv = smoothstep(0.0, 0.05, uReveal);
        float endEnv = 1.0 - smoothstep(0.90, 1.0, uReveal);
        preWarm = smoothstep(-0.15, 0.02, diff) * (1.0 - smoothstep(0.0, 0.11, diff)) * startEnv * endEnv;
        vis = smoothstep(-0.018, 0.058, diff) * startEnv;
        ignite = exp(-abs(diff - 0.012) * 30.0) * startEnv * endEnv;
    }

    // ── Organic Radial-Weighted Dissolve (rim -> core) ──────────────────────
    float alive = 1.0;
    float burn = 0.0;
    if (uDissolve > 0.0005)
    {
        float radialBias = (1.0 - clamp(r / max(maxBandR - 0.05, 0.4), 0.0, 1.0)) * 0.28;
        float dn = n0.g * 0.64 + n1.r * 0.22 + radialBias;
        float dth = mix(-0.04, 1.18, pow(clamp(uDissolve, 0.0, 1.0), 0.72));
        alive = smoothstep(dth - 0.015, dth + 0.015, dn);
        burn = exp(-abs(dn - dth) * 38.0)
             * smoothstep(0.0, 0.05, uDissolve)
             * (1.0 - smoothstep(0.94, 1.0, uDissolve));
    }

    // ── Core / Halo / Stone Slab ────────────────────────────────────────────
    float core = 1.0 - smoothstep(-px, px, d);
    float dpos = max(d, 0.0);
    float halo = exp(-dpos / (0.0074 * u_elemParams.w));

    float slab = 0.0;
    float edgeR = min(maxBandR + 0.040, 1.095);
    if (uStone > 0.001)
    {
        edgeR += (textureLod(texture0, p * 1.15, 1.0).r - 0.5) * 0.17;
        slab = (1.0 - smoothstep(edgeR - px, edgeR + px, r)) * uStone * outerFade;
    }

    // ── BODY Pass (BLEND_ALPHA): stone slab + deep saturated pigment ink ────
    // Keep body ink in the rich dark ember tone so bright daylight backgrounds
    // get strong darken%/chroma while dark arenas preserve full blackbody depth
    // (deep burgundy shadows -> fiery orange -> molten gold -> white-hot peaks)
    // without a flat mid-tone sticker coating dim strokes.
    if (passMode < 0.5)
    {
        vec3 richDeep = rc_vividPigment(colDeep, 1.04, 0.82);
        vec3 vividMid = rc_vividPigment(colMid,  1.15, 0.92);

        float intactSoft = mix(0.30, 1.0, intact);
        float strokeGain = clamp(gain * 1.14, 0.75, 1.0);
        float strokeMask = core * intactSoft * strokeGain * vis * alive;
        float edgeFlare = max(ignite, burn) * (core * 1.0 + halo * 0.42) * strokeGain;
        float crackInk = (uCracks > 0.001) ? crack * exp(-dpos / 0.018) * (1.0 - core) * 0.54 * vis * alive : 0.0;
        float collar = halo * (1.0 - core) * 0.42 * intact * strokeGain * vis * alive;

        float runeCov = clamp(max(strokeMask * 1.08, max(collar, max(edgeFlare * 0.88, crackInk))) * outerFade, 0.0, 0.95);
        vec3 bodyInk = mix(richDeep, vividMid, clamp(core * intact * 0.52 + edgeFlare * 0.50 + crackInk * 0.40, 0.0, 0.80));

        if (uStone > 0.001 && slab > 0.002)
        {
            const float E = 0.0045;
            vec2 grad = vec2(
                rc_stoneHeight(q + vec2(E, 0.0)) - rc_stoneHeight(q - vec2(E, 0.0)),
                rc_stoneHeight(q + vec2(0.0, E)) - rc_stoneHeight(q - vec2(0.0, E))
            ) / (2.0 * E);

            vec3 nrm = normalize(vec3(-grad * 0.22, 1.0));
            vec3 L = normalize(vec3(toLocal * vec2(-0.60, 0.65), 0.55));
            float diff = max(dot(nrm, L), 0.0);

            vec3 albedo = vec3(0.066, 0.061, 0.054);
            albedo = mix(albedo, vec3(0.050, 0.064, 0.042), smoothstep(0.55, 0.74, n0.g));
            albedo = mix(albedo, vec3(0.110, 0.094, 0.072), smoothstep(0.56, 0.78, n0.r) * 0.7);
            albedo *= 0.55 + 0.90 * n1.r + (n1.a - 0.5) * 0.5;

            vec3 stone = albedo * (0.18 + 1.25 * diff);
            stone *= 1.0 - core * mix(0.45, 0.80, keep);

            // Finite-difference carved bevel lip gradient (avoids non-uniform dFdx/dFdy).
            float be = max(px, 0.0016);
            float dx = (rc_evalBand(qw + vec2(be, 0.0), b, variant).x - dBase) / be;
            float dy = (rc_evalBand(qw + vec2(0.0, be), b, variant).x - dBase) / be;
            float lip = exp(-abs(d - 0.0018) * 520.0) * mix(0.35, 1.0, keep);
            float facing = dot(vec2(dx, dy), vec2(0.68, -0.73)) * 0.65;
            stone += albedo * lip * max(facing, 0.0) * 2.2;
            stone *= 1.0 - lip * max(-facing, 0.0) * 0.55;
            stone *= 1.0 - crack * 0.80;
            stone *= 1.0 - pit * 0.45;
            float seam = min(min(abs(r - 0.254), abs(r - 0.392)), min(abs(r - 0.736), abs(r - 0.935)));
            stone *= mix(0.28, 1.0, smoothstep(0.0015, 0.0075 + px, seam));
            stone *= mix(0.45, 1.0, smoothstep(0.0, 0.05, edgeR - r));

            float lit = activity * vis * alive * intact + ignite * 0.85;
            stone += albedo * colMid * (exp(-dpos / 0.022) * gain * lit * 1.55 + exp(-r * r * 1.6) * activity * 0.35) * glowGain;

            float outCov = max(slab, runeCov);
            if (outCov < 0.008) discard;
            vec3 blended = mix(bodyInk, stone, clamp(slab / max(outCov, 1e-4), 0.0, 1.0));
            finalColor = VFX_ResolveBody(blended, 1.0, outCov);
            return;
        }

        if (runeCov < 0.008) discard;
        finalColor = VFX_ResolveBody(bodyInk, 1.0, runeCov);
        return;
    }

    // ── EMISSION Pass (BLEND_ALPHA_PREMULTIPLY): full WebGL2 HDR radiance ───
    float flowT = uTime * u_elemParams.y;
    float flow = textureLod(texture0, p * 0.75 + vec2(flowT * 0.055, -flowT * 0.038), 1.0).g;
    float energy = 0.66 + 0.85 * smoothstep(0.34, 0.70, flow);
    energy *= 1.0 - u_elemParams.x * 0.5 + u_elemParams.x * (0.5 + 0.5 * sin(uTime * 11.5 + n0.r * 47.0));

    float heatPos = clamp(-d / 0.0044, 0.0, 1.0);
    float wideHalo = exp(-dpos / (0.024 * u_elemParams.w));
    vec3 lineCol = mix(colMid, colHot, heatPos * 0.86);
    vec3 emis = lineCol * core * intact * gain * energy * mottle * 2.45;
    emis += colMid * halo * (1.0 - core) * gain * energy * mottle * 0.34 * mix(0.06, 1.0, intact) * (1.0 - 0.7 * slab);
    // Soft wide corona approximating WebGL2's low-threshold (0.38) bloom bleed.
    emis += colMid * wideHalo * (1.0 - core) * gain * energy * mottle * 0.14 * mix(0.06, 1.0, intact) * (1.0 - 0.7 * slab);
    emis += colDeep * core * (1.0 - intact) * gain * (0.15 + 0.75 * n1.a) * 0.58;

    if (uErosion > 0.01)
    {
        float brink = exp(-abs(wear - th) * 46.0);
        emis += colHot * core * brink * gain * 1.85 * (0.6 + 0.4 * sin(uTime * 3.0 + n1.r * 30.0));
    }
    emis *= vis * alive;

    float intactSoft = mix(0.22, 1.0, intact);
    emis += colDeep * (core * 1.65 + halo * 0.32) * preWarm * gain * intactSoft * alive;
    emis += (colHot * core * 3.20 + colMid * halo * 1.15) * ignite * gain * intactSoft * alive;
    emis += (colHot * core * 4.20 + colMid * halo * 1.35) * burn * gain * vis;

    if (uCracks > 0.001)
    {
        emis += colMid * crack * exp(-dpos / 0.022) * (1.0 - core) * 0.72 * alive * vis;
    }

    // Subtle lifted 3D holographic aura when viewed at an angle.
    if (uStone < 0.99 && tiltNorm > 0.03 && liftH > 0.001 && r < min(maxBandR, 1.04))
    {
        float tLift = 1.0 - liftH / max(abs(u_camLocal.z), 0.35);
        vec2 pLift = mix(u_camLocal.xy, p, tLift);
        vec2 qLift = toLocal * pLift;
        float rl = length(qLift);
        if (rl > bounds.x + 0.002 && rl < bounds.y - 0.002)
        {
            vec2 bLift = rc_evalBand(qLift, b, variant);
            float auraHalo = exp(-max(bLift.x, 0.0) / 0.013) * bLift.y;
            emis += mix(colMid, colHot, 0.25) * auraHalo * 0.16 * vis * alive * intact * tiltNorm * (1.0 - slab);
        }
    }

    emis *= mix(1.0, 0.56, slab) * outerFade;
    vec3 rimMist = colDeep * 0.062 * n1.g * (1.0 - smoothstep(0.93, 1.0, r)) * activity * (1.0 - uStone);
    vec3 emitTotal = (emis + wash + rimMist) * glowGain;

    float peak = max(emitTotal.r, max(emitTotal.g, emitTotal.b));
    if (peak < 0.002) discard;

    // Emit through WebGL2 per-channel ACES + 1/2.2 lift -> Wuxing HDR inverse.
    // BODY pass already holds dark pigment for bright grounds, so keep emission
    // body tint zero to preserve crisp shadow->amber->gold->white-hot range.
    vec3 emitHdr = rc_webToEngineHdr(emitTotal, 1.55);
    finalColor = VFX_ResolvePremultiplied(
        vec3(0.0), 0.0, 0.0,
        VFX_Finite3(emitHdr), 1.0, 1.0);
}
