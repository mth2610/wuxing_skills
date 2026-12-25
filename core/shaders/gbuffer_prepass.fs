#version 330

#ifdef GL_ES
precision highp float;
#endif

// AAA Phase 2 — Thin G-Buffer MRT Fragment Shader.
// RT0 (RGBA16F): .rg = Octahedral World Normal [0..1], .b = Perceptual Roughness, .a = Metallic
// RT1 (R16G16F): .rg = Screen-space UV motion vector (currUV - prevUV, unjittered)
// RT2 (RGBA8):   .r  = Material flags bitmask, .g = Reactive mask for TAA, .ba = reserved

in vec2 fragTexCoord;
in vec3 fragWorldNormal;
in mat3 fragTBN;
in vec4 fragCurrClip;
in vec4 fragPrevClip;

uniform sampler2D texture0;        // Albedo (alpha cutout check)
uniform sampler2D normalMap;       // Optional tangent-space normal map
uniform sampler2D roughnessMap;    // Optional glTF metallicRoughness (G=rough, B=metal)
uniform vec4      colDiffuse;
uniform float     u_alphaCutoff;
uniform float     u_hasNormalMap;
uniform float     u_hasRoughnessMap;
uniform float     u_roughness;
uniform float     u_metallic;
uniform float     u_materialFlags; // Bitmask / 255.0
uniform float     u_reactiveMask;  // [0..1] TAA responsiveness

layout(location = 0) out vec4 outNormalRM;
layout(location = 1) out vec4 outVelocity;
layout(location = 2) out vec4 outFlags;

vec2 PrepassOctEncode(vec3 n) {
    float l1 = abs(n.x) + abs(n.y) + abs(n.z);
    vec2 p = n.xy / max(l1, 1e-6);
    if (n.z < 0.0) {
        vec2 sgn = vec2(p.x >= 0.0 ? 1.0 : -1.0, p.y >= 0.0 ? 1.0 : -1.0);
        p = (1.0 - abs(p.yx)) * sgn;
    }
    return p * 0.5 + 0.5;
}

void main() {
    if (u_alphaCutoff > 0.0) {
        float alpha = texture(texture0, fragTexCoord).a * colDiffuse.a;
        if (alpha < u_alphaCutoff) discard;
    }

    vec3 N = normalize(fragWorldNormal);
    if (!gl_FrontFacing) N = -N;
    if (u_hasNormalMap > 0.5) {
        vec3 nTex = texture(normalMap, fragTexCoord).rgb * 2.0 - 1.0;
        N = normalize(fragTBN * nTex);
    }

    float rough = clamp(u_roughness > 0.0 ? u_roughness : 0.72, 0.04, 1.0);
    float metal = clamp(u_metallic, 0.0, 1.0);
    if (u_hasRoughnessMap > 0.5) {
        vec3 mr = texture(roughnessMap, fragTexCoord).rgb;
        rough = clamp(mr.g * rough, 0.04, 1.0);
        metal = clamp(mr.b * metal, 0.0, 1.0);
    }

    vec2 currUV = (fragCurrClip.xy / max(abs(fragCurrClip.w), 1e-5)) * 0.5 + 0.5;
    vec2 prevUV = (fragPrevClip.xy / max(abs(fragPrevClip.w), 1e-5)) * 0.5 + 0.5;
    vec2 vel = currUV - prevUV;

    outNormalRM = vec4(PrepassOctEncode(N), rough, metal);
    outVelocity = vec4(vel, 0.0, 1.0);
    outFlags    = vec4(clamp(u_materialFlags, 0.0, 1.0), clamp(u_reactiveMask, 0.0, 1.0), 0.0, 1.0);
}
