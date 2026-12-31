#version 330
#include "maps/toolkit/shaders/nature_wind_impact.glsl"
#include "maps/toolkit/shaders/nature_wind_field.glsl"
#include "maps/toolkit/shaders/seismic_displacement.glsl"

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec4 vertexColor;

uniform mat4 mvp;
uniform float u_time;
uniform float u_windStrength;
uniform sampler2D u_treeInstanceTex;
uniform int u_instanceBaseOffset;
uniform float u_treeGlobalDryness;
uniform float u_treeGlobalScorch;

out vec2 fragTexCoord;

vec4 FetchTreeTexel(int texelIdx)
{
    return texelFetch(u_treeInstanceTex, ivec2(texelIdx & 511, texelIdx >> 9), 0);
}

void main()
{
    int base = (gl_InstanceID + u_instanceBaseOffset) * 2;
    vec4 t0 = FetchTreeTexel(base);
    vec4 t1 = FetchTreeTexel(base + 1);

    vec3 instPos = t0.xyz;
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
    vec2 cleanUV = vertexTexCoord;
    if (isFoliage) {
        float rankBucket = floor(vertexTexCoord.x);
        float shellBucket = floor(vertexTexCoord.y);
        float leafRank = (rankBucket + 0.5) * (1.0 / 64.0);
        cleanUV = vertexTexCoord - vec2(rankBucket, shellBucket);

        // Mirror visible-pass defoliation so dry trees cast crisp bare-branch shadows
        float retention = (1.0 - smoothstep(0.18, 0.94, dryness)) * (1.0 - smoothstep(0.35, 0.68, scorch));
        if (leafRank > retention) {
            fragTexCoord = vec2(0.0);
            gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
            return;
        }
    }

    float c = cos(rotRad);
    float s = sin(rotRad);
    vec3 lp = vec3(vertexPosition.x * scaleXZ, vertexPosition.y * scaleY, vertexPosition.z * scaleXZ);
    // Mirror visible-pass per-instance asymmetric crown flex so shadows stay registered.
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

    vec2 seismicSlope;
    float seismicY = EvaluateSeismicDisplacement(instPos.xz, seismicSlope);
    if (abs(seismicY) > 1e-5 || dot(seismicSlope, seismicSlope) > 1e-8) {
        world.y += seismicY;
        vec2 clampedSlope = clamp(seismicSlope, vec2(-0.45), vec2(0.45));
        world.xz -= clampedSlope * (lp.y * 0.65);
    }

    float compliance = vertexColor.a;
    bool individualBlade = isFoliage && (cleanUV.x >= 0.75 || cleanUV.y >= 0.5);
    if (isFoliage && dryness > 0.05) {
        float tipMask = clamp((compliance - 0.30) * 1.45, 0.0, 1.0);
        world.y -= dryness * 0.14 * tipMask * scaleY;
    }

    if (compliance > 0.001) {
        float hNorm = clamp(lp.y / max(scaleY * 5.2, 1.0), 0.0, 1.0);
        float stiffScale = 1.0 - 0.50 * dryness;
        vec2 macroBend = NatureVegetationWindBend(instPos, vec2(phase, hNorm), u_time, u_windStrength, 0.90);
        vec2 impactBend = NatureDominantWindImpact(world);
        vec2 totalBend = (macroBend + impactBend) * stiffScale;
        float bendSq = dot(totalBend, totalBend);
        if (bendSq > 1e-8) {
            float trunkSway = hNorm * hNorm * 0.40;
            vec2 sway = totalBend * trunkSway;
            if (individualBlade) {
                // Follow the caster leaf through the same branch sway and tip flutter as the lit pass.
                float branchPhase = u_time * 2.1 + phase * 6.283 + lp.x * 0.85 + lp.z * 0.92;
                float gustMag = min(sqrt(bendSq) * 0.35, 0.24);
                sway += vec2(sin(branchPhase), cos(branchPhase * 0.87)) * (gustMag * 0.32 * compliance);
                if (compliance > 0.38) {
                    float tipFlutterMask = clamp((compliance - 0.38) * 1.62, 0.0, 1.0);
                    float frondPhase = u_time * 4.6 + phase * 12.566 + lp.x * 2.4 + lp.z * 2.7;
                    sway += vec2(sin(frondPhase), cos(frondPhase * 1.13)) * (gustMag * 0.20 * tipFlutterMask);
                }
            }
            world.xz += sway;
            world.y -= bendSq * 0.06 * hNorm;
        }
    }

    fragTexCoord = cleanUV;
    gl_Position = mvp * vec4(world, 1.0);
}
