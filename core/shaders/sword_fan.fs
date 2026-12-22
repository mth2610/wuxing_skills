#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"

// Analytical 0-sampler shader rendering delicate wispy radial sword-light lines
// ("Kiếm Phiến / Phiến Ảnh") matching Độc Cô Cửu Kiếm (wr8MJJUyttA 00:33–00:35):
//   - No hard opaque triangle edges or thick outer tubes
//   - 24–36 ultra-fine fwidth-AA feathered speed-lines tapering softly at both ends
//   - Brief whisper-thin crescent sheen only during initial slash sweep (t < 0.34)
//   - Soft royal-indigo ink wash under the fine lines for daylight contrast

uniform vec4 u_phase; // x = t01, y = ribCount, z = intensity, w = seed
uniform vec4 u_style; // x = bloomBoost, y = inkDensity, z = sweepDir (+1/-1), w = unused
uniform vec3 u_body;  // deep royal-indigo ink wash
uniform vec3 u_mid;   // electric cobalt-azure fine line hue
uniform vec3 u_rim;   // transient ice-white sweep glint

float sf_hash(float n) { return fract(sin(n) * 43758.5453); }

void main()
{
    float t = clamp(u_phase.x, 0.0, 1.0);
    float ribCount = max(8.0, u_phase.y);
    float intensity = max(0.0, u_phase.z);
    float seed = u_phase.w;

    float uRaw = clamp(fragTexCoord.x, 0.0, 1.0);
    float u = (u_style.z < 0.0) ? (1.0 - uRaw) : uRaw;
    float v = clamp(fragTexCoord.y, 0.0, 1.0); // 0 = inner hub, 1 = outer feathered tip

    // Crisp sweep-open (0..0.24), linger softly on ground (0.24..0.68), whisper fade (0.68..1.0).
    float head = smoothstep(0.0, 0.24, t);
    float tail = smoothstep(0.56, 1.0, t);
    float headMask = 1.0 - smoothstep(head - 0.16, head + 0.03, u);
    float tailMask = smoothstep(tail - 0.22, tail + 0.06, u);
    // Soft bell taper across the arc so side borders vanish organically (no stiff wedge edges!).
    float arcSoft = pow(sin(u * 3.14159265), 0.72);
    float env = smoothstep(0.0, 0.06, t) * (1.0 - smoothstep(0.64, 1.0, t));
    float lifeMask = headMask * tailMask * arcSoft * env;
    if (lifeMask <= 0.002) discard;

    // Fine radial needle-rays with organic varied lengths & feathered inner/outer fade.
    float ribCoord = u * ribCount;
    float ribIdx = floor(ribCoord);
    float ribFrac = fract(ribCoord) - 0.5;
    float ribAA = max(0.022, fwidth(ribCoord) * 1.10);
    float ribRand = sf_hash(ribIdx + seed * 17.3);
    float ribRand2 = sf_hash(ribIdx * 3.7 + seed * 11.1);
    float ribLen = 0.62 + 0.36 * ribRand;
    float ribStart = 0.02 + 0.12 * ribRand2;

    // Razor-thin hairlines (much finer than geometric stripes)
    float ribCore = exp(-pow(abs(ribFrac) / max(0.032, ribAA * 0.72), 2.0));
    float ribSoft = exp(-pow(abs(ribFrac) / 0.14, 2.0));
    float radialFade = smoothstep(ribStart, ribStart + 0.18, v)
                     * (1.0 - smoothstep(ribLen - 0.24, ribLen, v));
    float ribEnergy = (0.55 + 0.70 * ribRand2) * radialFade;

    // Subtle wispy dark-cobalt ground haze ONLY where ribs live (zero hard wedge polygon)
    float softVeil = smoothstep(0.04, 0.35, v) * (1.0 - smoothstep(0.45, 0.96, v)) * (0.20 + 0.55 * ribSoft);

    // Whisper-thin crescent slash glint ONLY during the initial sweep flash (fades out by t=0.38!)
    float sweepFlash = (1.0 - smoothstep(0.14, 0.38, t)) * exp(-pow((u - head) / 0.18, 2.0));
    float thinRim = exp(-pow((v - 0.84) / max(0.018, fwidth(v) * 1.3), 2.0)) * sweepFlash;

    float covRaw = (softVeil * 0.52 * u_style.y + ribCore * ribEnergy * 0.68 + thinRim * 0.48) * lifeMask;
    float coverage = clamp(covRaw * clamp(intensity, 0.4, 1.6), 0.0, 0.82);
    if (coverage <= 0.002) discard;

    vec3 bodyCol = mix(u_body, u_mid * 0.42, clamp(ribCore * 0.42 + thinRim * 0.35, 0.0, 0.72));

    float bloomScale = mix(0.75, 1.30, clamp(u_style.x * 0.5, 0.0, 1.0));
    vec3 ribEmit = mix(u_mid, u_rim, 0.28 * ribCore * (1.0 - v * 0.45)) * (ribCore * ribEnergy * 1.65 + ribSoft * radialFade * 0.24);
    vec3 rimEmit = u_rim * thinRim * 2.10;
    vec3 radiance = (ribEmit + rimEmit) * (lifeMask * intensity);
    vec3 glow = VFX_TonemapSafeEmission(radiance, bloomScale, 1.0);

    finalColor = VFX_ResolvePremultiplied(bodyCol, 1.0, coverage, glow, 1.0, 1.0);
}
