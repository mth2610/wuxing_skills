#version 330

#ifdef GL_ES
precision highp float;
#endif

// ============================================================================
// frost_echo.fs — Frozen Humanoid Ice-Statue Clone Fragment Shader (Tuyết Ảnh)
// ============================================================================
// 100% 3D world/local-space glacial ice sculpture shading (ZERO UV-atlas
// dependency so humanoid character meshes never exhibit UV seam artifacts).
//
// Features:
//   - Subtle chiseled-ice facet blend (preserves human anatomy while reading as
//     carved solid glacial ice)
//   - Deep Beer-Lambert glacial-sapphire absorption (strong bright-bg darken%)
//   - Screen-space chromatic scene refraction on front pass (u_sceneTex)
//   - Bottom-to-top flash-freeze crystallization front (u_freezeY)
//   - Object-space 3D stress-fracture crack network (ridgedFbm3) that intensifies
//     as the statue approaches shatter
//   - Frosted hoarfrost Fresnel rim, dual ice speculars, and micro-sparkle
// ============================================================================

#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec3  fragWorldPos;
in vec3  fragWorldNormal;
in vec3  fragLocalPos;
in float fragHeight01;

uniform float     u_time;
uniform vec3      u_viewPos;
uniform vec2      u_resolution;
uniform vec3      u_lightDir;

uniform vec4      u_baseColor;   // Deep glacial sapphire body
uniform vec4      u_rimColor;    // Crisp frosted ice-cyan rim
uniform float     u_freezeY;     // Flash-freeze front height [0..1.25]
uniform float     u_crack;       // Pre-shatter fracture intensity [0..1.2]
uniform float     u_opacity;     // Overall statue opacity [0..1]
uniform float     u_isBackFace;  // 1.0 on inner back-face pass, 0.0 on front pass
uniform int       u_hasScene;
uniform int       u_style;       // 0 = ice statue, 1 = spectral azure sword phantom
uniform sampler2D u_sceneTex;

out vec4 finalColor;

