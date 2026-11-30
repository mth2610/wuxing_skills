#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;

/* Exact UV-inverse 8x8 tile occupancy with +/-1 texel pinhole halo.
 * Computes the true capture-texel span mapped to this occupancy tile so
 * non-multiple-of-8 resolutions (e.g. 960x540, 1440x810) never drop rows/cols.
 * Integer texelFetch avoids R32F linear filtering dependencies on GLES 3.x. */
void main() {
    ivec2 size = textureSize(texture0, 0);
    ivec2 maxCoord = max(size - ivec2(1), ivec2(0));
    ivec2 tiles = (size + ivec2(7)) / 8;
    ivec2 tile = clamp(ivec2(floor(fragTexCoord * vec2(tiles))),
                       ivec2(0), max(tiles - ivec2(1), ivec2(0)));

    vec2 tileScale = vec2(size) / vec2(tiles);
    ivec2 minTex = clamp(ivec2(floor(vec2(tile) * tileScale)) - ivec2(1), ivec2(0), maxCoord);
    ivec2 maxTex = clamp(ivec2(ceil(vec2(tile + ivec2(1)) * tileScale)), ivec2(0), maxCoord);
    ivec2 midTex = (minTex + maxTex) / 2;

    /* Fast interior probe: hit center + 4 quadrants first so occupied tiles
     * exit in 1-5 fetches instead of scanning the full 10x10..11x11 footprint. */
    if (texelFetch(texture0, midTex, 0).r < 0.99999) {
        finalColor = vec4(1.0, 0.0, 0.0, 1.0);
        return;
    }
    ivec2 qMin = (minTex + midTex) / 2;
    ivec2 qMax = (midTex + maxTex) / 2;
    if (texelFetch(texture0, ivec2(qMin.x, qMin.y), 0).r < 0.99999 ||
        texelFetch(texture0, ivec2(qMax.x, qMin.y), 0).r < 0.99999 ||
        texelFetch(texture0, ivec2(qMin.x, qMax.y), 0).r < 0.99999 ||
        texelFetch(texture0, ivec2(qMax.x, qMax.y), 0).r < 0.99999) {
        finalColor = vec4(1.0, 0.0, 0.0, 1.0);
        return;
    }

    /* Constant loop bounds (max span <= 11 for any target size) for GLES 3.x. */
    for (int dy = 0; dy <= 10; dy++) {
        int cy = minTex.y + dy;
        if (cy > maxTex.y) break;
        for (int dx = 0; dx <= 10; dx++) {
            int cx = minTex.x + dx;
            if (cx > maxTex.x) break;
            if (texelFetch(texture0, ivec2(cx, cy), 0).r < 0.99999) {
                finalColor = vec4(1.0, 0.0, 0.0, 1.0);
                return;
            }
        }
    }
    finalColor = vec4(0.0, 0.0, 0.0, 1.0);
}