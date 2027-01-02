#version 330
#include "maps/toolkit/shaders/nature_wind_impact.glsl"
#include "maps/toolkit/shaders/nature_wind_field.glsl"
#include "maps/toolkit/shaders/seismic_displacement.glsl"

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec4 vertexColor;

uniform mat4 mvp;
uniform mat4 u_currViewProjNoJitter;
uniform mat4 u_prevViewProjNoJitter;
uniform float u_time;
uniform float u_prevTime;
uniform float u_windStrength;
uniform vec3 u_viewPos;
uniform sampler2D u_treeInstanceTex;
uniform float u_treeDrawDistSq;
uniform int u_instanceBaseOffset;
uniform float u_treeGlobalDryness;
uniform float u_treeGlobalScorch;
uniform vec4 u_treeLodFade; // x = lod0Dist, y = lod1Dist, z = fadeHalfWidth, w = activeLod (0, 1)

out vec4 v_currClip;
out vec4 v_prevClip;
out vec2 fragTexCoord;
out float v_lodVis;
out vec3 v_cameraDelta;
out float v_reactive;

vec4 FetchTreeVelTexel(int texelIdx)
{
    return texelFetch(u_treeInstanceTex, ivec2(texelIdx & 511, texelIdx >> 9), 0);
}

void EmitCulledTreeVel(void)
{
    v_currClip = vec4(0.0, 0.0, 0.0, 1.0);
    v_prevClip = vec4(0.0, 0.0, 0.0, 1.0);
    fragTexCoord = vec2(-1.0);
    v_lodVis = 0.0;
    v_cameraDelta = vec3(0.0);
    v_reactive = 0.0;
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
}

vec3 EvalTreeWindAt(vec3 worldBase, vec3 instPos, vec3 lp, float hNorm, float phase,
                    float compliance, bool isFoliage, float dryness, float distSq, float t, vec2 impactBend)
{
    vec3 world = worldBase;
    float stiffScale = 1.0 - 0.50 * dryness;
    vec2 macroBend = NatureVegetationWindBend(instPos, vec2(phase, hNorm), t, u_windStrength, 0.90);
    vec2 totalBend = (macroBend + impactBend) * stiffScale;
    float bendSq = dot(totalBend, totalBend);
    if (bendSq > 1e-8) {
        float trunkSway = hNorm * hNorm * 0.40;
        vec2 swayXZ = totalBend * trunkSway;
        if (distSq < 12100.0) {
            float bendSpeed = sqrt(bendSq);
            float branchPhase = t * 2.1 + phase * 6.283 + lp.x * 0.85 + lp.z * 0.92;
            float gustMag = min(bendSpeed * 0.35, 0.24);
            swayXZ += vec2(sin(branchPhase), cos(branchPhase * 0.87)) * (gustMag * 0.32 * compliance);

            if (isFoliage && compliance > 0.38 && distSq < 3600.0) {
                float tipFlutterMask = clamp((compliance - 0.38) * 1.62, 0.0, 1.0);
                float frondPhase = t * 4.6 + phase * 12.566 + lp.x * 2.4 + lp.z * 2.7;
                swayXZ += vec2(sin(frondPhase), cos(frondPhase * 1.13)) * (gustMag * 0.20 * tipFlutterMask);
            }
        }
        world.xz += swayXZ;
        world.y -= bendSq * 0.06 * hNorm;
    }
    return world;
}