void main()
{
    // 0. Spectral azure-ink sword phantom branch (Độc Cô Kiếm Ảnh)
    if (u_style == 1) {
        vec3 nS = normalize(fragWorldNormal);
        vec3 vS = normalize(u_viewPos - fragWorldPos);
        if (u_isBackFace > 0.5) nS = -nS;
        float ndv = clamp(dot(nS, vS), 0.001, 1.0);
        float h = clamp(fragHeight01, 0.0, 1.0);
        float rim = pow(1.0 - ndv, 1.55);
        float flowN = fbm3(fragLocalPos * 4.2 + vec3(0.0, -u_time * 2.4, 0.0));
        float streak = 0.5 + 0.5 * sin(h * 22.0 - u_time * 12.0 + flowN * 5.0);
        float dissolve = clamp(u_crack, 0.0, 1.0);
        float erode = h + flowN * 0.26 - dissolve * 1.26;
        if (erode < -0.02) discard;
        float erodeEdge = exp(-pow(max(erode, 0.0) / 0.10, 2.0)) * step(0.02, dissolve);
        float matWave = 1.0 - smoothstep(u_freezeY - 0.14, u_freezeY + 0.04, h);
        // Luminous translucent azure-cyan phantom with crisp blazing ice-white Fresnel
        // shoulders/robes and deep royal-blue inner shadow for bright-bg readability.
        vec3 inkCore = mix(u_baseColor.rgb * 0.85, u_baseColor.rgb * 1.85 + vec3(0.08, 0.34, 0.62), h * 0.72 + streak * 0.20);
        vec3 auraCol = mix(inkCore, u_rimColor.rgb * 1.85, clamp(rim * 0.94 + erodeEdge * 0.90, 0.0, 1.0));
        auraCol += u_rimColor.rgb * (0.48 * streak * rim + 1.35 * erodeEdge + 0.28 * pow(rim, 2.2));
        float alphaS = clamp(mix(0.36, 0.92, rim) + erodeEdge * 0.35, 0.0, 0.96) * matWave * u_opacity;
        if (u_isBackFace > 0.5) {
            auraCol *= 0.55;
            alphaS *= 0.42;
        }
        finalColor = VFX_ResolveBody(auraCol, 1.0, alphaS);
        return;
    }

    // 1. Blend smooth anatomical normal with subtle flat-faceted ice planes
    vec3 smoothN = normalize(fragWorldNormal);
    vec3 dpdx    = dFdx(fragWorldPos);
    vec3 dpdy    = dFdy(fragWorldPos);
    vec3 rawFlat = cross(dpdx, dpdy);
    float fl2    = dot(rawFlat, rawFlat);
    vec3 flatN   = (fl2 > 1e-6) ? (rawFlat * inversesqrt(fl2)) : smoothN;
    if (dot(flatN, smoothN) < 0.0) flatN = -flatN;

    // Gentle micro-crystalline frost grain perturbation in 3D local space
    vec3 localSample = fragLocalPos * 6.5;
    float frostGrain = vnoise3(localSample * 2.6);
    float microIce   = fbm3(fragWorldPos * 7.5 + vec3(0.0, 1.3, 0.0));
    vec3 normal      = normalize(mix(smoothN, flatN, 0.34));
    vec3 microPert   = vec3(frostGrain - 0.5, microIce - 0.5, vnoise3(localSample * 3.1 + 7.3) - 0.5);
    normal           = normalize(normal + microPert * 0.14);

    vec3 viewDir  = normalize(u_viewPos - fragWorldPos);
    vec3 lightDir = normalize(u_lightDir);
    if (u_isBackFace > 0.5) {
        normal = -normal;
    }

    float ndotv = clamp(dot(normal, viewDir), 0.001, 1.0);
    float ndotl = dot(normal, lightDir);
    vec3 halfDir = normalize(lightDir + viewDir);
    float ndoth  = max(dot(normal, halfDir), 0.0);

    // 2. Vertical glacial gradient (deep dense frost at boots -> crystalline pale cyan at shoulders/head)
    float h01 = clamp(fragHeight01, 0.0, 1.0);
    vec3 deepIce = u_baseColor.rgb;
    vec3 paleIce = mix(u_baseColor.rgb * 1.45 + vec3(0.08, 0.22, 0.30), u_rimColor.rgb, 0.48);
    vec3 bodyAlbedo = mix(deepIce * 0.78, paleIce, smoothstep(0.08, 0.88, h01));

    // 3. Beer-Lambert internal absorption (thick torso absorbs -> dark rich sapphire on white snow!)
    float opticalDepth = mix(0.55, 1.85, 1.0 - ndotv) * (1.15 - 0.28 * h01);
    vec3 absorbCoeff   = max(vec3(1.0) - deepIce, vec3(0.14));
    vec3 beerLambert   = exp(-absorbCoeff * opticalDepth * 1.55);

    // 4. Sculpted directional lighting + subsurface backlit glow + cold sky bounce
    float directDiff = max(ndotl, 0.0);
    float wrapDiff   = clamp(ndotl * 0.5 + 0.5, 0.0, 1.0);
    float skyBounce  = 0.18 + 0.14 * clamp(normal.y, -1.0, 1.0);
    float backlit    = pow(max(dot(-lightDir, viewDir), 0.0), 2.8) * 0.42 + max(-ndotl, 0.0) * 0.16;

    vec3 sunTint = vec3(0.95, 0.99, 1.0);
    vec3 litIce  = bodyAlbedo * (skyBounce + directDiff * 0.88 * sunTint + wrapDiff * 0.16 + backlit * u_rimColor.rgb);
    litIce       = mix(litIce * beerLambert, litIce, 0.44);

    // 5. Dual Specular (sharp wet-ice mirror glint + frosty hoarfrost sheen)
    float specTight = pow(ndoth, 96.0);
    float specBroad = pow(ndoth, 18.0) * 0.22;
    litIce += vec3(0.94, 0.99, 1.0) * (specTight * 1.35 + specBroad);

    // 6. Hoarfrost Rime Crust along upward-facing ledges (shoulders, crown) & grazing Fresnel rim
    float fresnel     = pow(1.0 - ndotv, 2.65);
    float upwardFrost = smoothstep(0.32, 0.86, normal.y) * smoothstep(0.30, 0.80, microIce);
    float rimeMask    = clamp(fresnel * 0.92 + upwardFrost * 0.48, 0.0, 1.0);
    vec3  rimeColor   = mix(u_rimColor.rgb, vec3(0.94, 0.99, 1.0), 0.48);
    litIce            = mix(litIce, rimeColor, rimeMask * 0.56);
    litIce           += u_rimColor.rgb * (fresnel * 0.65);

    // 7. 3D Object-Space Stress Fractures (branching internal ice cracks before shatter)
    float crackMask = 0.0;
    if (u_crack > 0.001) {
        vec3 cp1 = (fragWorldPos - viewDir * 0.05) * 4.2 + vec3(1.7, -0.4, 2.3);
        vec3 cp2 = (fragWorldPos - viewDir * 0.12) * 7.8 + vec3(-3.1, 2.1, -1.4);
        float r1 = ridgedFbm3(cp1);
        float r2 = ridged3(cp2);
        // Carve sharp luminous fracture lines near ridge peaks
        float line1 = smoothstep(0.70, 0.94, r1);
        float line2 = smoothstep(0.76, 0.96, r2);
        crackMask = clamp((line1 * 0.90 + line2 * 0.60) * u_crack, 0.0, 1.5);
        vec3 crackCol = mix(u_rimColor.rgb, vec3(1.0, 1.0, 1.0), 0.72);
        litIce += crackCol * crackMask * 1.38;
    }

    // 8. Facet-Caught Ice Crystal Micro-Sparkle
    vec3 sp = fragWorldPos * 26.0;
    float spark = abs(sin(sp.x + u_time * 1.4) * cos(sp.y - u_time * 1.1) * sin(sp.z + u_time * 0.9));
    spark = pow(spark, 14.0);
    litIce += vec3(1.6, 1.9, 2.1) * spark * (0.35 + 0.65 * (specTight + fresnel));

    // 9. Bottom-to-Top Flash-Freeze Front (dramatic instant-crystallize wave on spawn)
    float frozenBelow = 1.0 - smoothstep(u_freezeY - 0.09, u_freezeY + 0.03, h01);
    float freezeBand  = exp(-pow((h01 - u_freezeY) / 0.065, 2.0)) * step(u_freezeY, 1.18);
    litIce += mix(u_rimColor.rgb, vec3(1.0), 0.60) * freezeBand * 1.45;

    // 10. Screen-Space Chromatic Refraction through translucent glacial torso (front pass)
    if (u_hasScene != 0 && u_isBackFace < 0.5) {
        vec2 sceneUV = gl_FragCoord.xy / max(u_resolution, vec2(1.0));
        vec2 refractOff = normal.xy * 0.022;
        vec3 refrScene = vec3(
            texture(u_sceneTex, clamp(sceneUV + refractOff + vec2(0.0010, 0.0), 0.002, 0.998)).r,
            texture(u_sceneTex, clamp(sceneUV + refractOff,                     0.002, 0.998)).g,
            texture(u_sceneTex, clamp(sceneUV + refractOff - vec2(0.0010, 0.0), 0.002, 0.998)).b
        );
        // Thick interior transmits tinted refracted scene; frosted rim & cracks stay opaque crisp ice
        float clearWindow = (1.0 - clamp(rimeMask * 0.72 + crackMask * 0.50 + upwardFrost * 0.35, 0.0, 0.92)) * frozenBelow;
        vec3 transmitted  = refrScene * mix(vec3(0.85, 0.93, 1.0), beerLambert, 0.86);
        litIce = mix(litIce, transmitted + u_rimColor.rgb * (fresnel * 0.30), clearWindow * 0.44);
    }

    // 11. Final Alpha & Back/Front Pass Balance
    float baseAlpha = mix(0.28, 0.90, frozenBelow);
    float alpha = clamp(baseAlpha + rimeMask * 0.14 + crackMask * 0.16 + freezeBand * 0.25, 0.0, 0.98) * u_opacity;

    if (u_isBackFace > 0.5) {
        // Inner rear wall gives unmistakable 3D hollow-ice-shell volume
        litIce *= 0.62;
        alpha   = clamp(0.42 * frozenBelow + rimeMask * 0.18, 0.0, 0.58) * u_opacity;
    }

    finalColor = VFX_ResolveBody(litIce, 1.0, alpha);
}
