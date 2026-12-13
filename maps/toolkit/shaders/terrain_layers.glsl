// Reserve wet sediment for the measured bank or wet splat. The land left
// between plants in a dry habitat is the local mineral substrate.
vec4 TerrainLayerWeights(float turf, float wet, float path, float margin, float cliff, float barren)
{
    float land = 1.0 - path;
    float rock = land * cliff;
    float shore = (land - rock) * max(wet, 1.0 - turf);
    float openSoil = land - rock - shore;
    float green = openSoil * (1.0 - margin) * (1.0 - barren);
    return vec4(green, land - shore - green, shore, path);
}

// Blend the local soil with the exposed parent material. Fragments of
// crust collect in irregular patches. Control the contrast of bright veins.
vec3 TerrainCrust(vec3 soil, vec3 stone, float exposure)
{
    const vec3 luma = vec3(0.2126, 0.7152, 0.0722);
    float value = dot(stone, luma);
    vec3 mineral = stone * (dot(soil, luma) / max(value, 0.08));
    mineral *= 1.0 + 0.58 * (value - 0.37);
    return mix(soil, mineral, exposure);
}

// Three neighbouring tiles, each translated in UV only. Sharing the same
// weights and offsets keeps normal, roughness and colour features registered.
// A vertex has the same offset in every triangle that touches it.
struct TerrainTiles {
    vec2 a;
    vec2 b;
    vec2 c;
    vec3 weights;
};

vec2 TerrainTileOffset(vec2 cell)
{
    return vec2(hash2(cell + 31.2), hash2(cell - 18.7));
}

TerrainTiles TerrainProject(vec2 metres)
{
    vec2 grid = mat2(1.0, 0.0, -0.57735, 1.1547) * metres * 0.49;
    vec2 corner = floor(grid);
    vec2 f = fract(grid);
    float stepDir = 1.0;
    if (f.x + f.y > 1.0) {
        corner += 1.0;
        f = 1.0 - f;
        stepDir = -1.0;
    }
    vec3 w = vec3(1.0 - f.x - f.y, f);
    w *= w;
    return TerrainTiles(TerrainTileOffset(corner),
                        TerrainTileOffset(corner + vec2(stepDir, 0.0)),
                        TerrainTileOffset(corner + vec2(0.0, stepDir)),
                        w / dot(w, vec3(1.0)));
}

vec4 TerrainSample(sampler2D tex, TerrainTiles tiles, vec2 uv, vec2 dx, vec2 dy)
{
    return textureGrad(tex, uv + tiles.a, dx, dy) * tiles.weights.x
         + textureGrad(tex, uv + tiles.b, dx, dy) * tiles.weights.y
         + textureGrad(tex, uv + tiles.c, dx, dy) * tiles.weights.z;
}

// Metre-scale detail in both arena and Open World. The original broad
// UVs remain available for tint variation. Warp mineral veins very gently.
vec2 TerrainDetailUV(vec2 macroUV, vec2 p, float mineral)
{
    vec2 drift = vec2(vnoise(p * 0.36), vnoise(p * 0.42 + 27.9)) - 0.5;
    return mix(macroUV, (p + 0.48 * drift) / 3.6, mineral);
}

// Smooth snow coverage follows the interpolated slope across DEM triangles.
// Frost can collect in sheltered pockets even on an exposed rock face.
float TerrainFrostScree(float scree, float slope, float bed)
{
    float exposure = smoothstep(0.12, 0.54, slope + 0.13 * (bed - 0.5));
    return smoothstep(0.48, 0.82, scree) * exposure;
}
