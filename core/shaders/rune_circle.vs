#version 330
#include "core/shaders/common/vs_header.glsl"

in vec4 vertexColor;
out vec4 fragColor;

// Vertex shader for Cổ Ấn Vạn Pháp (VFX_ComposeRuneCircle / Variant).
// Mode 0 (rune/stone disc): fragTexCoord in [0, 1] -> local disc coords in FS.
// Mode 2 (3D streaking sparks): fragTexCoord in [-1, 1], fragColor packs
//   (a01, kind/2.0, twinkle, fade * min(power*cover/2.6, 1.0)).
void main()
{
    fragColor = vertexColor;
    VS_FinalOutput(vertexPosition);
}
