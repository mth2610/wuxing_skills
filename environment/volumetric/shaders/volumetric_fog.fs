#version 330

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;          // Linearized scene depth (world units) bound via DrawTexturePro
uniform sampler2D u_depthTex;        // Secondary alias
uniform sampler2D u_shadowMap;       // Directional shadow map
uniform sampler2D u_staticShadowMap;// Cached static directional casters
uniform float     u_shadowEnabled;
uniform float     u_staticShadowEnabled;
uniform mat4      u_invViewProj;     // Inverse view-projection matrix
uniform mat4      u_lightVP;         // Sun light-space matrix
uniform mat4      u_staticLightVP;
uniform vec3      u_camPos;          // World-space camera position
uniform vec3      u_sunDir;          // Direction light travels (downward)
uniform vec3      u_sunColor;        // Sunlight linear color
uniform vec3      u_fogColor;        // Ambient fog color
uniform float     u_fogDensity;      // Base volume density
uniform vec3      u_fogFocus;
uniform vec3      u_fogForward;
uniform vec3      u_viewForward;
uniform float     u_fogSpan;         // >0: distant atmosphere uses ground framing
uniform float     u_distantCoverage;
uniform float     u_fogStart;        // Near-camera exclusion distance
uniform float     u_heightFalloff;   // Exponential decay k_e
uniform float     u_baseAltitude;    // Reference altitude Y
uniform float     u_sigmoidEnabled;  // >0.5 enables sigmoid inversion blanket
uniform vec3      u_sigmoidParams;   // x: layerAltitude, y: layerThickness, z: layerDensity
uniform float     u_mieAnisotropy;   // Henyey-Greenstein g (~0.75-0.85)
uniform float     u_godRayIntensity; // Intensity multiplier for sunlight shafts
uniform float     u_maxDist;         // Max raymarch distance (e.g. 150.0)
uniform int       u_stepCount;       // 12 for MED, 24 for HIGH
uniform vec2      u_screenResolution;// Resolution of the downscaled target
uniform sampler2D u_jitterTex;       // Immutable balanced blue-noise ranks
uniform vec2      u_jitterTexel;     // Zero selects midpoint fallback

// Local Fog Volumes (up to 8 active volumes)
uniform int       u_volumeCount;
uniform vec4      u_volPosShape[8];     // xyz = position, w = shape (0=box, 1=sphere, 2=cylinder)
uniform vec4      u_volExtentsDense[8]; // xyz = extents, w = density
uniform vec4      u_volColorSoft[8];    // rgb = color, a = edgeSoftness
uniform vec4      u_volAdvect[8];       // x = mode, y = speed, z = scale, w = strength
#ifndef VOL_FOG_LEAN
uniform vec4      u_volEmit[8];         // rgb = HDR emission radiance, a = emissionProfile
#endif
uniform vec4      u_volOptics[8];       // x = scatteringAlbedo, y = absorptionScale, z = phaseG, w = flags (bit0=ignoreFocus)
uniform vec2      u_volYBounds;         // x = minY, y = maxY across active local fog volumes
#ifndef VOL_FOG_LEAN
uniform float     u_volTime;

// P2.1 Volumetric Density Carvers (up to 8 active carvers)
uniform int       u_carverCount;
uniform vec4      u_carvA[8];           // xyz = start/center, w = shape (0=sphere,1=capsule,2=box,3=dirWave)
uniform vec4      u_carvB[8];           // xyz = end/halfExtents/axis, w = radius/halfWidth
uniform vec4      u_carvC[8];           // x = strength, y = softness, z = rimCompression, w = waveFrontDist
uniform vec4      u_carvD[8];           // x = waveStartR, y = waveEndR, z = rimWidth, w = unused
#endif

// P2.4 Optional Temporal Volumetric Reconstruction (half-res ping-pong)
uniform float     u_temporalEnabled;    // >0.5 enables temporal reprojection blend
uniform float     u_temporalPhase;      // frame-to-frame golden-ratio jitter phase
uniform mat4      u_prevViewProj;
uniform sampler2D u_prevVolTex;
uniform sampler2D u_prevDepthTex;

#include "environment/volumetric/shaders/fog_media_common.glsl"

