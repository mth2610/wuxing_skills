#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
uniform sampler2D u_exposureTex;
uniform float u_threshold;
uniform float u_exposure;
uniform float u_autoExposure;
uniform float u_highlightProtection;
uniform vec2 u_sourceTexelSize;
uniform vec2 u_brightTexelSize; // Actual extraction target, independent of TAA output
uniform float u_maxEnergy;
uniform float u_knee;

out vec4 finalColor;

const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);
float Peak(vec3 c) { return max(c.r, max(c.g, c.b)); }
float SafeFloat(float x, float fallback) {
    return (isnan(x) || isinf(x)) ? fallback : x;
}
vec3 SafeTap(vec2 uv) {
    vec3 c = textureLod(texture0, uv, 0.0).rgb;
    if (any(isnan(c)) || any(isinf(c))) return vec3(0.0);
    c = max(c, vec3(0.0));
    // Common scale rather than independent RGB clipping.
    return c * (min(1.0, 65000.0 / max(Peak(c), 1e-6)));
}

void main() {
    // Match the exposure range of post_process.fs. Only diffuse, nearly
    // achromatic highlights use auto exposure for the extraction threshold.
    // The output remains scene-referred; composite applies exposure once.
    float baseExp = clamp(SafeFloat(u_exposure, 1.0), 0.0, 16.0);
    float autoMix = clamp(SafeFloat(u_autoExposure, 0.0), 0.0, 1.0);
    float expAchromatic = baseExp;
    if (autoMix > 0.0) {
        float autoE = SafeFloat(texture(u_exposureTex, vec2(0.5)).r, 1.0);
        if (autoE > 0.0)
            expAchromatic = min(16.0, baseExp * mix(1.0, clamp(autoE, 0.1, 10.0), autoMix));
    }
    float threshold = max(0.0, SafeFloat(u_threshold, 1.0));
    float knee = SafeFloat(u_knee, 0.0);
    knee = (knee > 0.0) ? clamp(knee, 0.0001, 65000.0) : 0.15;
    float invFourKnee = 0.25 / knee;

    // Four bilinear quadrant samples. At an exact 4:1 reduction they cover
    // all 16 source texels with equal area weights (before nonlinear extraction).
    // Match the ceil-divided target sizes in the optimized post_fx.c; clamp
    // sampling at the texture edges through the caller's CLAMP sampler.
    vec2 h = 0.25 * u_brightTexelSize;
    if (!all(greaterThan(h, vec2(0.0)))) {
        // Compatibility with versions of PostFX predating the separate grids.
        vec2 t = u_sourceTexelSize;
        if (!all(greaterThan(t, vec2(0.0)))) t = 1.0 / vec2(textureSize(texture0, 0));
        h = 0.25 / ceil(floor(1.0 / t + 0.5) * 0.25);
    }
    const vec2 offsets[4] = vec2[4](vec2(-1,-1), vec2(1,-1), vec2(-1,1), vec2(1,1));

    float energySum = 0.0;
    float peakEnergy = 0.0;
    float bestBrightness = 0.0;
    vec3 hueSum = vec3(0.0);
    for (int i = 0; i < 4; ++i) {
        vec3 c = SafeTap(fragTexCoord + offsets[i] * h);
        float maxC = Peak(c);
        float minC = min(c.r, min(c.g, c.b));
        float sat = (maxC - minC) / max(maxC, 1e-6);
        float raw = mix(maxC, dot(c, LUMA), 0.2);
        // Keep the existing elemental VFX / bright terrain separation.
        float diffuseGate = 1.0 - smoothstep(1.35, 2.15, raw * baseExp);
        float achromatic = (1.0 - smoothstep(0.10, 0.32, sat)) * diffuseGate;
        float lift = (1.0 - smoothstep(0.08, 0.28, sat)) * diffuseGate * 0.28;
        // Extra diffuse rejection fades out for colored emitters and HDR cores.
        lift *= 1.0 + u_highlightProtection * 0.65;
        float b = max(0.0, raw * mix(baseExp, expAchromatic, achromatic) - lift);
        bestBrightness = max(bestBrightness, b);
        float soft = clamp(b - threshold + knee, 0.0, 2.0 * knee);
        float excess = max(soft * soft * invFourKnee, b - threshold);
        // Per-tap extraction: no hard brightCount step or winning-color switch.
        float w = (b > 0.0) ? clamp(excess / max(b, 1e-6), 0.0, 1.0) : 0.0;
        float energy = maxC * w;
        energySum += energy;
        peakEnergy = max(peakEnergy, energy);
        // Favor colored corona without letting a white-hot isolated tap dominate hue.
        hueSum += c * (w * (1.0 + 2.2 * sat) * (b / (1.0 + raw * 0.25)));
    }
    if (peakEnergy <= 1e-6) {
        finalColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    // Geometric mean of peak and mean energy keeps thin emissive lines visible
    // but reduces isolated bright samples. Continuous near the soft knee.
    float coverage = sqrt(clamp(0.25 * energySum / peakEnergy, 0.0, 1.0));
    float kneeCoverage = mix(0.25, 1.0, smoothstep(-knee, knee, bestBrightness - threshold));
    float energy = 2.2 * peakEnergy * coverage * kneeCoverage;
    float maxEnergy = SafeFloat(u_maxEnergy, 0.0);
    maxEnergy = (maxEnergy > 0.0) ? min(maxEnergy, 65000.0) : 12.0;
    float cappedEnergy = energy * (maxEnergy / (maxEnergy + energy));
    vec3 hue = hueSum / max(Peak(hueSum), 1e-20);
    finalColor = vec4(hue * cappedEnergy, 1.0);
}
