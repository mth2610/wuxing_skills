#version 330
#include "core/shaders/common/vs_header.glsl"

out vec3 v_viewPos;

void main()
{
    // Inside MyBeginMode3D, rlPushMatrix sets transformRequired=true with State.transform=matView,
    // so rlVertex3f pre-transforms immediate-mode vertices into exact view space before upload
    // (while VS_FinalOutput's matModel*vertexPosition would apply matView a second time).
    v_viewPos = vertexPosition;
    VS_FinalOutput(vertexPosition);
}
