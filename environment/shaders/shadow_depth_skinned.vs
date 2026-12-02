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
        ivec4 ids = ivec4(vertexBoneIds + 0.5);
        vec3 sp = vec3(0.0);
        if (w.x > 0.0) sp += SkinPosition(ids.x, pos) * w.x;
        if (w.y > 0.0) sp += SkinPosition(ids.y, pos) * w.y;
        if (w.z > 0.0) sp += SkinPosition(ids.z, pos) * w.z;
        if (w.w > 0.0) sp += SkinPosition(ids.w, pos) * w.w;
        pos = sp;
    }

    gl_Position = mvp * vec4(pos, 1.0);
}