void main()
{
    int base = (gl_InstanceID + u_instanceBaseOffset) * 2;
    vec4 t0 = FetchTreeVelTexel(base);
    vec3 instPos = t0.xyz;

    vec3 toCam = instPos - u_viewPos;
    float distSq = dot(toCam, toCam);
    if (distSq > u_treeDrawDistSq) {
        EmitCulledTreeVel();
        return;
    }

    float lodVis = 1.0;
    float fadeHalf = u_treeLodFade.z;
    if (fadeHalf > 0.01) {
        float lodIdx = u_treeLodFade.w;
        float lod0Lo = max(0.0, u_treeLodFade.x - fadeHalf);
        float lod0Hi = u_treeLodFade.x + fadeHalf;
        float lod1Lo = max(0.0, u_treeLodFade.y - fadeHalf);
        float lod1Hi = u_treeLodFade.y + fadeHalf;

        // Bark uses hard LOD boundaries in TREE_PASS_BARK.
        if (vertexTexCoord.x < 0.0) {
            float camDist = sqrt(max(distSq, 1e-4));
            if (lodIdx < 0.5 ? camDist >= u_treeLodFade.x
                             : (camDist < u_treeLodFade.x || camDist >= u_treeLodFade.y)) {
                EmitCulledTreeVel();
                return;
            }
        } else if (lodIdx < 0.5) {
            if (distSq > lod0Lo * lod0Lo) {
                float camDist = sqrt(max(distSq, 1e-4));
                lodVis = 1.0 - smoothstep(lod0Lo, lod0Hi, camDist);
                if (lodVis <= 0.005) {
                    EmitCulledTreeVel();
                    return;
                }
            }
        } else {
            if (distSq < lod0Hi * lod0Hi || distSq > lod1Lo * lod1Lo) {
                float camDist = sqrt(max(distSq, 1e-4));
                float fadeIn  = smoothstep(lod0Lo, lod0Hi, camDist);
                float fadeOut = 1.0 - smoothstep(lod1Lo, lod1Hi, camDist);
                float vis = min(fadeIn, fadeOut);
                if (vis <= 0.005) {
                    EmitCulledTreeVel();
                    return;
                }
                lodVis = (vis < 0.995) ? -vis : 1.0;
            }
        }
    }

    vec4 t1 = FetchTreeVelTexel(base + 1);
    float rotRad = t0.w;
    float scaleXZ = t1.x;
    float scaleY = t1.y;

    int packedState = int(max(t1.z, 0.0));
    float phase   = float(packedState & 255) * (1.0 / 255.0);
    float instDry = float((packedState >> 8) & 255) * (1.0 / 255.0);
    float instSco = float((packedState >> 16) & 15) * (1.0 / 15.0);
    float dryness = clamp(max(instDry, u_treeGlobalDryness), 0.0, 1.0);
    float scorch  = clamp(max(instSco, u_treeGlobalScorch), 0.0, 1.0);

    bool isFoliage = (vertexTexCoord.x >= 0.0);
    vec2 cleanUV = vertexTexCoord;
    if (isFoliage) {
        float rankBucket = floor(vertexTexCoord.x);
        float shellBucket = floor(vertexTexCoord.y);
        cleanUV = vertexTexCoord - vec2(rankBucket, shellBucket);
        float leafRank = (rankBucket + 0.5) * (1.0 / 64.0);
        float retention = (1.0 - smoothstep(0.18, 0.94, dryness)) * (1.0 - smoothstep(0.35, 0.68, scorch));
        if (leafRank > retention) {
            EmitCulledTreeVel();
            return;
        }
    }

    float c = cos(rotRad);
    float s = sin(rotRad);
    vec3 lp = vec3(vertexPosition.x * scaleXZ, vertexPosition.y * scaleY, vertexPosition.z * scaleXZ);
    // Mirror visible-pass per-instance asymmetric crown flex so motion vectors stay registered.
    float flex = smoothstep(2.0, 9.0, lp.y);
    if (flex > 0.001) {
        float pAng = phase * 6.2831853;
        float cp = cos(pAng);
        float sp = sin(pAng);
        lp.xz *= 1.0 + vec2(cp, -cp) * (flex * 0.14);
        lp.xz += vec2(sp, cp) * (flex * 0.28);
    }
    vec3 worldBase = vec3(
        instPos.x + lp.x * c + lp.z * s,
        instPos.y + lp.y,
        instPos.z - lp.x * s + lp.z * c
    );

    vec2 seismicSlope;
    float seismicY = EvaluateSeismicDisplacement(instPos.xz, seismicSlope);
    if (abs(seismicY) > 1e-5 || dot(seismicSlope, seismicSlope) > 1e-8) {
        worldBase.y += seismicY;
        vec2 clampedSlope = clamp(seismicSlope, vec2(-0.45), vec2(0.45));
        worldBase.xz -= clampedSlope * (lp.y * 0.65);
    }

    float compliance = vertexColor.a;
    if (isFoliage && dryness > 0.05) {
        float tipMask = clamp((compliance - 0.30) * 1.45, 0.0, 1.0);
        worldBase.y -= dryness * 0.14 * tipMask * scaleY;
    }

    vec3 currWorld = worldBase;
    vec3 prevWorld = worldBase;
    if (compliance > 0.001) {
        float hNorm = clamp(lp.y / max(scaleY * 5.2, 1.0), 0.0, 1.0);
        // Impact is frame state, independent of the macro wind evaluation time.
        vec2 impact = distSq < 12100.0 ? NatureDominantWindImpact(worldBase) : vec2(0.0);
        currWorld = EvalTreeWindAt(worldBase, instPos, lp, hNorm, phase, compliance, isFoliage,
                                  dryness, distSq, u_time, impact);
        prevWorld = (u_time == u_prevTime) ? currWorld :
            EvalTreeWindAt(worldBase, instPos, lp, hNorm, phase, compliance, isFoliage,
                           dryness, distSq, u_prevTime, impact);
    }

    v_currClip = u_currViewProjNoJitter * vec4(currWorld, 1.0);
    v_prevClip = u_prevViewProjNoJitter * vec4(prevWorld, 1.0);
    fragTexCoord = cleanUV;
    v_lodVis = lodVis;
    v_cameraDelta = u_viewPos - currWorld;
    v_reactive = clamp(length(currWorld - prevWorld) * 14.0, 0.0, 0.55);

    vec4 clipPos = mvp * vec4(currWorld, 1.0);
    clipPos.z -= 2.5e-5 * clipPos.w;
    gl_Position = clipPos;
}
