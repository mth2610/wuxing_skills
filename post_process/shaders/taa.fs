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
uniform float u_hasVelocity;         // >0.5 when u_velocityTex / u_flagsTex are bound
uniform float u_hasCameraReproj;     // >0.5 when u_invCurrViewProj / u_prevViewProj are valid
uniform mat4  u_invCurrViewProj;     // Unjittered inverse(currProj * currView)
uniform mat4  u_prevViewProj;        // Unjittered prevProj * prevView
uniform vec3  u_camPos;              // World camera pos
uniform vec3  u_camForward;          // Normalized world view forward
uniform vec2  u_jitterUV;            // Current frame subpixel jitter offset in UV space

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

// Reproject a pixel's world position from linear view-Z using unjittered camera matrices
vec2 ReprojectStaticUV(vec2 uv, float linearZ)
{
    vec2 ndc = uv * 2.0 - 1.0;
    vec4 farP = u_invCurrViewProj * vec4(ndc, 1.0, 1.0);
    vec3 rayDir = normalize(farP.xyz / max(abs(farP.w), 1e-5) - u_camPos);
    float cosView = max(dot(rayDir, u_camForward), 0.05);
    vec3 worldPos = u_camPos + rayDir * (linearZ / cosView);
    vec4 prevClip = u_prevViewProj * vec4(worldPos, 1.0);
    if (prevClip.w <= 1e-5) return vec2(-1.0);
    return (prevClip.xy / prevClip.w) * 0.5 + 0.5;
}

