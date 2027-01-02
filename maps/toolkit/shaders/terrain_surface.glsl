// Hardware anisotropy handles grazing soil angles in a single explicit-gradient fetch,
// keeping register pressure low on integrated/mobile GPUs.
vec3 TerrainGrainSample(sampler2D tex, vec2 uv, vec2 dx, vec2 dy)
{
    return textureGrad(tex, uv, dx, dy).rgb;
}

// A metre-scale soil bed shared by custom terrain and DEMs. Use the local
// texture's contrast around its own low-pass average, preserving the base
// palette even when the source image contains strongly coloured minerals.
float TerrainGrain(sampler2D material, vec2 p, vec2 dx, vec2 dy, float patchMix)
{
    const vec3 luma = vec3(0.2126, 0.7152, 0.0722);
    const mat2 turn = mat2(0.60, 0.80, -0.80, 0.60);
    float cA = 0.0;
    float cB = 0.0;
    if (patchMix < 0.995) {
        float a = dot(textureGrad(material, p, dx, dy).rgb, luma);
        float baseA = dot(textureLod(material, p, 4.0).rgb, luma);
        cA = a / max(baseA, 0.09) - 1.0;
    }
    if (patchMix > 0.005) {
        vec2 q = turn * p * 1.69 + vec2(0.31, 0.79);
        float b = dot(textureGrad(material, q, turn * dx * 1.69, turn * dy * 1.69).rgb, luma);
        float baseB = dot(textureLod(material, q, 4.0).rgb, luma);
        cB = b / max(baseB, 0.09) - 1.0;
    }
    return clamp(mix(cA, cB, patchMix), -0.52, 0.58);
}

#ifdef TERRAIN_PACKED_EARTH_GRAVEL
// Packed counterpart of TerrainGrain reading pre-baked local contrast from .r
// (0.0 at byte 120, scale 0.0045 => 1.1475), cutting 4 fetches + 2 divs to 1-2 textureGrad
// fetches while piggybacking clods noise from .a for free.
float TerrainGrainPacked(sampler2D packedTex, vec2 p, vec2 dx, vec2 dy, float patchMix, out float outClods)
{
    const mat2 turn = mat2(0.60, 0.80, -0.80, 0.60);
    float cA = 0.0;
    float cB = 0.0;
    outClods = 0.5;
    if (patchMix < 0.995) {
        vec2 ra = textureGrad(packedTex, p, dx, dy).ra;
        cA = (ra.x - (120.0 / 255.0)) * 1.1475;
        outClods = ra.y;
    }
    if (patchMix > 0.005) {
        vec2 q = turn * p * 1.69 + vec2(0.31, 0.79);
        vec2 rb = textureGrad(packedTex, q, turn * dx * 1.69, turn * dy * 1.69).ra;
        cB = (rb.x - (120.0 / 255.0)) * 1.1475;
        if (patchMix >= 0.995) outClods = rb.y;
    }
    return clamp(mix(cA, cB, patchMix), -0.52, 0.58);
}

vec2 TerrainGravelPacked(sampler2D packedTex, vec2 p)
{
    vec2 q = mat2(0.80, -0.60, 0.60, 0.80) * p * 7.8;
    q += vec2(sin(p.y * 2.3 + p.x * 1.1), cos(p.x * 2.1 - p.y * 1.3)) * 0.28;
    vec2 g = texture(packedTex, q * (1.0 / 32.0)).gb;
    return vec2((g.x - (96.0 / 255.0)) * 0.918, g.y * 0.023);
}
#endif

// Sediment sizes are independent of the map extent and camera. The coarser
// field also controls which side of a material boundary collects grit.
vec2 TerrainSedimentLod(vec2 p, bool needClods)
{
    vec2 q = mat2(0.80, 0.60, -0.60, 0.80) * p;
    float broad = vnoise(q * 0.48);
    float bed = vnoise(q * 1.52 + vec2(broad, -broad) * 1.65);
    float clods = needClods ? vnoise(p * 6.4 + bed * 1.29) : 0.5;
    return vec2(mix(broad, bed, 0.48), clods);
}

vec2 TerrainSediment(vec2 p)
{
    return TerrainSedimentLod(p, true);
}

