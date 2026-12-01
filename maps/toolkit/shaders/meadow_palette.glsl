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
const vec3  MEADOW_PALETTE_DEEP_MOSS    = vec3(0.09, 0.19, 0.08);
const vec3  MEADOW_PALETTE_LUSH_CLOVER  = vec3(0.16, 0.31, 0.10);
const vec3  MEADOW_PALETTE_SUNLIT_GOLD  = vec3(0.31, 0.38, 0.13);
const vec3  MEADOW_PALETTE_DRY_CREST    = vec3(0.42, 0.37, 0.17);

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