void main()
{
    vec2 srcUV = clamp(fragTexCoord - u_jitterUV, 0.5 * u_texelSize, 1.0 - 0.5 * u_texelSize);
    vec4 currSample = textureLod(texture0, srcUV, 0.0);
    vec3 curr = SafeColor(currSample.rgb, vec3(0.0));
    float alpha = (isnan(currSample.a) || isinf(currSample.a)) ? 1.0 : clamp(currSample.a, -65504.0, 65504.0);
    finalColor = vec4(curr, alpha);
    if (u_firstFrame > 0.5) return;

    // 1. Determine reprojected history UV via 3x3 closest-depth velocity dilation + static camera fallback
    vec2 prevUV = fragTexCoord;
    float dCurr = (u_depthValid > 0.5) ? textureLod(u_currDepthTex, fragTexCoord, 0.0).r : 1000.0;
    float closestDepth = dCurr;
    vec2 closestUV = fragTexCoord;
    if (u_depthValid > 0.5) {
        vec2 dStep = max(u_depthTexelSize, u_texelSize);
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                vec2 q = clamp(fragTexCoord + vec2(float(dx), float(dy)) * dStep, vec2(0.0), vec2(1.0));
                float dn = textureLod(u_currDepthTex, q, 0.0).r;
                if (dn > 0.01 && dn < closestDepth) {
                    closestDepth = dn;
                    closestUV = q;
                }
            }
        }
    }

    float reactiveMask = 0.0;
    bool usedVelocity = false;
    if (u_hasVelocity > 0.5) {
        vec2 vel = textureLod(u_velocityTex, closestUV, 0.0).rg;
        reactiveMask = clamp(textureLod(u_flagsTex, fragTexCoord, 0.0).g, 0.0, 1.0);
        if (!isnan(vel.x) && !isnan(vel.y) && dot(vel, vel) > 1e-10) {
            prevUV = fragTexCoord - vel;
            usedVelocity = true;
        }
    }
    if (!usedVelocity && u_hasCameraReproj > 0.5) {
        if (u_depthValid > 0.5 && closestDepth > 0.01 && closestDepth < 500.0) {
            prevUV = ReprojectStaticUV(fragTexCoord, closestDepth);
        } else {
            // Sky / infinite depth: rotation-only reprojection via far plane
            vec4 farP = u_invCurrViewProj * vec4(fragTexCoord * 2.0 - 1.0, 1.0, 1.0);
            vec3 rayDir = normalize(farP.xyz / max(abs(farP.w), 1e-5) - u_camPos);
            vec4 prevClip = u_prevViewProj * vec4(u_camPos + rayDir * 800.0, 1.0);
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
    vec3 rawHist = (motionMag > 0.05)
                       ? SampleHistoryCatmullRom(u_historyTex, prevUV, histTexel)
                       : textureLod(u_historyTex, prevUV, 0.0).rgb;
    if (!Finite(rawHist)) return;
    vec3 hist = SafeColor(rawHist, curr);
    float currPeak = Peak(curr), histPeak = Peak(hist);
    float difference = Peak(abs(curr - hist));
    if (motionMag < 0.02 && difference <= 1e-6 * max(1.0, max(currPeak, histPeak))) return;

    // 2. Neighborhood YCoCg statistics in compressed HDR space
    vec3 centerComp = Compress(curr);
    vec3 center = RGBToYCoCg(centerComp);
    vec3 m1 = center, m2 = center * center, lo = center, hi = center;
    vec3 crossLo = center, crossHi = center;
    float neighborhoodPeak = currPeak;
    vec3 mean, sigma, roundLo, roundHi;
    if (u_fastTaps > 0.5) {
        vec2 offsets[4] = vec2[4](
            vec2(-1.0, 0.0), vec2(1.0, 0.0), vec2(0.0, -1.0), vec2(0.0, 1.0)
        );
        for (int k = 0; k < 4; ++k) {
            vec3 sampleRGB = SafeColor(textureLod(texture0, clamp(srcUV + offsets[k] * u_texelSize, vec2(0.0), vec2(1.0)), 0.0).rgb, curr);
            neighborhoodPeak = max(neighborhoodPeak, Peak(sampleRGB));
            vec3 v = RGBToYCoCg(Compress(sampleRGB));
            m1 += v; m2 += v * v;
            crossLo = min(crossLo, v);
            crossHi = max(crossHi, v);
        }
        mean = m1 * (1.0 / 5.0);
        sigma = sqrt(max(m2 * (1.0 / 5.0) - mean * mean, vec3(0.0)));
        roundLo = crossLo;
        roundHi = crossHi;
    } else {
        for (int y = -1; y <= 1; ++y) {
            for (int x = -1; x <= 1; ++x) {
                if (x == 0 && y == 0) continue;
                vec3 sampleRGB = SafeColor(textureLod(texture0, clamp(srcUV + vec2(float(x), float(y)) * u_texelSize, vec2(0.0), vec2(1.0)), 0.0).rgb, curr);
                neighborhoodPeak = max(neighborhoodPeak, Peak(sampleRGB));
                vec3 v = RGBToYCoCg(Compress(sampleRGB));
                m1 += v; m2 += v * v; lo = min(lo, v); hi = max(hi, v);
                if (x == 0 || y == 0) { crossLo = min(crossLo, v); crossHi = max(crossHi, v); }
            }
        }
        mean = m1 * (1.0 / 9.0);
        sigma = sqrt(max(m2 * (1.0 / 9.0) - mean * mean, vec3(0.0)));
        roundLo = 0.5 * (lo + crossLo);
        roundHi = 0.5 * (hi + crossHi);
    }

    // 3. Reprojected depth disocclusion check
    float depthReactive = 0.0;
    if (u_depthValid > 0.5) {
        float dPrev = textureLod(u_prevDepthTex, prevUV, 0.0).r;
        bool pValid = dPrev > 0.01 && dPrev < 220.0;
        bool cValid = dCurr > 0.01 && dCurr < 220.0;
        if (pValid && cValid) {
            float relDepth = abs(dCurr - dPrev) / max(min(dCurr, dPrev), 0.5);
            // Slightly looser tolerance during fast camera motion to avoid thin-edge false triggers
            float tolLo = mix(0.030, 0.065, clamp(motionMag * 0.15, 0.0, 1.0));
            depthReactive = smoothstep(tolLo, tolLo * 2.5, relDepth);
        } else if (pValid != cValid) {
            depthReactive = 1.0;
        }
    }

    // 4. Variance-box ray clipping + motion/reactive blend control
    vec3 histYCoCg = RGBToYCoCg(Compress(hist));
    vec3 normDelta = abs(histYCoCg - mean) / max(sigma, vec3(0.022));
    float ldrReactive = smoothstep(2.4, 4.5, max(normDelta.x, max(normDelta.y, normDelta.z)));
    float hdrReactive = smoothstep(1.25, 3.5, max(currPeak, histPeak)) *
                        smoothstep(0.10, 0.65, difference / max(0.25, max(currPeak, histPeak)));
    float hardReactive = max(max(hdrReactive, depthReactive), reactiveMask);
    float motionTighten = clamp(motionMag * 0.08, 0.0, 0.65);
    float gamma = mix(1.45, 0.78, max(hardReactive, motionTighten));

    vec3 low  = min(center, max(roundLo, mean - gamma * sigma));
    vec3 high = max(center, min(roundHi, mean + gamma * sigma));
    vec3 clipped = ClipHistory(center, histYCoCg, low, high);

    // Base accumulation: steady 1/8..1/12; raises smoothly under camera motion or reactive VFX
    float baseAlpha = 1.0 / clamp(u_historySamples + 1.0, 2.0, 10.0);
    float motionAlpha = clamp(motionMag * 0.025, 0.0, 0.22);
    float alphaBlend = clamp(max(baseAlpha + motionAlpha, max(hardReactive * 0.75, ldrReactive * 0.30)), 0.08, 0.92);

    vec3 blendedYCoCg = mix(clipped, center, alphaBlend);
    vec3 resolved = Decompress(YCoCgToRGB(blendedYCoCg));
    resolved = clamp(resolved, vec3(0.0), vec3(max(neighborhoodPeak, currPeak) * 1.15 + 0.01));
    finalColor = vec4(SafeColor(resolved, curr), alpha);
}