// Reconstruct world-space ray direction from screen UV and inverse ViewProj
// Perspective rays originate at the camera; orthographic rays are parallel.
uniform float u_orthographic;
uniform float u_depthFar; // 0 = legacy depth encoding
void ReconstructRay(vec2 uv, out vec3 origin, out vec3 direction) {
    vec2 xy = uv * 2.0 - 1.0;
    if (u_orthographic > 0.5) {
        vec4 nearP = u_invViewProj * vec4(xy, -1.0, 1.0);
        direction = u_viewForward;
        origin = nearP.xyz / nearP.w;
        origin -= direction * dot(origin-u_camPos,direction);
    } else {
        vec4 farP = u_invViewProj * vec4(xy, 1.0, 1.0);
        origin = u_camPos;
        direction = normalize(farP.xyz / farP.w - origin);
    }
}

float HenyeyGreenstein(float cosTheta, float g) {
    float g2 = g * g;
    return (1.0 - g2) / (4.0 * 3.14159265 * (max(1.0 + g2 - 2.0 * g * cosTheta, 0.001) * sqrt(max(1.0 + g2 - 2.0 * g * cosTheta, 0.001))));
}

// Shadow factor from directional shadow map (1.0 = lit, 0.0 = shadowed)
float SampleShadowLS(sampler2D shadowMap, vec4 posLS, out bool inBounds) {
    inBounds = false;
    if (posLS.w <= 0.00001) return 1.0;
    vec3 proj = posLS.xyz / posLS.w * 0.5 + 0.5;
    if (proj.z < 0.0 || proj.z > 1.0 || proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0) {
        return 1.0;
    }
    inBounds = true;
    float shadowDepth = textureLod(shadowMap, proj.xy, 0.0).r;
    return (proj.z <= shadowDepth + 0.0015) ? 1.0 : 0.0;
}

