#version 330
#include "core/shaders/common/fs_header.glsl"

in vec4 vColor;
in vec3 vViewNormal;
in vec3 vViewDir;
in vec4 v_clipPos;

uniform sampler2D texture0;      // Seamless 256x256 procedural 3-ch texture (R=mask, G=erode/detail, B=flow)
uniform sampler2D u_sceneTex;    // Post-3D scene snapshot for true screen-space optical refraction
uniform int       u_hasScene;    // 1 when u_sceneTex is valid
uniform float     u_progress;    // 0..1 lifetime progress
uniform float     u_renderPass;  // 0=BODY, 1=EMISSION, 2=REFRACTION (pure optical distortion)
uniform float     u_mode;        // 0=AirMach, 1=Sumie, 2=Water, 3=Fire, 4=Lightning, 5=BloodMoon, 6=Ice, 7=Void, 8=Magma, 9=Wind
uniform float     u_texScale;
uniform float     u_texContrast;
uniform float     u_glow;
uniform float     u_airEdge;
uniform float     u_distortion;  // Refraction strength (0..3.0)
uniform float     u_chromatic;   // Optical RGB dispersion (0..2.5)
uniform float     u_fullCrescent;// 1.0 for Flying Wave (keeps full crescent intact), 0.0 for sweep
uniform vec3      u_coreColor;
uniform vec3      u_midColor;
uniform vec3      u_edgeColor;

