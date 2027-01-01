#version 330

#ifdef GL_ES
precision highp float;
#endif

// AAA Phase 2 — Full-Motion Temporal Anti-Aliasing & TSR-Lite Upscaler.
// Supports:
//  1. Per-object motion vectors (3x3 closest-depth velocity dilation) from Thin G-Buffer RT1
//  2. Analytical camera reprojection fallback (prevVP * invCurrVP * depth) for static world
//  3. 5-tap Catmull-Rom bicubic history resampling (crispness during camera pans)
//  4. YCoCg variance + rounded AABB ray-clipping + VFX reactive mask (zero spell ghosting)
//  5. TSR-Lite temporal upscaling when history resolution exceeds source scene resolution

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;          // Current frame HDR color (scene res)
uniform sampler2D u_historyTex;      // Previous resolved HDR color (display/history res)
uniform sampler2D u_currDepthTex;    // Current linear view-Z depth
uniform sampler2D u_prevDepthTex;    // Previous linear view-Z depth
uniform sampler2D u_velocityTex;     // Optional Thin G-Buffer RT1 (R16G16F screen UV velocity)
uniform sampler2D u_flagsTex;        // Optional Thin G-Buffer RT2 (.g = reactive mask)
uniform vec2 u_texelSize;            // 1 / currHdr size
uniform vec2 u_historyTexelSize;     // 1 / history target size
uniform vec2 u_depthTexelSize;       // 1 / depth texture size
uniform float u_firstFrame;
uniform float u_historySamples;
uniform float u_depthValid;
uniform float u_fastTaps;
uniform float u_depthFar;
uniform float u_hasVelocity;         // >0.5 when u_velocityTex / u_flagsTex are bound
uniform float u_hasCameraReproj;     // >0.5 when u_invCurrViewProj / u_prevViewProj are valid
uniform mat4  u_invCurrViewProj;     // Unjittered inverse(currProj * currView)
uniform mat4  u_prevViewProj;        // Unjittered prevProj * prevView
uniform vec3  u_camPos;              // World camera pos
uniform vec3  u_camForward;          // Normalized world view forward
uniform vec2  u_jitterUV;            // Current frame subpixel jitter offset in UV space
uniform int   u_gfxDebugView;