// Intersections are clipped to the actual ray interval (metres).
bool ClipSlab(float p, float d, inout vec2 span) {
    if (abs(d) < 1e-8) return abs(p) < 1.0;
    vec2 t = (vec2(-1.0, 1.0) - p) / d;
    span = vec2(max(span.x, min(t.x,t.y)), min(span.y,max(t.x,t.y)));
    return span.y > span.x;
}
bool ClipRound(vec3 p, vec3 d, inout vec2 span) {
    float a = dot(d,d);
    if (a < 1e-16) return dot(p,p) < 1.0;
    // Closest approach avoids cancellation in b*b-a*c for distant small fog.
    float t = -dot(p,d)/a;
    vec3 closest = p+d*t;
    float room = 1.0-dot(closest,closest);
    if (room <= 0.0) return false;
    float r = sqrt(room/a);
    span = vec2(max(span.x,t-r), min(span.y,t+r));
    return span.y > span.x;
}
vec2 LocalInterval(int i, vec3 origin, vec3 dir, float lo, float hi) {
    vec3 inv = 1.0 / max(u_volExtentsDense[i].xyz,vec3(0.001));
    vec3 p = (origin-u_volPosShape[i].xyz)*inv, d = dir*inv;
    vec2 span = vec2(lo,hi);
    float shape = u_volPosShape[i].w;
    bool hit;
    if (shape > 1.5) {
        hit = ClipSlab(p.y,d.y,span);
        if (hit) hit = ClipRound(vec3(p.x,0.0,p.z),vec3(d.x,0.0,d.z),span);
    } else if (shape > 0.5) hit = ClipRound(p,d,span);
    else {
        hit = ClipSlab(p.x,d.x,span);
        if (hit) hit = ClipSlab(p.y,d.y,span);
        if (hit) hit = ClipSlab(p.z,d.z,span);
    }
    return hit ? span : vec2(1.0,0.0);
}
float LocalWeight(int i, vec3 pos) {
    vec3 q = abs(pos-u_volPosShape[i].xyz)/max(u_volExtentsDense[i].xyz,vec3(0.001));
    float shape = u_volPosShape[i].w;
    float dist = shape > 1.5 ? max(length(q.xz),q.y) :
                 shape > 0.5 ? length(q) : max(q.x,max(q.y,q.z));
    float fade = 1.0-smoothstep(1.0-clamp(u_volColorSoft[i].a,0.1,0.99),1.0,dist);
    return fade*fade*(3.0-2.0*fade);
}
float LocalFade(vec3 pos, float t, float ignoreFocus) {
    float w = smoothstep(u_fogStart,u_fogStart+clamp(u_fogStart*0.35,1.2,8.0),t);
    if (u_fogSpan > 0.0 && ignoreFocus < 0.5) {
        vec2 d = pos.xz-u_fogFocus.xz;
        w *= smoothstep(1.0,3.0,length(d));
    }
    return w;
}
// Two-point Gaussian quadrature over the clipped interval; narrow volumes
// cannot be missed simply because their centre lies between march samples.
// Advection noise is evaluated once at segment midpoint, and shared world-space
// wind mist (mode == 6) is cached once per raymarch step across overlapping volumes.
void LocalSegmentMedia(int i, vec3 origin, vec3 dir, vec2 span,
                       vec3 stepSamplePos, float stepSampleT,
                       inout bool hasWindCache, inout vec2 windCacheKey, inout float windCacheWisp,
                       out float outSigmaS, out float outSigmaA, out vec3 outEmit) {
    outSigmaS = 0.0;
    outSigmaA = 0.0;
    outEmit = vec3(0.0);
    float len = span.y - span.x;
    if (len <= 0.0) return;
    float mid = (span.x + span.y) * 0.5;
    float ignoreFocus = u_volOptics[i].w;
    vec4 advP = u_volAdvect[i];
    bool isWindMist = (advP.x > 5.5 && advP.x < 6.5);
    float baseDen = max(u_volExtentsDense[i].w, 0.0);
    float albedo = clamp(u_volOptics[i].x, 0.0, 1.0);
    float absorbExtra = max(u_volOptics[i].y, 0.0);
#ifdef VOL_FOG_LEAN
    if (isWindMist) {
        vec3 pm = origin + dir * mid;
        float wm = LocalWeight(i, pm) * LocalFade(pm, mid, ignoreFocus);
        if (wm <= 0.00001) return;
        float advMid = 1.0;
        if (advP.w > 0.001) {
            float spd = advP.y;
            float scl = max(advP.z, 0.05);
            if (!hasWindCache || abs(windCacheKey.x - spd) > 1e-4 || abs(windCacheKey.y - scl) > 1e-4) {
                windCacheWisp = FogWindWisp3D(stepSamplePos, spd, scl, stepSampleT);
                windCacheKey = vec2(spd, scl);
                hasWindCache = true;
            }
            advMid = mix(1.0, 0.35 + 1.30 * windCacheWisp, clamp(advP.w, 0.0, 1.0));
        }
        float tauBase = len * max(baseDen * wm * advMid, 0.0);
        outSigmaS = tauBase * albedo;
        outSigmaA = tauBase * ((1.0 - albedo) + absorbExtra);
        return;
    }

    float offset = len * 0.2886751346;
    float a = mid - offset, b = mid + offset;
    vec3 pa = origin + dir * a, pb = origin + dir * b;
    float wa = LocalWeight(i, pa) * LocalFade(pa, a, ignoreFocus);
    float wb = LocalWeight(i, pb) * LocalFade(pb, b, ignoreFocus);
    float tauBase = 0.5 * len * max(baseDen * (wa + wb), 0.0);
    outSigmaS = tauBase * albedo;
    outSigmaA = tauBase * ((1.0 - albedo) + absorbExtra);
#else
    bool hasVolEmit = max(u_volEmit[i].r, max(u_volEmit[i].g, u_volEmit[i].b)) > 1e-5;

    // Broad soft-edge wind mist volumes (e.g. 24m river mist banks) vary smoothly across a
    // raymarch step; single midpoint integration halves LocalWeight+LocalFade ALU cleanly.
    if (isWindMist && !hasVolEmit && u_carverCount <= 0) {
        vec3 pm = origin + dir * mid;
        float wm = LocalWeight(i, pm) * LocalFade(pm, mid, ignoreFocus);
        if (wm <= 0.00001) return;
        float advMid = 1.0;
        if (advP.w > 0.001) {
            float spd = advP.y;
            float scl = max(advP.z, 0.05);
            if (!hasWindCache || abs(windCacheKey.x - spd) > 1e-4 || abs(windCacheKey.y - scl) > 1e-4) {
                windCacheWisp = FogWindWisp3D(stepSamplePos, spd, scl, stepSampleT);
                windCacheKey = vec2(spd, scl);
                hasWindCache = true;
            }
            advMid = mix(1.0, 0.35 + 1.30 * windCacheWisp, clamp(advP.w, 0.0, 1.0));
        }
        float tauBase = len * max(baseDen * wm * advMid, 0.0);
        outSigmaS = tauBase * albedo;
        outSigmaA = tauBase * ((1.0 - albedo) + absorbExtra);
        return;
    }

    float offset = len * 0.2886751346;
    float a = mid - offset, b = mid + offset;
    vec3 pa = origin + dir * a, pb = origin + dir * b;
    float wa = LocalWeight(i, pa) * LocalFade(pa, a, ignoreFocus);
    float wb = LocalWeight(i, pb) * LocalFade(pb, b, ignoreFocus);
    float advMid = 1.0;
    if (advP.x > 0.5 && advP.w > 0.001) {
        int advMode = int(advP.x + 0.5);
        if (advMode == 6) {
            float spd = advP.y;
            float scl = max(advP.z, 0.05);
            if (!hasWindCache || abs(windCacheKey.x - spd) > 1e-4 || abs(windCacheKey.y - scl) > 1e-4) {
                windCacheWisp = FogWindWisp3D(stepSamplePos, spd, scl, stepSampleT);
                windCacheKey = vec2(spd, scl);
                hasWindCache = true;
            }
            advMid = mix(1.0, 0.35 + 1.30 * windCacheWisp, clamp(advP.w, 0.0, 1.0));
        } else {
            vec3 pm = origin + dir * mid;
            advMid = FogAdvectModulation(pm, u_volPosShape[i].xyz, u_volExtentsDense[i].xyz, advP, u_volTime, mid);
        }
    }
    float rawA = max(baseDen * wa * advMid, 0.0);
    float rawB = max(baseDen * wb * advMid, 0.0);
    float dA = u_carverCount > 0 ? FogApplyCarvers(pa, rawA) : rawA;
    float dB = u_carverCount > 0 ? FogApplyCarvers(pb, rawB) : rawB;
    float tauBase = 0.5 * len * (dA + dB);
    outSigmaS = tauBase * albedo;
    outSigmaA = tauBase * ((1.0 - albedo) + absorbExtra);
    if (hasVolEmit) {
        int eProf = int(u_volEmit[i].a + 0.5);
        float carveA = (u_carverCount > 0 && rawA > 1e-6) ? clamp(dA / rawA, 0.0, 1.4) : 1.0;
        float carveB = (u_carverCount > 0 && rawB > 1e-6) ? clamp(dB / rawB, 0.0, 1.4) : 1.0;
        vec3 eA = FogEvalEmission(u_volEmit[i].rgb, eProf, pa, u_volPosShape[i].xyz, u_volExtentsDense[i].xyz, wa, advMid) * carveA;
        vec3 eB = FogEvalEmission(u_volEmit[i].rgb, eProf, pb, u_volPosShape[i].xyz, u_volExtentsDense[i].xyz, wb, advMid) * carveB;
        outEmit = 0.5 * len * (eA + eB);
    }
#endif
}

