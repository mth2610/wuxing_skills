#version 330

#ifdef GL_ES
precision highp float;
#endif

// GPU-skinned depth-only vertex shader for the shadow caster pass.
// Matches surface_lit_skinned.vs 4-bone affine LBS using u_boneRows[192].

in vec3 vertexPosition;
in vec4 vertexBoneIds;
in vec4 vertexBoneWeights;

uniform mat4 mvp;
uniform vec4 u_boneRows[192]; // 64 bones * 3 affine rows

vec3 SkinPosition(int boneIdx, vec3 p) {
    int r = clamp(boneIdx, 0, 63) * 3;
    vec4 p4 = vec4(p, 1.0);
    return vec3(dot(u_boneRows[r + 0], p4),
                dot(u_boneRows[r + 1], p4),
                dot(u_boneRows[r + 2], p4));
}

void main() {
    vec3 pos = vertexPosition;
    vec4 w = vertexBoneWeights;
    float wSum = w.x + w.y + w.z + w.w;
    if (wSum > 0.0001) {
        w /= wSum;
        ivec4 ids = clamp(ivec4(vertexBoneIds + 0.5), ivec4(0), ivec4(63)) * 3;
        vec4 r0 = vec4(0.0);
        vec4 r1 = vec4(0.0);
        vec4 r2 = vec4(0.0);
        if (w.x > 0.0) { r0 += u_boneRows[ids.x + 0] * w.x; r1 += u_boneRows[ids.x + 1] * w.x; r2 += u_boneRows[ids.x + 2] * w.x; }
        if (w.y > 0.0) { r0 += u_boneRows[ids.y + 0] * w.y; r1 += u_boneRows[ids.y + 1] * w.y; r2 += u_boneRows[ids.y + 2] * w.y; }
        if (w.z > 0.0) { r0 += u_boneRows[ids.z + 0] * w.z; r1 += u_boneRows[ids.z + 1] * w.z; r2 += u_boneRows[ids.z + 2] * w.z; }
        if (w.w > 0.0) { r0 += u_boneRows[ids.w + 0] * w.w; r1 += u_boneRows[ids.w + 1] * w.w; r2 += u_boneRows[ids.w + 2] * w.w; }
        vec4 p4 = vec4(pos, 1.0);
        pos = vec3(dot(r0, p4), dot(r1, p4), dot(r2, p4));
    }

    gl_Position = mvp * vec4(pos, 1.0);
}
