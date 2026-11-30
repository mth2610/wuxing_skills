#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
uniform mat4 mvp;
uniform mat4 matModel;
out vec2 fragTexCoord;
out vec4 v_clipPos;

void main() {
    fragTexCoord = vertexTexCoord;
    // World position and normal are unused by the refraction fragment shader.
    v_clipPos = mvp * vec4(vertexPosition, 1.0);
    gl_Position = v_clipPos;
}
