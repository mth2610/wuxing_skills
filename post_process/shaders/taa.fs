#version 330

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;
uniform sampler2D u_historyTex;
uniform sampler2D u_currDepthTex;
uniform sampler2D u_prevDepthTex;
uniform vec2 u_texelSize;
uniform vec2 u_depthTexelSize;  // 1/depthWidth, 1/depthHeight (often half-res)
uniform float u_firstFrame;
uniform float u_historySamples; // Number of consecutive resolved frames, capped at 8
uniform float u_depthValid;     // >0.5 when curr/prev linear view-Z depth pair is valid
uniform float u_fastTaps;       // >0.5 on GFX_HIGH: 5-tap cross neighborhood instead of 9-tap 3x3

float Peak(vec3 c) { return max(c.r, max(c.g, c.b)); }
bool Finite(vec3 c) { return !any(isnan(c)) && !any(isinf(c)); }
vec3 SafeColor(vec3 c, vec3 fallback)
{
    return Finite(c) ? clamp(c, vec3(0.0), vec3(65504.0)) : fallback;
}
vec3 RGBToYCoCg(vec3 c)
{
    return vec3(dot(c, vec3(0.25, 0.50, 0.25)),
                0.5*(c.r-c.b), 0.5*c.g-0.25*(c.r+c.b));
}
vec3 YCoCgToRGB(vec3 c)
{
    return vec3(c.x+c.y-c.z, c.x+c.z, c.x-c.y-c.z);
}
// Peak-based compression keeps saturated HDR colors within the same bounded
// space as white, rather than allowing blue spikes to dominate variance.
// Scale 4 preserves more contrast around ordinary scene radiance.
vec3 Compress(vec3 c) { return c / (1.0 + 0.25*Peak(c)); }
vec3 Decompress(vec3 c)
{
    c = max(c, vec3(0.0));
    return c / max(1.0 - 0.25*Peak(c), 4.0/65508.0);
}
// Clip along the ray from the actual current sample to history, rather than
// clamping three independent YCoCg channels (which can introduce false hues).
vec3 ClipHistory(vec3 center, vec3 history, vec3 lo, vec3 hi)
{
    vec3 d = history-center;
    vec3 extent = mix(center-lo, hi-center, greaterThanEqual(d, vec3(0.0)));
    vec3 t = max(extent, vec3(0.0)) / max(abs(d), vec3(1e-7));
    // A zero component imposes no constraint even on a zero-width box.
    t = mix(t, vec3(1.0), lessThan(abs(d), vec3(1e-7)));
    return center + d*clamp(min(t.x,min(t.y,t.z)),0.0,1.0);
}
void main()
{
    vec4 currSample = textureLod(texture0, fragTexCoord, 0.0);
    vec3 curr = SafeColor(currSample.rgb, vec3(0.0));
    float alpha = (isnan(currSample.a) || isinf(currSample.a)) ? 1.0 : clamp(currSample.a,-65504.0,65504.0);
    finalColor = vec4(curr,alpha);
    if (u_firstFrame > 0.5) return;

    vec3 rawHist = textureLod(u_historyTex,fragTexCoord,0.0).rgb;
    if (!Finite(rawHist)) return;
    vec3 hist = SafeColor(rawHist,curr);
    float currPeak = Peak(curr), histPeak = Peak(hist);
    float difference = Peak(abs(curr-hist));
    // Exact/near agreement: no neighborhood work and no needless color-space roundtrip.
    if (difference <= 1e-6*max(1.0,max(currPeak,histPeak))) return;

    vec3 centerComp = Compress(curr);
    vec3 center = RGBToYCoCg(centerComp);
    vec3 m1=center, m2=center*center, lo=center, hi=center;
    vec3 crossLo=center, crossHi=center;
    float neighborhoodPeak=currPeak;
    // Both source and history have clamp-to-edge sampling. On GFX_HIGH, use the
    // 5-tap axial cross (44% fewer full-res RGBA16F fetches); on GFX_ULTRA, use full 3x3.
    vec3 mean, sigma, roundLo, roundHi;
    if (u_fastTaps > 0.5) {
        vec2 offsets[4] = vec2[4](
            vec2(-1.0, 0.0), vec2(1.0, 0.0), vec2(0.0, -1.0), vec2(0.0, 1.0)
        );
        for (int k = 0; k < 4; ++k) {
            vec3 sampleRGB = SafeColor(textureLod(texture0, fragTexCoord + offsets[k] * u_texelSize, 0.0).rgb, curr);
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
        for (int y=-1; y<=1; ++y) {
            for (int x=-1; x<=1; ++x) {
                if (x==0 && y==0) continue;
                vec3 sampleRGB = SafeColor(textureLod(texture0,fragTexCoord+vec2(float(x),float(y))*u_texelSize,0.0).rgb,curr);
                neighborhoodPeak = max(neighborhoodPeak,Peak(sampleRGB));
                vec3 v = RGBToYCoCg(Compress(sampleRGB));
                m1+=v; m2+=v*v; lo=min(lo,v); hi=max(hi,v);
                if (x==0 || y==0) { crossLo=min(crossLo,v); crossHi=max(crossHi,v); }
            }
        }
        mean = m1 * (1.0 / 9.0);
        sigma = sqrt(max(m2 * (1.0 / 9.0) - mean * mean, vec3(0.0)));
        // Rounded AABB (average of 3x3 box and 5-tap cross) trims diagonal corners
        // that otherwise allow diagonally swaying grass blades to escape clipping.
        roundLo = 0.5 * (lo + crossLo);
        roundHi = 0.5 * (hi + crossHi);
    }

    // Depth disocclusion at a stationary camera directly flags moving geometry
    // (swaying grass/plumes, animated characters, projectiles) without motion vectors.
    // Compare previous depth against the current 3x3 depth interval [dMin, dMax] using
    // the depth buffer's own texel step (often half-res) so +-0.5px Halton subpixel jitter
    // across thin/diagonal silhouettes (grass blades, leaves, roof eaves) never misses
    // its neighbor texel and false-triggers history rejection.
    float depthReactive = 0.0;
    if (u_depthValid > 0.5) {
        float dCurr = textureLod(u_currDepthTex, fragTexCoord, 0.0).r;
        float dPrev = textureLod(u_prevDepthTex, fragTexCoord, 0.0).r;
        bool pValid = dPrev > 0.01 && dPrev < 220.0;
        bool cValid = dCurr > 0.01 && dCurr < 220.0;
        // Exact early-out: when both sky (!cValid && !pValid) or center depths agree within
        // the 2.5% floor, the 3x3 depth interval cannot trigger disocclusion (skips 8 fetches
        // on >95% of pixels, including all sky and stationary interiors).
        bool needNeighborhood = !(!pValid && !cValid) &&
            !(pValid && cValid && abs(dCurr - dPrev) <= 0.025 * max(min(dCurr, dPrev), 0.5));
        if (needNeighborhood) {
            vec2 dStep = max(u_depthTexelSize, u_texelSize);
            float dMin = cValid ? dCurr : 1e6;
            float dMax = cValid ? dCurr : 0.0;
            bool anyCurrValid = cValid;
            bool anyCurrInvalid = !cValid;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    float dn = textureLod(u_currDepthTex, fragTexCoord + vec2(float(dx), float(dy)) * dStep, 0.0).r;
                    if (dn > 0.01 && dn < 220.0) {
                        dMin = min(dMin, dn);
                        dMax = max(dMax, dn);
                        anyCurrValid = true;
                    } else {
                        anyCurrInvalid = true;
                    }
                }
            }
            if (pValid && anyCurrValid) {
                float outside = max(0.0, max(dMin - dPrev, dPrev - dMax));
                float relDepth = outside / max(min(dPrev, dMin), 0.5);
                depthReactive = smoothstep(0.025, 0.080, relDepth);
            } else if (pValid && !anyCurrValid) {
                depthReactive = 1.0;
            } else if (!pValid && !anyCurrInvalid) {
                depthReactive = 1.0;
            }
        }
    }

    // React to both arrival AND departure of emissive color AND LDR/mid-range
    // moving objects/VFX/foliage (kiếm khí, trails, smoke, fire, actors, swaying grass).
    vec3 histYCoCg = RGBToYCoCg(Compress(hist));
    vec3 normDelta = abs(histYCoCg - mean) / max(sigma, vec3(0.022));
    float ldrReactive = smoothstep(2.4, 4.5, max(normDelta.x, max(normDelta.y, normDelta.z)));
    float hdrReactive = smoothstep(1.25, 3.5, max(currPeak, histPeak)) *
                        smoothstep(0.10, 0.65, difference / max(0.25, max(currPeak, histPeak)));
    // High-variance foliage guard: require stronger temporal divergence so stationary
    // +-0.5px Halton jitter on thin blades/leaves/thatch settles cleanly instead of
    // shimmering at 60 Hz, while swaying blades still flush ghosts.
    float lumaDiff = abs(center.x - histYCoCg.x) / max(max(center.x, histYCoCg.x), 0.06);
    float chromaDiff = length(center.yz - histYCoCg.yz) / max(max(center.x, histYCoCg.x), 0.08);
    float temporalDelta = max(lumaDiff, chromaDiff * 1.25);
    float foliageReactive = smoothstep(0.32, 0.72, temporalDelta) *
                            smoothstep(0.055, 0.160, sigma.x);
    float hardReactive = max(hdrReactive, depthReactive);
    float softReactive = max(ldrReactive * 0.35, foliageReactive * 0.28);
    float gamma = mix(1.50, 0.85, hardReactive);
    // Intersect variance box and rounded neighborhood bounds; always include
    // the current sample, so thin HDR features cannot be erased by clipping.
    vec3 low = min(center, max(roundLo, mean - gamma * sigma));
    vec3 high = max(center, min(roundHi, mean + gamma * sigma));
    vec3 clipped = ClipHistory(center, histYCoCg, low, high);
    // Cap soft/clip reactivity so stationary subpixel AA converges smoothly without
    // leaking raw Halton jitter into high-frequency textures or thin foliage.
    float histDist = length(histYCoCg - center);
    float clipDist = length(histYCoCg - clipped);
    float clipFrac = (histDist > 1e-4) ? clamp(clipDist / histDist, 0.0, 1.0) : 0.0;
    float softBlend = max(softReactive, smoothstep(0.28, 0.80, clipFrac) * 0.24);
    float age = clamp(u_historySamples, 1.0, 8.0);
    // Arrival is weighted more strongly than departure: tone-space blending
    // otherwise attenuates a newly appearing very bright HDR pixel.
    float arrival = smoothstep(0.10, 0.65, (currPeak - histPeak) / max(0.25, currPeak));
    float hardWeight = mix(0.82, 0.96, arrival);
    float targetWeight = max(mix(0.08, 0.22, softBlend), mix(0.08, hardWeight, hardReactive));
    float currentWeight = max(1.0 / (age + 1.0), targetWeight);
    vec3 clippedRgb = max(YCoCgToRGB(clipped), vec3(0.0));
    vec3 resolved=Decompress(mix(clippedRgb,centerComp,currentWeight));
    // Numerical guard near the compression asymptote; no amplification beyond
    // the brightest current neighborhood sample, and no per-channel hue clamp.
    resolved=Finite(resolved) ? max(resolved,vec3(0.0)) : curr;
    resolved *= min(1.0, neighborhoodPeak/max(Peak(resolved),1e-7));
    finalColor=vec4(resolved,alpha);
}
