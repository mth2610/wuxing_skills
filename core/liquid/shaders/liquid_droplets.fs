#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec4 v_props; // r = style/4, g = alpha, b = elongation01 (or lifeFrac for MIST), a = 1

uniform sampler2D texture0;     // Scene color snapshot for real convex-lens refraction
uniform sampler2D u_mistAtlas;  // 512x512 4x4 (16-frame) coherently expanding micro-spray atlas
uniform vec2 u_invRes;
uniform int u_hasSceneSnap;
uniform vec3 u_sunColor;
uniform vec3 u_skyAmbient;
uniform float u_nightFactor;
uniform vec2 u_sunScreenDir;    // Sun direction projected onto camera right/up
uniform float u_sunBacklit;     // 0..1 when looking toward sun (backlit spray/glint boost)

void main()
{
    vec2 uv = fragTexCoord; // [-1, 1]; +x is velocity direction when elongated
    float style = v_props.r * 4.0;
    float alphaIn = v_props.g;
    float elong = v_props.b;
    float dayFactor = 1.0 - clamp(u_nightFactor, 0.0, 1.0);
    vec3 skyBase = max(u_skyAmbient, vec3(0.08, 0.11, 0.15));
    vec3 sunBase = max(u_sunColor, vec3(0.24, 0.28, 0.34));

    // Rotate the projected sun into each velocity-aligned quad. A turning
    // droplet should keep its glint facing the sun, not its direction of travel.
    vec2 sun = normalize(u_sunScreenDir + vec2(0.0001));
    vec2 axis = vec2(dFdx(uv.x), dFdy(uv.x));
    axis *= inversesqrt(max(dot(axis,axis), 1e-12));
    vec2 across = vec2(-axis.y, axis.x);
    vec2 sDir = vec2(dot(sun,axis), dot(sun,across));

    if (style < 0.5) {
        // Style 0: Photorealistic aerodynamic teardrop water bead (convex lens + sun-tracked glint & caustic)
        // Taper trailing tail (-uv.x) while keeping leading head (+uv.x) plump when moving fast
        float tailTaper = mix(1.0, mix(0.42, 1.0, smoothstep(-1.0, 0.35, uv.x)), elong);
        vec2 shapeUV = vec2(uv.x, uv.y / max(tailTaper, 0.25));
        float r = dot(shapeUV, shapeUV);

        // Screen-space derivative anti-aliased edge (Thuy-Anh dropFS): crisp close up, zero sub-pixel shimmer
        float fw = clamp(fwidth(r), 0.06, 0.85);
        if (r >= 1.0) discard;
        float a = 1.0 - smoothstep(0.92 - fw, 0.96 + fw, r);
        float z = sqrt(max(0.0, 1.0 - r));
        float rim = smoothstep(0.18, 0.95, r);

        // Sun-tracked solid convex-sphere lighting & opposite focused internal caustic crescent
        float sunGrad = smoothstep(-0.48, 0.76, dot(shapeUV, sDir));
        vec2 glintPos = sDir * 0.40;
        float sunDot = exp2(-11.5 * dot(shapeUV - glintPos, shapeUV - glintPos));
        float caustArc = smoothstep(0.28, 0.88, -dot(shapeUV, sDir)) * smoothstep(0.12, 0.78, r);

        // Solid dielectric water drop body (never a hollow soap-bubble outline)
        vec3 deepDrop = skyBase * vec3(0.24, 0.44, 0.54) + vec3(0.04, 0.11, 0.14) * dayFactor;
        vec3 skyDrop  = skyBase * vec3(1.18, 1.32, 1.40) + vec3(0.22, 0.30, 0.35) * dayFactor;
        vec3 drop = mix(deepDrop, skyDrop, 0.24 + 0.48 * sunGrad + 0.28 * z);
        if (u_hasSceneSnap > 0) {
            // Solid convex water drop refracts & inverts the scene behind it with subtle chromatic spread
            vec2 baseUV = gl_FragCoord.xy * u_invRes;
            vec2 lensOff = -0.015 * (axis * shapeUV.x + across * shapeUV.y);
            float bR = textureLod(texture0, clamp(baseUV + lensOff * 0.90, vec2(0.002), vec2(0.998)), 0.0).r;
            float bG = textureLod(texture0, clamp(baseUV + lensOff,        vec2(0.002), vec2(0.998)), 0.0).g;
            float bB = textureLod(texture0, clamp(baseUV + lensOff * 1.10, vec2(0.002), vec2(0.998)), 0.0).b;
            vec3 refr = min(vec3(bR, bG, bB), vec3(1.50)) * vec3(0.54, 0.72, 0.80);
            drop = mix(refr, drop, 0.34 + 0.36 * rim);
        }

        // Subtle refractive outer edge darkening (solid drop silhouette against bright skies/white plates)
        drop *= mix(1.0, 0.48, smoothstep(0.45, 0.94, r));

        // Bright focused caustic crescent on bottom-opposite rim + razor-sharp GGX pinpoint sun sparkle
        drop += mix(skyBase * 1.2, sunBase, 0.68) * (caustArc * (0.58 + 0.36 * u_sunBacklit));
        drop += mix(sunBase, vec3(1.0), 0.62) * (sunDot * (1.35 + 0.35 * u_sunBacklit));

        float outA = clamp(alphaIn * a * (0.90 - 0.16 * (1.0 - rim) * sunGrad), 0.0, 1.0);
        finalColor = VFX_ResolveBody(min(drop, vec3(1.55)), 1.0, outA);
    } else if (style < 1.5) {
        // Style 1: 16-frame coherently expanding micro-spray cloud (Thuy-Anh sprayAtlas)
        // Replaces soft gradient puffs with hundreds of crisp sunlit micro-droplets.
        float lifeFrac = clamp(elong, 0.0, 0.999);
        float frameTime = lifeFrac * 15.0;
        float frameIdx = floor(frameTime);
        vec2 cell = vec2(mod(frameIdx, 4.0), floor(frameIdx * 0.25));
        vec2 atlasUV = (cell + 0.5 + uv * 0.494) * 0.25;
        float nextIdx = min(frameIdx + 1.0, 15.0);
        vec2 cellNext = vec2(mod(nextIdx, 4.0), floor(nextIdx * 0.25));
        vec2 nextUV = (cellNext + 0.5 + uv * 0.494) * 0.25;
        float haze = mix(textureLod(u_mistAtlas, atlasUV, 0.0).a,
                         textureLod(u_mistAtlas, nextUV, 0.0).a, fract(frameTime));
        float mistA = alphaIn * haze * 0.94 * (1.0 - smoothstep(0.49, 1.0, lifeFrac));
        if (mistA <= 0.004) discard;

        float litGrad = clamp(0.48 + 0.44 * dot(uv, sun), 0.0, 1.0);
        // Subtle cool-refractive shadow on underside so spray micro-beads remain readable on white backgrounds
        vec3 mistShadow = skyBase * vec3(0.86, 0.98, 1.06) + vec3(0.14, 0.20, 0.24) * dayFactor;
        vec3 mistSun    = sunBase * (0.85 + 0.42 * u_sunBacklit) + skyBase * 0.55 + vec3(0.24, 0.28, 0.30) * dayFactor;
        vec3 mistCol = mix(mistShadow, mistSun, litGrad);
        finalColor = VFX_ResolveBody(min(mistCol, vec3(1.28)), 1.0, clamp(mistA, 0.0, 0.72));
    } else if (style < 2.5) {
        // Style 2: Frothy aerated sunlit whitewater foam fleck (organic irregular spray speck)
        vec2 shapeUV = vec2(uv.x, uv.y * mix(1.0, 1.35, elong));
        float r = dot(shapeUV, shapeUV);
        float edgeMod = 0.80 + 0.20 * sin(atan(shapeUV.y, shapeUV.x) * 3.0 + shapeUV.x * 5.0);
        if (r >= edgeMod) discard;
        float a = 1.0 - smoothstep(edgeMod * 0.35, edgeMod, r);
        float topLit = clamp(0.55 + 0.45 * dot(shapeUV, sDir), 0.0, 1.0);
        vec3 foamCol = vec3(0.92, 0.95, 0.97) * (skyBase * 0.88 + sunBase * (0.38 + 0.62 * topLit) + vec3(0.16) * dayFactor);
        finalColor = VFX_ResolveBody(min(foamCol, vec3(1.32)), 1.0, clamp(alphaIn * a * 0.88, 0.0, 0.92));
    } else {
        // Style 3: High-speed motion-blurred translucent water ligament/filament streak
        float taper = mix(0.22, 1.0, smoothstep(-1.0, 0.45, uv.x)) * (1.0 - smoothstep(0.65, 1.0, uv.x) * 0.35);
        vec2 sUV = vec2(uv.x, uv.y / max(taper, 0.16));
        float r = dot(sUV, sUV);
        float fw = clamp(fwidth(r), 0.06, 0.85);
        if (r >= 1.0) discard;
        float core = 1.0 - smoothstep(0.90 - fw, 0.96 + fw, r);
        float edge = smoothstep(0.26, 0.88, r);
        float meniscus = smoothstep(0.28, 0.70, r) * (1.0 - smoothstep(0.76, 0.98, r));
        vec3 col = mix(skyBase * 1.25 + vec3(0.14, 0.20, 0.24) * dayFactor,
                       mix(sunBase, vec3(0.95, 0.98, 1.0), 0.55),
                       0.36 + 0.42 * edge + 0.25 * u_sunBacklit);
        if (u_hasSceneSnap > 0) {
            vec2 refUV = clamp(gl_FragCoord.xy * u_invRes - sUV * 0.009, vec2(0.002), vec2(0.998));
            vec3 bg = min(textureLod(texture0, refUV, 0.0).rgb, vec3(1.4));
            col = mix(bg * vec3(0.58, 0.76, 0.84), col, 0.40 + 0.46 * edge);
        }
        col *= mix(1.0, 0.42, meniscus);
        finalColor = VFX_ResolveBody(min(col, vec3(1.48)), 1.0, clamp(alphaIn * core * 0.90, 0.0, 0.95));
    }
}
