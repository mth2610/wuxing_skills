#version 330

#ifdef GL_ES
precision highp float;
#endif

// GPU-skinned stylized-realism surface vertex shader for characters & clothing.
// Uses 3x4 affine bone rows packed in u_boneRows (up to 64 bones = 192 vec4s)
// so skinned meshes stay static in DEVICE_LOCAL VRAM with zero per-frame
// UpdateMeshBuffer() stalls (ENGINE_LANDMINES §30).
// AAA Phase 1+3: rlvk now composes BONES + TANGENT vertex layouts sequentially,
// enabling full skinned tangent-space normal maps and anisotropic silk/hair TBN.

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;
in vec4 vertexTangent;
in vec4 vertexBoneIds;
in vec4 vertexBoneWeights;

uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
uniform mat4 matView;
uniform mat4 u_worldFromShaderSpace;
uniform vec4 u_boneRows[192]; // 64 bones * 3 affine rows

out vec2 fragTexCoord;
out vec4 fragColor;
out vec3 fragNormal;     // world space
out vec3 fragWorldPos;   // world space
out vec3 fragViewNormal; // view space
out mat3 fragTBN;        // world-space orthonormal basis

vec3 SkinPosition(int boneIdx, vec3 p) {
    int r = clamp(boneIdx, 0, 63) * 3;
    vec4 p4 = vec4(p, 1.0);
    return vec3(dot(u_boneRows[r + 0], p4),
                dot(u_boneRows[r + 1], p4),
                dot(u_boneRows[r + 2], p4));
}

vec3 SkinNormal(int boneIdx, vec3 n) {
    int r = clamp(boneIdx, 0, 63) * 3;
    return vec3(dot(u_boneRows[r + 0].xyz, n),
                dot(u_boneRows[r + 1].xyz, n),
                dot(u_boneRows[r + 2].xyz, n));
}

void main() {
    vec3 pos = vertexPosition;
    vec3 nrm = vertexNormal;
    vec3 tanDir = vertexTangent.xyz;
    float tanSign = (abs(vertexTangent.w) > 0.5) ? vertexTangent.w : 1.0;

    vec4 w = vertexBoneWeights;
    float wSum = w.x + w.y + w.z + w.w;
    if (wSum > 0.0001) {
        w /= wSum;
        ivec4 ids = ivec4(vertexBoneIds + 0.5);
        vec3 sp = vec3(0.0);
        vec3 sn = vec3(0.0);
        vec3 st = vec3(0.0);
        if (w.x > 0.0) { sp += SkinPosition(ids.x, pos) * w.x; sn += SkinNormal(ids.x, nrm) * w.x; st += SkinNormal(ids.x, tanDir) * w.x; }
        if (w.y > 0.0) { sp += SkinPosition(ids.y, pos) * w.y; sn += SkinNormal(ids.y, nrm) * w.y; st += SkinNormal(ids.y, tanDir) * w.y; }
        if (w.z > 0.0) { sp += SkinPosition(ids.z, pos) * w.z; sn += SkinNormal(ids.z, nrm) * w.z; st += SkinNormal(ids.z, tanDir) * w.z; }
        if (w.w > 0.0) { sp += SkinPosition(ids.w, pos) * w.w; sn += SkinNormal(ids.w, nrm) * w.w; st += SkinNormal(ids.w, tanDir) * w.w; }
        pos = sp;
        float nLen = length(sn);
        nrm = (nLen > 0.0001) ? (sn / nLen) : vertexNormal;
        float tLen = length(st);
        tanDir = (tLen > 0.0001) ? (st / tLen) : tanDir;
    }

    fragTexCoord = vertexTexCoord;
    fragColor    = vertexColor;

    vec3 shaderPosition = vec3(matModel * vec4(pos, 1.0));
    fragWorldPos = vec3(u_worldFromShaderSpace * vec4(shaderPosition, 1.0));

    vec3 worldNrm = mat3(u_worldFromShaderSpace) * vec3(matNormal * vec4(nrm, 0.0));
    float wnLen = length(worldNrm);
    vec3 Nw = (wnLen > 0.0001) ? (worldNrm / wnLen) : vec3(0.0, 1.0, 0.0);
    fragNormal = Nw;

    vec3 viewNrm = mat3(matView) * Nw;
    float vnLen = length(viewNrm);
    vec3 Vn = (vnLen > 0.0001) ? (viewNrm / vnLen) : vec3(0.0, 0.0, 1.0);
    fragViewNormal = Vn;

    vec3 worldTan = mat3(u_worldFromShaderSpace) * vec3(matModel * vec4(tanDir, 0.0));
    worldTan = worldTan - dot(worldTan, Nw) * Nw;
    float wtLen = length(worldTan);
    vec3 T;
    if (wtLen > 0.001) {
        T = worldTan / wtLen;
    } else {
        vec3 up = (abs(Nw.y) < 0.99) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
        T = normalize(cross(up, Nw));
    }
    vec3 B = cross(Nw, T) * tanSign;
    fragTBN = mat3(T, B, Nw);

    gl_Position = mvp * vec4(pos, 1.0);
}
