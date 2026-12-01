#version 330

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;
uniform sampler2D u_historyTex;
uniform vec2 u_texelSize;
uniform float u_firstFrame;
uniform float u_historySamples; // Number of consecutive resolved frames, capped at 8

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
    vec4 currSample = texture(texture0, fragTexCoord);
    vec3 curr = SafeColor(currSample.rgb, vec3(0.0));
    float alpha = (isnan(currSample.a) || isinf(currSample.a)) ? 1.0 : clamp(currSample.a,-65504.0,65504.0);
    finalColor = vec4(curr,alpha);
    if (u_firstFrame > 0.5) return;

    vec3 rawHist = texture(u_historyTex,fragTexCoord).rgb;
    if (!Finite(rawHist)) return;
    vec3 hist = SafeColor(rawHist,curr);
    float currPeak = Peak(curr), histPeak = Peak(hist);
    float difference = Peak(abs(curr-hist));
    // Exact/near agreement: no neighborhood work and no needless color-space roundtrip.
    if (difference <= 1e-6*max(1.0,max(currPeak,histPeak))) return;

    vec3 centerComp = Compress(curr);
    vec3 center = RGBToYCoCg(centerComp);
    vec3 m1=center, m2=center*center, lo=center, hi=center;
    float neighborhoodPeak=currPeak;
    // Both source and history have clamp-to-edge sampling. Current samples are
    // the complete 3x3 neighborhood; no added texture or render pass.
    for (int y=-1; y<=1; ++y) {
        for (int x=-1; x<=1; ++x) {
            if (x==0 && y==0) continue;
            vec3 sampleRGB = SafeColor(texture(texture0,fragTexCoord+vec2(float(x),float(y))*u_texelSize).rgb,curr);
            neighborhoodPeak = max(neighborhoodPeak,Peak(sampleRGB));
            vec3 v = RGBToYCoCg(Compress(sampleRGB));
            m1+=v; m2+=v*v; lo=min(lo,v); hi=max(hi,v);
        }
    }
    vec3 mean=m1*(1.0/9.0);
    vec3 sigma=sqrt(max(m2*(1.0/9.0)-mean*mean,vec3(0.0)));
    // React to both arrival AND departure of emissive color AND LDR/mid-range
    // moving objects/VFX (kiếm khí, trails, smoke, fire, actors) without motion vectors.
    vec3 histYCoCg = RGBToYCoCg(Compress(hist));
    vec3 normDelta = abs(histYCoCg - mean) / max(sigma, vec3(0.015));
    float ldrReactive = smoothstep(2.0, 4.5, max(normDelta.x, max(normDelta.y, normDelta.z)));
    float hdrReactive = smoothstep(1.25, 3.5, max(currPeak, histPeak)) *
                        smoothstep(0.10, 0.65, difference / max(0.25, max(currPeak, histPeak)));
    float reactive = max(hdrReactive, ldrReactive * 0.85);
    float gamma=mix(1.25,0.80,reactive);
    // Intersect variance box and actual neighborhood bounds; always include
    // the current sample, so thin HDR features cannot be erased by clipping.
    vec3 low=min(center,max(lo,mean-gamma*sigma));
    vec3 high=max(center,min(hi,mean+gamma*sigma));
    vec3 clipped=ClipHistory(center,histYCoCg,low,high);
    float age=clamp(u_historySamples,1.0,8.0);
    // Arrival is weighted more strongly than departure: tone-space blending
    // otherwise attenuates a newly appearing very bright HDR pixel.
    float arrival = smoothstep(0.10,0.65,(currPeak-histPeak)/max(0.25,currPeak));
    float reactiveWeight = mix(0.90,0.98,arrival);
    float currentWeight=max(1.0/(age+1.0),mix(0.11,reactiveWeight,reactive));
    vec3 clippedRgb = max(YCoCgToRGB(clipped), vec3(0.0));
    vec3 resolved=Decompress(mix(clippedRgb,centerComp,currentWeight));
    // Numerical guard near the compression asymptote; no amplification beyond
    // the brightest current neighborhood sample, and no per-channel hue clamp.
    resolved=Finite(resolved) ? max(resolved,vec3(0.0)) : curr;
    resolved *= min(1.0, neighborhoodPeak/max(Peak(resolved),1e-7));
    finalColor=vec4(resolved,alpha);
}
