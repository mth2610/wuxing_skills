#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec4 fractureColor;

// ── Earth fracture surface detail (AAA layer) ──────────────────────────────
// Screen coverage of this material is ~1% of frame, so the budget goes to
// fragment detail (facets / strata / erosion), never to geometry or CPU work.
// Every high-frequency term fades with fwidth so detail melts out instead of
// aliasing to sparkle when the fissure is far away. All hashes come from
// noise.glsl (non-sin, Mali-safe). Function prefix ef_ avoids collisions with
// the shared includes (ENGINE_LANDMINES #17).

// Rotated plate facets: per-cell tonal hash + a dark seam at cell borders.
// Returns the cell tone in [0,1]; `seam` is 1 on the border, 0 inside.
float ef_facet(vec2 p, out float seam)
{
    vec2 g = mat2(0.8776, -0.4794, 0.4794, 0.8776) * p;
    vec2 cell = floor(g);
    vec2 f = fract(g);
    vec2 borderDist = min(f, 1.0 - f);
    float border = min(borderDist.x, borderDist.y);
    float soft = clamp(1.25 - max(fwidth(g.x), fwidth(g.y)) * 2.2, 0.0, 1.0);
    seam = (1.0 - smoothstep(0.0, 0.11, border)) * soft;
    return hash2(cell + vec2(19.19, 7.77));
}

void main()
{
    float across = fragTexCoord.x;          // [-1,1] ribbon core; skirt to ~1.74
    float along  = fragTexCoord.y;          // metres along the fissure
    float edge   = abs(across);
    vec3  base   = fractureColor.rgb;

    // Derivative-driven fades (per-pixel footprint along the ribbon).
    float fwAlong = fwidth(along) + fwidth(across) * 0.35;
    float fadeMid = clamp(1.0 - fwAlong * 7.0, 0.0, 1.0);
    float fadeHi  = clamp(1.0 - fwAlong * 16.0, 0.0, 1.0);

    // Layered rock: broad mottling + mid fbm + elongated splinters that run
    // ALONG the crack (stretch in `along`, compressed in `across`).
    float rock     = vnoise(vec2(along * 3.5 + across * 1.8, across * 4.4 + along * 0.7));
    float mid      = mix(0.5, fbm2(vec2(along * 9.0, across * 10.0)), fadeMid);
    float splinter = mix(0.5, vnoise(vec2(along * 26.0 + across * 3.0, across * 15.0)), fadeHi);

    // Plate facets (~0.6 m cells): tonal jump per plate, dark seam between.
    float seam = 0.0;
    float facet = ef_facet(vec2(along * 0.9, across * 2.1), seam);
    float facetFade = clamp(1.0 - fwAlong * 3.0, 0.0, 1.0);

    // Abyss mask: only near-black fracture-floor verts get AO/strata treatment,
    // so bright consumers of this shader (bronze inlay, seismic crest) are
    // untouched by the chasm-specific terms.
    float lum = dot(base, vec3(0.299, 0.587, 0.114));
    float abyssMask = 1.0 - smoothstep(0.04, 0.22, lum);

    // Wall strata: wobbled sedimentary bands on the chasm walls.
    float wallBand = smoothstep(0.12, 0.38, edge) * (1.0 - smoothstep(0.62, 0.88, edge));
    float strata = sin(edge * 46.0 + rock * 7.0 + along * 2.0) * 0.5 + 0.5;
    strata = pow(strata, 1.6);

    vec3 rgb = base * (0.60 + rock * 0.52 + splinter * 0.22 + mid * 0.18);
    rgb *= mix(1.0, 0.80 + facet * 0.38, facetFade);            // plate-to-plate tone
    rgb *= 1.0 - seam * 0.30 * facetFade * (0.45 + 0.55 * abyssMask);
    rgb *= 1.0 - strata * wallBand * abyssMask * 0.30;          // strata shadow lines
    rgb *= 1.0 - 0.34 * abyssMask * (1.0 - smoothstep(0.0, 0.45, edge)); // floor AO

    // Sunlit flake shelf on the shoulders (vertex colour already encodes
    // which lip faces the sun; this only adds the broken-rock sparkle).
    float flake = smoothstep(0.38, 0.72, rock * 0.60 + mid * 0.40);
    float shelf = smoothstep(0.34, 0.55, edge) * (1.0 - smoothstep(0.70, 0.98, edge));
    rgb += base * shelf * flake * 0.30;

    // Loose grains near the lip: sparse bright/dark speckle, faded at distance.
    vec2 grainCell = floor(vec2(along * 38.0, across * 30.0));
    float grain = hash2(grainCell + vec2(3.7, 91.3));
    float grainMask = smoothstep(0.74, 0.92, grain)
                    * smoothstep(0.45, 0.70, edge)
                    * (1.0 - smoothstep(1.0, 1.35, edge));
    rgb *= 1.0 + (grain - 0.5) * 0.60 * grainMask * fadeHi;

    // Coverage: chipped shoulder flakes + noise-eroded rim. The rim term is
    // what kills the "perfect straight ribbon" silhouette — the paint edge
    // splinters by up to ~0.2 of ribbon half-width. Consumers whose UV never
    // reaches |across| > 0.72 (bronze inlay bars) are unaffected.
    float erode = vnoise(vec2(along * 14.0 + 7.0, across * 3.0)) * 0.62
                + vnoise(vec2(along * 31.0, across * 7.0)) * 0.38;
    erode = mix(0.5, erode, clamp(1.0 - fwAlong * 10.0, 0.0, 1.0));
    float rimCut = smoothstep(0.74, 1.06, edge + (erode - 0.5) * 0.42);

    float coverage = fractureColor.a;
    coverage *= mix(1.0, 0.42 + 0.58 * flake, smoothstep(0.55, 1.0, edge));
    coverage *= 1.0 - rimCut * 0.85;

    finalColor = VFX_ResolveBody(rgb, 1.0, coverage);
}
