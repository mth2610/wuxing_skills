#version 330

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;       // Linearized scene depth (world units)
uniform mat4      u_invViewProj;  // Camera inverse ViewProj
uniform vec3      u_camPos;       // Camera position
uniform vec3      u_viewForward;  // Camera forward vector
uniform vec3      u_sunDir;       // Direction light travels (downward)
uniform vec3      u_sunColor;     // Sunlight linear color
uniform vec3      u_fogColor;     // Ambient fog color
uniform float     u_fogDensity;   // Base volume density
uniform float     u_fogStart;     // Near exclusion start distance
uniform vec3      u_fogFocus;
uniform vec3      u_fogForward;
uniform float     u_fogSpan;
uniform float     u_distantCoverage;
uniform float     u_maxDist;      // Max distance clamp
uniform float     u_heightFalloff;// Exponential decay rate k_e along Y
uniform float     u_baseAltitude; // Ground reference altitude Y
uniform float     u_sigmoidEnabled;
uniform vec3      u_sigmoidParams;// x: layerAlt, y: layerThickness, z: layerDensity
uniform float     u_mieAnisotropy;// Henyey-Greenstein g
uniform float     u_godRayIntensity;

// Local Fog Volumes (up to 8 active volumes)
uniform int       u_volumeCount;
uniform vec4      u_volPosShape[8];     // xyz = position, w = shape
uniform vec4      u_volExtentsDense[8]; // xyz = extents, w = density
uniform vec4      u_volColorSoft[8];    // rgb = color, a = edgeSoftness
uniform vec4      u_volAdvect[8];       // x = mode, y = speed, z = scale, w = strength
uniform vec4      u_volEmit[8];         // rgb = HDR emission radiance, a = emissionProfile
uniform vec4      u_volOptics[8];       // x = scatteringAlbedo, y = absorptionScale, z = phaseG, w = flags (bit0=ignoreFocus)
uniform vec2      u_volYBounds;         // x = minY, y = maxY across active local fog volumes
uniform float     u_volTime;

// P2.1 Volumetric Density Carvers (up to 8 active carvers)
uniform int       u_carverCount;
uniform vec4      u_carvA[8];
uniform vec4      u_carvB[8];
uniform vec4      u_carvC[8];
uniform vec4      u_carvD[8];

