// environment/shaders/aerial_perspective.glsl
// Unified 3-layer atmospheric depth perspective shared across terrain, village architecture,
// trees, grass, and reeds so near / midground-foothill / far-mountain planes separate
// cleanly with zero horizon cutouts (even when volumetric fog is disabled).

vec3 Environment_ApplyAerialPerspective(vec3 lit, float distToCam, float worldY,
                                        vec3 hazeColor, float strength, float nightFactor)
{
    if (strength <= 0.001 || distToCam <= 48.0)
        return lit;
    float d = distToCam - 48.0;
    // Layered atmospheric depth: humid valley basins plus gentle cool mountain-plane separation
    float heightFactor = mix(0.72, 1.14, exp(-max(worldY - 1.0, 0.0) * 0.020));
    float density = mix(0.00275, 0.00330, clamp(nightFactor, 0.0, 1.0));
    float air = (1.0 - exp(-d * density * heightFactor)) * clamp(strength, 0.0, 0.92);
    // Soften distant chroma so far hills sit cleanly behind the village in atmospheric depth
    float luma = dot(lit, vec3(0.2126, 0.7152, 0.0722));
    vec3 muted = mix(lit, vec3(luma), air * 0.36);
    return mix(muted, hazeColor, air);
}
