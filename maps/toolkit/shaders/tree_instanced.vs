#version 330
#include "maps/toolkit/shaders/nature_wind_impact.glsl"
#include "maps/toolkit/shaders/nature_wind_field.glsl"
#include "maps/toolkit/shaders/seismic_displacement.glsl"

in vec3 vertexPosition;
in vec2 vertexTexCoord; // .x < 0.0 => bark (negative style band, scaled arc length); .x >= 0.0 => packed (rankBucket + u, shellBucket + v)
in vec3 vertexNormal;
in vec4 vertexColor;    // rgb = vertex botanical albedo, a = wind compliance (0=root, 1=outer tip)

uniform mat4 mvp;
uniform mat4 u_lightVP;
uniform mat4 u_staticLightVP;
uniform float u_time;
uniform float u_windStrength;
uniform vec3 u_viewPos;
uniform sampler2D u_treeInstanceTex;
uniform float u_treeDrawDistSq;
uniform int u_instanceBaseOffset;
uniform float u_treeGlobalDryness;
uniform float u_treeGlobalScorch;
uniform vec4 u_treeLodFade;  // x = lod0Dist, y = lod1Dist, z = fadeHalfWidth, w = activeLod (0, 1, 2, 3)
uniform vec4 u_treeLod3Fade; // x = lod2Dist, y = lod2FadeHalf, z = drawFadeStart, w = drawDist

out vec3 fragPosition;
out vec3 fragNormal;
out vec4 fragColor;    // rgb = vertex color * instance tint, a = canopy mask (0=bark, 1=foliage)
out vec2 fragTexCoord; // Clean atlas UV for foliage, style band and scaled arc length for bark
out float v_localY;
out float v_lodVis;    // [0..1] for even LODs (0, 2); negative [-1..0) for odd LOD1 (complementary Bayer)
out float v_instPhase;
out vec4 v_treeState;  // x = dryness, y = scorch, z = canopyShell [0..1], w = leafRank [0..1]
out vec4 v_lightSpace;
out vec4 v_staticLightSpace;

vec4 FetchTreeTexel(int texelIdx)
{
    return texelFetch(u_treeInstanceTex, ivec2(texelIdx & 511, texelIdx >> 9), 0);
}

void EmitCulledVertex(vec4 treeState)
{
    fragPosition = vec3(0.0);
    fragNormal = vec3(0.0, 1.0, 0.0);
    fragColor = vec4(0.0);
    fragTexCoord = vec2(0.0);
    v_localY = 0.0;
    v_lodVis = 0.0;
    v_instPhase = 0.0;
    v_treeState = treeState;
    v_lightSpace = vec4(0.0, 0.0, 0.0, -1.0);
    v_staticLightSpace = vec4(0.0, 0.0, 0.0, -1.0);
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
}

