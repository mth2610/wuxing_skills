#version 330
// Optional 8x8 mask. Include a one-texel halo for the pinhole fill.
// Derive tile indices from the same UV convention as the depth pass.
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
void main() {
    ivec2 size = textureSize(texture0, 0);
    ivec2 tile = ivec2(fragTexCoord * vec2((size + 7) / 8));
    ivec2 begin = max(tile * 8 - 1, ivec2(0));
    ivec2 end = min(tile * 8 + 9, size);
    for (int y = begin.y; y < end.y; ++y)
        for (int x = begin.x; x < end.x; ++x)
            if (texelFetch(texture0, ivec2(x,y), 0).r < 0.99999) {
                finalColor = vec4(1.0);
                return;
            }
    finalColor = vec4(0.0);
}
