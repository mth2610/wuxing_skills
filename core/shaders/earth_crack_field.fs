#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec4 crackColor;

uniform sampler2D texture0;       // crack field (R: dist/fieldPad, G: tArr/spreadDur, B: halfW/maxHalfW, A: plateTilt)
uniform sampler2D u_rockNoise;    // R: fbm1, G: fbm2, B: warped Voronoi edge dist, A: high-freq grit

uniform vec4 u_fieldParams;       // x: halfSpan, y: fieldPad, z: maxHalfW, w: visualDepth
uniform vec4 u_timing;            // x: timer, y: spreadDur, z: openDur, w: lifeAlpha
uniform vec3 u_camR;
uniform vec3 u_camU;
uniform vec3 u_camF;
uniform vec3 u_sunDir;            // world-space vector toward sun
uniform vec3 u_baseColor;         // linear soil/rock albedo
uniform vec3 u_rockColor;         // linear deep wall rock albedo
uniform vec3 u_hotColor;          // linear molten/Qi glow color
uniform vec3 u_coreColor;         // linear incandescent core tint
uniform vec4 u_styleParams;       // x: glowStrength, y: animTime, z: shockActive, w: shockRadius
uniform vec4 u_passParams;        // x: passMode (0=body, 1=emission), y: warpAmp, z: texelWorld, w: scaleFactor
uniform vec2 u_shockOrigin;       // field-local XZ epicenter for shockwave ring

vec4 ecf_sampleNoise(vec2 p)
{
    return textureLod(u_rockNoise, p, 0.0);
}

vec4 ecf_crack(vec2 p)
{
    float halfSpan = u_fieldParams.x;
    float fieldPad = u_fieldParams.y;
    float maxHalfW = u_fieldParams.z;
    float dep      = u_fieldParams.w;

    if (abs(p.x) > halfSpan * 0.99 || abs(p.y) > halfSpan * 0.99)
        return vec4(0.0, fieldPad, 0.0, u_timing.y + 1.0);

    float warpAmp = u_passParams.y;
    vec2 n1 = ecf_sampleNoise(p * 0.52).rg - 0.5;
    vec2 n2 = ecf_sampleNoise(p * 2.05 + vec2(0.17, 0.41)).gr - 0.5;
    vec2 q  = p + n1 * warpAmp + n2 * (warpAmp * 0.34);

    vec2 uv = q / (halfSpan * 2.0) + 0.5;
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0)
        return vec4(0.0, fieldPad, 0.0, u_timing.y + 1.0);

    vec4 s = textureLod(texture0, uv, 0.0);
    float d = s.r * fieldPad;
    float tArr = s.g * u_timing.y;
    float openDur = max(u_timing.z, 0.04);
    float op = clamp((u_timing.x - tArr) / openDur, 0.0, 1.0);
    float opInv = 1.0 - op;
    op = 1.0 - opInv * opInv * opInv;
    float W = s.b * maxHalfW * op;

    float k = (W > 0.0005) ? (1.0 - smoothstep(W * 0.30, W, d)) : 0.0;
    float y = -dep * k * min(1.0, W * 42.0);
    return vec4(y, d, W, tArr);
}

float ecf_macroHeight(vec2 p, vec4 c)
{
    float x = (c.y - c.z * 1.48) / (c.z * 0.88 + 0.008);
    float lipHeave = c.z * 0.68 * exp(-x * x);
    return c.x + lipHeave;
}

float ecf_microHeight(vec2 p)
{
    vec4 n  = texture(u_rockNoise, p * 0.36);
    vec4 n2 = texture(u_rockNoise, p * 1.75);
    return n.r * 0.095 + n.b * 0.024 + n2.a * 0.008;
}