// An irregular deposit of rounded stones. Return both albedo contrast
// and a dome height in metres, so every chip faces the current sun.
// Constrained cell jitter + 0.50 max radius guarantees every chip lies within
// the 2x2 nearest lattice cells (4 cells instead of 9 -> 2.25x faster Voronoi).
vec2 TerrainGravel(vec2 p)
{
    vec2 q = mat2(0.80, -0.60, 0.60, 0.80) * p * 7.8;
    q += vec2(sin(p.y * 2.3 + p.x * 1.1), cos(p.x * 2.1 - p.y * 1.3)) * 0.28;
    vec2 baseCell = floor(q);
    vec2 frac = q - baseCell;
    vec2 startCell = baseCell - vec2(frac.x < 0.5 ? 1.0 : 0.0, frac.y < 0.5 ? 1.0 : 0.0);
    vec2 rock = vec2(0.0);
    for (int x = 0; x <= 1; ++x) for (int y = 0; y <= 1; ++y) {
        vec2 id = startCell + vec2(float(x), float(y));
        float size = hash2(id);
        float peak = 0.005 + 0.018 * size;
        if (peak <= rock.y) continue;
        vec2 center = id + vec2(0.16, 0.16) + 0.68 * vec2(hash2(id + 73.1), hash2(id - 19.7));
        // Rotation preserves radius and the minor axis only contracts.
        // Reject outside the enclosing circle before computing the ellipse.
        float radius = 0.10 + 0.42 * size * size;
        vec2 delta = q - center;
        if (dot(delta, delta) > radius * radius + 0.00001) continue;
        vec2 rawAxis = vec2(hash2(id + 28.3) - 0.5, hash2(id - 47.9) - 0.5) + vec2(0.001, 0.0);
        float axisSq = dot(rawAxis, rawAxis);
        vec2 axis = axisSq > 1e-12 ? rawAxis * inversesqrt(axisSq) : vec2(1.0, 0.0);
        vec2 local = delta * mat2(axis, vec2(-axis.y, axis.x));
        local.y *= 1.0 + 0.85 * hash2(id - 31.0);
        local /= radius;
        float r2 = dot(local, local);
        float dome = max(0.0, 1.0 - r2) * peak;
        if (dome > rock.y) {
            float mineral = mix(-0.34, 0.56, hash2(id + 8.6));
            rock = vec2(mineral * (1.0 - smoothstep(0.52, 1.0, r2)), dome);
        }
    }
    return rock;
}

// Unified gravel/soil/damp/rut corridor shading shared by terrain roads, dry stream beds,
// mitered road ribbons, and packed-earth paddy dikes. Callers compute dFdx/dFdy gradients
// in uniform control flow and pass pixel-footprint chipDetail so relief stays stable.
vec3 TerrainShadeCorridorWithRock(vec3 baseColor, float grain, vec2 bed, float dirt,
                                  float cover, float speckle, float fine, float chipDetail,
                                  float mask, float rut, float shoulder, float wetness,
                                  vec4 style, vec4 detail, vec3 gravelDark, vec3 gravelLight,
                                  vec2 rock,
                                  out float outChips, out float outMacroH, out float outMicroH)
{
    // style  = (gravelExposure, shoulderGravel, gravelTintMix, dampContrast)
    // detail = (looseStrength, rutDepth, wetBase, reliefScale)
    float deposit = smoothstep(0.24, 0.79, bed.x + 0.26 * (bed.y - 0.5) + cover * 0.52);
    float exposure = max(mask * style.x, shoulder * style.y) * (1.0 - 0.68 * rut);
    outChips = exposure * (0.18 + 0.82 * deposit);

    vec3 gravel = mix(gravelDark, gravelLight, deposit);
    vec3 gravelTone = gravel * (1.03 + 0.42 * grain + 0.22 * speckle * fine);
    vec3 surface = mix(baseColor, gravelTone, clamp(style.z, 0.0, 1.0));

    // wetBase = 1.0 passes caller wetness directly (dry stream); lower values add moist hollows.
    float moistPatch = smoothstep(0.04, 0.34, -cover + 0.35 * (bed.x - 0.5));
    float damp = clamp(wetness * (detail.z + (1.0 - detail.z) * moistPatch), 0.0, 1.0);
    float loose = mask * detail.x * (1.0 - 0.48 * rut);
    surface *= 1.0 + outChips * chipDetail * rock.x - damp * style.w;
    surface *= 1.0 + loose * (1.48 * dirt + (bed.y - 0.5) * 0.24 * fine + (bed.x - 0.5) * 0.30);
    surface = mix(surface, surface * vec3(0.91, 0.84, 0.78), rut * damp);

    float rel = detail.w;
    outMacroH = (-detail.y * rut - 0.009 * mask + 0.014 * shoulder
                 + (bed.x - 0.5) * 0.024 * loose) * rel;
    outMicroH = (loose * (0.013 * dirt + 0.012 * (bed.y - 0.5)) + outChips * rock.y) * rel;
    return surface;
}

vec3 TerrainShadeCorridor(vec3 baseColor, vec2 p, float grain, vec2 bed, float dirt,
                          float cover, float speckle, float fine, float chipDetail,
                          float mask, float rut, float shoulder, float wetness,
                          vec4 style, vec4 detail, vec3 gravelDark, vec3 gravelLight,
                          out float outChips, out float outMacroH, out float outMicroH)
{
    float deposit = smoothstep(0.24, 0.79, bed.x + 0.26 * (bed.y - 0.5) + cover * 0.52);
    float exposure = max(mask * style.x, shoulder * style.y) * (1.0 - 0.68 * rut);
    float chips = exposure * (0.18 + 0.82 * deposit);
    vec2 rock = (chips * chipDetail > 0.001) ? TerrainGravel(p) : vec2(0.0);
    return TerrainShadeCorridorWithRock(baseColor, grain, bed, dirt, cover, speckle, fine,
                                        chipDetail, mask, rut, shoulder, wetness,
                                        style, detail, gravelDark, gravelLight, rock,
                                        outChips, outMacroH, outMicroH);
}