float Peak(vec3 c) { return max(c.r, max(c.g, c.b)); }
bool Finite(vec3 c) { return !any(isnan(c)) && !any(isinf(c)); }
vec3 SafeColor(vec3 c, vec3 fallback)
{
    return Finite(c) ? clamp(c, vec3(0.0), vec3(65504.0)) : fallback;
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

// Reproject a pixel's world position from linear view-Z using unjittered camera matrices.
// Uses ndc.z = 0.0 (near mid-plane ~2m) instead of far-plane z = 1.0 for high float32 precision.
vec2 ReprojectStaticUV(vec2 uv, float linearZ)
{
    vec2 ndc = uv * 2.0 - 1.0;
    vec4 midP = u_invCurrViewProj * vec4(ndc, 0.0, 1.0);
    vec3 rayDir = normalize(midP.xyz / max(abs(midP.w), 1e-5) - u_camPos);
    float cosView = max(dot(rayDir, u_camForward), 0.05);
    vec3 worldPos = u_camPos + rayDir * (linearZ / cosView);
    vec4 prevClip = u_prevViewProj * vec4(worldPos, 1.0);
    if (prevClip.w <= 1e-5) return vec2(-1.0);
    return (prevClip.xy / prevClip.w) * 0.5 + 0.5;
}

// Keep the accumulation in row order while making every offset and
// cross/diagonal decision constant, including on drivers that keep GLSL loops.
struct Neighborhood {
    vec3 m1, m2;
    float weight, peak;
    vec3 lo, hi, crossLo, crossHi;
};

void AccumulateNeighbor(inout Neighborhood n, vec2 uv, vec2 offset)
{
    vec2 q = clamp(uv + offset * u_texelSize, vec2(0.0), vec2(1.0));
    vec3 rgb = max(textureLod(texture0, q, 0.0).rgb, vec3(0.0));
    float sp = Peak(rgb);
    n.peak = max(n.peak, sp);
    vec3 v = RGBToYCoCg(Compress(rgb));
    float w = 1.0 / (1.0 + sp * 0.35);
    n.m1 += v * w;
    n.m2 += (v * v) * w;
    n.weight += w;
    n.lo = min(n.lo, v);
    n.hi = max(n.hi, v);
    if (offset.x == 0.0 || offset.y == 0.0) {
        n.crossLo = min(n.crossLo, v);
        n.crossHi = max(n.crossHi, v);
    }
}

void main()
{
    // Sample current frame at exact integer texel center (zero bilinear blur!) for native 1:1 TAA.
    // Only apply +u_jitterUV alignment when temporally upscaling (history res > source res);
    // rlFrustum(-right - jitX, ...) shifts rendered pixels by +u_jitterUV in UV space.
    bool isUpscaling = u_historyTexelSize.x > 0.0 && (u_texelSize.x > u_historyTexelSize.x * 1.01);
    vec2 srcUV = isUpscaling
                     ? clamp(fragTexCoord + u_jitterUV, 0.5 * u_texelSize, 1.0 - 0.5 * u_texelSize)
                     : fragTexCoord;
    vec4 currSample = textureLod(texture0, srcUV, 0.0);
    vec3 curr = SafeColor(currSample.rgb, vec3(0.0));
    float alpha = (isnan(currSample.a) || isinf(currSample.a)) ? 1.0 : clamp(currSample.a, -65504.0, 65504.0);
    finalColor = vec4(curr, alpha);
    if (u_firstFrame > 0.5) return;

    // 1. Reproject from velocity or camera motion. A stationary pixel needs
    // no depth until the disocclusion check after the history fast path.
    float farPlane = (u_depthFar > 10.0) ? u_depthFar : 1000.0;
    float farValidLimit = farPlane * 0.992;
    vec2 prevUV = fragTexCoord;
    // Lazy velocity dilation: sample the center velocity first and only gather the
    // 4 depth neighbors when it is actually moving. At a stationary camera most
    // pixels have zero velocity, and the depth-interval check below still rejects
    // true disocclusions, so the eager dilation was 4 wasted fetches per pixel.
    vec2 centerVel = vec2(0.0);
    bool needDilation = false;
    if (u_hasVelocity > 0.5) {
        centerVel = textureLod(u_velocityTex, fragTexCoord, 0.0).rg;
        needDilation = !isnan(centerVel.x) && !isnan(centerVel.y) &&
                       dot(centerVel, centerVel) > 1e-10;
    }
    bool earlyDepth = needDilation || u_hasCameraReproj > 0.5;
    float dCurr = (u_depthValid > 0.5 && earlyDepth)
        ? textureLod(u_currDepthTex, fragTexCoord, 0.0).r : farPlane;
    float dMin = dCurr, dMax = dCurr;
    vec2 closestUV = fragTexCoord;
    bool gatheredDepthNeighbors = u_depthValid > 0.5 && needDilation;
    if (gatheredDepthNeighbors) {
        float closestDepth = dCurr;
        vec2 dStep = max(u_depthTexelSize, u_texelSize);
        vec2 dOffs[4] = vec2[4](
            vec2(-1.0, 0.0), vec2(1.0, 0.0), vec2(0.0, -1.0), vec2(0.0, 1.0)
        );
        for (int k = 0; k < 4; ++k) {
            vec2 q = clamp(fragTexCoord + dOffs[k] * dStep, vec2(0.0), vec2(1.0));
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

    bool usedVelocity = false;
    if (u_hasVelocity > 0.5) {
        vec2 vel = (closestUV == fragTexCoord) ? centerVel
                                              : textureLod(u_velocityTex, closestUV, 0.0).rg;
        if (!isnan(vel.x) && !isnan(vel.y) && dot(vel, vel) > 1e-10) {
            prevUV = fragTexCoord - vel;
            usedVelocity = true;
        }
    }
    if (!usedVelocity && u_hasCameraReproj > 0.5) {
        // Use this pixel's own depth (dCurr) across the full view frustum (no 500m cliff!)
        // so distant 1-6km mountains reproject identically to foreground geometry.
        if (u_depthValid > 0.5 && dCurr > 0.01 && dCurr < farValidLimit) {
            prevUV = ReprojectStaticUV(fragTexCoord, dCurr);
        } else {
            vec4 midP = u_invCurrViewProj * vec4(fragTexCoord * 2.0 - 1.0, 0.0, 1.0);
            vec3 rayDir = normalize(midP.xyz / max(abs(midP.w), 1e-5) - u_camPos);
            vec4 prevClip = u_prevViewProj * vec4(u_camPos + rayDir * (farPlane * 0.95), 1.0);
            prevUV = (prevClip.w > 1e-5) ? ((prevClip.xy / prevClip.w) * 0.5 + 0.5) : vec2(-1.0);
        }
    }

    // Off-screen disocclusion -> accept current frame cleanly
    if (any(lessThan(prevUV, vec2(0.001))) || any(greaterThan(prevUV, vec2(0.999)))) {
        return;
    }

    vec2 histTexel = (u_historyTexelSize.x > 0.0) ? u_historyTexelSize : u_texelSize;
    vec2 motionPx = (fragTexCoord - prevUV) / max(histTexel, vec2(1e-6));
    float motionMag = length(motionPx);
    vec3 rawHist = (motionMag > 0.35)
                       ? SampleHistoryCatmullRom(u_historyTex, prevUV, histTexel)
                       : textureLod(u_historyTex, prevUV, 0.0).rgb;
    if (!Finite(rawHist)) return;
    vec3 hist = SafeColor(rawHist, curr);
    float currPeak = Peak(curr), histPeak = Peak(hist);
    float difference = Peak(abs(curr - hist));
    if (u_gfxDebugView != 11 && u_gfxDebugView != 12 &&
        motionMag < 0.02 && difference <= 0.01 * max(0.5, max(currPeak, histPeak))) {
        float fastAlpha = 1.0 / clamp(u_historySamples + 1.0, 2.0, 8.0);
        finalColor = vec4(mix(hist, curr, fastAlpha), alpha);
        return;
    }

    // These reads only contribute to the full resolve.
    float reactiveMask = (u_hasVelocity > 0.5)
        ? clamp(textureLod(u_flagsTex, fragTexCoord, 0.0).g, 0.0, 1.0) : 0.0;
    if (u_depthValid > 0.5 && !earlyDepth) {
        dCurr = textureLod(u_currDepthTex, fragTexCoord, 0.0).r;
        dMin = dMax = dCurr;
    }

    // 2. Neighborhood YCoCg statistics in Karis-weighted compressed HDR space
    //    (Karis SIGGRAPH 2014: suppresses isolated specular fireflies from expanding AABB).
    vec3 centerComp = Compress(curr);
    vec3 center = RGBToYCoCg(centerComp);
    float wCenter = 1.0 / (1.0 + currPeak * 0.35);
    vec3 m1 = center * wCenter, m2 = (center * center) * wCenter;
    float wSum = wCenter;
    vec3 crossLo = center, crossHi = center;
    float neighborhoodPeak = currPeak;
    vec3 mean, sigma, roundLo, roundHi;
    if (u_fastTaps > 0.5) {
        vec2 offsets[4] = vec2[4](
            vec2(-1.0, 0.0), vec2(1.0, 0.0), vec2(0.0, -1.0), vec2(0.0, 1.0)
        );
        for (int k = 0; k < 4; ++k) {
            vec3 sampleRGB = max(textureLod(texture0, srcUV + offsets[k] * u_texelSize, 0.0).rgb, vec3(0.0));
            float sp = Peak(sampleRGB);
            neighborhoodPeak = max(neighborhoodPeak, sp);
            vec3 v = RGBToYCoCg(Compress(sampleRGB));
            float w = 1.0 / (1.0 + sp * 0.35);
            m1 += v * w; m2 += (v * v) * w; wSum += w;
            crossLo = min(crossLo, v);
            crossHi = max(crossHi, v);
        }
        mean = m1 / max(wSum, 1e-5);
        sigma = sqrt(max(m2 / max(wSum, 1e-5) - mean * mean, vec3(0.0)));
        roundLo = crossLo;
        roundHi = crossHi;
    } else {
        Neighborhood n = Neighborhood(m1, m2, wSum, currPeak, center, center, center, center);
        AccumulateNeighbor(n, srcUV, vec2(-1.0, -1.0));
        AccumulateNeighbor(n, srcUV, vec2( 0.0, -1.0));
        AccumulateNeighbor(n, srcUV, vec2( 1.0, -1.0));
        AccumulateNeighbor(n, srcUV, vec2(-1.0,  0.0));
        AccumulateNeighbor(n, srcUV, vec2( 1.0,  0.0));
        AccumulateNeighbor(n, srcUV, vec2(-1.0,  1.0));
        AccumulateNeighbor(n, srcUV, vec2( 0.0,  1.0));
        AccumulateNeighbor(n, srcUV, vec2( 1.0,  1.0));
        neighborhoodPeak = n.peak;
        mean = n.m1 / max(n.weight, 1e-5);
        sigma = sqrt(max(n.m2 / max(n.weight, 1e-5) - mean * mean, vec3(0.0)));
        roundLo = 0.5 * (n.lo + n.crossLo);
        roundHi = 0.5 * (n.hi + n.crossHi);
    }

    // 3. Reprojected depth-interval disocclusion check (jitter-safe at silhouettes across full farPlane)
    float depthReactive = 0.0;
    if (u_depthValid > 0.5) {
        float dPrev = textureLod(u_prevDepthTex, prevUV, 0.0).r;
        bool pValid = dPrev > 0.01 && dPrev < farValidLimit;
        float tolLo = mix(0.030, 0.065, clamp(motionMag * 0.15, 0.0, 1.0));
        bool centerValid = dCurr > 0.01 && dCurr < farValidLimit;
        // Fast path (~95% of interior pixels): if center depth already matches prevDepth
        // within tolLo, the 4-neighbor interval [dMin..dMax] also contains dPrev -> 0.0.
        bool needNeighbors = !gatheredDepthNeighbors &&
                             ((pValid != centerValid) ||
                              (pValid && centerValid && abs(dCurr - dPrev) > tolLo * max(min(dCurr, dPrev), 0.5)));
        if (needNeighbors) {
            vec2 dStep = max(u_depthTexelSize, u_texelSize);
            vec2 dOffs[4] = vec2[4](
                vec2(-1.0, 0.0), vec2(1.0, 0.0), vec2(0.0, -1.0), vec2(0.0, 1.0)
            );
            for (int k = 0; k < 4; ++k) {
                vec2 q = clamp(fragTexCoord + dOffs[k] * dStep, vec2(0.0), vec2(1.0));
                float dn = textureLod(u_currDepthTex, q, 0.0).r;
                if (dn > 0.01) {
                    dMin = min(dMin, dn);
                    dMax = max(dMax, dn);
                }
            }
        }
        bool cValid = dMin > 0.01 && dMax < farValidLimit;
        if (pValid && cValid) {
            float dDist = max(dMin - dPrev, max(dPrev - dMax, 0.0));
            float relDepth = dDist / max(min(dMin, dPrev), 0.5);
            depthReactive = smoothstep(tolLo, tolLo * 2.5, relDepth);
        } else if (pValid != cValid) {
            depthReactive = 1.0;
        }
    }

    // 4. Crisp variance-box ray clipping + anti-smear motion & un-vectored ghosting rejection
    vec3 histYCoCg = RGBToYCoCg(Compress(hist));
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

    // Compensate for fractional bicubic resampling blur during camera pans: when prevUV
    // lands mid-texel, raise current-frame authority so fine textures do not turn to mush.
    vec2 histPos = prevUV / max(histTexel, vec2(1e-6)) - 0.5;
    vec2 subpixDist = abs(fract(histPos) - 0.5);
    float resampleBlur = clamp(1.0 - 2.0 * min(subpixDist.x, subpixDist.y), 0.0, 1.0);
    float movingFactor = smoothstep(0.08, 0.80, motionMag);

    // 8-sample Halton steady accumulation (12.5% steady current) kills sub-pixel shimmer;
    // rises decisively under real motion or disocclusion to stay crisp and ghost-free.
    float baseAlpha = 1.0 / clamp(u_historySamples + 1.0, 2.0, 8.0);
    float motionAlpha = clamp(motionMag * 0.12, 0.0, 0.36) + resampleBlur * 0.14 * movingFactor;
    float reactiveAlpha = max(hardReactive * 0.80, max(clipReactive * 0.62, ldrReactive * 0.34));
    float alphaBlend = clamp(max(baseAlpha + motionAlpha, reactiveAlpha), 0.125, 0.92);

    vec3 blendedYCoCg = mix(clipped, center, alphaBlend);
    vec3 resolved = Decompress(YCoCgToRGB(blendedYCoCg));
    resolved = clamp(resolved, vec3(0.0), vec3(max(neighborhoodPeak, currPeak) * 1.15 + 0.01));
    if (u_gfxDebugView == 11) {
        vec2 velUV = fragTexCoord - prevUV;
        vec2 velPx = velUV / max(histTexel, vec2(1e-6));
        // Encode signed pixel velocity: 0.5 = zero motion, R = +X, G = +Y, B = magnitude
        vec3 vis = vec3(clamp(0.5 + velPx.x * 0.125, 0.0, 1.0),
                        clamp(0.5 + velPx.y * 0.125, 0.0, 1.0),
                        clamp(length(velPx) * 0.125, 0.0, 1.0));
        finalColor = vec4(vis, 1.0);
        return;
    }
    if (u_gfxDebugView == 12) {
        // R = current-frame authority (disocclusion/rejection), G = history retention, B = depth reactive
        finalColor = vec4(alphaBlend, 1.0 - alphaBlend, depthReactive, 1.0);
        return;
    }
    finalColor = vec4(SafeColor(resolved, curr), alpha);
}
