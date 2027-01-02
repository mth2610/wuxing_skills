#version 330

#ifdef GL_ES
precision highp float;
#endif

// AAA Phase 2 — Full-Motion Temporal Anti-Aliasing & TSR-Lite Upscaler.
// Supports:
//  1. Per-object motion vectors (cross-shaped closest-depth velocity dilation) from Thin G-Buffer RT1
//  2. Analytical camera reprojection fallback (prevVP * invCurrVP * depth) for static world
//  3. 5-tap Catmull-Rom bicubic history resampling (crispness during camera pans)
//  4. YCoCg variance + rounded AABB ray-clipping + VFX reactive mask
//  5. TSR-Lite temporal upscaling when history resolution exceeds source scene resolution

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;          // Current frame HDR color (scene res)
uniform sampler2D u_historyTex;      // Previous resolved HDR color (display/history res)
uniform sampler2D u_currDepthTex;    // Current linear view-Z depth
uniform sampler2D u_prevDepthTex;    // Previous linear view-Z depth
#ifndef TAA_NO_VELOCITY
uniform sampler2D u_velocityTex;     // Optional Thin G-Buffer RT1 (R16G16F screen UV velocity)
uniform sampler2D u_flagsTex;        // Optional Thin G-Buffer RT2 (.g = reactive mask)
uniform float u_hasVelocity;         // >0.5 when u_velocityTex / u_flagsTex are bound
#endif
uniform vec2 u_texelSize;            // 1 / currHdr size
uniform vec2 u_historyTexelSize;     // 1 / history target size
uniform vec2 u_depthTexelSize;       // 1 / depth texture size
uniform float u_firstFrame;
uniform float u_historySamples;
uniform float u_depthValid;
uniform float u_fastTaps;
uniform float u_depthFar;
#ifndef TAA_STATIC_CAM
uniform float u_hasCameraReproj;     // >0.5 when u_invCurrViewProj / u_prevViewProj are valid
uniform mat4  u_invCurrViewProj;     // Unjittered inverse(currProj * currView)
uniform mat4  u_prevViewProj;        // Unjittered prevProj * prevView
uniform vec3  u_camPos;              // World camera pos
uniform vec3  u_camForward;          // Normalized world view forward
#endif
uniform vec2  u_jitterUV;            // Current frame subpixel jitter offset in UV space
uniform vec2  u_prevJitterUV;        // Previous depth lives on its jittered scene grid
#ifndef TAA_NO_DEBUG
uniform int   u_gfxDebugView;
#endif

float Peak(vec3 c) { return max(c.r, max(c.g, c.b)); }
bool Finite(vec3 c) { float s = c.r + c.g + c.b; return s >= -1e30 && s <= 1e30; }
vec3 SafeColor(vec3 c, vec3 fallback)
{
    float s = c.r + c.g + c.b;
    return (s >= -1e30 && s <= 1e30) ? clamp(c, vec3(0.0), vec3(65504.0)) : fallback;
}
vec3 RGBToYCoCg(vec3 c)
{
    return vec3(dot(c, vec3(0.25, 0.50, 0.25)),
                0.5 * (c.r - c.b), 0.5 * c.g - 0.25 * (c.r + c.b));
}
vec3 YCoCgToRGB(vec3 c)
{
    return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z);
}
vec3 Compress(vec3 c) { return c / (1.0 + 0.25 * Peak(c)); }
vec3 Decompress(vec3 c)
{
    c = max(c, vec3(0.0));
    return c / max(1.0 - 0.25 * Peak(c), 4.0 / 65508.0);
}
vec3 ClipHistory(vec3 center, vec3 history, vec3 lo, vec3 hi)
{
    vec3 d = history - center;
    vec3 extent = mix(center - lo, hi - center, greaterThanEqual(d, vec3(0.0)));
    vec3 t = max(extent, vec3(0.0)) / max(abs(d), vec3(1e-7));
    t = mix(t, vec3(1.0), lessThan(abs(d), vec3(1e-7)));
    return center + d * clamp(min(t.x, min(t.y, t.z)), 0.0, 1.0);
}