void main()
{
    int base = (gl_InstanceID + u_instanceBaseOffset) * 2;
    vec4 t0 = FetchTreeTexel(base);
    vec3 instPos = t0.xyz;

    vec3 toCam = instPos - u_viewPos;
    float distSq = dot(toCam, toCam);
    if (distSq > u_treeDrawDistSq) {
        EmitCulledVertex(vec4(0.0));
        return;
    }

    // Smooth complementary IGN screen-door LOD cross-fade across 4 LODs (0=pos, 1=neg, 2=pos, 3=neg).
    // Solid opaque bark snaps cleanly at the midpoint so zero Z-fighting occurs and FS has zero discard.
    float lodVis = 1.0;
    float fadeHalf = u_treeLodFade.z;
    if (fadeHalf > 0.01) {
        float lodIdx = u_treeLodFade.w;
#ifdef TREE_PASS_BARK
        float camDist = sqrt(max(distSq, 1e-4));
        float lod0Dist = u_treeLodFade.x;
        float lod1Dist = u_treeLodFade.y;
        float lod2Dist = u_treeLod3Fade.x;
        bool hasLod3 = (lod2Dist > 1.0);
        if (lodIdx < 0.5) {
            if (camDist >= lod0Dist) { EmitCulledVertex(vec4(0.0)); return; }
        } else if (lodIdx < 1.5) {
            if (camDist < lod0Dist || camDist >= lod1Dist) { EmitCulledVertex(vec4(0.0)); return; }
        } else if (lodIdx < 2.5) {
            if (camDist < lod1Dist || (hasLod3 && camDist >= lod2Dist)) { EmitCulledVertex(vec4(0.0)); return; }
        } else {
            if (hasLod3 && camDist < lod2Dist) { EmitCulledVertex(vec4(0.0)); return; }
        }
#else
        float lod0Lo = max(0.0, u_treeLodFade.x - fadeHalf);
        float lod0Hi = u_treeLodFade.x + fadeHalf;
        float lod1Lo = max(0.0, u_treeLodFade.y - fadeHalf);
        float lod1Hi = u_treeLodFade.y + fadeHalf;
        float lod2Dist = u_treeLod3Fade.x;
        float lod2Half = max(u_treeLod3Fade.y, 1.0);
        float lod2Lo = max(0.0, lod2Dist - lod2Half);
        float lod2Hi = lod2Dist + lod2Half;

        if (lodIdx < 0.5) {
            if (distSq > lod0Lo * lod0Lo) {
                float camDist = sqrt(max(distSq, 1e-4));
                lodVis = 1.0 - smoothstep(lod0Lo, lod0Hi, camDist);
                if (lodVis <= 0.005) {
                    EmitCulledVertex(vec4(0.0));
                    return;
                }
            }
        } else if (lodIdx < 1.5) {
            if (distSq < lod0Hi * lod0Hi || distSq > lod1Lo * lod1Lo) {
                float camDist = sqrt(max(distSq, 1e-4));
                float fadeIn  = smoothstep(lod0Lo, lod0Hi, camDist);
                float fadeOut = 1.0 - smoothstep(lod1Lo, lod1Hi, camDist);
                float vis = min(fadeIn, fadeOut);
                if (vis <= 0.005) {
                    EmitCulledVertex(vec4(0.0));
                    return;
                }
                lodVis = (vis < 0.995) ? -vis : 1.0;
            }
        } else if (lodIdx < 2.5) {
            bool hasLod3 = (lod2Dist > 1.0);
            if (distSq < lod1Hi * lod1Hi || (hasLod3 && distSq > lod2Lo * lod2Lo)) {
                float camDist = sqrt(max(distSq, 1e-4));
                float fadeIn  = smoothstep(lod1Lo, lod1Hi, camDist);
                float fadeOut = hasLod3 ? (1.0 - smoothstep(lod2Lo, lod2Hi, camDist)) : 1.0;
                lodVis = min(fadeIn, fadeOut);
                if (lodVis <= 0.005) {
                    EmitCulledVertex(vec4(0.0));
                    return;
                }
            }
        } else {
            // Distant LOD3 impostor: cross-fades in from LOD2 (complementary negative sign)
            // and dissolves smoothly into the DEM mountain canopy carpet near drawDist.
            float camDist = sqrt(max(distSq, 1e-4));
            float fadeIn = (lod2Dist > 1.0) ? smoothstep(lod2Lo, lod2Hi, camDist) : 1.0;
            float drawStart = u_treeLod3Fade.z;
            float drawEnd = max(u_treeLod3Fade.w, drawStart + 1.0);
            float fadeOut = (drawStart > 1.0) ? (1.0 - smoothstep(drawStart, drawEnd, camDist)) : 1.0;
            float vis = min(fadeIn, fadeOut);
            if (vis <= 0.005) {
                EmitCulledVertex(vec4(0.0));
                return;
            }
            lodVis = (vis < 0.995) ? -vis : 1.0;
        }
#endif
    }

    vec4 t1 = FetchTreeTexel(base + 1);
    float rotRad = t0.w;
    float scaleXZ = t1.x;
    float scaleY = t1.y;

    // Atlas stores an exact integer in float32. Do not add 0.5 (rounding at 2^23).
    int packedState = int(max(t1.z, 0.0));
    float phase   = float(packedState & 255) * (1.0 / 255.0);
    float instDry = float((packedState >> 8) & 255) * (1.0 / 255.0);
    float instSco = float((packedState >> 16) & 15) * (1.0 / 15.0);
    float dryness = clamp(max(instDry, u_treeGlobalDryness), 0.0, 1.0);
    float scorch  = clamp(max(instSco, u_treeGlobalScorch), 0.0, 1.0);

    bool isFoliage = (vertexTexCoord.x >= 0.0);
#ifdef TREE_PASS_BARK
    isFoliage = false;
#endif
    float foliageMask = isFoliage ? 1.0 : 0.0;
    float leafRank = 0.5;
    float canopyShell = 0.5;
    vec2 cleanUV = vertexTexCoord;

    if (isFoliage) {
        float rankBucket = floor(vertexTexCoord.x);
        float shellBucket = floor(vertexTexCoord.y);
        canopyShell = (shellBucket + 0.5) * (1.0 / 64.0);
        cleanUV = vertexTexCoord - vec2(rankBucket, shellBucket);
        leafRank = (rankBucket + 0.5) * (1.0 / 64.0);

        // Zero-overdraw progressive vertex-shader leaf shedding as tree dries or scorches
        float retention = (1.0 - smoothstep(0.18, 0.94, dryness)) * (1.0 - smoothstep(0.35, 0.68, scorch));
        if (leafRank > retention) {
            EmitCulledVertex(vec4(dryness, scorch, canopyShell, leafRank));
            return;
        }
    }

    float c = cos(rotRad);
    float s = sin(rotRad);
    vec3 lp = vec3(vertexPosition.x * scaleXZ, vertexPosition.y * scaleY, vertexPosition.z * scaleXZ);
    // Per-instance height-dependent crown flex & elliptical spread (Dai_Ngan-style anti-clone silhouette).
    float flex = smoothstep(2.0, 9.0, lp.y);
    if (flex > 0.001) {
        float pAng = phase * 6.2831853;
        float cp = cos(pAng);
        float sp = sin(pAng);
        lp.xz *= 1.0 + vec2(cp, -cp) * (flex * 0.14);
        lp.xz += vec2(sp, cp) * (flex * 0.28);
    }
    vec3 world = vec3(
        instPos.x + lp.x * c + lp.z * s,
        instPos.y + lp.y,
        instPos.z - lp.x * s + lp.z * c
    );

#ifndef TREE_PASS_CARD
    // P4.2: Ground-wave seismic lift & trunk tilt
    vec2 seismicSlope;
    float seismicY = EvaluateSeismicDisplacement(instPos.xz, seismicSlope);
    if (abs(seismicY) > 1e-5 || dot(seismicSlope, seismicSlope) > 1e-8) {
        world.y += seismicY;
        vec2 clampedSlope = clamp(seismicSlope, vec2(-0.45), vec2(0.45));
        world.xz -= clampedSlope * (lp.y * 0.65);
    }
#endif

    // Exact inverse-transpose scale for non-uniform scaleXZ != scaleY (preserves snow N.y & lighting)
    vec3 sn = vec3(vertexNormal.x * scaleY, vertexNormal.y * scaleXZ, vertexNormal.z * scaleY);
    vec3 wn = vec3(
        sn.x * c + sn.z * s,
        sn.y,
        -sn.x * s + sn.z * c
    );

    // Subtle turgor-loss droop on surviving dry foliage tips
    float compliance = vertexColor.a;
    if (isFoliage && dryness > 0.05) {
        float tipMask = clamp((compliance - 0.30) * 1.45, 0.0, 1.0);
        world.y -= dryness * 0.14 * tipMask * scaleY;
    }

    // 3-stage phase-coupled wind sway driven by live Wind_GetMacro + local impacts
    if (compliance > 0.001) {
        float hNorm = clamp(lp.y / max(scaleY * 5.2, 1.0), 0.0, 1.0);
        float stiffScale = 1.0 - 0.50 * dryness;
        vec2 macroBend = NatureVegetationWindBend(instPos, vec2(phase, hNorm), u_time, u_windStrength, 0.90);
#ifdef TREE_PASS_CARD
        vec2 totalBend = macroBend * stiffScale;
#else
        vec2 impactBend = (distSq < 12100.0) ? NatureDominantWindImpact(world) : vec2(0.0);
        vec2 totalBend = (macroBend + impactBend) * stiffScale;
#endif
        float bendSq = dot(totalBend, totalBend);
        if (bendSq > 1e-8) {
            float trunkSway = hNorm * hNorm * 0.40;
            vec2 swayXZ = totalBend * trunkSway;
#ifndef TREE_PASS_CARD
            // Beyond 65m (4225m^2) 3cm branch-gust flutter is <0.3px; keep smooth macro trunkSway only.
            if (distSq < 4225.0) {
                float bendSpeed = sqrt(bendSq);
                float branchPhase = u_time * 2.1 + phase * 6.283 + lp.x * 0.85 + lp.z * 0.92;
                float gustMag = min(bendSpeed * 0.35, 0.24);
                swayXZ += vec2(sin(branchPhase), cos(branchPhase * 0.87)) * (gustMag * 0.32 * compliance);

                if (isFoliage && compliance > 0.38 && distSq < 3600.0) {
                    float tipFlutterMask = clamp((compliance - 0.38) * 1.62, 0.0, 1.0);
                    float frondPhase = u_time * 4.6 + phase * 12.566 + lp.x * 2.4 + lp.z * 2.7;
                    swayXZ += vec2(sin(frondPhase), cos(frondPhase * 1.13)) * (gustMag * 0.20 * tipFlutterMask);
                }
            }
#endif
            world.xz += swayXZ;
            world.y -= bendSq * 0.06 * hNorm;
        }
    }

    vec3 colRGB = vertexColor.rgb;
    if (isFoliage) {
        // All RGB24 values are exactly representable; adding 0.5 corrupts high odd codes.
        int packedRGB = int(max(t1.w, 0.0));
        vec3 tint = vec3(
            float((packedRGB >> 16) & 255),
            float((packedRGB >> 8) & 255),
            float(packedRGB & 255)
        ) * (1.0 / 255.0);
        colRGB *= tint;
    } else {
        // Shift bark V per tree to prevent repeating ring bands across neighboring trunks.
        cleanUV.y += phase * 3.7;
        if (cleanUV.x < -57.0) {
            // Valley wood occupies [-64,-58]. The phase byte is stable across
            // LODs and visibility compaction. Keep the tint after relief fades.
            int style = 1 + (packedState & 255) % 5;
            cleanUV.x += float(56 - 8 * style);
            if (style == 2) colRGB *= vec3(1.16, 0.94, 0.86);
            if (style == 3) colRGB *= vec3(1.38, 1.32, 1.13);
            if (style == 4) colRGB *= vec3(1.44, 1.58, 1.61);
            if (style == 5) colRGB *= vec3(0.91, 1.07, 0.88);
        }
    }

    fragPosition = world;
    fragNormal = wn * inversesqrt(max(dot(wn, wn), 1e-8));
    fragColor = vec4(colRGB, foliageMask);
    fragTexCoord = cleanUV;
    v_localY = lp.y;
    v_lodVis = lodVis;
    v_instPhase = phase;
    v_treeState = vec4(dryness, scorch, canopyShell, leafRank);

#ifdef TREE_PASS_CARD
    v_lightSpace = vec4(0.0, 0.0, 0.0, -1.0);
    v_staticLightSpace = vec4(0.0, 0.0, 0.0, -1.0);
#else
    if (distSq <= 4624.0) { // 68m shadow receiver cutoff
        vec4 world4 = vec4(world, 1.0);
        v_lightSpace = u_lightVP * world4;
        v_staticLightSpace = u_staticLightVP * world4;
    } else {
        v_lightSpace = vec4(0.0, 0.0, 0.0, -1.0);
        v_staticLightSpace = vec4(0.0, 0.0, 0.0, -1.0);
    }
#endif

    gl_Position = mvp * vec4(world, 1.0);
}
