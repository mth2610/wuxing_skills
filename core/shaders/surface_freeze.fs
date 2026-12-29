#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"

// ============================================================================
// surface_freeze.fs — Photorealistic 3D Depth-Projected Surface Freezing
// ============================================================================
// Projects directly onto real scene geometry (terrain, stone paving, stairs,
// curbs, rocks, water) via linear scene depth and physically transforms the
// underlying surface instead of pasting an opaque mat on top:
//   1. Exact 3D world-space reconstruction + edge-preserving surface normal
//   2. Real-surface illumination, cast shadows & brick/stone micro-relief
//   3. Crystal-clear chilled wet-ice glaze preserving real surface texture
//   4. Selective hoarfrost nucleating on real seams, crevices, ridges & cracks
//   5. Interlocking faceted ice plates with dielectric Fresnel sky/sun sheen
//   6. Adaptive Snell-refracted parallax internal glass cleavage & air bubbles
//   7. Crisp organic crystalline perimeter (zero blurry airbrush halo)
// ============================================================================

in vec3 v_viewPos;

uniform sampler2D texture0;       // Oriented freeze field (R: tArr, G: thickness, B: tapered macro crack, A: cloudy frost veil)
uniform sampler2D u_iceNoise;     // Tileable ice microstructure (R: Voronoi crack, G: facet ID, B: lacy frost FBM, A: bubbles/sparkle)
uniform sampler2D u_sceneTex;     // Sample-safe full-scene HDR snapshot
uniform sampler2D u_depthTex;     // Full-resolution linear view-axis scene depth (R32F)

uniform vec4 u_boxParams;         // x: halfU, y: halfV, z: crackPad, w: iceThickness
uniform vec4 u_timing;            // x: timer, y: spreadDur, z: snapDur, w: thaw01
uniform vec4 u_opticParams;       // x: frostDensity, y: crackDensity, z: jaggedness, w: refractionStrength
uniform vec4 u_matParams;         // x: roughness, y: specularGain, z: waterMask, w: styleId
uniform vec4 u_envParams;         // x: hasScene, y: sceneResX, z: sceneResY, w: hasDepth
uniform vec4 u_seedParams;        // xy: seed offset (world m), z: fieldScale, w: hasRealMap
uniform vec4 u_volY;              // x: minY, y: maxY, z: centerY, w: boxCenterX
uniform vec3 u_boxOrigin;         // World-space oriented box center (centerX, centerY, centerZ)
uniform vec3 u_axisU;             // World-space horizontal U axis
uniform vec3 u_axisV;             // World-space horizontal V axis
uniform vec3 u_camPos;            // World-space camera eye position
uniform vec3 u_camR;
uniform vec3 u_camU;
uniform vec3 u_camF;
uniform vec3 u_sunDir;            // World-space unit vector toward sun
uniform vec3 u_sunColor;          // Linear sun color
uniform vec3 u_deepIceColor;      // Linear cool mineral slate absorption albedo
uniform vec3 u_glazeTintColor;    // Linear pale ice midtone
uniform vec3 u_rimeFrostColor;    // Linear natural winter hoarfrost white-silver

vec4 sf_sampleField(vec2 localP)
{
    vec2 halfExt = max(u_boxParams.xy, vec2(0.25));
    vec2 uv = localP / (halfExt * 2.0) + 0.5;
    if (uv.x < 0.002 || uv.x > 0.998 || uv.y < 0.002 || uv.y > 0.998) {
        return vec4(1.0, 0.0, 0.0, 0.0);
    }
    return textureLod(texture0, uv, 0.0);
}

// Break up periodicity with the cast-specific veil and two rotated scales.
// The rime follows long crystal axes in the tile, with clear windows between drifts.
void sf_frostPatterns(vec4 plate, vec4 branch, vec4 grain, float veil,
                      out float macroDrift, out float fineCrystals)
{
    macroDrift = clamp(0.42 * plate.b + 0.38 * veil + 0.20 * branch.b, 0.0, 1.0);
    fineCrystals = clamp(0.58 * branch.b + 0.30 * grain.b + 0.12 * plate.a, 0.0, 1.0);
}