void main() {
    float sceneDepth = texture(texture0, fragTexCoord).r;
    bool sky = !(sceneDepth > 0.001) || (u_depthFar>0.0 && sceneDepth>=u_depthFar*0.998);
    if (sky) sceneDepth = u_maxDist;

    vec3 rayOrigin, rayDir;
    ReconstructRay(fragTexCoord, rayOrigin, rayDir);
    // The depth snapshot stores view-axis Z, not distance along this pixel ray.
    float rayDist = min(sceneDepth / max(dot(rayDir, u_viewForward), 0.001), u_maxDist);
    float marchStart = max(u_fogStart, 0.8);
    float marchDist = rayDist - marchStart;

    // Tránh raymarch quá ngắn
    if (marchDist <= 0.2) {
        finalColor = vec4(0.0);
        return;
    }

    vec3 receiverPos = rayOrigin + rayDir * rayDist;
    int steps = clamp(u_stepCount, 4, 32);
    vec3 startRayPos = rayOrigin + rayDir * marchStart;
    float volMinY = (u_volYBounds.y > u_volYBounds.x) ? u_volYBounds.x : -3.0;
    float volMaxY = (u_volYBounds.y > u_volYBounds.x) ? u_volYBounds.y : 8.5;
    bool rayMayHitVolumes = (u_volumeCount > 0)
        && (min(startRayPos.y, receiverPos.y) <= volMaxY)
        && (max(startRayPos.y, receiverPos.y) >= volMinY);


    int localCount = clamp(u_volumeCount,0,8);
    vec2 localSpans[8];
    int hitMask = 0;
    float localMinT = 1e9;
    float localMaxT = -1e9;
    if (rayMayHitVolumes) {
        for (int i=0; i<localCount; ++i) {
            localSpans[i] = LocalInterval(i,rayOrigin,rayDir,marchStart,rayDist);
            if (localSpans[i].y > localSpans[i].x) {
                hitMask |= (1 << i);
                localMinT = min(localMinT, localSpans[i].x);
                localMaxT = max(localMaxT, localSpans[i].y);
            }
        }
    }
    float frameFade = 1.0;
    if (u_fogSpan > 0.0) {
        float framedDepth = dot(receiverPos-u_fogFocus,u_fogForward)/max(u_fogSpan,0.001);
        if (u_distantCoverage < 1.0)
            framedDepth = 1.0+(framedDepth-1.0)/max(u_distantCoverage,0.0001);
        frameFade = u_distantCoverage > 0.0 ? smoothstep(0.12,0.80,framedDepth) : 0.0;
    }
    float globalDensity = max(u_fogDensity,0.0)*frameFade;
    if (globalDensity <= 0.0 && hitMask == 0) { finalColor=vec4(0.0); return; }
    float fadeWidth = clamp(u_fogStart*0.35,1.2,8.0);
    float invSteps = 1.0/float(steps);
    bool directEnabled = u_godRayIntensity > 0.0 && max(u_sunColor.r,max(u_sunColor.g,u_sunColor.b)) > 0.0;
    // Static ranks avoid frame-to-frame flicker without a history buffer. The
    // balanced tile and interval rotation avoid a coherent short screen grid.
    vec2 jitterUV = fract((floor(fragTexCoord * u_screenResolution) + 0.5) * u_jitterTexel);
    float dither = u_jitterTexel.x > 0.0
        ? texture(u_jitterTex, jitterUV).r * (255.0 / 256.0) + (0.5 / 256.0)
        : 0.5;
    if (u_temporalEnabled > 0.5) {
        dither = fract(dither + u_temporalPhase);
    }


    // Normalized Mie phase: actual occluders determine spatial shaft structure.
    vec3 sunToLight = -u_sunDir / max(length(u_sunDir), 1e-5);
    float cosTheta = dot(rayDir, sunToLight);
    float miePhase = directEnabled ? HenyeyGreenstein(cosTheta, clamp(u_mieAnisotropy, 0.4, 0.75)) : 0.0;
    vec3 sunlight = u_sunColor*(u_godRayIntensity*miePhase);

    vec3 accumRadiance = vec3(0.0);
    float transmittance = 1.0;

    // Linear projection of ray into light space: posLS = camPosLS + rayDirLS * t
    // Replaces 4x4 matrix multiplication at every ray step with 1 MAD
    vec4 camPosLS = vec4(0.0), rayDirLS = vec4(0.0), staticCamPosLS = vec4(0.0), staticRayDirLS = vec4(0.0);
    if (directEnabled && u_shadowEnabled > 0.5) {
        camPosLS = u_lightVP * vec4(rayOrigin, 1.0);
        rayDirLS = u_lightVP * vec4(rayDir, 0.0);
    }
    if (directEnabled && u_staticShadowEnabled > 0.5) {
        staticCamPosLS = u_staticLightVP * vec4(rayOrigin, 1.0);
        staticRayDirLS = u_staticLightVP * vec4(rayDir, 0.0);
    }

    for (int i = 0; i < steps; i++) {
        // Concentrate samples near the receiver so thin ground mist survives
        // at far zoom. Each sample integrates its own exact interval length.
        float u0 = float(i) * invSteps;
        float u1 = float(i + 1) * invSteps;
        float t0 = marchStart + marchDist * (1.0 - (1.0 - u0) * (1.0 - u0));
        float t1 = marchStart + marchDist * (1.0 - (1.0 - u1) * (1.0 - u1));
        float stepSize = t1 - t0;
        float samplePhase = u_jitterTexel.x > 0.0
            ? fract(dither + float(i) * 0.61803398875) : 0.5;
        float t = mix(t0, t1, 0.25 + 0.5 * samplePhase);

        vec3 samplePos = rayOrigin + rayDir * t;

        float globalTau = 0.0;
        if (globalDensity > 0.0) {
            float fade = u_fogSpan > 0.0 ? 1.0 : smoothstep(u_fogStart,u_fogStart+fadeWidth,t);
            float heightCoeff = exp(-u_heightFalloff*max(samplePos.y-u_baseAltitude,0.0));
            float layer = 0.0;
            if (u_sigmoidEnabled > 0.5) {
                layer = FogMeanLayerDensity(rayOrigin.y + rayDir.y * t0,
                                            rayOrigin.y + rayDir.y * t1, u_sigmoidParams);
                if (u_layerVariation > 0.0 && layer > 0.0001)
                    layer *= FogLayerModulation(rayOrigin + rayDir * t0, rayOrigin + rayDir * t1);
            }
            float rawGlobalDen = (globalDensity * heightCoeff + frameFade * layer) * fade;
#ifdef VOL_FOG_LEAN
            globalTau = rawGlobalDen * stepSize;
#else
            float carvedGlobalDen = u_carverCount > 0 ? FogApplyCarvers(samplePos, rawGlobalDen) : rawGlobalDen;
            globalTau = carvedGlobalDen * stepSize;
#endif
        }
        float scatterTau = globalTau;
        float absorbTau = 0.0;
        vec3 weightedColor = u_fogColor * globalTau;
#ifndef VOL_FOG_LEAN
        vec3 stepEmit = vec3(0.0);
#endif
        float weightedT = t * globalTau;
        if (hitMask != 0 && t1 > localMinT && t0 < localMaxT) {
            bool hasWindCache = false;
            vec2 windCacheKey = vec2(0.0);
            float windCacheWisp = 0.0;
            for (int j=0;j<localCount;++j) {
                if ((hitMask & (1<<j)) == 0) continue;
                vec2 span = vec2(max(t0,localSpans[j].x),min(t1,localSpans[j].y));
                if (span.y <= span.x) continue;
                float segS, segA;
                vec3 segE;
                LocalSegmentMedia(j, rayOrigin, rayDir, span, samplePos, t,
                                  hasWindCache, windCacheKey, windCacheWisp,
                                  segS, segA, segE);
                scatterTau += segS;
                absorbTau += segA;
                weightedColor += u_volColorSoft[j].rgb * segS;
#ifndef VOL_FOG_LEAN
                stepEmit += segE;
#endif
                weightedT += (span.x + span.y) * 0.5 * (segS + segA);
            }
        }
        float opticalThickness = scatterTau + absorbTau;
#ifdef VOL_FOG_LEAN
        if (opticalThickness <= 0.000001) continue;
#else
        float hasEmit = max(stepEmit.r, max(stepEmit.g, stepEmit.b));
        if (opticalThickness <= 0.000001 && hasEmit <= 0.000001) continue;
#endif

        vec3 fogColor = (scatterTau > 0.000001) ? (weightedColor / scatterTau) : u_fogColor;
        float lightT = (opticalThickness > 0.000001) ? (weightedT / opticalThickness) : t;
        float shadow = 1.0;
        if (directEnabled && scatterTau > 0.000001) {
            bool inDyn = false;
            if (u_shadowEnabled > 0.5)
                shadow = SampleShadowLS(u_shadowMap, camPosLS + rayDirLS * lightT, inDyn);
            // Dynamic cascade already includes all static casters inside its bounds;
            // only sample the 16 MB static shadow map outside dynamic coverage.
            if (!inDyn && shadow > 0.0 && u_staticShadowEnabled > 0.5) {
                bool inStat = false;
                shadow = min(shadow, SampleShadowLS(u_staticShadowMap, staticCamPosLS + staticRayDirLS * lightT, inStat));
            }
        }
        // Radiance calculation: warm golden sunlight in-scattering + luminous morning sky ambient
        vec3 directTerm = sunlight * shadow;
        vec3 ambientTerm = fogColor * 0.85;
        vec3 stepLight = directTerm + ambientTerm;

        // Apply the visibility floor before integrating in-scattering, keeping
        // premultiplied radiance consistent with the retained extinction.
        float naturalT = exp(-opticalThickness);
        float stepTransmittance = clamp(naturalT, min(1.0,0.20 / transmittance), 1.0);

        // Exact Beer-Lambert segment transfer with small-tau Taylor limit Phi(tau):
        // handles both pure scattering (matches legacy bit-exact) and pure emission (sigma_t == 0).
        float phi = opticalThickness < 0.001 ? FogPhiTau(opticalThickness) : (1.0 - naturalT) / opticalThickness;
        vec3 scatterRad = stepLight * (scatterTau * phi);
        float floorScale = (opticalThickness > 0.00001)
            ? clamp((1.0 - stepTransmittance) / max(1.0 - naturalT, 1e-6), 0.0, 1.0)
            : 1.0;
#ifdef VOL_FOG_LEAN
        vec3 stepRadiance = scatterRad * floorScale;
#else
        vec3 emitRad = stepEmit * phi;
        vec3 stepRadiance = scatterRad * floorScale + emitRad;
#endif
        accumRadiance += transmittance * stepRadiance;
        transmittance *= stepTransmittance;

        // Soft floor so fog never completely blinds the player
        if (transmittance <= 0.200001) {
            transmittance = 0.20;
            break;
        }
    }

    // Clamp radiance for FP16 safety (allows HDR > 1 to feed bloom without inf/NaN).
    vec4 currOut = vec4(min(max(accumRadiance, vec3(0.0)), vec3(64.0)), clamp(1.0 - transmittance, 0.0, 1.0));

    // P2.4 Optional Temporal Volumetric Reconstruction (weighted-T reprojection + depth/transmittance rejection)
    if (u_temporalEnabled > 0.5) {
        vec4 prevClip = u_prevViewProj * vec4(receiverPos, 1.0);
        if (prevClip.w > 0.0001) {
            vec2 prevUV = prevClip.xy / prevClip.w * 0.5 + 0.5;
            if (prevUV.x > 0.001 && prevUV.x < 0.999 && prevUV.y > 0.001 && prevUV.y < 0.999) {
                float prevD = textureLod(u_prevDepthTex, prevUV, 0.0).r;
                bool prevSky = !(prevD > 0.001) || (u_depthFar > 0.0 && prevD >= u_depthFar * 0.998);
                // For capped rays the previous scene can be behind the integrated receiver.
                float viewZ = rayDist * max(dot(rayDir, u_viewForward), 0.001);
                bool capped = sky || sceneDepth > viewZ + 0.01;
                float depthDiff = capped
                    ? (prevSky ? 0.0 : max(prevClip.w - prevD, 0.0) / max(prevClip.w, 1.0))
                    : (prevSky ? 1.0 : abs(prevD - prevClip.w) / max(prevClip.w, 1.0));
                vec4 hist = textureLod(u_prevVolTex, prevUV, 0.0);
                float transDiff = abs(hist.a - currOut.a);
                // Drop history aggressively on depth disocclusion, strong carving, or rapid opacity change
#ifdef VOL_FOG_LEAN
                float keep = (1.0 - smoothstep(0.04, 0.14, depthDiff))
                           * (1.0 - smoothstep(0.12, 0.32, transDiff));
#else
                float carverDrop = u_carverCount > 0 ? 0.45 : 1.0;
                float keep = (1.0 - smoothstep(0.04, 0.14, depthDiff))
                           * (1.0 - smoothstep(0.12, 0.32, transDiff))
                           * carverDrop;
#endif
                float blendWeight = clamp(0.72 * keep, 0.0, 0.72);
                currOut = mix(currOut, clamp(hist, vec4(0.0), vec4(64.0, 64.0, 64.0, 1.0)), blendWeight);
            }
        }
    }

    // Output Premultiplied Alpha: RGB = In-scattering + emissive radiance, A = Opacity (1 - transmittance)
    finalColor = currOut;
}