#if !defined(TAA_STATIC_CAM) || !defined(TAA_NO_VELOCITY)
// 5-tap optimized Catmull-Rom bicubic history fetch (Jorge Jimenez / UE4 Filmic SMAA)
vec3 SampleHistoryCatmullRom(sampler2D tex, vec2 uv, vec2 texel)
{
    vec2 texSize = 1.0 / max(texel, vec2(1e-6));
    vec2 samplePos = uv * texSize;
    vec2 tc1 = floor(samplePos - 0.5) + 0.5;
    vec2 f = samplePos - tc1;
    vec2 f2 = f * f;
    vec2 f3 = f2 * f;

    vec2 w0 = f2 - 0.5 * (f3 + f);
    vec2 w1 = 1.5 * f3 - 2.5 * f2 + 1.0;
    vec2 w3 = 0.5 * (f3 - f2);
    vec2 w2 = 1.0 - w0 - w1 - w3;

    vec2 w12 = w1 + w2;
    vec2 tc0 = (tc1 - 1.0) * texel;
    vec2 tc3 = (tc1 + 2.0) * texel;
    vec2 tc12 = (tc1 + w2 / max(w12, vec2(1e-5))) * texel;

    vec2 halfT = 0.5 * texel;
    tc0  = clamp(tc0,  halfT, 1.0 - halfT);
    tc12 = clamp(tc12, halfT, 1.0 - halfT);
    tc3  = clamp(tc3,  halfT, 1.0 - halfT);

    vec3 result = vec3(0.0);
    result += SafeColor(textureLod(tex, vec2(tc12.x, tc0.y),  0.0).rgb, vec3(0.0)) * (w12.x * w0.y);
    result += SafeColor(textureLod(tex, vec2(tc0.x,  tc12.y), 0.0).rgb, vec3(0.0)) * (w0.x  * w12.y);
    result += SafeColor(textureLod(tex, vec2(tc12.x, tc12.y), 0.0).rgb, vec3(0.0)) * (w12.x * w12.y);
    result += SafeColor(textureLod(tex, vec2(tc3.x,  tc12.y), 0.0).rgb, vec3(0.0)) * (w3.x  * w12.y);
    result += SafeColor(textureLod(tex, vec2(tc12.x, tc3.y),  0.0).rgb, vec3(0.0)) * (w12.x * w3.y);
    float wSum = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return max(result / max(wSum, 1e-5), vec3(0.0));
}
#endif

#ifndef TAA_STATIC_CAM
// Reproject a pixel's world position from linear view-Z using unjittered camera matrices.
// Uses ndc.z = 0.0 (near mid-plane ~2m) instead of far-plane z = 1.0 for high float32 precision.
vec4 PreviousClip(vec2 uv, float linearZ)
{
    vec4 midP = u_invCurrViewProj * vec4(uv * 2.0 - 1.0, 0.0, 1.0);
    // Ray scale cancels in the view-Z ratio. Avoid both normalization
    // and a separate homogeneous divide, especially in long-range views.
    vec3 ray = midP.xyz - u_camPos * midP.w;
    vec3 worldPos = u_camPos + ray * (linearZ / max(dot(ray, u_camForward), 1e-6));
    return u_prevViewProj * vec4(worldPos, 1.0);
}
#endif

// Compact neighborhood accumulator: tracks one active (lo, hi) pair to save 6 live scalar
// registers per fragment; crossLo/crossHi are snapshotted once after the 4 axial taps.
struct Neighborhood {
    vec3 m1, m2;
    float weight, peak;
    vec3 lo, hi;
};

void AccumulateNeighbor(inout Neighborhood n, vec2 uv, vec2 offset)
{
    // Hardware TEXTURE_WRAP_CLAMP already clamps out-of-bounds UVs; reuse sp in Compress.
    vec3 rgb = SafeColor(textureLod(texture0, uv + offset * u_texelSize, 0.0).rgb, vec3(0.0));
    float sp = Peak(rgb);
    n.peak = max(n.peak, sp);
    vec3 v = RGBToYCoCg(rgb * (1.0 / (1.0 + 0.25 * sp)));
    float w = 1.0 / (1.0 + sp * 0.35);
    n.m1 += v * w;
    n.m2 += (v * v) * w;
    n.weight += w;
    n.lo = min(n.lo, v);
    n.hi = max(n.hi, v);
}