#include "environment/volumetric/shaders/fog_media_common.glsl"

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
void LocalSegmentMedia(int i, vec3 origin, vec3 dir, vec2 span,
                       out float outSigmaS, out float outSigmaA, out vec3 outEmit) {
    outSigmaS = 0.0;
    outSigmaA = 0.0;
    outEmit = vec3(0.0);
    float len = span.y - span.x;
    if (len <= 0.0) return;
    float mid = (span.x + span.y) * 0.5;
    float offset = len * 0.2886751346;
    float a = mid - offset, b = mid + offset;
    vec3 pa = origin + dir * a, pb = origin + dir * b;
    float ignoreFocus = u_volOptics[i].w;
    float wa = LocalWeight(i, pa) * LocalFade(pa, a, ignoreFocus);
    float wb = LocalWeight(i, pb) * LocalFade(pb, b, ignoreFocus);
    float advA = (u_volAdvect[i].x > 0.5) ? FogAdvectModulation(pa, u_volPosShape[i].xyz, u_volExtentsDense[i].xyz, u_volAdvect[i], u_volTime, a) : 1.0;
    float advB = (u_volAdvect[i].x > 0.5) ? FogAdvectModulation(pb, u_volPosShape[i].xyz, u_volExtentsDense[i].xyz, u_volAdvect[i], u_volTime, b) : 1.0;
    float baseDen = max(u_volExtentsDense[i].w, 0.0);
    float rawA = max(baseDen * wa * advA, 0.0);
    float rawB = max(baseDen * wb * advB, 0.0);
    float dA = u_carverCount > 0 ? FogApplyCarvers(pa, rawA) : rawA;
    float dB = u_carverCount > 0 ? FogApplyCarvers(pb, rawB) : rawB;
    float tauBase = 0.5 * len * (dA + dB);
    float albedo = clamp(u_volOptics[i].x, 0.0, 1.0);
    float absorbExtra = max(u_volOptics[i].y, 0.0);
    outSigmaS = tauBase * albedo;
    outSigmaA = tauBase * ((1.0 - albedo) + absorbExtra);
    if (max(u_volEmit[i].r, max(u_volEmit[i].g, u_volEmit[i].b)) > 1e-5) {
        int eProf = int(u_volEmit[i].a + 0.5);
        float carveA = (u_carverCount > 0 && rawA > 1e-6) ? clamp(dA / rawA, 0.0, 1.4) : 1.0;
        float carveB = (u_carverCount > 0 && rawB > 1e-6) ? clamp(dB / rawB, 0.0, 1.4) : 1.0;
        vec3 eA = FogEvalEmission(u_volEmit[i].rgb, eProf, pa, u_volPosShape[i].xyz, u_volExtentsDense[i].xyz, wa, advA) * carveA;
        vec3 eB = FogEvalEmission(u_volEmit[i].rgb, eProf, pb, u_volPosShape[i].xyz, u_volExtentsDense[i].xyz, wb, advB) * carveB;
        outEmit = 0.5 * len * (eA + eB);
    }
}
// Stable closed-form integration of exp(-k*max(y,0)).
float PositiveHeightIntegral(float y0,float y1,float len,float k) {
    float lo=min(y0,y1), hi=max(y0,y1);
    if (hi<=0.0) return len;
    if (k<=0.0) return len;
    float below=lo<0.0 ? clamp(-lo/max(hi-lo,1e-8),0.0,1.0) : 0.0;
    lo=max(lo,0.0);
    float x=k*(hi-lo);
    float ratio=x<0.001 ? 1.0-x*0.5+x*x/6.0 : (1.0-exp(-x))/x;
    return len*(below+(1.0-below)*exp(-k*lo)*ratio);
}
void main() {
    float sceneDepth = textureLod(texture0, fragTexCoord, 0.0).r;
    bool isSky = (!(sceneDepth > 0.001) || sceneDepth >= (u_depthFar>0.0 ? u_depthFar*0.999999 : 900.0));
    if (isSky) sceneDepth = u_maxDist;

    vec3 rayOrigin, rayDir;
    ReconstructRay(fragTexCoord,rayOrigin,rayDir);
    float cosView = max(dot(rayDir, u_viewForward), 0.001);
    float rayDist = min(sceneDepth / cosView, u_maxDist);

    float tStart = max(u_fogStart, 0.5);
    if (rayDist <= tStart + 0.1) {
        finalColor = vec4(0.0);
        return;
    }

    float L = rayDist - tStart;
    vec3 startPos = rayOrigin + rayDir * tStart;
    vec3 endPos   = rayOrigin + rayDir * rayDist;

    float yStart = startPos.y - u_baseAltitude;
    float yEnd   = endPos.y - u_baseAltitude;

    float opticalDepth = max(u_fogDensity,0.0)*PositiveHeightIntegral(yStart,yEnd,L,max(u_heightFalloff,0.0));
    if (u_sigmoidEnabled > 0.5 && u_fogDensity > 0.0) {
        if (u_layerVariation > 0.0) {
            // Fixed quadrature for the horizontal field only. Each slice
            // still integrates the full vertical profile at steep angles.
            for (int i = 0; i < 8; ++i) {
                vec3 a = mix(startPos, endPos, float(i) * 0.125);
                vec3 b = mix(startPos, endPos, float(i + 1) * 0.125);
                float layer = FogMeanLayerDensity(a.y, b.y, u_sigmoidParams);
                opticalDepth += L * 0.125 * layer * FogLayerModulation(a, b);
            }
        } else {
            opticalDepth += L * FogMeanLayerDensity(startPos.y, endPos.y, u_sigmoidParams);
        }
    }
    vec3 localFogAccum=vec3(0.0);
    vec3 localEmitAccum=vec3(0.0);
    float localScatterSum=0.0;
    float localDensitySum=0.0;
    if (u_volumeCount>0 && min(startPos.y,endPos.y)<=u_volYBounds.y && max(startPos.y,endPos.y)>=u_volYBounds.x) {
        int volCount = clamp(u_volumeCount, 0, 8);
        for (int i = 0; i < volCount; ++i) {
            if (u_volExtentsDense[i].w <= 0.0 &&
                max(u_volEmit[i].r, max(u_volEmit[i].g, u_volEmit[i].b)) <= 1e-5)
                continue;
            vec2 span = LocalInterval(i, rayOrigin, rayDir, tStart, rayDist);
            if (span.y <= span.x) continue;
            float segS, segA;
            vec3 segE;
            LocalSegmentMedia(i, rayOrigin, rayDir, span, segS, segA, segE);
            localScatterSum += segS;
            localDensitySum += (segS + segA);
            localFogAccum += u_volColorSoft[i].rgb * segS;
            localEmitAccum += segE;
        }
    }
    // Distant aerial perspective boost for distant terrain and sky horizon (14m..maxDist)
    if (isSky || rayDist > 14.0) {
        float distantBlend = smoothstep(14.0, max(14.001,u_maxDist), rayDist);
        opticalDepth += distantBlend * u_fogDensity * 0.65;
    }

    // Subtle low-altitude river-valley mist veil along low water banks (relative to baseAltitude)
    float relEndY = endPos.y - u_baseAltitude;
    if (relEndY < 2.2 && rayDist > 8.0) {
        float valleyFactor = (1.0-smoothstep(-0.4,2.2,relEndY)) * smoothstep(8.0, 32.0, rayDist);
        opticalDepth += valleyFactor * u_fogDensity * 0.45;
    }

    // P2.1 Analytical carving on global height fog (two-point ray sample for smooth corridors)
    if (u_carverCount > 0 && opticalDepth > 0.0001) {
        vec3 midPos = mix(startPos, endPos, 0.5);
        float cMid = FogApplyCarvers(midPos, 1.0);
        float cEnd = FogApplyCarvers(endPos, 1.0);
        opticalDepth *= max(0.0, 0.5 * (cMid + cEnd));
    }

    // Distant profiles share the volumetric renderer's receiver footprint.
    // Apply it only to global atmosphere; local mist keeps its world placement.
    if (u_fogSpan > 0.0) {
        float behindFocus = dot(endPos - u_fogFocus, u_fogForward);
        float framedDepth = behindFocus / max(u_fogSpan, 0.001);
        if (u_distantCoverage < 1.0)
            framedDepth = 1.0 + (framedDepth - 1.0) / max(u_distantCoverage, 0.0001);
        float distantFade = u_distantCoverage > 0.0 ? smoothstep(0.12, 0.80, framedDepth) : 0.0;
        opticalDepth *= distantFade;
    }
    float globalScatterTau = opticalDepth;
    opticalDepth += localDensitySum;

    float hasEmit = max(localEmitAccum.r, max(localEmitAccum.g, localEmitAccum.b));
    if (opticalDepth <= 0.0001 && hasEmit <= 0.0001) {
        finalColor = vec4(0.0);
        return;
    }

    // 4. In-scattered sunlight & Mie forward-scattering + golden-hour aerial sun glow
    vec3 sunToLight = (-u_sunDir / max(length(u_sunDir), 1e-5));
    float cosTheta = clamp(dot(rayDir, sunToLight), -1.0, 1.0);
    float miePhase = HenyeyGreenstein(cosTheta, clamp(u_mieAnisotropy, 0.4, 0.85));
    float forwardGlow = pow(max(cosTheta, 0.0), 6.0) * smoothstep(18.0, 90.0, rayDist);
    vec3 directSun = u_sunColor * (miePhase * u_godRayIntensity * 1.6 + forwardGlow * 0.14);

    // Directional aerial perspective: cool slate-blue Rayleigh backscatter vs warm apricot solar forward scatter
    vec3 antiSunColor = mix(u_fogColor, vec3(0.68, 0.78, 0.90) * dot(u_fogColor, vec3(0.33333)), 0.42);
    vec3 directionalBase = mix(antiSunColor, u_fogColor, smoothstep(-0.55, 0.35, cosTheta));
    vec3 baseColor = directionalBase;
    if (localScatterSum > 0.001) {
        baseColor = mix(baseColor, localFogAccum / localScatterSum, clamp(localScatterSum / (globalScatterTau + localScatterSum + 0.001), 0.0, 1.0));
    }

    // Blend ambient fog with sunlight scattering
    float sunScatteringWeight = clamp(opticalDepth * 0.4, 0.0, 0.85);
    vec3 inScatteredRadiance = mix(baseColor * 0.95, baseColor * 0.5 + directSun, sunScatteringWeight);

    // Beer-Lambert transmittance: T = exp(-tau) with exact small-tau emission factor Phi(tau)
    float transmittance = max(0.20,exp(-opticalDepth));
    float extinction = clamp(1.0 - transmittance, 0.0, 1.0);
    float phi = FogPhiTau(opticalDepth);
    float scatterFraction = (opticalDepth > 0.0001) ? clamp((globalScatterTau + localScatterSum) / opticalDepth, 0.0, 1.0) : 0.0;
    vec3 totalRad = inScatteredRadiance * (extinction * scatterFraction) + localEmitAccum * phi;
    totalRad = min(max(totalRad, vec3(0.0)), vec3(64.0));

    // Premultiplied alpha output
    finalColor = vec4(totalRad, extinction);
}
