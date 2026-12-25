#version 330

#ifdef GL_ES
precision highp float;
#endif

// AAA Phase 2 — GPU-Skinned Depth + Thin G-Buffer Pre-Pass Vertex Shader.
// Skins vertexPosition, vertexNormal, AND vertexTangent (enabled by Phase 1's
// sequential rlvk vertex-binding fix) and evaluates previous-frame bone matrices
// for exact per-vertex motion vectors on animated characters, cloth, and weapons.

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexTangent;
in vec4 vertexBoneIds;
in vec4 vertexBoneWeights;

uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
uniform mat4 u_worldFromShaderSpace;
uniform mat4 u_currViewProjNoJitter;
uniform mat4 u_prevViewProjNoJitter;
uniform mat4 u_prevWorldDelta;
uniform float u_hasPrevWorldDelta;
uniform vec4 u_boneRows[192];
uniform vec4 u_prevBoneRows[192];
uniform float u_hasPrevBones;

out vec2 fragTexCoord;
out vec3 fragWorldNormal;
out mat3 fragTBN;
out vec4 fragCurrClip;
out vec4 fragPrevClip;

vec3 PrepassSkinPos(int boneIdx, vec3 p) {
    int r = clamp(boneIdx, 0, 63) * 3;
    vec4 p4 = vec4(p, 1.0);
    return vec3(dot(u_boneRows[r + 0], p4),
                dot(u_boneRows[r + 1], p4),
                dot(u_boneRows[r + 2], p4));
}

vec3 PrepassSkinPrevPos(int boneIdx, vec3 p) {
    int r = clamp(boneIdx, 0, 63) * 3;
    vec4 p4 = vec4(p, 1.0);
    return vec3(dot(u_prevBoneRows[r + 0], p4),
                dot(u_prevBoneRows[r + 1], p4),
                dot(u_prevBoneRows[r + 2], p4));
}

vec3 PrepassSkinDir(int boneIdx, vec3 v) {
    int r = clamp(boneIdx, 0, 63) * 3;
    return vec3(dot(u_boneRows[r + 0].xyz, v),
                dot(u_boneRows[r + 1].xyz, v),
                dot(u_boneRows[r + 2].xyz, v));
}

void main() {
    vec3 pos = vertexPosition;
    vec3 prevPos = vertexPosition;
    vec3 nrm = vertexNormal;
    vec3 tanDir = vertexTangent.xyz;

    vec4 w = vertexBoneWeights;
    float wSum = w.x + w.y + w.z + w.w;
    if (wSum > 0.0001) {
        w /= wSum;
        ivec4 ids = ivec4(vertexBoneIds + 0.5);
        vec3 sp = vec3(0.0);
        vec3 pp = vec3(0.0);
        vec3 sn = vec3(0.0);
        vec3 st = vec3(0.0);
        bool usePrev = (u_hasPrevBones > 0.5);
        if (w.x > 0.0) {
            sp += PrepassSkinPos(ids.x, pos) * w.x;
            if (usePrev) pp += PrepassSkinPrevPos(ids.x, pos) * w.x;
            sn += PrepassSkinDir(ids.x, nrm) * w.x;
            st += PrepassSkinDir(ids.x, tanDir) * w.x;
        }
        if (w.y > 0.0) {
            sp += PrepassSkinPos(ids.y, pos) * w.y;
            if (usePrev) pp += PrepassSkinPrevPos(ids.y, pos) * w.y;
            sn += PrepassSkinDir(ids.y, nrm) * w.y;
            st += PrepassSkinDir(ids.y, tanDir) * w.y;
        }
        if (w.z > 0.0) {
            sp += PrepassSkinPos(ids.z, pos) * w.z;
            if (usePrev) pp += PrepassSkinPrevPos(ids.z, pos) * w.z;
            sn += PrepassSkinDir(ids.z, nrm) * w.z;
            st += PrepassSkinDir(ids.z, tanDir) * w.z;
        }
        if (w.w > 0.0) {
            sp += PrepassSkinPos(ids.w, pos) * w.w;
            if (usePrev) pp += PrepassSkinPrevPos(ids.w, pos) * w.w;
            sn += PrepassSkinDir(ids.w, nrm) * w.w;
            st += PrepassSkinDir(ids.w, tanDir) * w.w;
        }
        pos = sp;
        prevPos = usePrev ? pp : sp;
        float nLen = length(sn);
        nrm = (nLen > 0.0001) ? (sn / nLen) : vertexNormal;
        tanDir = st;
    }

    fragTexCoord = vertexTexCoord;

    vec3 shaderPos = vec3(matModel * vec4(pos, 1.0));
    vec3 worldPos  = vec3(u_worldFromShaderSpace * vec4(shaderPos, 1.0));
    vec3 prevShaderPos = vec3(matModel * vec4(prevPos, 1.0));
    vec3 prevWorld = vec3(u_worldFromShaderSpace * vec4(prevShaderPos, 1.0));
    if (u_hasPrevWorldDelta > 0.5) {
        prevWorld = vec3(u_prevWorldDelta * vec4(prevWorld, 1.0));
    }

    vec3 worldN = mat3(u_worldFromShaderSpace) * vec3(matNormal * vec4(nrm, 0.0));
    float wnLen = length(worldN);
    vec3 N = (wnLen > 0.0001) ? (worldN / wnLen) : vec3(0.0, 1.0, 0.0);
    fragWorldNormal = N;

    vec3 T = mat3(u_worldFromShaderSpace) * vec3(matNormal * vec4(tanDir, 0.0));
    float wtLen = length(T);
    if (wtLen > 0.0001) {
        T = normalize(T - N * dot(N, T));
    } else {
        vec3 up = (abs(N.y) < 0.99) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
        T = normalize(cross(up, N));
    }
    float handed = (vertexTangent.w < 0.0) ? -1.0 : 1.0;
    vec3 B = cross(N, T) * handed;
    fragTBN = mat3(T, B, N);

    fragCurrClip = u_currViewProjNoJitter * vec4(worldPos, 1.0);
    fragPrevClip = u_prevViewProjNoJitter * vec4(prevWorld, 1.0);

    gl_Position = mvp * vec4(pos, 1.0);
}
