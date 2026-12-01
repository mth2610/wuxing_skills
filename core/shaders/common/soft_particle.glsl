#ifndef WUXING_SOFT_PARTICLE_GLSL
#define WUXING_SOFT_PARTICLE_GLSL
// Shared linear view-axis depth (R32F), conventional window depth [0,1].
// Declare u_resolution in the including shader, as before. Bind through
// SceneTargets_BindDepthForSoftParticles and unbind after drawing.
// Disable hardware depth TEST as well as depth WRITE for intersecting billboards
// if the shader must control the contact fade. History is not a collision test.
uniform sampler2D u_cameraDepthTex;
uniform float u_cameraNear;
uniform float u_cameraFar;
uniform float u_cameraOrthographic;
// 0 = same-screen UV (also the backward-compatible default),
// 1 = full reprojection, 2 = no scene depth, 3 = XY-only clip translation (TAA jitter).
uniform int u_softDepthMode;
uniform mat4 u_softDepthReprojection;

vec2 SoftParticle_Planes() {
    float n = u_cameraNear, f = u_cameraFar;
    if (!(n > 0.0 && f > n) || isinf(n) || isinf(f)) return vec2(1.0, 1000.0);
    return vec2(n, f);
}
float SoftParticle_LinearDepthAt(float depthSample, vec2 planes) {
    float d = clamp(depthSample, 0.0, 1.0);
    if (u_cameraOrthographic > 0.5) return mix(planes.x, planes.y, d);
    if (d >= 1.0) return planes.y;
    return clamp(planes.x / max(1.0 - d + d * (planes.x / planes.y), 1e-30), planes.x, planes.y);
}
float SoftParticle_LinearDepth(float depthSample) {
    if (isnan(depthSample) || isinf(depthSample)) depthSample = 1.0;
    return SoftParticle_LinearDepthAt(depthSample, SoftParticle_Planes());
}

float SoftParticle_Factor(float fadeDistance) {
    if (!(fadeDistance > 0.0) || isinf(fadeDistance)) fadeDistance = 1e-4;
    vec2 planes = SoftParticle_Planes();
    float fragLinear = SoftParticle_LinearDepthAt(gl_FragCoord.z, planes);
    float camT = clamp((fragLinear - planes.x) / max(fadeDistance * 0.35, 0.25), 0.0, 1.0);
    float camFade = camT * (2.0 - camT);
    if (u_softDepthMode == 2 || camFade <= 0.0) return camFade;

    vec2 uv = gl_FragCoord.xy / max(u_resolution, vec2(1.0));
    float comparisonDepth = fragLinear;
    if (u_softDepthMode == 3) {
        uv += u_softDepthReprojection[3].xy * 0.5;
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return camFade;
    } else if (u_softDepthMode == 1) {
        // Reproject the current fragment's world point into the previous frame.
        // Both cameras have the same depth convention/planes (otherwise history
        // is invalidated by SceneTargets). Assumes static scene geometry.
        vec4 prev = u_softDepthReprojection * vec4(uv * 2.0 - 1.0, gl_FragCoord.z * 2.0 - 1.0, 1.0);
        if (!(prev.w > 1e-6) || any(isnan(prev)) || any(isinf(prev))) return camFade;
        vec3 ndc = prev.xyz / prev.w;
        if (any(greaterThan(abs(ndc), vec3(1.0)))) return camFade;
        uv = ndc.xy * 0.5 + 0.5;
        comparisonDepth = SoftParticle_LinearDepthAt(ndc.z * 0.5 + 0.5, planes);
    }
    float sceneLinear = textureLod(u_cameraDepthTex, uv, 0.0).r;
    // Invalid samples fail open for contact fade, but retain near-camera fade.
    if (!(sceneLinear > 0.0) || isinf(sceneLinear)) return camFade;
    float t = clamp((sceneLinear - comparisonDepth) / max(fadeDistance, 1e-4), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t) * camFade;
}
#endif
