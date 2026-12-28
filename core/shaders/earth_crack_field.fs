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
    // Narrow faults still have a chipped mouth. Keep the finest tips tapered.
    float width = s.b * maxHalfW;
    float W = (width + min(width * 0.58, 0.016) * (1.25 - s.a)) * op;

    float k = (W > 0.0005) ? (1.0 - smoothstep(W * 0.30, W, d)) : 0.0;
    float y = -dep * k * min(1.0, W * 42.0);
    return vec4(y, d, W, tArr);
}

float ecf_macroHeight(vec4 c)
{
    float x = (c.y - c.z * 1.48) / (c.z * 0.88 + 0.008);
    float lipHeave = c.z * 0.90 * exp(-x * x);
    return c.x + lipHeave;
}

float ecf_microHeight(vec4 n)
{
    return n.r * 0.085 + n.b * 0.038 + n.a * 0.006;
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
    // Evaluate derivatives before divergent discard and parallax branches.
    vec2 pixel = fwidth(pXZ);
    float fw = max(pixel.x, pixel.y);
    float rockLod = max(0.0, log2(max(fw * (0.36 * 512.0), 1.0)));
    float edgeDist = halfSpan - max(abs(pXZ.x), abs(pXZ.y));
    float edgeFade = smoothstep(0.0, max(halfSpan * 0.08, 0.12), edgeDist);
    if (edgeFade <= 0.002 || lifeA <= 0.002) discard;

    // Early shockwave calculation (radial mode impact ripple).
    float shock = 0.0;
    if (passMode < 0.5 && shockOn > 0.5 && timer < 1.48) {
        float ringSpeed = max(shockRad * 1.85, 2.4);
        float ringX = (length(pXZ - u_shockOrigin) - timer * ringSpeed) * (10.5 / sqrt(scaleF));
        if (abs(ringX) < 3.6) {
            vec4 grit = textureLod(u_rockNoise, pXZ * 0.36, rockLod);
            ringX += (grit.r - 0.5) * 3.4;
            shock = exp(-ringX * ringX - timer * 3.0) * smoothstep(0.24, 0.62, grit.g);
        }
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

    // The outer pressure front needs no wall shading or normal reconstruction.
    float apronW = min(c0.z * 1.18 + 0.045 * scaleF, 0.22 * scaleF);
    if (vis0 <= 0.002 || out0 > apronW * 1.5) {
        if (shock < 0.012) discard;
        vec3 dust = u_baseColor * 0.9 + u_hotColor * glow * 0.45;
        finalColor = VFX_ResolveBody(dust, 1.0, shock * 0.68 * lifeA * edgeFade);
        return;
    }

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
                // A steep wall can cross an entire narrow vein in a step.
                // Refine the bracket before interpolation to avoid terraces.
                vec3 lo = q - st;
                for (int j = 0; j < 2; ++j) {
                    vec3 mid = (lo + q) * 0.5;
                    float delta = mid.y - ecf_crack(mid.xz).x;
                    if (delta > 0.0) { lo = mid; prev = delta; }
                    else { q = mid; df = delta; }
                }
                q = mix(lo, q, prev / max(prev - df, 1e-6));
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
    float h0m = ecf_macroHeight(c);
    vec2 gMac = vec2(h0m - ecf_macroHeight(ecf_crack(hitP + vec2(eMac, 0.0))),
                     h0m - ecf_macroHeight(ecf_crack(hitP + vec2(0.0, eMac)))) / eMac;

    // Reuse the albedo lookup for relief. A matched footprint keeps rock
    // facets stable on the move, even at grazing angles and the far rim.
    float eMic = clamp(fw, 0.008, 0.038);
    vec4 n = textureLod(u_rockNoise, hitP * 0.36, rockLod);
    vec4 n2 = textureLod(u_rockNoise, hitP * 1.75, rockLod + 1.65);
    vec4 n3 = textureLod(u_rockNoise, hitP * 0.14, max(rockLod - 1.36, 0.0));
    float h0f = ecf_microHeight(n);
    vec2 gMic = vec2(h0f - ecf_microHeight(textureLod(u_rockNoise, (hitP + vec2(eMic, 0.0))*0.36, rockLod)),
                     h0f - ecf_microHeight(textureLod(u_rockNoise, (hitP + vec2(0.0, eMic))*0.36, rockLod))) / eMic;
    vec2 slope = gMac + gMic * (0.78 * clamp(1.0 - fw * 5.0, 0.0, 1.0));
    vec3 nor = normalize(vec3(slope.x, 1.0, slope.y));

    float plateMask = 0.56 + 0.58 * smoothstep(0.0, 0.22, n.b);
    vec3 rockTint = mix(u_baseColor, u_rockColor, smoothstep(0.05, 0.75, depth));
    vec3 alb = rockTint * (0.42 + 0.98 * n.g) * plateMask * (0.76 + 0.48 * n2.a) * (0.74 + 0.52 * n3.r);

    // Directional key + cool sky ambient + crisp rock rim for dark arenas.
    vec3 sun = normalize(u_sunDir);
    float dif = max(dot(nor, sun), 0.0);
    vec3 col = alb * (vec3(0.30, 0.34, 0.43) + vec3(2.30, 2.10, 1.88) * dif);

    // Subtle crisp bevel highlight right on the broken inner lip edge (keeps silhouette sharp on black).
    float lipEdge = exp(-abs(c0.y - c0.z * 1.15) * (95.0 / scaleF));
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

    // Catch the key light on fresh fracture planes. The exposed mineral
    // edge is strongest just behind the opening front, then settles.
    float bevel = smoothstep(0.0, 0.32, n.b) * (0.42 + 0.58 * dif);
    float ridge = 1.0 - smoothstep(0.0, 0.48 * apronW, abs(c0.y - c0.z - apronW * 0.27));
    float fresh = exp(-max(timer - c0.w, 0.0) * 5.0);
    col += u_baseColor * ridge * bevel * (0.85 + 2.5 * fresh) * vis0 * (1.0 - depth);

    // Sedimentary horizontal strata shadowing on vertical chasm walls.
    float wallMask = smoothstep(0.05, 0.22, depth) * (1.0 - smoothstep(0.76, 0.96, depth));
    float strata = pow(0.5 + 0.5 * sin(depth * 28.0 + n.r * 6.5 + hitP.x * 1.3 + hitP.y * 1.1), 1.6);
    // Sky bounce reveals split rock on the far wall while leaving the
    // recessed floor dark. Tie the layers to stone, independent of the ray step.
    vec3 bounce = mix(u_rockColor, u_baseColor, 0.53) * vec3(0.78, 0.85, 1.0);
    float ledge = smoothstep(0.20, 0.90, c0.y / max(c0.z, 0.001));
    float wallLight = max(wallMask, ledge * smoothstep(0.025, 0.14, depth));
    col += bounce * wallLight * (0.62 + 0.56 * dif) * (0.42 + 1.20 * n.g) * plateMask;
    col *= 1.0 - strata * wallMask * 0.42;

    // Deep molten/Qi subterranean glow framed by dark parallax chasm rock walls.
    if (glow > 0.01) {
        float t1 = textureLod(u_rockNoise, hitP * 1.15 + vec2(animT * 0.021, -animT * 0.016), rockLod + 1.1).r;
        float t2 = textureLod(u_rockNoise, hitP * 2.40 - vec2(animT * 0.027, animT * 0.019), rockLod + 1.9).g;
        float fl = t1 * t2 * 4.4;
        float crustBreak = smoothstep(0.28, 1.35, fl);
        float whiteVein  = smoothstep(0.85, 1.95, fl);
        vec3 hot = u_hotColor * (0.08 + 1.85 * crustBreak * crustBreak) + u_coreColor * whiteVein * 0.92;
        float rim = exp(-abs(c0.y - c0.z) * (115.0 / scaleF)) * vis0 * (1.0 - depth);
        float seam = 1.0 - smoothstep(0.02, 0.57, c0.y / max(c0.z, 0.001));
        float deepMask = max(smoothstep(0.32, 0.98, depth), seam * vis0 * 0.65);
        col += glow * cool * (
            hot * deepMask * 1.85 +
            u_hotColor * halo * (0.10 + 0.14 * dif) * (1.0 - depth) +
            u_hotColor * flash * halo * 0.85 +
            u_hotColor * rim * (0.28 + crustBreak * 0.55)
        );
    }

    // Impact shockwave ground ring (subtle dust + glow pulse on radial cast).
    if (shock > 0.008) {
        vec3 shockCol = u_hotColor * (glow * 0.60) + alb * 1.35;
        col += shockCol * shock * 1.25;
    }

    // Razor-tight chipped rock apron hugging the fissure rim (zero fuzzy sausage halo).
    float vorBreak = 0.70 + 0.74 * n.b + 0.33 * n.r;
    float lipCov = vis0 * (1.0 - smoothstep(apronW * 0.33, apronW, out0 * vorBreak));
    float innerCov = (depth > 0.004 || c0.x < -0.001) ? 1.0 : 0.0;
    float shockCov = shock * 0.72;
    float cov = clamp(max(max(innerCov, lipCov), shockCov), 0.0, 1.0);
    cov *= edgeFade * lifeA;

    if (cov <= 0.003) discard;

    finalColor = VFX_ResolveBody(col, 1.0, cov);
}
