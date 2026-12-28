// environment/shaders/aerial_perspective.glsl
// Unified 3-layer atmospheric depth perspective shared across terrain, village architecture,
// trees, grass, and reeds so near / midground-foothill / far-mountain planes separate
// cleanly with zero horizon cutouts (even when volumetric fog is disabled).

vec3 Environment_ApplyAerialPerspective(vec3 lit, float distToCam, float worldY,
                                        vec3 hazeColor, float strength, float nightFactor)
{
    if (strength <= 0.001 || distToCam <= 56.0)
        return lit;
    float d = distToCam - 56.0;
    // Gentle valley-floor humidity falloff so low basins carry soft mist while tall peaks
    // still blend smoothly into horizon haze at long range.
    float heightFactor = mix(0.68, 1.12, exp(-max(worldY - 1.0, 0.0) * 0.022));
    float density = mix(0.00245, 0.00310, clamp(nightFactor, 0.0, 1.0));
    float air = (1.0 - exp(-d * density * heightFactor)) * clamp(strength, 0.0, 0.92);
    // Subtle saturation softening in distant planes so far hills sit back behind the village
    float luma = dot(lit, vec3(0.2126, 0.7152, 0.0722));
    vec3 muted = mix(lit, vec3(luma), air * 0.28);
    return mix(muted, hazeColor, air);
}