void main()
{
#ifdef TAA_NATIVE_RES
    vec2 srcUV = fragTexCoord;
#else
    // Sample current frame at exact integer texel center (zero bilinear blur!) for native 1:1 TAA.
    // Only apply +u_jitterUV alignment when temporally upscaling (history res > source res);
    // rlFrustum(-right - jitX, ...) shifts rendered pixels by +u_jitterUV in UV space.
    bool isUpscaling = all(greaterThan(u_historyTexelSize, vec2(0.0))) && any(greaterThan(u_texelSize, u_historyTexelSize));
    vec2 srcUV = isUpscaling
                     ? clamp(fragTexCoord + u_jitterUV, 0.5 * u_texelSize, 1.0 - 0.5 * u_texelSize)
                     : fragTexCoord;
#endif
    vec4 currSample = textureLod(texture0, srcUV, 0.0);
    vec3 curr = SafeColor(currSample.rgb, vec3(0.0));
    float alpha = (isnan(currSample.a) || isinf(currSample.a)) ? 1.0 : clamp(currSample.a, -65504.0, 65504.0);
    finalColor = vec4(curr, alpha);
    if (u_firstFrame > 0.5) return;
#ifdef TAA_NO_DEBUG
    const bool debugVelocity = false;
    const bool debugReject = false;
#else
    bool debugVelocity = u_gfxDebugView == 11;
    bool debugReject = u_gfxDebugView == 12;
#endif
#ifdef TAA_NO_VELOCITY
    const float reactiveMask = 0.0;
    const bool needDilation = false;
    vec2 prevUV = fragTexCoord;
    vec2 histTexel = (u_historyTexelSize.x > 0.0) ? u_historyTexelSize : u_texelSize;
#elif defined(TAA_VEL_ONLY_FLAGS)
    // Velocity-only pass (no G-buffer pre-pass): u_flagsTex is only written on swaying
    // vegetation fragments that also write u_velocityTex. Reading velocity first skips
    // the 3.7 MB u_flagsTex fetch on ~80% of screen pixels (sky, terrain, buildings).
    vec2 prevUV = fragTexCoord;
    vec2 histTexel = (u_historyTexelSize.x > 0.0) ? u_historyTexelSize : u_texelSize;
    vec2 centerVel = vec2(0.0);
    bool needDilation = false;
    float reactiveMask = 0.0;
    if (u_hasVelocity > 0.5) {
        centerVel = textureLod(u_velocityTex, srcUV, 0.0).rg;
        float velSum = centerVel.x + centerVel.y;
        if (velSum >= -1e30 && velSum <= 1e30 && dot(centerVel, centerVel) > 1e-10) {
            reactiveMask = clamp(textureLod(u_flagsTex, srcUV, 0.0).g, 0.0, 1.0);
            if (!debugReject && reactiveMask >= 0.999) return;
            vec2 cVelPx = centerVel / max(histTexel, vec2(1e-6));
            needDilation = dot(cVelPx, cVelPx) > 0.0625;
        }
    }
#else
    // Masks are attached to the current G-buffer, not the unjittered display.
    float reactiveMask = (u_hasVelocity > 0.5 && !debugVelocity)
        ? clamp(textureLod(u_flagsTex, srcUV, 0.0).g, 0.0, 1.0) : 0.0;
    if (!debugReject && reactiveMask >= 0.999) return;

    vec2 prevUV = fragTexCoord;
    vec2 histTexel = (u_historyTexelSize.x > 0.0) ? u_historyTexelSize : u_texelSize;
    // Lazy velocity dilation: sample the center velocity first and only gather the
    // 4 depth neighbors when motion exceeds 0.25 px (sub-quarter-pixel grass sway
    // stays within the current pixel silhouette, while centerVel still drives exact reprojection).
    vec2 centerVel = vec2(0.0);
    bool needDilation = false;
    if (u_hasVelocity > 0.5) {
        centerVel = textureLod(u_velocityTex, srcUV, 0.0).rg;
        float velSum = centerVel.x + centerVel.y;
        if (velSum >= -1e30 && velSum <= 1e30) {
            vec2 cVelPx = centerVel / max(histTexel, vec2(1e-6));
            needDilation = dot(cVelPx, cVelPx) > 0.0625;
        }
    }
#endif

    // 1. Reproject from velocity or camera motion. A stationary pixel needs
    // no depth until the disocclusion check after the history fast path.
    float farPlane = (u_depthFar > 0.01) ? u_depthFar : 1000.0;
    float farValidLimit = farPlane * 0.992;
#ifdef TAA_STATIC_CAM
    bool earlyDepth = needDilation;
#else
    bool earlyDepth = needDilation || u_hasCameraReproj > 0.5;
#endif
    float dCurr = (u_depthValid > 0.5 && earlyDepth)
        ? textureLod(u_currDepthTex, srcUV, 0.0).r : farPlane;
    float dMin = dCurr, dMax = dCurr;
    vec2 closestUV = srcUV;
    bool gatheredDepthNeighbors = u_depthValid > 0.5 && needDilation;
#ifndef TAA_NO_VELOCITY
    if (gatheredDepthNeighbors) {
        float closestDepth = dCurr;
        vec2 dStep = max(u_depthTexelSize, u_texelSize);
        vec2 dOffs[4] = vec2[4](
            vec2(-1.0, 0.0), vec2(1.0, 0.0), vec2(0.0, -1.0), vec2(0.0, 1.0)
        );
        for (int k = 0; k < 4; ++k) {
            vec2 q = clamp(srcUV + dOffs[k] * dStep, vec2(0.0), vec2(1.0));
            float dn = textureLod(u_currDepthTex, q, 0.0).r;
            if (dn > 0.01) {
                dMin = min(dMin, dn);
                dMax = max(dMax, dn);
                if (dn < closestDepth) {
                    closestDepth = dn;
                    closestUV = q;
                }
            }
        }
    }
#endif

    float expectedPrevZ = dCurr;
    bool usedVelocity = false;
#ifndef TAA_NO_VELOCITY
    if (u_hasVelocity > 0.5) {
        vec2 vel = (closestUV == srcUV) ? centerVel
                                              : textureLod(u_velocityTex, closestUV, 0.0).rg;
        if (!any(isnan(vel)) && !any(isinf(vel)) && dot(vel, vel) > 1e-10) {
            prevUV = fragTexCoord - vel;
            usedVelocity = true;
        }
    }
#endif
#ifndef TAA_STATIC_CAM
    if (!usedVelocity && u_hasCameraReproj > 0.5) {
        // Use this pixel's own depth (dCurr) across the full view frustum (no 500m cliff!)
        // so distant 1-6km mountains reproject identically to foreground geometry.
        if (u_depthValid > 0.5 && dCurr > 0.01 && dCurr < farValidLimit) {
            vec4 clip = PreviousClip(fragTexCoord, dCurr);
            expectedPrevZ = clip.w;
            prevUV = clip.w > 1e-5 ? (clip.xy / clip.w) * 0.5 + 0.5 : vec2(-1.0);
        } else {
            vec4 midP = u_invCurrViewProj * vec4(fragTexCoord * 2.0 - 1.0, 0.0, 1.0);
            // Sky is a direction. Camera translation must not shift it.
            vec3 rayDir = midP.xyz - u_camPos * midP.w;
            vec4 prevClip = u_prevViewProj * vec4(rayDir, 0.0);
            prevUV = (prevClip.w > 1e-5) ? ((prevClip.xy / prevClip.w) * 0.5 + 0.5) : vec2(-1.0);
        }
    }
#endif

#if defined(TAA_STATIC_CAM) && defined(TAA_NO_VELOCITY)
    const float motionMag = 0.0;
    vec3 rawHist = textureLod(u_historyTex, prevUV, 0.0).rgb;
#else
    if (any(isnan(prevUV)) || any(isinf(prevUV))) return;
    vec2 motionPx = (fragTexCoord - prevUV) / max(histTexel, vec2(1e-6));
    float motionMag = length(motionPx);
#ifndef TAA_NO_DEBUG
    if (debugVelocity) {
        finalColor = vec4(clamp(vec3(0.5 + motionPx * 0.125, motionMag * 0.125), 0.0, 1.0), 1.0);
        return;
    }
#endif
    // Use a texel-relative guard. A fixed 0.001 excluded several rows at 4K.
    vec2 guard = 0.499 * histTexel;
    if (any(lessThan(prevUV, guard)) || any(greaterThan(prevUV, 1.0 - guard))) {
#ifndef TAA_NO_DEBUG
        if (debugReject) finalColor = vec4(1.0,0.0,1.0,1.0);
#endif
        return;
    }
    // Pure smooth sky has zero high-frequency detail; 1-tap bilinear reprojection matches
    // 5-tap Catmull-Rom visually while saving 4 RGBA16F fetches per sky pixel during pans.
    bool currIsSky = (u_depthValid > 0.5 && earlyDepth && !(dCurr > 0.01 && dCurr < farValidLimit));
    vec3 rawHist = (motionMag > 0.35 && !(currIsSky && !usedVelocity))
                       ? SampleHistoryCatmullRom(u_historyTex, prevUV, histTexel)
                       : textureLod(u_historyTex, prevUV, 0.0).rgb;
#endif
    if (!Finite(rawHist)) return;
    vec3 hist = SafeColor(rawHist, curr);
    float currPeak = Peak(curr), histPeak = Peak(hist);
    float difference = Peak(abs(curr - hist));
    if (!debugReject && reactiveMask <= 0.001 &&
        motionMag < 0.02 && difference <= 0.01 * max(0.5, max(currPeak, histPeak))) {
        float fastAlpha = 1.0 / clamp(u_historySamples + 1.0, 2.0, 8.0);
        finalColor = vec4(mix(hist, curr, fastAlpha), alpha);
        return;
    }

    // These reads only contribute to the full resolve.
    if (u_depthValid > 0.5 && !earlyDepth) {
        dCurr = textureLod(u_currDepthTex, srcUV, 0.0).r;
        dMin = dMax = expectedPrevZ = dCurr;
    }

    // Reject depth disocclusions before the 5/9-tap color neighborhood.
    // A foreground/background transition must not be accepted just because
    // a neighboring texel happens to contain the old surface.
    float depthReactive = 0.0;
    bool isSmoothSky = false;
    if (u_depthValid > 0.5) {
        float dPrev = textureLod(u_prevDepthTex, prevUV + u_prevJitterUV, 0.0).r;
        bool oldSurface = dPrev > 0.01 && dPrev < farValidLimit;
        bool surface = dCurr > 0.01 && dCurr < farValidLimit;
        isSmoothSky = !oldSurface && !surface;
        if (oldSurface != surface || !(dPrev > 0.0) || !(dCurr > 0.0)) {
            depthReactive = 1.0;
        } else if (surface) {
            float tol = mix(0.030, 0.065, clamp(motionMag * 0.15, 0.0, 1.0));
#ifndef TAA_STATIC_CAM
            // A velocity gives UV displacement only. Even with nonzero
            // velocity, camera motion shifts the depth of a static plane.
            if (usedVelocity && u_hasCameraReproj > 0.5)
                expectedPrevZ = PreviousClip(fragTexCoord, dCurr).w;
#endif
            float denom = max(min(expectedPrevZ, dPrev), 0.5);
            float deltaZ = abs(expectedPrevZ - dPrev) / denom;
            if (deltaZ > tol) {
                // Reuse the velocity dilation interval. For static geometry
                // compare in the previous camera's view space, including dolly.
                float rejection = smoothstep(tol, 2.5 * tol, deltaZ);
                if (gatheredDepthNeighbors && dPrev >= dMin && dPrev <= dMax)
                    rejection *= mix(0.25, 1.0, smoothstep(2.0 * tol, 5.0 * tol, deltaZ));
                depthReactive = rejection;
            }
        }
        // A static, unmasked silhouette can flip coverage under jitter.
        // Test only the two directions that the old sample could occupy.
        // Require an actual matching surface, not an arbitrary depth interval.
#ifdef TAA_STATIC_CAM
        if (depthReactive > 0.40 && !needDilation &&
            reactiveMask <= 0.001 && dPrev > 0.01 && dCurr > 0.01) {
#else
        if (depthReactive > 0.40 && u_hasCameraReproj < 0.5 && !needDilation &&
            reactiveMask <= 0.001 && dPrev > 0.01 && dCurr > 0.01) {
#endif
            vec2 shift = (u_jitterUV - u_prevJitterUV) / max(u_texelSize, vec2(1e-6));
            vec2 stepUV = max(u_depthTexelSize, u_texelSize) * sign(shift);
            for (int axis = 0; axis < 2; ++axis) {
                if (abs(shift[axis]) < 0.05) continue;
                vec2 q = srcUV + (axis == 0 ? vec2(stepUV.x, 0.0) : vec2(0.0, stepUV.y));
                if (any(lessThan(q, vec2(0.0))) || any(greaterThanEqual(q, vec2(1.0)))) continue;
                float candidate = textureLod(u_currDepthTex, q, 0.0).r;
                if (abs(candidate - dPrev) < 0.03 * dPrev) {
                    depthReactive = 0.40;
                    break;
                }
            }
        }
        if (depthReactive >= 0.999 || reactiveMask >= 0.999) {
#ifndef TAA_NO_DEBUG
            if (debugReject) finalColor = vec4(1.0,0.0,depthReactive,1.0);
#endif
            return;
        }
    }

    // 2. Neighborhood YCoCg statistics in Karis-weighted compressed HDR space
    //    (Karis SIGGRAPH 2014: suppresses isolated specular fireflies from expanding AABB).
    vec3 centerComp = curr * (1.0 / (1.0 + 0.25 * currPeak));
    vec3 center = RGBToYCoCg(centerComp);
    vec3 histYCoCg = RGBToYCoCg(hist * (1.0 / (1.0 + 0.25 * histPeak)));
    float wCenter = 1.0 / (1.0 + currPeak * 0.35);
    vec3 m1 = center * wCenter, m2 = (center * center) * wCenter;
    float wSum = wCenter;
    float neighborhoodPeak = currPeak;
    vec3 mean, sigma, roundLo, roundHi;
    {
        Neighborhood n = Neighborhood(m1, m2, wSum, currPeak, center, center);
        // Evaluate the 4 axial cross taps first. On smooth interior surfaces, pure sky, or when
        // u_fastTaps is active, skip the 4 diagonal taps; every diagonal edge, foliage silhouette,
        // or moving pixel on >= HIGH still runs all 9 taps.
        AccumulateNeighbor(n, srcUV, vec2( 0.0, -1.0));
        AccumulateNeighbor(n, srcUV, vec2(-1.0,  0.0));
        AccumulateNeighbor(n, srcUV, vec2( 1.0,  0.0));
        AccumulateNeighbor(n, srcUV, vec2( 0.0,  1.0));
        vec3 crossLo = n.lo;
        vec3 crossHi = n.hi;
        vec3 crossSpan = crossHi - crossLo;
        bool skipDiagonals = (u_fastTaps > 0.5) ||
                             (isSmoothSky && reactiveMask <= 0.001) ||
                             (all(greaterThanEqual(histYCoCg, crossLo)) &&
                              all(lessThanEqual(histYCoCg, crossHi)) &&
                              max(crossSpan.x, max(crossSpan.y, crossSpan.z)) < 0.26 &&
                              motionMag < 0.15 && depthReactive <= 0.001 && reactiveMask <= 0.001);
        if (!skipDiagonals) {
            AccumulateNeighbor(n, srcUV, vec2(-1.0, -1.0));
            AccumulateNeighbor(n, srcUV, vec2( 1.0, -1.0));
            AccumulateNeighbor(n, srcUV, vec2(-1.0,  1.0));
            AccumulateNeighbor(n, srcUV, vec2( 1.0,  1.0));
        }
        neighborhoodPeak = n.peak;
        float invW = 1.0 / max(n.weight, 1e-5);
        mean = n.m1 * invW;
        sigma = sqrt(max(n.m2 * invW - mean * mean, vec3(0.0)));
        roundLo = skipDiagonals ? crossLo : 0.5 * (n.lo + crossLo);
        roundHi = skipDiagonals ? crossHi : 0.5 * (n.hi + crossHi);
    }

    // 3. Crisp variance-box ray clipping + anti-smear motion & un-vectored ghosting rejection
    vec3 normDelta = abs(histYCoCg - mean) / max(sigma, vec3(0.022));
    float ldrReactive = smoothstep(2.0, 4.0, max(normDelta.x, max(normDelta.y, normDelta.z)));
    float hdrReactive = smoothstep(1.35, 3.6, max(currPeak, histPeak)) *
                        smoothstep(0.12, 0.68, difference / max(0.25, max(currPeak, histPeak)));
    float hardReactive = max(max(hdrReactive, depthReactive), reactiveMask);
    float motionTighten = clamp(motionMag * 0.18, 0.0, 0.80);
    float gamma = mix(1.15, 0.72, max(hardReactive, motionTighten));

    vec3 low  = min(center, max(roundLo, mean - gamma * sigma));
    vec3 high = max(center, min(roundHi, mean + gamma * sigma));
    vec3 clipped = ClipHistory(center, histYCoCg, low, high);

    // Clip-distance reactivity catches un-vectored moving objects (hero, weapons,
    // swaying foliage) while avoiding over-reacting to sub-pixel micro-shimmer.
    float clipDist = length(histYCoCg - clipped);
    float boxSpan  = max(length(high - low), 0.032);
    float clipReactive = smoothstep(0.16, 0.72, clipDist / boxSpan);

    // 8-sample Halton steady accumulation (12.5% steady current) kills sub-pixel shimmer;
    // rises decisively under real motion or disocclusion to stay crisp and ghost-free.
    float baseAlpha = 1.0 / clamp(u_historySamples + 1.0, 2.0, 8.0);
#if defined(TAA_STATIC_CAM) && defined(TAA_NO_VELOCITY)
    float motionAlpha = 0.0;
#else
    // Compensate for fractional bicubic resampling blur during camera pans: when prevUV
    // lands mid-texel, raise current-frame authority so fine textures do not turn to mush.
    vec2 histPos = prevUV / max(histTexel, vec2(1e-6)) - 0.5;
    vec2 subpixDist = abs(fract(histPos) - 0.5);
    float resampleBlur = clamp(1.0 - 2.0 * min(subpixDist.x, subpixDist.y), 0.0, 1.0);
    float movingFactor = smoothstep(0.08, 0.80, motionMag);
    float motionAlpha = clamp(motionMag * 0.12, 0.0, 0.36) + resampleBlur * 0.14 * movingFactor;
#endif
    float reactiveAlpha = max(max(depthReactive, reactiveMask), max(hdrReactive * 0.80, max(clipReactive * 0.62, ldrReactive * 0.34)));
    float alphaBlend = clamp(max(baseAlpha + motionAlpha, reactiveAlpha), 0.125, 1.0);

    vec3 blendedYCoCg = mix(clipped, center, alphaBlend);
    vec3 resolved = Decompress(YCoCgToRGB(blendedYCoCg));
    resolved = clamp(resolved, vec3(0.0), vec3(max(neighborhoodPeak, currPeak) * 1.15 + 0.01));
#ifndef TAA_NO_DEBUG
    if (u_gfxDebugView == 12) {
        // R = current-frame authority (disocclusion/rejection), G = history retention, B = depth reactive
        finalColor = vec4(alphaBlend, 1.0 - alphaBlend, depthReactive, 1.0);
        return;
    }
#endif
    finalColor = vec4(SafeColor(resolved, curr), alpha);
}
