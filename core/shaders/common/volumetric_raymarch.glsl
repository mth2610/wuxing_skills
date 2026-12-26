// ============================================================================
// volumetric_raymarch.glsl — Shared Volumetric Raymarching Primitives
// ============================================================================
// Backend-agnostic (Vulkan 1.1 rlvk, OpenGL 3.3 Core, Android GLES 3.00):
//   - 64^3 seamless tileable RGBA8 3D noise packed into a 528x528 2D atlas
//     (8x8 tiles of 66x66: 64x64 interior + 1px periodic wrap border on all
//     4 sides), giving exact periodic trilinear 3D filtering in 2 textureLod taps.
//   - Jimenez 2014 Interleaved Gradient Noise (mobile-safe, zero sin()).
//   - Exact world-space ray reconstruction + linear view-axis scene depth clip.
//   - Exact premultiplied volumetric compositing with occluded air refraction
//     and bright-background optical adaptation via VFX_ResolvePremultiplied.
// ============================================================================

const float VR_NOISE_N         = 64.0;
const float VR_NOISE_TILE      = 66.0;
const float VR_NOISE_TILES_ROW = 8.0;
const float VR_NOISE_INV_ATLAS = 1.0 / 528.0;

// Precomputed rot2(0.32) matrix for tilted equatorial Mach/accretion ring (zero trig per step)
const mat2 VR_RING_TILT = mat2(0.94924, -0.31457, 0.31457, 0.94924);

// Interleaved Gradient Noise (Jimenez 2014) — decorrelated in both screen axes, no sin()
float vr_ign(vec2 p, float frame)
{
    p += fract(frame * 0.61803399) * 5.588238;
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

// Analytic Ray-Sphere intersection centered at local origin
vec2 vr_intersectSphere(vec3 ro, vec3 rd, float r)
{
    float b = dot(ro, rd);
    float c = dot(ro, ro) - r * r;
    float h = b * b - c;
    if (h < 0.0) return vec2(-1.0);
    h = sqrt(h);
    return vec2(-b - h, -b + h);
}

mat2 vr_rot2(float a)
{
    float s = sin(a);
    float c = cos(a);
    return mat2(c, -s, s, c);
}

float vr_luma(vec3 c)
{
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

// Exact periodic bilinear sample of one Z-slice from the 528x528 8x8 padded atlas.
// Interior texels 0..63 reside at atlas pixel indices 1..64; index 0 wraps 63,
// index 65 wraps 0. Coordinate `xy01 * 64.0 + 1.5` spans [1.5, 65.5) seamlessly.
vec4 vr_sampleNoiseSlice(sampler2D atlasTex, vec2 xy01, float slice)
{
    float tx = mod(slice, VR_NOISE_TILES_ROW);
    float ty = floor(slice / VR_NOISE_TILES_ROW);
    vec2 px = vec2(tx, ty) * VR_NOISE_TILE + xy01 * VR_NOISE_N + 1.5;
    return textureLod(atlasTex, px * VR_NOISE_INV_ATLAS, 0.0);
}

// Exact seamless periodic trilinear 3D texture sample (R: fBm, G: Worley, B: Warp, A: Ridged)
vec4 vr_sampleNoise3D(sampler2D atlasTex, vec3 uvw)
{
    vec3 f = fract(uvw);
    float zf = f.z * VR_NOISE_N;
    float z0 = floor(zf);
    float z1 = mod(z0 + 1.0, VR_NOISE_N);
    float tz = zf - z0;
    return mix(vr_sampleNoiseSlice(atlasTex, f.xy, z0),
               vr_sampleNoiseSlice(atlasTex, f.xy, z1), tz);
}

// Saturation-preserving HDR shaping for volumetric plasma emission in Wuxing's linear pipeline.
// Keeps mid-tones richly chromatic (deep crimson, burnt amber, electric teal, violet, jade)
// while allowing only true narrow incandescent cores/filaments to cross the 1.25 bloom threshold.
vec3 vr_shapeEmissionHDR(vec3 hdr, float exposure, float brightBg)
{
    vec3 col = max(hdr * exposure, vec3(0.0));
    float lum = vr_luma(col);
    if (lum <= 1e-5) return vec3(0.0);

    // Gentle shoulder compression for broad glow so bright mid-tones stay vivid under global ACES,
    // plus a controlled incandescent lift for narrow peak filaments (> 1.45 linear).
    float softLum = lum / (1.0 + lum * 0.22);
    float peakLift = smoothstep(1.35, 3.60, lum) * mix(1.05, 0.62, brightBg);
    float targetLum = softLum + peakLift;
    vec3 shaped = col * (targetLum / lum);

    // Subtle white-hot desaturation ONLY at the hottest core tips (matches WebGL2 filmic peak)
    float hotDesat = smoothstep(1.85, 5.20, lum) * 0.34;
    return mix(shaped, vec3(targetLum), hotDesat);
}

// Prepare straight body + linear HDR emission + premultiplied coverage for VFX_ResolvePremultiplied.
// Exact radiative transfer with BLEND_ALPHA_PREMULTIPLY:
//   outAlpha  = 1 - transmittance * (1 - refractMask)
//   outPremul = accumLight + bgRefr * (refractMask * transmittance)
//   result    = outPremul + bgOrig * (1 - outAlpha)
//             = accumLight + mix(bgOrig, bgRefr, refractMask) * transmittance
void vr_prepareVolumeOutputs(vec3 accumSmoke, vec3 accumEmission, float transmittance,
                             vec3 bgRefr, float refractMask, float exposure, float brightBg,
                             out vec3 outBodyStraight, out float outAlpha, out vec3 outEmitLin)
{
    float T = clamp(transmittance, 0.0, 1.0);
    float rMask = clamp(refractMask, 0.0, 1.0);
    outAlpha = clamp(1.0 - T * (1.0 - rMask), 0.0, 1.0);

    // Smoke stays grounded in linear physical reflectance; slightly deeper charcoal on bright daylight plates
    vec3 smokeLin = max(accumSmoke * exposure * mix(1.0, 0.74, brightBg), vec3(0.0));
    outEmitLin = vr_shapeEmissionHDR(accumEmission, exposure, brightBg);

    // Carry refracted background + scattered smoke in the BODY slot so VFX_LuminousOpacity
    // responds strictly to saturated plasma emission, never to refracted white scenery.
    vec3 bodyPremul = smokeLin + bgRefr * (rMask * T);
    outBodyStraight = (outAlpha > 1e-4) ? (bodyPremul / outAlpha) : vec3(0.0);
}
