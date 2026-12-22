#version 330
#include "core/shaders/common/vs_header.glsl"

uniform int u_mesh;
uniform vec4 u_shape;  // width, height, crest, tip
uniform vec4 u_rangeV; // azimuth rad, polar rad, distortion, wireframe

out vec3 v_unitDir;

const float SW_VS_PI = 3.14159265359;

vec3 sw_vs_pointOn(float a, float v)
{
    vec2 az = vec2(sin(a), cos(a));
    if (u_mesh == 4) {
        float b = u_rangeV.y * (1.0 - v);
        float r = (v >= 1.0 || (v <= 0.0 && u_rangeV.y >= SW_VS_PI - 0.00001)) ? 0.0 : sin(b);
        return vec3(az.x * r, cos(b), az.y * r);
    }
    if (u_mesh == 5) {
        float r = mix(u_shape.w, 0.79, v);
        return vec3(u_shape.y * v, az.x * r, az.y * r);
    }
    if (u_mesh == 3) return vec3(0.90 * az.x, u_shape.y * (v - 0.5), 0.90 * az.y);
    float crest = clamp(u_shape.z, 0.05, 0.95);
    float r = 1.0 - (1.0 - v) * u_shape.x;
    float ramp = (v < crest) ? pow(v / crest, 2.08) : (1.0 - (v - crest) / (1.0 - crest));
    if (u_mesh == 2) {
        float g = max(0.0, cos(a * SW_VS_PI / max(0.0001, u_rangeV.x)));
        if (abs(u_rangeV.x - SW_VS_PI) < 0.0001) {
            float sag = max(0.001, 1.0 - u_shape.x);
            float delta = 0.5 * (1.0 / sag - sag);
            float inner = (g * g) / (sqrt(delta * delta + g * g) + delta);
            return vec3(az.x, u_shape.y * ramp * g, mix(inner, g, v));
        }
        float rho = 1.0 - (1.0 - v) * u_shape.x * g;
        return vec3(rho * az.x, u_shape.y * ramp * g, rho * az.y);
    }
    return vec3(az.x * r, u_mesh == 0 ? 0.0 : u_shape.y * ramp, az.y * r);
}

void main()
{
    // Reconstruct exact un-rotated local unitDir from (u, v) because rlvk
    // CPU-transforms vertexNormal by the camera view matrix during BeginMode3D.
    float a = (vertexTexCoord.x - 0.5) * u_rangeV.x;
    v_unitDir = sw_vs_pointOn(a, vertexTexCoord.y);
    VS_FinalOutput(vertexPosition);
}
