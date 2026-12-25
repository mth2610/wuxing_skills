// ============================================================
// WUXING — Unified 3D Froxel Volumetric Fog Sampler (AAA Phase 6)
// Include in opaques, water, or transparent VFX shaders for coherent volumetric depth fog.
// All symbols prefixed FroxelFog_ (safe under validate_shader_includes.py).
// ============================================================

#ifndef WUXIA_FROXEL_APPLY_GLSL
#define WUXIA_FROXEL_APPLY_GLSL

#if !defined(GL_ES) && __VERSION__ >= 330

uniform sampler3D u_froxelFogTex;
uniform float     u_froxelFogEnabled;
uniform vec4      u_froxelDepthParams; // x=near, y=far, z=1/log(far/near), w=-log(near)/log(far/near)

vec3 FroxelFog_Apply(vec3 sceneColor, vec2 screenUV, float linearViewZ) {
    if (u_froxelFogEnabled < 0.5) return sceneColor;
    float w = clamp(log(max(linearViewZ, u_froxelDepthParams.x)) * u_froxelDepthParams.z + u_froxelDepthParams.w, 0.0, 1.0);
    vec4 fog = texture(u_froxelFogTex, vec3(clamp(screenUV, vec2(0.001), vec2(0.999)), w));
    return sceneColor * fog.a + fog.rgb;
}

#else

vec3 FroxelFog_Apply(vec3 sceneColor, vec2 screenUV, float linearViewZ) {
    return sceneColor;
}

#endif

#endif // WUXIA_FROXEL_APPLY_GLSL
