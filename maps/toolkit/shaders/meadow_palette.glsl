// Habitat -> canopy colour. Counterpart of meadow_palette.h. Habitat comes from ecology A.
//
// ===== PALETTE DEFINITION: must stay IDENTICAL in both files =====
// Distant ground takes its colour from here while near blades use the header's baked values,
// so drift between the two shows up as a seam where blades fade into ground.
// maps/tests/test_meadow_palette_sync.py parses the MEADOW_PALETTE_* block below and the
// matching block in meadow_palette.h, and fails on any mismatch. Edit both in one change.
//
// Four bands are blended by overlapping smoothsteps over habitat:
//   deep moss    -> lush clover : habitat 0.14 .. 0.42
//   lush clover  -> sunlit gold : habitat 0.36 .. 0.70
//   sunlit gold  -> dry crest   : habitat 0.64 .. 0.90
//
// Colour-space note: values are returned unchanged. Whether the caller treats them as linear
// or display-referred is decided by the consuming shader, not here.
const vec3  MEADOW_PALETTE_DEEP_MOSS    = vec3(0.132, 0.205, 0.088);
const vec3  MEADOW_PALETTE_LUSH_CLOVER  = vec3(0.195, 0.264, 0.104);
const vec3  MEADOW_PALETTE_SUNLIT_GOLD  = vec3(0.272, 0.312, 0.118);
const vec3  MEADOW_PALETTE_DRY_CREST    = vec3(0.340, 0.318, 0.136);

const float MEADOW_PALETTE_CLOVER_EDGE0 = 0.14;
const float MEADOW_PALETTE_CLOVER_EDGE1 = 0.42;
const float MEADOW_PALETTE_GOLD_EDGE0   = 0.36;
const float MEADOW_PALETTE_GOLD_EDGE1   = 0.70;
const float MEADOW_PALETTE_CREST_EDGE0  = 0.64;
const float MEADOW_PALETTE_CREST_EDGE1  = 0.90;

vec3 MeadowCanopyColor(float habitat)
{
    // Match MeadowSmoothstep in the CPU palette for an invalid habitat.
    // Valid habitat samples retain the exact same blending and constants.
    if (isnan(habitat)) habitat = 0.0;
    vec3 c0 = mix(MEADOW_PALETTE_DEEP_MOSS, MEADOW_PALETTE_LUSH_CLOVER,
                  smoothstep(MEADOW_PALETTE_CLOVER_EDGE0, MEADOW_PALETTE_CLOVER_EDGE1, habitat));
    vec3 c1 = mix(c0, MEADOW_PALETTE_SUNLIT_GOLD,
                  smoothstep(MEADOW_PALETTE_GOLD_EDGE0, MEADOW_PALETTE_GOLD_EDGE1, habitat));
    return mix(c1, MEADOW_PALETTE_DRY_CREST,
               smoothstep(MEADOW_PALETTE_CREST_EDGE0, MEADOW_PALETTE_CREST_EDGE1, habitat));
}

// Same world-space habitat as MeadowHabitat in meadow_palette.h.
float MeadowHabitat(vec2 p)
{
    float w1 = sin(dot(p, vec2(0.085, 0.055))) * 0.5 + 0.5;
    float w2 = sin(dot(p, vec2(-0.065, 0.12)) + 1.8) * 0.5 + 0.5;
    float w3 = sin(dot(p, vec2(0.18, -0.14)) + 0.6) * 0.5 + 0.5;
    return w1 * 0.50 + w2 * 0.35 + w3 * 0.15;
}

// Transfer only the hue of live turf. Preserve the material's luminance
// and grain at every coverage and distance. Cast shadows supply contact.
// Snow, straw, ash and exposed mineral soil retain their own reflectance.
vec3 MeadowGround(vec3 soil, vec3 canopy, float roots, float colony,
                  float liveTurf, float distanceToEye)
{
    float farMix = smoothstep(14.0, 52.0, distanceToEye);
    float cover = mix(colony * 0.85 + roots * 0.15, colony, farMix);
    float weight = clamp(cover * liveTurf, 0.0, 1.0) * mix(0.56, 0.78, farMix);
    const vec3 luma = vec3(0.2126, 0.7152, 0.0722);
    float soilLuma = dot(soil, luma);
    float canopyLuma = max(dot(canopy, luma), 0.001);
    // Keep bare dirt bright, but pull rooted meadow understory softly toward shaded mossy turf
    // so sunlit grass blades read brighter than the root bed (never dark spikes on pale ground),
    // and smoothly match the lit grass canopy value where distant blades fade out.
    float targetLuma = mix(mix(soilLuma, canopyLuma * 1.18, 0.42), canopyLuma * 1.24, farMix);
    vec3 matched = canopy * (targetLuma / canopyLuma);
    // Colony-mip-driven bed shade stays smooth with zero per-tuft horizontal pancake striping.
    float bedMask = clamp(colony * liveTurf, 0.0, 1.0);
    float turfBedAO = mix(1.0, 0.80, bedMask * (1.0 - farMix * 0.48));
    return mix(soil, matched, weight) * turfBedAO;
}
