#version 330 core
#include "core/shaders/common/vfx_composite.glsl"
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
out vec4 finalColor;
void main() {
    vec4 texel=texture(texture0,fragTexCoord);
    vec4 body=texel*fragColor;
    // The default white texture otherwise produces razor-sharp strip edges.
    float x = clamp(fragTexCoord.x, 0.0, 1.0);
    float edge = min(x, 1.0 - x);
    float feather = clamp(fwidth(x) * 0.8, 0.015, 0.22);
    body.a *= smoothstep(0.0, feather, edge);
    finalColor=VFX_ResolveBody(body.rgb,1.0,body.a);
}