float sf_luma(vec3 c)
{
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

void main()
{
    vec2  halfExt    = max(u_boxParams.xy, vec2(0.25));
    float slabMaxH   = max(u_boxParams.w, 0.02);

    float timer      = u_timing.x;
    float spreadDur  = max(u_timing.y, 0.05);
    float snapDur    = max(u_timing.z, 0.04);
    float thaw01     = clamp(u_timing.w, 0.0, 1.0);

    float frostDens  = clamp(u_opticParams.x, 0.0, 1.2);
    float crackDens  = clamp(u_opticParams.y, 0.0, 1.8);
    float jagged     = clamp(u_opticParams.z, 0.0, 1.4);
    float refrStr    = clamp(u_opticParams.w, 0.0, 1.0);

    float baseRough  = clamp(u_matParams.x, 0.03, 0.60);
    float specGain   = clamp(u_matParams.y, 0.20, 2.20);
    float waterMask  = clamp(u_matParams.z, 0.0, 1.0);
    float styleId    = u_matParams.w;

    bool  hasScene   = (u_envParams.x > 0.5);
    vec2  sceneRes   = max(u_envParams.yz, vec2(1.0));
    bool  hasDepth   = (u_envParams.w > 0.5);
    vec2  seedOff    = u_seedParams.xy;
    bool  hasRealMap = (u_seedParams.w > 0.5);

    if (thaw01 >= 0.998) discard;

    // 1. Reconstruct exact 3D world-space scene surface from linear view-axis depth
    vec2 sceneUV = gl_FragCoord.xy / sceneRes;
    vec3 camToFrag = u_camR * v_viewPos.x + u_camU * v_viewPos.y - u_camF * v_viewPos.z;
    vec3 rd = normalize(camToFrag);
    vec3 V  = -rd;

    vec3 surfWorldPos;
    vec3 surfN = vec3(0.0, 1.0, 0.0);
    float depthJump = 0.0;
    bool projectedReal = false;
    vec2 pxStep = 1.4 / sceneRes;

    if (hasDepth) {
        float sceneZ = textureLod(u_depthTex, sceneUV, 0.0).r;
        if (sceneZ > 0.08 && sceneZ < 450.0) {
            float fragViewZ = max(-v_viewPos.z, 1e-4);
            surfWorldPos = u_camPos + camToFrag * (sceneZ / fragViewZ);

            // Multi-tap depth discontinuity check across the entire texture-relief filter footprint
            // so raised curbs / stairs / prop silhouettes NEVER create a 1px dashed white seam!
            float zL = textureLod(u_depthTex, clamp(sceneUV + vec2(-pxStep.x, 0.0), vec2(0.002), vec2(0.998)), 0.0).r;
            float zR = textureLod(u_depthTex, clamp(sceneUV + vec2( pxStep.x, 0.0), vec2(0.002), vec2(0.998)), 0.0).r;
            float zD = textureLod(u_depthTex, clamp(sceneUV + vec2(0.0, -pxStep.y), vec2(0.002), vec2(0.998)), 0.0).r;
            float zU = textureLod(u_depthTex, clamp(sceneUV + vec2(0.0,  pxStep.y), vec2(0.002), vec2(0.998)), 0.0).r;
            float zSpan = max(abs(zR - zL), abs(zU - zD)) / max(sceneZ, 1.0);
            float zStepJump = smoothstep(0.007, 0.022, zSpan);

            // Edge-preserving geometric surface normal
            vec3 dpdx = dFdx(surfWorldPos);
            vec3 dpdy = dFdy(surfWorldPos);
            float maxStep = max(length(dpdx), length(dpdy));
            depthJump = max(zStepJump, smoothstep(0.045, 0.18, maxStep));

            vec3 rawN = cross(dpdx, dpdy);
            float n2  = dot(rawN, rawN);
            if (n2 > 1e-10) {
                vec3 estN = rawN * inversesqrt(n2);
                if (dot(estN, V) < 0.0) estN = -estN;
                surfN = normalize(mix(estN, vec3(0.0, 1.0, 0.0), depthJump));
            }
            projectedReal = true;
        }
    }

    if (!projectedReal) {
        if (hasRealMap && hasDepth) discard;
        if (rd.y >= -0.02) discard;
        float tPlane = (u_volY.z - u_camPos.y) / rd.y;
        if (tPlane <= 0.05 || tPlane > 300.0) discard;
        surfWorldPos = u_camPos + rd * tPlane;
        surfN = vec3(0.0, 1.0, 0.0);
    }

    vec2 wXZ = surfWorldPos.xz;
    vec2 dx = dFdx(wXZ), dyXZ = dFdy(wXZ);
    float footprint = max(max(length(dx), length(dyXZ)), 0.001);

    // 2. Transform reconstructed world point into oriented local freeze coordinates
    vec3 rel = surfWorldPos - u_boxOrigin;
    vec2 pLocal = vec2(dot(rel, u_axisU), dot(rel, u_axisV));
    if (abs(pLocal.x) >= halfExt.x || abs(pLocal.y) >= halfExt.y) discard;

    // Vertical volume & slope acceptance:
    //   - Ground, raised stone courtyards, stairs, low stone steps, water: seamlessly frosted
    //   - Vertical curb faces / pillar plinths: frost creeps naturally up 22 cm
    //   - Tall benches, carts, stall roofs, overhangs, characters: cleanly excluded
    float dy = surfWorldPos.y - u_volY.z;
    if (surfWorldPos.y < u_volY.x || surfWorldPos.y > u_volY.y) discard;
    if (surfN.y < -0.05) discard;

    float upMask    = smoothstep(0.12, 0.62, surfN.y);
    float wallCreep = (1.0 - smoothstep(0.04, 0.24, max(dy, 0.0))) * smoothstep(0.0, 0.28, surfN.y);
    float roofCut   = 1.0 - smoothstep(0.42, 0.72, dy);
    float surfAccept = clamp(max(upMask * roofCut, wallCreep), 0.0, 1.0);
    if (surfAccept <= 0.005) discard;

    vec2 edgeMargin = halfExt - abs(pLocal);
    float boxFade = smoothstep(0.0, max(min(halfExt.x, halfExt.y) * 0.08, 0.12), min(edgeMargin.x, edgeMargin.y));
    if (boxFade <= 0.002) discard;

    // 3. Sample macro propagation field & multi-scale ice microstructure
    vec4 field = sf_sampleField(pLocal);
    if (field.r >= 0.992 || field.g <= 0.003) discard;

    // Earliest possible arrival includes facet, lace and relief offsets below.
    if (field.r > timer / spreadDur + 0.080 * jagged + 0.088) discard;

    vec2 plateUV = wXZ * 0.155 + seedOff + vec2(0.085, -0.061) * (field.a - 0.5);
    vec4 iceMacro = textureGrad(u_iceNoise, plateUV, dx * 0.155, dyXZ * 0.155);
    mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    vec2 twigUV = rot * wXZ * 0.27 - seedOff * 0.63 + vec2(0.21, 0.57);
    vec4 iceMed = textureGrad(u_iceNoise, twigUV, rot * dx * 0.27, rot * dyXZ * 0.27);
    vec4 iceFine = textureGrad(u_iceNoise, wXZ * 0.91 + seedOff * 1.27, dx * 0.91, dyXZ * 0.91);
    float macroDrift, fineCrystals;
    sf_frostPatterns(iceMacro, iceMed, iceFine, field.a, macroDrift, fineCrystals);

    // 4. Extract REAL underlying surface color, cast shadows & brick/stone micro-relief
    vec3 bgOrig = vec3(0.04, 0.05, 0.07);
    float bgLuma = 0.05;
    float bgAvgLuma = 0.05;
    float surfaceEdge = 0.0;
    float surfacePeak = 0.0;
    float surfaceCrevice = 0.0;
    vec2  surfaceMicroSlope = vec2(0.0);

    if (hasScene) {
        bgOrig = min(texture(u_sceneTex, clamp(sceneUV, vec2(0.002), vec2(0.998))).rgb, vec3(2.4));
        vec3 bgL = min(texture(u_sceneTex, clamp(sceneUV + vec2(-pxStep.x, 0.0), vec2(0.002), vec2(0.998))).rgb, vec3(2.4));
        vec3 bgR = min(texture(u_sceneTex, clamp(sceneUV + vec2( pxStep.x, 0.0), vec2(0.002), vec2(0.998))).rgb, vec3(2.4));
        vec3 bgD = min(texture(u_sceneTex, clamp(sceneUV + vec2(0.0, -pxStep.y), vec2(0.002), vec2(0.998))).rgb, vec3(2.4));
        vec3 bgU = min(texture(u_sceneTex, clamp(sceneUV + vec2(0.0,  pxStep.y), vec2(0.002), vec2(0.998))).rgb, vec3(2.4));

        bgLuma = sf_luma(bgOrig);
        float lL = sf_luma(bgL), lR = sf_luma(bgR), lD = sf_luma(bgD), lU = sf_luma(bgU);
        bgAvgLuma = (bgLuma + lL + lR + lD + lU) * 0.20;

        // Suppress depth-discontinuity silhouette spikes so only true surface texture relief drives frost!
        float texTrust = 1.0 - depthJump;
        float normDenom = max(bgAvgLuma + 0.035, 0.045);
        surfaceEdge    = clamp(length(vec2(lR - lL, lU - lD)) / normDenom, 0.0, 1.6) * texTrust;
        surfacePeak    = clamp((bgLuma - bgAvgLuma) / normDenom, 0.0, 1.0) * texTrust;
        surfaceCrevice = clamp((bgAvgLuma - bgLuma) / normDenom, 0.0, 1.0) * texTrust;
        surfaceMicroSlope = clamp(vec2(lL - lR, lD - lU) / normDenom, vec2(-0.85), vec2(0.85)) * texTrust;
    }

    // Couple frost, sky reflection & specular tightly to REAL surface lighting + cast shadows!
    // On night arena (bgAvgLuma ~ 0.03), stays moody & grounded; in sunlit courtyard (~0.35), brightens;
    // inside dappled tree shadows (~0.10), dims seamlessly WITH the shadow!
    float sceneEnvGain = hasScene
        ? clamp(pow(clamp(bgAvgLuma, 0.0, 1.2), 0.48) * 1.15 + 0.12, 0.22, 1.08)
        : 0.72;
    // Detect bright flat calibration background vs real dark/lit terrain
    float brightBgT = hasScene ? smoothstep(0.45, 0.90, bgAvgLuma) : 0.0;

    // 5. Crystallization Front & Organic Crystalline Boundary (NO blurry airbrush stain!)
    float facetSnap   = (iceMacro.g - 0.5) * 0.038 * jagged;
    float laceLead    = (fineCrystals - 0.48) * 0.115 * jagged;
    float reliefGuide = (surfaceEdge * 0.032 + surfaceCrevice * 0.036);
    float tArrEff     = clamp(field.r + facetSnap - laceLead - reliefGuide, 0.0, 0.994);

    float rawAge      = (timer - tArrEff * spreadDur) / snapDur;
    float freeze01    = clamp(rawAge, 0.0, 1.0);
    if (freeze01 <= 0.002) discard;

    float snapCurve   = 1.0 - (1.0 - freeze01) * (1.0 - freeze01);
    float solidAge    = clamp((rawAge - 0.06) * 1.30, 0.0, 1.0);

    // Crisp organic crystalline perimeter:
    //   - Outermost fringe: frost creeps along REAL brick joints & crevices FIRST!
    //   - Glaze sheet: enters along sharp lacy crystal fingers (NO blurry smudge halo!)
    float rawThick    = field.g;
    float crystalWarp = (fineCrystals - 0.48) * 0.34 * jagged
                      + (macroDrift   - 0.48) * 0.22 * jagged
                      + (surfaceCrevice * 0.16 + surfaceEdge * 0.10);
    float shapedT     = rawThick + crystalWarp;

    // Crisp-yet-organic ice sheet coverage (replaces blurry soft outer smudge)
    float glazeMask   = smoothstep(0.19, 0.46, shapedT);
    // Outermost seam-creeping frost halo: ONLY appears on real mortar grooves/crevices & wispy crystal tips
    float seamCreepZone = smoothstep(0.04, 0.24, shapedT) * (1.0 - glazeMask * 0.55);
    float seamCreepMask = seamCreepZone * clamp(surfaceCrevice * 1.35 + surfaceEdge * 0.65 + smoothstep(0.56, 0.86, fineCrystals) * 0.35, 0.0, 1.0);
    float chillMask   = clamp(max(glazeMask, seamCreepMask * 0.85), 0.0, 1.0);
    if (chillMask <= 0.004) discard;

    // Organic perimeter-first thaw dissolution
    float thawKeep = 1.0;
    float thawRimeKeep = 1.0;
    float thawWetSheen = 0.0;
    if (thaw01 > 0.001) {
        float meltResist = rawThick * 0.64 + macroDrift * 0.22 + (1.0 - iceMacro.r) * 0.14;
        float meltCut = thaw01 * 1.16;
        thawKeep     = smoothstep(meltCut - 0.12, meltCut + 0.10, meltResist);
        thawRimeKeep = smoothstep(meltCut - 0.02, meltCut + 0.18, meltResist);
        thawWetSheen = smoothstep(meltCut - 0.24, meltCut + 0.06, meltResist) * (1.0 - thawKeep);
        if (thawKeep + thawWetSheen <= 0.003) discard;
    }

    vec4 iceMicro = textureGrad(u_iceNoise, wXZ * 2.73 - seedOff * 0.41, dx * 2.73, dyXZ * 2.73);
    float thick = clamp(rawThick * snapCurve * thawKeep, 0.0, 1.0);

    // SNOW_ICE has shallow translucent seams under opaque powder. A single
    // refracted tap through the seams replaces the deep-glass slice loop.
    if (styleId > 3.5) {
        float dendrite = smoothstep(0.58, 0.86, max(iceMacro.b, iceMed.b));
        float grain = (iceFine.b - 0.5) * 0.27 + (iceMicro.a - 0.34) * 0.12;
        float drift = macroDrift + grain + 0.14 * dendrite + 0.11 * surfaceCrevice;
        float powder = smoothstep(0.43, 0.62, drift) * clamp(frostDens, 0.0, 1.0) * thawRimeKeep;
        float join = (1.0 - smoothstep(0.01, 0.095, iceMacro.r)) * (0.25 + 0.45 * iceMed.g);
        float split = max(smoothstep(0.075, 0.55, field.b), join);
        float groove = clamp(split * crackDens * solidAge * (1.0 - 0.55 * powder), 0.0, 1.0);
        float facet = smoothstep(0.24, 0.78, 0.56 * iceMacro.g + 0.44 * field.a);
        // Test a broad span of ground before adapting to daylight. A bright
        // flurry over a small patch must not cast a dark imprint on the powder.
        float day = 0.0;
        if (hasScene && bgAvgLuma > 0.16) {
            vec2 span = vec2(0.16 * sceneRes.y / sceneRes.x, 0.0);
            float left = sf_luma(textureLod(u_sceneTex, clamp(sceneUV - span, 0.0, 1.0), 0.0).rgb);
            float right = sf_luma(textureLod(u_sceneTex, clamp(sceneUV + span, 0.0, 1.0), 0.0).rgb);
            day = smoothstep(0.16, 0.45, min(bgAvgLuma, min(left, right)));
        }
        float sun = clamp(dot(surfN, u_sunDir), 0.0, 1.0);
        float depth = clamp(slabMaxH * 9.0 + 0.38 * thick, 0.0, 1.0);
        vec3 frost = mix(u_glazeTintColor, u_rimeFrostColor, 0.55 + 0.45 * dendrite);
        vec3 ice = mix(u_deepIceColor, u_glazeTintColor, 0.28 + 0.66 * facet);
        if (hasScene) {
            vec2 shift = (iceMed.ga - vec2(0.5, 0.35)) * (0.012 * refrStr * depth);
            vec3 ground = textureLod(u_sceneTex, clamp(sceneUV + shift, vec2(0.002), vec2(0.998)), 0.0).rgb;
            ice = mix(ice, min(ground, vec3(1.0)), 0.14 + 0.19 * (1.0 - depth));
        }
        vec3 snow = mix(ice * (0.56 + 0.46 * facet), frost, powder);
        // Diffuse skylight lifts the clear patches beneath the snow in shade.
        snow = mix(snow, frost, 0.34 * (1.0 - day) * thawRimeKeep);
        snow *= (0.82 + 0.35 * sun + grain) * (1.0 - 0.78 * groove);
        // Powder catches light first at the advancing edge. A cool contact
        // shadow keeps thin patches legible on sunlit stone and sand.
        float edge = 1.0 - smoothstep(0.24, 0.55, shapedT);
        float front = 1.0 - smoothstep(0.25, 0.82, freeze01);
        float crest = max(dendrite, max(front, edge) * (0.30 + 0.70 * iceFine.b));
        float glint = smoothstep(0.82, 0.98, iceMicro.a) * (1.0 - baseRough) * specGain;
        // Preserve a blue-white diffuse floor even where the scene is backlit.
        float cap = smoothstep(0.64, 0.96, powder);
        vec3 packedIce = u_deepIceColor * (0.31 + 0.36 * facet);
        float diffuse = clamp(0.72 * bgAvgLuma, 0.36, 0.70);
        vec3 sunlit = mix(packedIce, frost * diffuse, cap) * (1.0 - 0.78 * groove);
        snow = mix(snow, sunlit, day);
        snow += frost * (0.69 * crest * crest + glint) * thawRimeKeep;
        snow = mix(snow, bgOrig * 0.76 + u_glazeTintColor * 0.14, thawWetSheen);
        float coverage = max(chillMask, seamCreepZone * (0.34 + 0.66 * dendrite));
        float alpha = coverage * smoothstep(0.02, 0.18, freeze01) * boxFade * surfAccept
                    * max(thawKeep, thawWetSheen * 0.45);
        finalColor = VFX_ResolveBody(snow, 1.0, min(alpha, 0.98));
        return;
    }

    float slabH = slabMaxH * (0.28 + 0.72 * thick) * (0.35 + 0.65 * solidAge);

    // 6. Snell-Refracted Parallax Internal Glass Cleavage & Trapped Air Bubbles
    vec3 refrRay = refract(rd, surfN, 0.764);
    if (dot(refrRay, refrRay) < 1e-4) refrRay = rd;
    float downY  = max(-refrRay.y, 0.30);
    vec2 stepW   = refrRay.xz / downY;
    vec2 stepL   = vec2(dot(refrRay, u_axisU), dot(refrRay, u_axisV)) / downY;

    float crackReveal = smoothstep(0.08, 0.50, freeze01) * crackDens * smoothstep(0.10, 0.38, rawThick) * glazeMask;
    vec3  parallaxTIR    = vec3(0.0);
    float parallaxShadow = 0.0;
    float parallaxBubble = 0.0;
    float topHairline    = 0.0;
    float crackHalo      = 0.0;

    if (crackReveal > 0.005) {
        // Trace only as many layers as the projected shift can resolve.
        // Explicit gradients keep mip selection stable inside a varying loop.
        vec2 shift = stepW * slabH;
        vec2 fieldUV = pLocal / (halfExt * 2.0) + 0.5;
        vec2 fieldShift = stepL * slabH / (halfExt * 2.0);
        vec2 plateShift = shift * 0.155 + vec2(0.007, -0.005);
        int slices = int(clamp(2.5 + length(shift) / footprint, 3.0, 12.0));
        float invSlices = 1.0 / float(slices);
        float jitter = (iceFine.g - 0.5) * 0.36;

        // Only selected joins catch the light. Keep primary stress fractures dominant.
        float joinLight = smoothstep(0.32, 0.74, iceMed.g * 0.62 + field.a * 0.38);
        float jagTop = 0.76 + 0.48 * iceFine.b;
        float macTop = smoothstep(0.115, 0.62, field.b * jagTop);
        float vorTop = (1.0 - smoothstep(0.0, 0.053, iceMacro.r)) * smoothstep(0.20, 0.60, rawThick);
        float vorSub = (1.0 - smoothstep(0.0, 0.052, iceMed.r)) * smoothstep(0.28, 0.72, rawThick) * 0.42;
        topHairline  = clamp(max(macTop, max(vorTop * (0.10 + 0.55 * joinLight), vorSub)) * crackReveal, 0.0, 1.0);
        crackHalo    = smoothstep(0.08, 0.54, field.b * jagTop) * 0.62 * crackReveal;

        for (int s = 0; s < slices; s++) {
            float z = (float(s) + 0.5 + jitter) * invSlices;
            vec4 fZ = textureLod(texture0, fieldUV + fieldShift * z, 0.0);
            vec4 iZ1 = textureGrad(u_iceNoise, plateUV + plateShift * z, dx * 0.155, dyXZ * 0.155);

            float jagMod   = 0.76 + 0.46 * iZ1.b;
            float macLine  = smoothstep(0.12, 0.63, fZ.b * jagMod);
            float vorLine  = (1.0 - smoothstep(0.0, 0.050 + z * 0.014, iZ1.r)) * smoothstep(0.22, 0.64, fZ.g);
            float sliceCrack = clamp(max(macLine, vorLine * (0.09 + 0.32 * joinLight)), 0.0, 1.0);

            float atten = exp(-z * 1.55) * (1.95 * invSlices);
            vec3 sliceTint = mix(vec3(0.96, 0.99, 1.0), vec3(0.56, 0.72, 0.84), z * (1.45 - 0.45 * z));
            parallaxTIR += sliceTint * (sliceCrack * atten);

            if (z > 0.20) {
                parallaxShadow += sliceCrack * exp(-z * 0.80) * (1.55 * invSlices);
            }
            if (z > 0.14 && z < 0.88) {
                float bub = smoothstep(0.76, 0.96, iZ1.a) * (0.35 + 0.65 * fZ.a);
                parallaxBubble += bub * exp(-z * 1.1) * (1.15 * invSlices);
            }
        }
        parallaxTIR    *= crackReveal;
        parallaxShadow  = clamp(parallaxShadow * crackReveal, 0.0, 0.72);
        parallaxBubble  = clamp(parallaxBubble * smoothstep(0.20, 0.68, thick) * solidAge, 0.0, 0.68);
    }

    // 7. Selective Surface-Nucleated Hoarfrost (Clear Glassy Plates vs Crisp Grout/Crack Frost!)
    //    NO uniform mid-frequency foam & NO blurry cotton blobs! Frost forms with razor-fine
    //    crystalline breakup in:
    //      (a) Real brick mortar grooves, stone crevices & raised micro-edges
    //      (b) Crushed-ice lips of macro stress fractures
    //      (c) Crisp-edged crystalline frost patches (leaving wide clear glassy windows!)
    //      (d) Delicate lacy crystalline needles right at the perimeter & advancing front
    float driftField   = macroDrift;
    float crystalGrain = (fineCrystals - 0.5) * 0.34 + (iceFine.b - 0.5) * 0.24 + (iceMicro.b - 0.5) * 0.14;
    float driftThresh  = mix(0.71, 0.65 - frostDens * 0.12, clamp(rawThick, 0.0, 1.0));
    float macroFrost   = smoothstep(driftThresh, driftThresh + 0.12, driftField + crystalGrain) * glazeMask;

    // Real surface joints/grooves accumulate powdery frost FIRST (key realism cue!)
    float groutFrost   = clamp(surfaceCrevice * 1.15 + surfaceEdge * 0.50 + surfacePeak * 0.22, 0.0, 0.95)
                       * (0.48 + 0.52 * fineCrystals)
                       * clamp(glazeMask + seamCreepZone * 1.25, 0.0, 1.0);

    // Crushed white frost clinging closely to major fracture fissures
    float crackFrost   = crackHalo * (0.48 + 0.52 * iceFine.b) * 0.80;

    // Delicate crisp crystal-lace dusting along the outer edge of the glaze
    float outerLaceBand = smoothstep(0.10, 0.26, shapedT) * (1.0 - smoothstep(0.32, 0.54, shapedT));
    float needles = smoothstep(0.58, 0.89, max(iceMacro.b, iceMed.b));
    float borderLace = outerLaceBand * (0.135 + 1.1 * needles);
    float frontDist = (freeze01 - 0.23) / 0.21;
    float activeFront = exp(-frontDist * frontDist);
    float frontFrost = activeFront * (0.30 + 0.70 * needles);

    float rimeScale = frostDens;
    float rimeCap   = 0.78;
    if (styleId > 0.5 && styleId < 1.5) {
        // BLACK ICE: ultra-clear mirror glaze, almost zero drift frost, crisp cracks
        rimeScale *= 0.22; rimeCap = 0.40;
        macroFrost *= 0.16;
    } else if (styleId > 1.5 && styleId < 2.5) {
        // HOARFROST RIME: heavy crystalline winter rime clinging to stone relief & sharp frosty drifts
        // capped at 0.78 so real bricks & grass blades still breathe cleanly through the frost!
        rimeScale = clamp(frostDens * 1.28 + 0.22, 0.0, 1.32); rimeCap = 0.78;
        macroFrost = smoothstep(driftThresh - 0.09, driftThresh + 0.085, driftField + crystalGrain) * glazeMask;
    } else if (styleId > 2.5) {
        // PERMAFROST CRUST: dense frosted glacier shelves
        rimeScale = clamp(frostDens * 1.15 + 0.16, 0.0, 1.22); rimeCap = 0.82;
        macroFrost = smoothstep(driftThresh - 0.08, driftThresh + 0.06, driftField + crystalGrain) * glazeMask;
    }

    float rimeMask = clamp((macroFrost * 0.72 + needles * 0.27 * glazeMask + groutFrost * 0.74 + crackFrost + borderLace + frontFrost)
                           * rimeScale * thawRimeKeep, 0.0, rimeCap);
    // Keep razor fracture hairlines crisp and un-buried by frost
    rimeMask *= (1.0 - topHairline * 0.75);

    // 8. Surface-Coupled Ice Normal (Real Brick/Stone Relief + Interlocking Ice Plate Facets + Frost Grain)
    float microFade = 1.0 - smoothstep(0.02, 0.10, footprint);
    vec2 gRipple = (iceFine.ba - vec2(0.54, 0.36)) * (0.042 * glazeMask);
    vec3 realBumpW = (u_camR * surfaceMicroSlope.x + u_camU * surfaceMicroSlope.y)
                   * (0.18 * chillMask * (1.0 - thick * 0.35));

    // Distinct interlocking crystal-plate tilts (gives authentic subtle planar ice sheen!)
    vec2 plateFacet = vec2(iceMacro.g - 0.5, iceMed.g - 0.5) * (0.25 * glazeMask * (1.0 - rimeMask * 0.82));
    vec2 frostGrain = vec2(iceMicro.b - 0.5, iceMicro.a - 0.5) * (0.16 * rimeMask * microFade);

    vec3 N = normalize(surfN + realBumpW + vec3(gRipple.x + plateFacet.x + frostGrain.x,
                                                0.0,
                                                gRipple.y + plateFacet.y + frostGrain.y));

    // 9. Physically Based Dielectric Glaze Lighting (Tightly Harmonized with Real Shadows & Sky!)
    vec3 L = normalize(u_sunDir);
    vec3 H = normalize(L + V);
    float ndotv = clamp(dot(N, V), 0.02, 1.0);
    float ndotl = max(dot(N, L), 0.0);
    float wrapL = clamp(dot(N, L) * 0.55 + 0.45, 0.0, 1.0);
    float ndoth = max(dot(N, H), 0.0);

    float f0 = mix(0.036, 0.068, 1.0 - baseRough);
    float fresnel = f0 + (1.0 - f0) * pow(1.0 - ndotv, 3.6);

    // Cool overcast/clear sky dome reflection (subtle silver-blue, NOT neon cyan!)
    vec3 R = reflect(rd, N);
    float skyElev = clamp(R.y * 1.15 + 0.20, 0.0, 1.0);
    float plateGlint = 0.56 + 0.88 * iceMacro.g;
    vec3 skyZenith  = vec3(0.24, 0.31, 0.40) * sceneEnvGain * plateGlint;
    vec3 skyHorizon = vec3(0.64, 0.72, 0.80) * sceneEnvGain * plateGlint;
    vec3 skyRefl    = mix(skyHorizon, skyZenith, skyElev);

    // Crisp wet-ice specular highlight (suppressed inside cast shadows via sceneEnvGain!)
    float rough = clamp(mix(baseRough, 0.82, rimeMask) - thawWetSheen * 0.04, 0.03, 0.88);
    float shininess = mix(260.0, 14.0, rough * rough);
    float specTight = pow(ndoth, shininess) * mix(1.85, 0.06, rough) * specGain * sceneEnvGain;
    float specBroad = pow(ndoth, 20.0) * mix(0.24, 0.03, rimeMask) * specGain * sceneEnvGain;
    vec3 specCol    = u_sunColor * min(specTight + specBroad, 1.25);

    // 10. Transform the ACTUAL Surface Underneath into Crystal-Clear Chilled Ice!
    // Physically thin surface ice (2..6 cm) has minimal red extinction on real stone/brick/grass
    // so warm bricks & green grass stay recognizable as FROZEN BRICK/GRASS — NOT dark navy soot!
    // On pure white calibration plates (brightBgT -> 1), optical depth deepens into crisp glacier slate.
    vec3 absorbCoeff = mix(vec3(0.56, 0.28, 0.15), vec3(1.85, 1.02, 0.65), brightBgT);
    float optDepth = (0.16 + 0.78 * thick + waterMask * 0.28) / max(ndotv, 0.40);
    if (styleId > 0.5 && styleId < 1.5) optDepth *= 1.38;
    vec3 beer = exp(-absorbCoeff * optDepth * 0.74);

    vec3 glazeBody;
    if (hasScene) {
        // Subtle Snell refraction of the REAL ground texture beneath the clear ice slab
        vec2 refractUV = vec2(dot(N - surfN, u_camR), dot(N - surfN, u_camU))
                       * (0.014 * refrStr * glazeMask * (0.25 + 0.75 * thick) * (1.0 - rimeMask * 0.88));
        vec2 uvG = clamp(sceneUV + refractUV, vec2(0.002), vec2(0.998));
        vec3 bgRefr = textureLod(u_sceneTex, uvG, 0.0).rgb;
        bgRefr = min(bgRefr, vec3(2.4));

        // Step A: Gently chill the REAL surface while keeping brick/grass/wood identity intact!
        float refrLuma = sf_luma(bgRefr);
        vec3 coolNeutral = vec3(refrLuma) * vec3(0.88, 0.95, 1.03);
        float chillDesat = clamp(glazeMask * 0.28 + seamCreepMask * 0.14, 0.0, 0.42);
        vec3 chilledBg = mix(bgRefr, coolNeutral, chillDesat);

        // Step B: Natural wet-ice sheen darkening (restrained on lit terrain, deeper on white plate)
        float wetDarken = mix(1.0, mix(0.88, 0.66, brightBgT) + 0.07 * field.a, glazeMask * (0.35 + 0.65 * thick));
        vec3 transmitted = chilledBg * mix(vec3(1.0), beer, glazeMask * (0.38 + 0.62 * thick)) * wetDarken;

        // Step C: Subtle translucent icy milkiness ONLY in thick cloudy air-pocket cores
        float plateTone = 0.52 + 0.92 * iceMacro.g;
        vec3 volumeTint = mix(u_deepIceColor * 0.88, u_glazeTintColor, 0.20 + 0.42 * field.a) * plateTone;
        vec3 volumeLit  = volumeTint * (vec3(0.32, 0.38, 0.44) + u_sunColor * (0.54 * wrapL + 0.26 * ndotl)) * sceneEnvGain;

        float scatterAmt = clamp(glazeMask * thick * (0.19 + 0.24 * field.a), 0.0, 0.36);
        if (styleId > 0.5 && styleId < 1.5) scatterAmt *= 0.40; // Black ice stays crystal clear
        if (styleId > 2.5) scatterAmt = clamp(scatterAmt + 0.22 * glazeMask, 0.0, 0.58); // Permafrost denser
        glazeBody = mix(transmitted, volumeLit, scatterAmt);
    } else {
        vec3 volumeTint = mix(u_deepIceColor * 0.78, u_glazeTintColor, 0.45 + 0.35 * field.a);
        glazeBody = volumeTint * (vec3(0.28, 0.34, 0.40) + u_sunColor * (0.56 * wrapL)) * beer;
    }

    // Dark channels under raised, sky-facing facets reveal the thickness of the sheet.
    float core = smoothstep(0.16, 0.56, rawThick) * glazeMask;
    float facet = smoothstep(0.20, 0.84, iceMacro.g * 0.42 + field.a * 0.42 + iceMed.b * 0.16);
    float clearChannel = (1.0 - facet) * (1.0 - rimeMask);
    float skyLight = max(sceneEnvGain, 0.64);
    float blackIce = float(styleId > 0.5 && styleId < 1.5);
    glazeBody *= mix(vec3(1.0), vec3(0.35, 0.66, 0.86), core);
    glazeBody *= 1.0 - core * (0.63 * clearChannel + 0.16 * blackIce);
    glazeBody += core * facet * vec3(0.044, 0.120, 0.158) * (1.0 - blackIce * 0.80);
    glazeBody *= (1.0 - parallaxShadow * 0.76);

    // 11. Composite Parallax Cleavage Ribbons, Trapped Bubbles, Fresnel Sky & Specular
    float lightCatch = (0.54 + 0.70 * ndotl + 0.30 * fresnel) * skyLight;
    vec3 iceCol = glazeBody;
    iceCol += parallaxTIR * lightCatch * (1.22 + 0.25 * (1.0 - rimeMask));
    iceCol += u_rimeFrostColor * (parallaxBubble * 0.68 * lightCatch * (1.0 - rimeMask * 0.74));

    // Crisp silver-white top fracture hairline
    vec3 hairlineCol = mix(u_glazeTintColor * 1.15, u_rimeFrostColor, 0.90) * ((0.91 + 0.85 * ndotl) * skyLight);
    iceCol = mix(iceCol, hairlineCol, clamp(topHairline * 0.88, 0.0, 0.92));

    // Glassy dielectric Fresnel sky reflection & crisp sun specular (the true visual hallmark of ice!)
    float reflWeight = clamp(fresnel * (1.0 - rimeMask * 0.82) * (0.14 * seamCreepMask + 0.74 * glazeMask), 0.0, 0.66);
    iceCol = mix(iceCol, skyRefl * 1.08, reflWeight);
    iceCol += specCol * (0.20 * seamCreepMask + 0.85 * glazeMask) * (1.0 - rimeMask * 0.65);

    // 12. Surface-Harmonized Crystalline Hoarfrost Overlay (Preserves Exact Real Shadows & Light!)
    float frostRelief = clamp(iceFine.b * 0.40 + fineCrystals * 0.42 + iceMicro.b * 0.18, 0.0, 1.0);
    float grainShadow = 0.64 + 0.58 * pow(frostRelief, 1.15);
    vec3 rimeCoolShadow = mix(u_deepIceColor * 0.88, u_glazeTintColor, 0.66);
    vec3 rimeLit = mix(rimeCoolShadow, u_rimeFrostColor * 1.24, smoothstep(0.14, 0.80, frostRelief * (0.58 + 0.42 * ndotl)))
                 * ((0.62 + 0.74 * ndotl + 0.16 * wrapL) * grainShadow * skyLight * mix(vec3(1.0), u_sunColor, 0.25));
    float frostMicroShadow = 1.0 - smoothstep(0.12, 0.44, rimeMask) * (1.0 - rimeMask) * 0.18;
    iceCol *= frostMicroShadow;
    iceCol = mix(iceCol, rimeLit, rimeMask);

    // Delicate winter micro-crystal sparkle (scales with real sunlight, vanishes in shadow)
    float spark = smoothstep(0.920, 0.995, iceMicro.a) * smoothstep(0.70, 0.94, ndoth) * microFade * sceneEnvGain;
    iceCol += u_sunColor * spark * (0.65 * specGain) * (0.35 + 0.65 * rimeMask);

    // Crisp transient frost-crystal glint right along the advancing freezing wave
    float rim = outerLaceBand * (0.10 + 0.85 * needles) * thawRimeKeep;
    float daylight = smoothstep(0.080, 0.34, bgAvgLuma);
    float fresh = activeFront * (mix(0.48, 0.13, daylight) + 0.82 * needles);
    iceCol += u_rimeFrostColor * (rim * (0.94 - blackIce * 0.55) + fresh) * skyLight;

    // Strong backlighting reveals the absorbing layer below the frosted surface.
    // Leave the tips and glancing fracture highlights exposed to direct light.
    float exposed = smoothstep(0.55, 0.98, max(needles, topHairline));
    iceCol *= mix(vec3(1.0), vec3(0.44, 0.54, 0.65), daylight * (1.0 - 0.82 * exposed));

    if (thawWetSheen > 0.005) {
        vec3 wetCol = mix(glazeBody * 0.88, skyRefl * 0.78 + specCol * 0.70, 0.48 + 0.40 * fresnel);
        iceCol = mix(iceCol, wetCol, thawWetSheen * 0.62);
    }

    // 13. Seamless Zero-Cutout Surface Blend
    float lifeFade = smoothstep(0.02, 0.20, freeze01)
                   * max(thawKeep, thawWetSheen * 0.45)
                   * boxFade
                   * surfAccept;

    float effectPresence = clamp(max(glazeMask, max(seamCreepMask, max(rimeMask * 1.18, topHairline * 0.95))), 0.0, 1.0);
    float finalAlpha = clamp(lifeFade * effectPresence, 0.0, 0.98);
    if (finalAlpha <= 0.004) discard;

    finalColor = VFX_ResolveBody(iceCol, 1.0, finalAlpha);
}
