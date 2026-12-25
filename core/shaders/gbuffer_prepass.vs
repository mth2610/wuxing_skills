#version 330

#ifdef GL_ES
precision highp float;
#endif

// AAA Phase 2 — Static & Rigid-Body Depth + Thin G-Buffer Pre-Pass Vertex Shader.
// Emits world-space TBN and unjittered current/previous clip positions for exact
// per-pixel motion vectors (static world via camera reprojection, moving rigid
// objects via optional u_prevModelDelta).

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexTangent;

uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
uniform mat4 u_worldFromShaderSpace;
uniform mat4 u_currViewProjNoJitter;
uniform mat4 u_prevViewProjNoJitter;
uniform mat4 u_prevWorldDelta;      // Identity for static world; prevWorld * inv(currWorld) for dynamic rigid actors
uniform float u_hasPrevWorldDelta;

out vec2 fragTexCoord;
out vec3 fragWorldNormal;
out mat3 fragTBN;
out vec4 fragCurrClip;
out vec4 fragPrevClip;

void main() {
    fragTexCoord = vertexTexCoord;

    vec3 shaderPos = vec3(matModel * vec4(vertexPosition, 1.0));
    vec3 worldPos  = vec3(u_worldFromShaderSpace * vec4(shaderPos, 1.0));
    vec3 prevWorld = (u_hasPrevWorldDelta > 0.5)
                         ? vec3(u_prevWorldDelta * vec4(worldPos, 1.0))
                         : worldPos;

    vec3 worldN = mat3(u_worldFromShaderSpace) * vec3(matNormal * vec4(vertexNormal, 0.0));
    float nLen = length(worldN);
    vec3 N = (nLen > 0.0001) ? (worldN / nLen) : vec3(0.0, 1.0, 0.0);
    fragWorldNormal = N;

    vec3 T = mat3(u_worldFromShaderSpace) * vec3(matNormal * vec4(vertexTangent.xyz, 0.0));
    float tLen = length(T);
    if (tLen > 0.0001) {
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

    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