void main()
{
    // Derivatives MUST be computed before any non-uniform discard
    vec2 uvDx = dFdx(fragTexCoord);
    vec2 uvDy = dFdy(fragTexCoord);
    vec2 screenUV = v_clipPos.xy / max(v_clipPos.w, 1e-6) * 0.5 + 0.5;
    vec2 screenGrad = vec2(uvDx.x, uvDy.x);
    screenGrad *= vec2(dFdx(screenUV.x) < 0.0 ? -1.0 : 1.0,
                       dFdy(screenUV.y) < 0.0 ? -1.0 : 1.0);
    float sg2 = dot(screenGrad, screenGrad);
    vec2 flowDir = sg2 > 1e-12 ? screenGrad * inversesqrt(sg2) : vec2(1.0, 0.0);
    vec2 perpDir = vec2(-flowDir.y, flowDir.x);

    // Exact WebGL Studio UV convention:
    // fragTexCoord.x = u along sweep (0 = tail, 1 = head)
    // fragTexCoord.y = v across blade (0 = inner trailing edge, 1 = outer razor edge)
    vec2 vUv = clamp(fragTexCoord, 0.0, 1.0);

    float head = clamp(pow(u_progress * 1.45, 0.52), 0.0, 1.18);
    float tail = clamp((u_progress - 0.12) * 1.25, 0.0, 1.0);

    vec2 texUv = vec2(vUv.x * 2.2 * u_texScale - u_time * 2.4, vUv.y * u_texScale);
    int mode = int(u_mode + 0.5);
    if (mode == 4) {
        texUv.y += sin(u_time * 55.0 + vUv.x * 18.0) * 0.038;
    }

    vec3 texSample = texture(texture0, texUv).rgb;
    float texR = clamp(pow(max(texSample.r, 0.0001), u_texContrast), 0.0, 1.0);
    float texG = texSample.g;
    float texB = texSample.b;

    float erode      = mix(0.0, 0.30, u_progress);
    float headMask   = 1.0 - smoothstep(head - 0.12, head + 0.01, vUv.x);
    float tailMask   = smoothstep(tail - 0.22, tail + 0.08, vUv.x - (1.0 - texG) * erode);
    float endTaper   = pow(sin(vUv.x * 3.14159265), 0.62);
    float fadeOut    = 1.0 - smoothstep(0.68, 1.0, u_progress);
    if (u_fullCrescent > 0.5) {
        // Flying Sword-Qi Wave: keep the full crescent scythe intact throughout flight
        headMask = 1.0;
        tailMask = smoothstep(0.0, 0.10, u_progress);
        fadeOut  = 1.0 - smoothstep(0.74, 1.0, u_progress);
    }
    float bladeProf  = smoothstep(0.0, 0.32, vUv.y) * smoothstep(1.0, 0.78, vUv.y);
    float sharpEdge  = smoothstep(0.60, 0.88, vUv.y) * smoothstep(1.0, 0.88, vUv.y);
    float ribbonMask = headMask * tailMask * endTaper * fadeOut * bladeProf * vColor.a;

    if (ribbonMask < 0.004) discard;

    float fresnel    = pow(1.0 - abs(dot(normalize(vViewNormal), normalize(vViewDir))), 2.2);
    float machRipple = sin((vUv.y * 14.0 - u_progress * 10.0) + texB * 5.0);
    float airSheen   = (sharpEdge * 0.95 + max(0.0, machRipple) * 0.35 + fresnel * 0.40) * texR * u_airEdge;

    // ── PASS 2: PURE SCREEN-SPACE OPTICAL REFRACTION & RGB DISPERSION ───────
    if (u_renderPass > 1.5) {
        if (u_hasScene == 0 || u_distortion <= 0.001 || v_clipPos.w <= 1e-6) discard;

        // Finite-difference normal perturbation from procedural texture height/flow (B channel)
        vec2 eps = vec2(0.014, 0.014);
        float hL = texture(texture0, texUv - vec2(eps.x, 0.0)).b;
        float hR = texture(texture0, texUv + vec2(eps.x, 0.0)).b;
        float hD = texture(texture0, texUv - vec2(0.0, eps.y)).b;
        float hU = texture(texture0, texUv + vec2(0.0, eps.y)).b;
        vec2 texGrad = vec2(hR - hL, hU - hD);

        // N-wave Mach pressure compression at leading edge + turbulent wake ripples behind
        float nWave = (vUv.y - 0.55) * exp(-pow((vUv.y - 0.78) * 5.2, 2.0)) * 3.2;
        vec2 distortVec = perpDir * (nWave + sharpEdge * 1.45 + machRipple * 0.65 * (1.0 - vUv.y * 0.4))
                        + flowDir * (texGrad.x * 2.5)
                        + (flowDir * texGrad.x + perpDir * texGrad.y) * 3.0;
        if (mode == 7) {
            // Void Cosmos gravitational lensing pull
            distortVec = perpDir * ((vUv.y - 0.5) * 2.8) + (flowDir * texGrad.x + perpDir * texGrad.y) * 3.4;
        }

        vec2 res = max(u_resolution, vec2(1.0));
        vec2 aspectFix = vec2(res.y / res.x, 1.0);
        vec2 warp = distortVec * (0.044 * u_distortion * ribbonMask) * aspectFix;
        float ca  = 0.018 * u_chromatic * ribbonMask * (0.40 + sharpEdge * 0.90);

        vec2 uvR = clamp(screenUV + warp * (1.0 + ca * 22.0), vec2(0.002), vec2(0.998));
        vec2 uvG = clamp(screenUV + warp,                     vec2(0.002), vec2(0.998));
        vec2 uvB = clamp(screenUV + warp * (1.0 - ca * 22.0), vec2(0.002), vec2(0.998));

        vec3 refractedBg = vec3(
            textureLod(u_sceneTex, uvR, 0.0).r,
            textureLod(u_sceneTex, uvG, 0.0).g,
            textureLod(u_sceneTex, uvB, 0.0).b
        );

        // At u_airEdge == 0.0 this is 100% pure optical distortion (zero paint!)
        vec3 outCol = refractedBg + vec3(0.85, 0.96, 1.0) * airSheen * 1.1;
        float alpha = smoothstep(0.0, 0.12, ribbonMask);
        finalColor = vec4(outCol, alpha);
        return;
    }

    // ── PASS 0: BODY (Alpha-blended dark core / ink / crust / contrast anchor) ─
    if (u_renderPass < 0.5) {
        if (mode == 0) discard; // Air Mach is 100% refraction-driven (never paints dark blob!)

        vec3 bodyCol = u_edgeColor;
        float bodyA  = 0.0;

        if (mode == 1) {
            float inkMask  = smoothstep(0.24, 0.62, texR) * ribbonMask;
            float flyWhite = smoothstep(0.74, 0.95, texR) * sharpEdge;
            bodyCol = mix(u_coreColor, u_midColor, flyWhite);
            bodyA   = clamp(inkMask * 1.35, 0.0, 0.96);
        } else if (mode == 2) {
            bodyCol = u_edgeColor;
            bodyA   = ribbonMask * clamp(texR * 0.42 + 0.18, 0.0, 0.55);
        } else if (mode == 5) {
            float darkCore = smoothstep(0.42, 0.72, texR) * ribbonMask;
            bodyCol = u_coreColor;
            bodyA   = clamp(darkCore * 1.38, 0.0, 0.96);
        } else if (mode == 7) {
            float blackHole = smoothstep(0.40, 0.70, texR) * ribbonMask;
            bodyCol = u_coreColor;
            bodyA   = clamp(blackHole * 1.42, 0.0, 0.97);
        } else if (mode == 8) {
            float crust = smoothstep(0.30, 0.64, texG) * ribbonMask;
            bodyCol = u_edgeColor;
            bodyA   = clamp(crust * 1.15, 0.0, 0.92);
        } else if (mode == 10) {
            // Forged Steel (Hàn Thiết Ngân Mang): deep Damascus gunmetal ink core
            // along the blade fuller so the cut holds strong darken% on bright daylight.
            float steelBody = smoothstep(0.26, 0.60, texR) * smoothstep(0.15, 0.48, vUv.y) * ribbonMask;
            bodyCol = u_coreColor;
            bodyA   = clamp(steelBody * 1.48, 0.0, 0.96);
        } else {
            float carrier = clamp(texR * 0.85 + sharpEdge * 0.45, 0.0, 1.0) * ribbonMask;
            bodyCol = u_edgeColor * 0.50;
            bodyA   = carrier * 0.36;
        }

        if (bodyA <= 0.004) discard;
        finalColor = vec4(bodyCol, bodyA);
    } else {
        // ── PASS 1: EMISSION (Premultiplied HDR glow & optical bloom) ──
        if (mode == 0) {
            // Pure invisible Air Mach when u_airEdge <= 0.005!
            if (u_airEdge <= 0.005) discard;
            vec3 sheenCol = vec3(0.85, 0.96, 1.0) * airSheen * ribbonMask * 1.35;
            float sheenA  = clamp(airSheen * ribbonMask, 0.0, 1.0);
            if (sheenA <= 0.004) discard;
            finalColor = vec4(sheenCol, sheenA);
            return;
        }

        vec3 emCol = vec3(0.0);
        float emA  = 0.0;

        if (mode == 1) {
            float inkMask = smoothstep(0.24, 0.62, texR);
            float redRim  = (smoothstep(0.14, 0.28, texR) * (1.0 - inkMask) + sharpEdge * 0.42) * ribbonMask;
            emCol = u_edgeColor * redRim * (1.4 + u_glow * 1.1);
            emA   = clamp(redRim * 1.2, 0.0, 1.0);
        } else if (mode == 2) {
            float foam = smoothstep(0.42, 0.86, texR + sharpEdge * 0.55);
            emCol = (u_midColor * texR * 0.95 + u_coreColor * foam * 1.65) * (0.95 + u_glow * 0.65) * ribbonMask;
            emA   = clamp((texR * 0.7 + foam) * ribbonMask, 0.0, 1.0);
        } else if (mode == 5) {
            float darkCore   = smoothstep(0.42, 0.72, texR);
            float crimsonRim = clamp((smoothstep(0.16, 0.50, texR) - darkCore * 0.85) + sharpEdge * 0.90, 0.0, 1.0) * ribbonMask;
            emCol = u_midColor * crimsonRim * (1.6 + u_glow * 1.25);
            emA   = clamp(crimsonRim * 1.2, 0.0, 1.0);
        } else if (mode == 7) {
            float blackHole = smoothstep(0.40, 0.70, texR);
            float horizon   = clamp((smoothstep(0.16, 0.48, texR) - blackHole * 0.90) + sharpEdge * 0.75, 0.0, 1.0) * ribbonMask;
            float stars     = texG * blackHole * ribbonMask;
            emCol = u_midColor * horizon * (1.65 + u_glow * 1.25) + vec3(0.95, 0.90, 1.0) * stars * 3.2;
            emA   = clamp(max(horizon * 1.2, stars), 0.0, 1.0);
        } else if (mode == 8) {
            float lava = smoothstep(0.26, 0.74, texR + sharpEdge * 0.38) * ribbonMask;
            vec3 lavaCol = mix(u_midColor, u_coreColor, lava);
            emCol = lavaCol * lava * (1.8 + u_glow * 1.35);
            emA   = clamp(lava * 1.3, 0.0, 1.0);
        } else if (mode == 10) {
            // Forged Steel (Hàn Thiết Ngân Mang): preserve dark gunmetal core in the fuller
            // (suppress emission where darkCore is opaque) and concentrate platinum-silver
            // + pale champagne-gold ONLY along the calligraphy rims and razor cutting wire.
            float darkCore   = smoothstep(0.32, 0.62, texR) * smoothstep(0.18, 0.52, vUv.y);
            float rimHalo    = clamp(smoothstep(0.12, 0.46, texR) - darkCore * 0.92, 0.0, 1.0) * ribbonMask;
            float razorWire  = smoothstep(0.74, 0.88, vUv.y) * smoothstep(0.99, 0.87, vUv.y) * ribbonMask;
            vec3 silverCol   = u_midColor * rimHalo * (1.45 + u_glow * 0.95);
            vec3 goldCol     = u_edgeColor * razorWire * (1.90 + u_glow * 1.15);
            vec3 whiteTip    = vec3(1.0, 0.99, 0.95) * pow(razorWire, 2.0) * 1.25;
            emCol = silverCol + goldCol + whiteTip;
            emA   = clamp(max(rimHalo * 1.15, razorWire * 1.35), 0.0, 1.0);
        } else {
            float intensity = clamp(texR * 0.95 + sharpEdge * 0.68, 0.0, 1.0) * ribbonMask;
            vec3 gradCol = mix(u_edgeColor, u_midColor, smoothstep(0.10, 0.52, intensity));
            gradCol      = mix(gradCol, u_coreColor, smoothstep(0.52, 0.88, intensity));
            float gain   = (mode == 9) ? 1.25 : (mode == 6 ? 1.55 : 1.95);
            emCol = gradCol * intensity * gain * (0.90 + u_glow * 0.75) + u_coreColor * airSheen * 0.85;
            emA   = clamp(intensity * 1.25, 0.0, 1.0);
        }

        if (emA <= 0.004 && dot(emCol, emCol) <= 0.0001) discard;
        finalColor = vec4(emCol, emA);
    }
}