void main()
{
    float halfSpan = u_fieldParams.x;
    float dep      = u_fieldParams.w;
    float timer    = u_timing.x;
    float lifeA    = clamp(u_timing.w, 0.0, 1.0);
    float glow     = u_styleParams.x;
    float animT    = u_styleParams.y;
    float shockOn  = u_styleParams.z;
    float shockRad = max(u_styleParams.w, 0.5);
    float passMode = u_passParams.x;
    float texelW   = max(u_passParams.z, 0.008);
    float scaleF   = max(u_passParams.w, 0.5);

    vec2 pXZ = fragTexCoord;
    float edgeDist = halfSpan - max(abs(pXZ.x), abs(pXZ.y));
    float edgeFade = smoothstep(0.0, max(halfSpan * 0.08, 0.12), edgeDist);
    if (edgeFade <= 0.002 || lifeA <= 0.002) discard;

    // Early shockwave calculation (radial mode impact ripple).
    float shock = 0.0;
    if (shockOn > 0.5 && timer < 2.2) {
        float ringSpeed = max(shockRad * 1.85, 2.4);
        float ringX = (length(pXZ - u_shockOrigin) - timer * ringSpeed) * (10.5 / sqrt(scaleF));
        shock = exp(-ringX * ringX) * exp(-timer * 3.0);
    }

    vec4 c0 = ecf_crack(pXZ);
    float vis0 = min(1.0, c0.z * 48.0);
    float out0 = max(c0.y - c0.z, 0.0);

    // Quick reject for completely uncracked space outside aprons & shock ring.
    float maxHaloRange = (glow > 0.01) ? (c0.z * 2.2 + 0.20 * scaleF) : (c0.z * 1.05 + 0.10 * scaleF);
    if (passMode > 0.5) {
        if (glow <= 0.01) discard;
        if (vis0 <= 0.002 || out0 > maxHaloRange) discard;
        float age0 = timer - c0.w;
        float halo0 = vis0 * exp(-out0 * (22.0 / scaleF));
        float flash0 = exp(-max(age0, 0.0) * 4.5) * vis0;
        float cool0 = mix(1.0, 0.52, clamp((age0 - 1.5) / 5.0, 0.0, 1.0));
        float pulse0 = 0.92 + 0.08 * sin(animT * 3.2 + pXZ.x * 2.4 + pXZ.y * 1.9);
        vec3 outerGlow = u_hotColor * glow * cool0 * pulse0 * (halo0 * 0.15 + flash0 * halo0 * 1.15);
        float a0 = clamp((halo0 * 0.36 + flash0 * 0.72) * edgeFade * lifeA, 0.0, 1.0);
        if (dot(outerGlow, vec3(0.333)) < 0.002) discard;
        finalColor = VFX_ResolveEmission(outerGlow, a0, 1.0, 1.0);
        return;
    }

    if (shock < 0.012 && (vis0 <= 0.002 || out0 > maxHaloRange)) discard;

    // Reconstruct exact world-space view ray from view-space fragPosition.
    // Raylib/rlvk uses camera-space (-Z forward, +X right, +Y up).
    vec3 rd = normalize(u_camR * fragPosition.x + u_camU * fragPosition.y - u_camF * fragPosition.z);

    // 24-step parallax-occlusion raymarch into the sunken chasm.
    vec4 c = c0;
    vec2 hitP = pXZ;
    float depth = 0.0;
    if (c0.x < -0.0015 && dep > 0.005) {
        float downY = max(-rd.y, 0.28);
        vec3 st = vec3(rd.x, -downY, rd.z) * (dep / downY) / 24.0;
        vec3 q = vec3(pXZ.x, 0.0, pXZ.y);
        float prev = -c0.x;
        for (int i = 0; i < 24; i++) {
            q += st;
            vec4 cs = ecf_crack(q.xz);
            float df = q.y - cs.x;
            if (df <= 0.0) {
                float denom = df - prev;
                if (abs(denom) > 1e-6) {
                    q -= st * (df / denom);
                }
                c = ecf_crack(q.xz);
                break;
            }
            c = cs;
            prev = df;
        }
        hitP = q.xz;
        depth = clamp(-q.y / dep, 0.0, 1.0);
    }

    // Separate macro SDF step (band-free on 8-bit SDF) + fine rock micro-normal.
    float eMac = max(0.016, texelW * 1.25);
    float h0m = ecf_macroHeight(hitP, c);
    vec2 gMac = vec2(h0m - ecf_macroHeight(hitP + vec2(eMac, 0.0), ecf_crack(hitP + vec2(eMac, 0.0))),
                     h0m - ecf_macroHeight(hitP + vec2(0.0, eMac), ecf_crack(hitP + vec2(0.0, eMac)))) / eMac;

    float eMic = 0.008;
    float h0f = ecf_microHeight(hitP);
    vec2 gMic = vec2(h0f - ecf_microHeight(hitP + vec2(eMic, 0.0)),
                     h0f - ecf_microHeight(hitP + vec2(0.0, eMic))) / eMic;

    // Fade micro-normal with screen-space derivative to eliminate distant sparkle.
    float fw = fwidth(hitP.x) + fwidth(hitP.y);
    float micFade = clamp(1.0 - fw * 5.0, 0.0, 1.0);
    vec3 nor = normalize(vec3(gMac.x + gMic.x * micFade * 0.72, 1.0, gMac.y + gMic.y * micFade * 0.72));

    // Multi-scale rock albedo with warped Voronoi plates & fine grit.
    vec4 n  = texture(u_rockNoise, hitP * 0.36);
    vec4 n2 = texture(u_rockNoise, hitP * 1.75);
    vec4 n3 = texture(u_rockNoise, hitP * 0.14);
    float plateMask = 0.56 + 0.58 * smoothstep(0.0, 0.22, n.b);
    vec3 rockTint = mix(u_baseColor, u_rockColor, smoothstep(0.05, 0.75, depth));
    vec3 alb = rockTint * (0.42 + 0.98 * n.g) * plateMask * (0.76 + 0.48 * n2.a) * (0.74 + 0.52 * n3.r);

    // Directional key + cool sky ambient + crisp rock rim for dark arenas.
    vec3 sun = normalize(u_sunDir);
    float dif = max(dot(nor, sun), 0.0);
    vec3 col = alb * (vec3(0.22, 0.25, 0.32) + vec3(2.15, 1.85, 1.50) * dif);

    // Subtle crisp bevel highlight right on the broken inner lip edge (keeps silhouette sharp on black).
    float lipEdge = exp(-abs(c.y - c.z * 1.15) * (95.0 / scaleF));
    col += alb * lipEdge * (0.20 + 0.55 * dif) * (1.0 - depth) * vis0;

    float vis  = min(1.0, c.z * 58.0);
    float age  = timer - c.w;
    float out_ = max(c.y - c.z, 0.0);
    float halo = vis * exp(-out_ * (26.0 / scaleF));
    float flash = exp(-max(age, 0.0) * 4.2) * vis;
    float cool = mix(1.0, 0.55, clamp((age - 1.5) / 5.0, 0.0, 1.0))
               * (0.92 + 0.08 * sin(animT * 3.0 + hitP.x * 2.5 + hitP.y * 2.0));

    // Tight AO darkening around the fractured mouth + deep interior chasm occlusion.
    float mouthAO = mix(1.0, 0.32 + 0.68 * clamp(out_ / (0.042 * scaleF + 0.014), 0.0, 1.0), vis);
    col *= mouthAO;
    col *= (1.0 - depth * 0.90);

    // Sedimentary horizontal strata shadowing on vertical chasm walls.
    float wallMask = smoothstep(0.05, 0.22, depth) * (1.0 - smoothstep(0.76, 0.96, depth));
    float strata = pow(0.5 + 0.5 * sin(depth * 28.0 + n.r * 6.5 + hitP.x * 1.3 + hitP.y * 1.1), 1.6);
    col *= 1.0 - strata * wallMask * 0.48;

    // Deep molten/Qi subterranean glow framed by dark parallax chasm rock walls.
    if (glow > 0.01) {
        float t1 = texture(u_rockNoise, hitP * 1.15 + vec2(animT * 0.021, -animT * 0.016)).r;
        float t2 = texture(u_rockNoise, hitP * 2.40 - vec2(animT * 0.027, animT * 0.019)).g;
        float fl = t1 * t2 * 4.4;
        float crustBreak = smoothstep(0.28, 1.35, fl);
        float whiteVein  = pow(max(fl * 0.85, 0.0), 3.6);
        vec3 hot = u_hotColor * (0.08 + 1.85 * crustBreak * crustBreak) + u_coreColor * whiteVein * 0.92;
        float rim = exp(-abs(c.y - c.z) * (210.0 / scaleF)) * vis * (1.0 - depth);
        float deepMask = smoothstep(0.32, 0.98, depth);
        col += glow * cool * (
            hot * deepMask * 3.4 +
            u_hotColor * halo * (0.10 + 0.14 * dif) * (1.0 - depth) +
            u_hotColor * flash * halo * 1.6 +
            u_hotColor * rim * (0.28 + crustBreak * 0.55)
        );
    }

    // Impact shockwave ground ring (subtle dust + glow pulse on radial cast).
    if (shock > 0.008) {
        vec3 shockCol = u_hotColor * (glow * 0.60) + alb * 1.35;
        col += shockCol * shock * 1.25;
    }

    // Razor-tight chipped rock apron hugging the fissure rim (zero fuzzy sausage halo).
    float apronW = clamp(c.z * 0.78 + 0.028 * scaleF, 0.032, 0.17 * scaleF);
    float vorBreak = 0.70 + 0.68 * n.b;
    float lipCov = vis * (1.0 - smoothstep(apronW * 0.22, apronW, out_ * vorBreak));
    float innerCov = (depth > 0.004 || c0.x < -0.001) ? 1.0 : 0.0;
    float shockCov = shock * 0.72;
    float cov = clamp(max(max(innerCov, lipCov), shockCov), 0.0, 1.0);
    cov *= edgeFade * lifeA;

    if (cov <= 0.003) discard;

    finalColor = VFX_ResolveBody(col, 1.0, cov);
}
