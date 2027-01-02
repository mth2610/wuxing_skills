#version 330
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/liquid_water.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;       // smoothed nearest fluid depth (POINT-filtered)
uniform sampler2D u_thicknessTex; // dual-depth thickness, metres
uniform sampler2D u_sceneTex;
uniform sampler2D u_sceneDepthTex;
/* The RAW front capture (RGBA32F): .r depth, .g coverage, .b liquid-table
 * slot. Read unfiltered and unsmoothed on purpose — the depth filter averages
 * its taps, and an averaged material id is a different material. */
uniform sampler2D u_materialIdTex;
uniform vec2 u_texel;      // fluid reconstruction texel
uniform vec2 u_sceneTexel; // full-resolution scene texel
uniform int u_hasSceneDepth;
uniform int u_qualityTier;
// World-space radius of one reconstruction kernel (LiquidSurface_SetReconstructionRadius).
uniform float u_kernelRadius;
uniform float u_materialKernels[6];
/* Material topology of this frame (set by LiquidSurface_Capture). With one
 * participant the identity search below is dead work: every fringe pixel can
 * only belong to that one slot, so it is resolved without a single fetch. */
uniform int u_multipleMaterials;
uniform int u_singleMaterial;

uniform mat4 u_projection;
uniform mat4 u_inverseProjection;
uniform mat4 u_viewToWorld;
uniform vec3 u_sunDirectionView;  // surface -> sun, view space
uniform vec3 u_sunColor;
uniform vec3 u_skyAmbient;
uniform vec3 u_groundAmbient;
uniform float u_time;

#define LIQUID_MATERIAL_SLOTS 6   // == LIQUID_SURFACE_MATERIAL_SLOTS
#define LIQUID_CLASS_DIELECTRIC 0
#define LIQUID_CLASS_EMISSIVE   1
#define LIQUID_CLASS_CONDUCTOR  2
uniform vec4 u_materialBody[LIQUID_MATERIAL_SLOTS];   // rgb body, a = class
uniform vec4 u_materialGlow[LIQUID_MATERIAL_SLOTS];   // rgb glow, a = emission
uniform vec4 u_materialSoft[LIQUID_MATERIAL_SLOTS];   // rgb soft, a = crust/foam gain
uniform vec4 u_materialOptics[LIQUID_MATERIAL_SLOTS]; // x ior, y roughness, z opacity/m, w shared water optics

#define LIQUID_POINT_LIGHTS 4
uniform int u_pointLightCount;
uniform vec4 u_pointLightPosRadius[LIQUID_POINT_LIGHTS];
uniform vec4 u_pointLightColor[LIQUID_POINT_LIGHTS];

#define LIQUID_REFERENCE_DEPTH_M 0.25
#define LIQUID_TURBIDITY_PER_M 0.10
vec3 ReconstructViewPosition(vec2 uv, float depth) {
    vec4 clip = vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 view = u_inverseProjection * clip;
    float invW = (view.w >= 0.0 ? 1.0 : -1.0) / max(abs(view.w), 1e-6);
    return view.xyz * invW;
}

/* Fast 2-MAD view-space distance (avoids full mat4*vec4 for depth-only queries). */
float ViewDistance(float deviceDepth) {
    float ndcZ = deviceDepth * 2.0 - 1.0;
    float viewZ = u_inverseProjection[2][2] * ndcZ + u_inverseProjection[3][2];
    float viewW = u_inverseProjection[2][3] * ndcZ + u_inverseProjection[3][3];
    float invW = (viewW >= 0.0 ? 1.0 : -1.0) / max(abs(viewW), 1e-7);
    return max(0.0001, -viewZ * invW);
}

float DecodeOpticalThickness(float measuredThicknessMetres) {
    return max(measuredThicknessMetres, 0.0);
}

bool SampleSceneDistance(vec2 uv, out float outDistance) {
    outDistance = 1e20; // GLSL out arguments are undefined on entry.
    float d = textureLod(u_sceneDepthTex, uv, 0.0).r;
    if (u_hasSceneDepth == 2) {
        if (!(d > 0.0) || d >= 990.0) return false;
        outDistance = d;
        return true;
    }
    if (d >= 0.99999) return false;
    outDistance = ViewDistance(d);
    return true;
}

/* Returns 0 = foreground occluder (reject offset completely), 1 = depth-layer edge
 * (pull back gently), 2 = clean background match. */
int ClassifyRefractSample(vec2 uv, float baseSceneDistance, float fluidDistance) {
    if (u_hasSceneDepth == 0) return 2;
    bool baseHasGeometry = baseSceneDistance < 1e19;
    float sampleDistance = 1e20;
    bool sampleHasGeometry = SampleSceneDistance(uv, sampleDistance);
    if (sampleHasGeometry && sampleDistance <= fluidDistance + 0.002) return 0;
    if (baseHasGeometry != sampleHasGeometry) return 1;
    if (!sampleHasGeometry) return 2;
    float layerTolerance = max(0.060, baseSceneDistance * 0.018);
    return (abs(sampleDistance - baseSceneDistance) <= layerTolerance) ? 2 : 1;
}

/* Lightweight Screen Space Reflection (SSR) raymarcher using 2-MAD ViewDistance. */
vec4 TraceSSR(vec3 rayOrigin, vec3 rayDir) {
    if (u_hasSceneDepth == 0 || rayDir.z >= 0.05) return vec4(0.0);

    float stepSize = 0.035;
    vec3 currentRay = rayOrigin + rayDir * stepSize;

    for (int i = 0; i < 8; i++) {
        vec4 clip = u_projection * vec4(currentRay, 1.0);
        if (clip.w <= 0.0001) break;
        vec2 sampleUV = clip.xy / clip.w * 0.5 + 0.5;
        if (sampleUV.x < 0.0 || sampleUV.x > 1.0 || sampleUV.y < 0.0 || sampleUV.y > 1.0) break;

        float sceneDist = 1e20;
        if (SampleSceneDistance(sampleUV, sceneDist)) {
            float rayDist = -currentRay.z;

            if (rayDist >= sceneDist && rayDist - sceneDist < 0.25) {
                vec3 refinedRay = currentRay - rayDir * (stepSize * 0.5);
                vec4 refinedClip = u_projection * vec4(refinedRay, 1.0);
                if (refinedClip.w > 0.0001) {
                    sampleUV = clamp(refinedClip.xy / refinedClip.w * 0.5 + 0.5, 0.001, 0.999);
                }

                vec3 hitColor = textureLod(u_sceneTex, sampleUV, 0.0).rgb;
                float edgeFade = smoothstep(0.0, 0.08, sampleUV.x) * (1.0 - smoothstep(0.92, 1.0, sampleUV.x)) *
                                 smoothstep(0.0, 0.08, sampleUV.y) * (1.0 - smoothstep(0.92, 1.0, sampleUV.y));
                float distFade = 1.0 - float(i) * 0.10;
                return vec4(hitColor, edgeFade * distFade * 0.85);
            }
        }
        currentRay += rayDir * stepSize;
        stepSize *= 1.25;
    }
    return vec4(0.0);
}

void main() {
    /* Snap to the exact texel center of the POINT-filtered depth map and record
     * sub-texel offset f in [-0.5, 0.5] for C1-smooth quadratic normal reconstruction. */
    vec2 texelCoord = fragTexCoord / u_texel;
    vec2 texelCenterUV = (floor(texelCoord) + 0.5) * u_texel;
    vec2 subF = texelCoord - (floor(texelCoord) + 0.5);

    float fluidDepth = textureLod(texture0, texelCenterUV, 0.0).r;
    float thicknessProxy = max(textureLod(u_thicknessTex, fragTexCoord, 0.0).r, 0.0);
    if (fluidDepth >= 0.99999 && thicknessProxy <= 0.0002) discard;

    /* Fetch the 4 exact cardinal neighbours once and reuse for fringe dilation,
     * quadratic sub-texel normal reconstruction, mask coverage, and curvature. */
    vec2 uvL = texelCenterUV - vec2(u_texel.x, 0.0);
    vec2 uvR = texelCenterUV + vec2(u_texel.x, 0.0);
    vec2 uvD = texelCenterUV - vec2(0.0, u_texel.y);
    vec2 uvU = texelCenterUV + vec2(0.0, u_texel.y);

    float depthLeft  = textureLod(texture0, uvL, 0.0).r;
    float depthRight = textureLod(texture0, uvR, 0.0).r;
    float depthDown  = textureLod(texture0, uvD, 0.0).r;
    float depthUp    = textureLod(texture0, uvU, 0.0).r;

    bool dilatedFringe = false;
    if (fluidDepth >= 0.99999) {
        dilatedFringe = true;
        fluidDepth = min(min(depthLeft, depthRight), min(depthDown, depthUp));
        if (fluidDepth >= 0.99999) discard;
    }

    /* Two-ring material identity search: 3x3 ring first (8 taps), outer 5x5 only on miss.
     * Single-material frames skip all identity fetches completely. */
    float rawSlot = float(u_singleMaterial);
    if (u_multipleMaterials != 0) {
        vec4 identity = textureLod(u_materialIdTex, texelCenterUV, 0.0);
        if (identity.r >= 0.99999) {
            float nearest = 1.0;
            for (int y = -1; y <= 1; y++) {
                for (int x = -1; x <= 1; x++) {
                    if (x == 0 && y == 0) continue;
                    vec4 candidate = textureLod(u_materialIdTex, texelCenterUV + vec2(x, y) * u_texel, 0.0);
                    if (candidate.r < nearest) { nearest = candidate.r; identity = candidate; }
                }
            }
            if (nearest >= 0.99999) {
                for (int y = -2; y <= 2; y++) {
                    for (int x = -2; x <= 2; x++) {
                        if (abs(x) <= 1 && abs(y) <= 1) continue;
                        vec4 candidate = textureLod(u_materialIdTex, texelCenterUV + vec2(x, y) * u_texel, 0.0);
                        if (candidate.r < nearest) { nearest = candidate.r; identity = candidate; }
                    }
                }
            }
        }
        rawSlot = identity.b;
    }

    int slot = clamp(int(rawSlot + 0.5), 0, LIQUID_MATERIAL_SLOTS - 1);
    float kernelRadius = u_materialKernels[slot] > 0.0 ? u_materialKernels[slot] : u_kernelRadius;
    vec3 materialBody = u_materialBody[slot].rgb;
    vec3 materialGlow = u_materialGlow[slot].rgb;
    vec3 materialSoft = u_materialSoft[slot].rgb;
    int liquidClass = int(u_materialBody[slot].a + 0.5);
    float emissionStrength = u_materialGlow[slot].a;
    float crustGain = u_materialSoft[slot].a;
    float materialIor = max(u_materialOptics[slot].x, 1.0001);
    float roughnessScale = max(u_materialOptics[slot].y, 0.01);
    float extraOpacityPerM = max(u_materialOptics[slot].z, 0.0);

    vec3 posCenter = ReconstructViewPosition(texelCenterUV, fluidDepth);
    vec3 positionView = ReconstructViewPosition(fragTexCoord, fluidDepth);
    vec3 V = abs(u_projection[2][3]) > 0.5 ? normalize(-positionView) : vec3(0.0, 0.0, 1.0);
    float fluidDistance = -positionView.z;

    float sceneDistanceAtSurface = 1e20;
    float intersectionVisibility = 1.0;
    if (u_hasSceneDepth != 0) {
        if (SampleSceneDistance(fragTexCoord, sceneDistanceAtSurface)) {
            float frontGap = sceneDistanceAtSurface - fluidDistance;
            if (frontGap <= -0.002) discard;
            intersectionVisibility = smoothstep(-0.002, 0.012, frontGap);
        }
    }

    bool hasL = depthLeft < 0.99999;
    bool hasR = depthRight < 0.99999;
    bool hasD = depthDown  < 0.99999;
    bool hasU = depthUp    < 0.99999;

    // A neighbouring sheet can be well inside a splat radius yet several
    // pixels behind the front. Bound slope by the projected footprint too.
    // For the symmetric frustum and orthographic cameras used by capture,
    // neighbouring pixels at the same depth differ only along one axis.
    float pixelW = abs(-u_projection[2][3] * fluidDistance + u_projection[3][3]);
    vec3 stepX = vec3(2.0 * u_texel.x * u_inverseProjection[0][0] * pixelW, 0.0, 0.0);
    vec3 stepY = vec3(0.0, 2.0 * u_texel.y * u_inverseProjection[1][1] * pixelW, 0.0);
    float pixelSize = max(max(length(stepX), length(stepY)), 1e-6);
    float maxJump = min(max(1.8 * kernelRadius, 0.025), pixelSize * 4.0);
    float centerDistTexel = -posCenter.z;

    float zLeft = hasL ? -ViewDistance(depthLeft) : posCenter.z;
    float zRight = hasR ? -ViewDistance(depthRight) : posCenter.z;
    float zDown = hasD ? -ViewDistance(depthDown) : posCenter.z;
    float zUp = hasU ? -ViewDistance(depthUp) : posCenter.z;

    bool validL = hasL && abs(-zLeft - centerDistTexel) <= maxJump;
    bool validR = hasR && abs(-zRight - centerDistTexel) <= maxJump;
    bool validD = hasD && abs(-zDown - centerDistTexel) <= maxJump;
    bool validU = hasU && abs(-zUp - centerDistTexel) <= maxJump;

    // Interpolate the slopes with a quadratic B-spline across all nine
    // samples. Opposite sides of a texel boundary use the same derivative.
    // Extrapolate the real one-sided slope where a neighbour is missing.
    float l = validL ? zLeft - posCenter.z : (validR ? posCenter.z - zRight : 0.0);
    float r = validR ? zRight - posCenter.z : -l;
    float d = validD ? zDown - posCenter.z : (validU ? posCenter.z - zUp : 0.0);
    float u = validU ? zUp - posCenter.z : -d;
    vec4 corners = vec4(l + d, r + d, l + u, r + u);
    if (validL && validR && validD && validU && !dilatedFringe) {
        vec4 raw = vec4(textureLod(texture0, uvL - vec2(0.0, u_texel.y), 0.0).r,
                        textureLod(texture0, uvR - vec2(0.0, u_texel.y), 0.0).r,
                        textureLod(texture0, uvL + vec2(0.0, u_texel.y), 0.0).r,
                        textureLod(texture0, uvR + vec2(0.0, u_texel.y), 0.0).r);
        vec4 dz = centerDistTexel - vec4(ViewDistance(raw.x), ViewDistance(raw.y),
                                        ViewDistance(raw.z), ViewDistance(raw.w));
        corners = mix(corners, dz, lessThan(abs(dz), vec4(maxJump)));
    }
    mat3 heights = mat3(corners.x, l, corners.z, d, 0.0, u, corners.y, r, corners.w);
    vec2 lo = 0.5 - subF;
    vec2 hi = 0.5 + subF;
    vec3 wx = vec3(0.5 * lo.x * lo.x, 0.75 - subF.x * subF.x, 0.5 * hi.x * hi.x);
    vec3 wy = vec3(0.5 * lo.y * lo.y, 0.75 - subF.y * subF.y, 0.5 * hi.y * hi.y);
    float dzdx = dot(wy, heights * vec3(-lo.x, -2.0 * subF.x, hi.x));
    float dzdy = dot(vec3(-lo.y, -2.0 * subF.y, hi.y), heights * wx);
    vec2 slope = vec2(dzdx, dzdy) / pixelSize;
    slope *= inversesqrt(1.0 + dot(slope, slope) * 0.25);
    vec3 ray = (abs(u_projection[2][3]) > 0.5) ? posCenter / posCenter.z : vec3(0.0, 0.0, 1.0);
    vec3 dx = stepX + ray * (pixelSize * slope.x);
    vec3 dy = stepY + ray * (pixelSize * slope.y);

    vec3 nCross = cross(dx, dy);
    float nLen2 = dot(nCross, nCross);
    vec3 N = (nLen2 > 1e-12) ? (nCross * inversesqrt(nLen2)) : V;
    if (dot(N, V) < 0.0) N = -N;

    float kernelThickness = DecodeOpticalThickness(thicknessProxy);
    float mediumOpacity = 1.0 - exp(-extraOpacityPerM * LIQUID_REFERENCE_DEPTH_M);
    bool conductor = (liquidClass == LIQUID_CLASS_CONDUCTOR);
    bool emissive = (liquidClass == LIQUID_CLASS_EMISSIVE);

    /* Apply organic dynamic wave perturbation (skipped on molten crust, subtle on mercury). */
    mat3 viewToWorld3 = mat3(u_viewToWorld);
    vec3 worldPosition = (u_viewToWorld * vec4(positionView, 1.0)).xyz;
    vec3 worldNormal = normalize(viewToWorld3 * N);
    if (!emissive) {
        float waveGain = conductor ? 0.012 : 0.080 * (1.0 - smoothstep(0.32, 6.0, extraOpacityPerM));
        worldNormal = LiquidWaterNormal(worldNormal, worldPosition, u_time, u_qualityTier, waveGain);
        N = normalize(worldNormal * viewToWorld3);
        if (dot(N, V) < 0.0) { N = -N; worldNormal = -worldNormal; }
    }

    float ndv = clamp(dot(N, V), 0.0, 1.0);
    float oneMinusNdv = 1.0 - ndv;
    float insideCount = float(hasL) + float(hasR) + float(hasD) + float(hasU);
    float maskCoverage = dilatedFringe ? (0.25 * insideCount)
                                       : (0.5 + 0.125 * insideCount);

    float thicknessCoverage = smoothstep(0.0, 1.35 * kernelRadius, kernelThickness);
    float geometricCoverage = dilatedFringe ? (thicknessCoverage * 0.85)
                                            : clamp(0.65 + 0.35 * thicknessCoverage, 0.0, 1.0);
    float surfaceCoverage = geometricCoverage * intersectionVisibility * maskCoverage;

    float sceneGap = 1.0;
    float waterColumnDepth = kernelThickness;
    if (sceneDistanceAtSurface < 1e19) {
        float depthGap = max(sceneDistanceAtSurface - fluidDistance, 0.0);
        sceneGap = depthGap;
        waterColumnDepth = min(kernelThickness, max(0.022, depthGap * 1.25));
    }

    float opticalPath = min(waterColumnDepth / max(ndv, 0.22),
                            LIQUID_REFERENCE_DEPTH_M * 2.5);
    float airborneWeight = smoothstep(0.070, 0.220, sceneGap);

    bool clearWater = u_materialOptics[slot].w > 0.5 && !conductor && !emissive;
    vec3 L = normalize(u_sunDirectionView);
    float ndl = max(dot(N, L), 0.0);
    vec3 sunDirWorld = normalize(viewToWorld3 * L);
    vec3 viewWorld = normalize(viewToWorld3 * V);
    vec3 ambient = mix(u_groundAmbient, u_skyAmbient, clamp(worldNormal.y * 0.5 + 0.5, 0.0, 1.0));
    vec3 dielectricF0 = vec3(IorToF0(materialIor));
    vec3 specularF0 = conductor ? materialBody : dielectricF0;
    float blinnGate = conductor ? 0.0 : 1.0;
    float roughness, lobeScale;
    vec3 transmittance, base, specular;
    float surfaceNoise = 0.5;
    LiquidWaterLight waterLight;
    if (clearWater) {
        waterLight = LiquidWaterShade(worldNormal, viewWorld, sunDirWorld, u_sunColor,
                                     u_skyAmbient, u_groundAmbient, materialBody, materialGlow,
                                     materialSoft, waterColumnDepth, materialIor, extraOpacityPerM, roughnessScale);
        transmittance = waterLight.transmission;
    } else {
        float materialPeak = max(max(materialBody.r, materialBody.g), max(materialBody.b, 0.001));
        vec3 materialTransmission = mix(vec3(1.0), clamp(materialBody / materialPeak, vec3(0.24), vec3(1.0)), 0.58);
        vec3 absorption = -log(materialTransmission) / (LIQUID_REFERENCE_DEPTH_M * 1.55)
                        + vec3(LIQUID_TURBIDITY_PER_M + extraOpacityPerM * 0.65);
        transmittance = exp(-absorption * opticalPath);
    }
    float maxTransmittance = max(max(transmittance.r, transmittance.g), transmittance.b);
    vec3 refractedScene = ambient;
    if (!conductor && !emissive && maxTransmittance > 0.015) {
        vec2 refractOffset = LiquidRefractOffset(V, N, materialIor, opticalPath, u_sceneTexel);
        vec2 refractUV = clamp(fragTexCoord + refractOffset, u_sceneTexel, vec2(1.0) - u_sceneTexel);

        int sampleClass = ClassifyRefractSample(refractUV, sceneDistanceAtSurface, fluidDistance);
        if (sampleClass == 0) {
            /* Foreground occluder: reject refraction offset completely to avoid character bleed. */
            refractUV = fragTexCoord;
            refractOffset = vec2(0.0);
        } else if (sampleClass == 1) {
            refractUV = mix(refractUV, fragTexCoord, 0.70);
            refractOffset *= 0.30;
        }

        if (u_qualityTier >= 2 && airborneWeight < 0.5 && sampleClass != 0) {
            vec2 dispersion = refractOffset * mix(0.018, 0.045, oneMinusNdv);
            vec2 refractUVRed = clamp(refractUV + dispersion, u_sceneTexel, vec2(1.0) - u_sceneTexel);
            vec2 refractUVBlue = clamp(refractUV - dispersion, u_sceneTexel, vec2(1.0) - u_sceneTexel);
            refractedScene.r = textureLod(u_sceneTex, refractUVRed, 0.0).r;
            refractedScene.g = textureLod(u_sceneTex, refractUV, 0.0).g;
            refractedScene.b = textureLod(u_sceneTex, refractUVBlue, 0.0).b;
        } else {
            refractedScene = textureLod(u_sceneTex, refractUV, 0.0).rgb;
        }
    }

    if (clearWater) {
        base = refractedScene * transmittance + waterLight.radiance;
        // Recover the thin meniscus where the bilateral fit flattens against
        // empty space. The rim follows silhouette coverage, never depth steps.
        float rim = (1.0 - maskCoverage) * smoothstep(0.004, 0.05, kernelThickness);
        base = mix(base, materialSoft, min(0.58, 1.45 * rim));
        roughness = waterLight.roughness;
        lobeScale = waterLight.lobeScale;
        specular = vec3(0.0);
        if (u_qualityTier >= 2 && waterLight.fresnel > 0.10 && airborneWeight < 0.45) {
            vec4 hit = TraceSSR(positionView, reflect(-V, N));
            base += (hit.rgb - waterLight.reflection) * (hit.a * waterLight.fresnel);
        }
    } else {
        vec3 waterScatterColor = mix(materialBody, materialGlow, 0.28);
        vec3 illumination = ambient + u_sunColor * (0.14 + 0.34 * ndl);
        vec3 transmitted = (!conductor && !emissive) ? (refractedScene * transmittance) : vec3(0.0);
        float illuminationEnergy = dot(illumination, vec3(0.2126, 0.7152, 0.0722));
        float backgroundScatter = 1.0 - dot(transmittance, vec3(0.2126, 0.7152, 0.0722));
        float scatterAmount = clamp(0.18 + 0.65 * backgroundScatter, 0.0, 1.0);

        float grazingWeight = mix(mix(0.22, 1.0, pow(oneMinusNdv, 1.5)), 1.0, mediumOpacity);
        float suspendedScatter = mix(0.22, 1.0, mediumOpacity);
        vec3 inScatter = waterScatterColor * scatterAmount * (0.07 + illuminationEnergy * 0.14)
                       * grazingWeight * suspendedScatter;
        inScatter += materialBody * illumination * (0.20 + 0.80 * ndl) * mediumOpacity * 0.75;


        /* Backlit Subsurface Scattering & internal caustic web (only for clear/translucent dielectrics). */
        if (!conductor) {
            if (!emissive) {
                float sssFactor = pow(oneMinusNdv, 2.2) * exp(-waterColumnDepth * 0.55);
                float forwardSSS = pow(clamp(dot(-viewWorld, sunDirWorld + worldNormal * 0.45), 0.0, 1.0), 2.4);
                vec3 sssColor = materialGlow * (sssFactor * 0.30 + forwardSSS * 0.32 +
                                                max(0.0, worldNormal.y) * 0.08 +
                                                0.04 * exp(-waterColumnDepth * 0.9))
                              * (1.0 - mediumOpacity * 0.65);
                inScatter += sssColor;

                if (mediumOpacity < 0.92 && kernelThickness > 0.012 && u_qualityTier >= 1) {
                    float causticFbm = fbm2(worldPosition.xz * 2.2 - vec2(u_time * 1.45, u_time * 1.05));
                    float internalCaustics = smoothstep(0.48, 0.76, causticFbm)
                                           * smoothstep(0.012, 0.08, kernelThickness)
                                           * (1.0 - mediumOpacity * 0.75);
                    inScatter += mix(materialGlow, vec3(0.55, 0.95, 1.0), 0.45)
                               * (internalCaustics * 0.26 * (0.35 + illuminationEnergy));
                }
            } else {
                inScatter *= 0.35;
            }
        }

        vec3 fresnel = FresnelSchlick(ndv, dielectricF0);
        float volumeWeight = smoothstep(0.016, 0.095, kernelThickness);
        vec3 visibleFresnel = clamp(max(fresnel, vec3(pow(oneMinusNdv, 3.2) * 0.52)) * mix(0.08, 1.0, volumeWeight),
                                    vec3(0.0), vec3(1.0));

        float rimStrength = (oneMinusNdv * oneMinusNdv) * smoothstep(0.012, 0.10, kernelThickness);
        vec3 rimLight = conductor ? vec3(0.0)
                                  : materialGlow * rimStrength * (0.12 + 0.55 * illuminationEnergy)
                                    * (0.30 + 0.70 * ndl);

        vec3 reflectedWorld = reflect(-viewWorld, worldNormal);
        float skyReflection = conductor ? smoothstep(-0.045, 0.045, reflectedWorld.y)
                                        : smoothstep(-0.18, 0.62, reflectedWorld.y);
        float skyLuma = dot(u_skyAmbient, vec3(0.2126, 0.7152, 0.0722));
        vec3 skyReflectionColor = max(u_skyAmbient * 1.45, vec3(0.24, 0.38, 0.48))
                                + materialGlow * 0.55 * clamp(1.0 - skyLuma, 0.0, 1.0);
        vec3 reflection;
        if (conductor) {
            float up = reflectedWorld.y;
            vec3 zenith     = u_skyAmbient * 1.5;
            vec3 horizonSky = u_skyAmbient * 4.0 + materialSoft * 0.08;
            vec3 skyColor   = mix(horizonSky, zenith, smoothstep(0.02, 0.85, up));
            vec3 floorColor = u_groundAmbient * mix(1.15, 0.55, (1.0 - smoothstep(-0.75, 0.0, up)))
                            + u_skyAmbient * 0.22;
            reflection = mix(floorColor, skyColor, skyReflection);

            float bands = 0.82 + 0.18 * sin(up * 11.0 + 1.7) * sin(up * 4.3 - 0.6);
            reflection *= bands;

            float bandBase = 1.0 - min(abs(up) * 7.0, 1.0);
            reflection += materialSoft * (bandBase * bandBase * bandBase) * 1.05;

            float sunDisc = pow(max(dot(reflectedWorld, sunDirWorld), 0.0), 260.0);
            reflection += u_sunColor * sunDisc * 2.4;
        } else {
            reflection = mix(u_groundAmbient * 0.68, skyReflectionColor, skyReflection);
            float horBase = 1.0 - abs(reflectedWorld.y);
            float horizonReflection = horBase * horBase * horBase;
            reflection += materialSoft * (0.045 + horizonReflection * 0.10);
        }

        /* Skip SSR for rough matte surfaces (mud, lava crust) where reflections are diffuse. */
        float visibleFresnelLuma = max(max(visibleFresnel.r, visibleFresnel.g), visibleFresnel.b);
        float ssrWeight = conductor ? 1.0 : visibleFresnelLuma;
        if (u_qualityTier >= 2 && !emissive && roughnessScale < 1.8 &&
            ssrWeight > 0.10 && airborneWeight < 0.45) {
            vec3 rayDirView = reflect(-V, N);
            vec4 ssrHit = TraceSSR(positionView, rayDirView);
            if (ssrHit.a > 0.0) {
                reflection = mix(reflection, ssrHit.rgb, ssrHit.a);
            }
        }

        if (!conductor) {
            vec3 localReflectionFill = mix(refractedScene, u_skyAmbient, 0.30) * 0.42;
            float lowerHemisphere = 1.0 - skyReflection;
            reflection = mix(reflection, max(reflection, localReflectionFill), airborneWeight * lowerHemisphere);
        }
        vec3 dielectricBase = mix(transmitted + inScatter, reflection, visibleFresnel);

        surfaceNoise = emissive
                           ? fbm3(worldPosition * 2.7 + vec3(0.0, u_time * 0.35, 0.0))
                           : (0.5 + 0.25 * (sin(worldPosition.x * 5.3 + u_time * 1.4) +
                                            cos(worldPosition.z * 4.9 - u_time * 1.1)));
        float authoredRoughness = clamp(mix(0.110, 0.170, surfaceNoise) * roughnessScale, 0.03, 0.98);
        roughness = NormalFilteredRoughness(N, authoredRoughness);
        lobeScale = BlinnExponentScale(authoredRoughness, roughness);

        vec3 sunHalf = normalize(V + L);
        float sunNdh = max(dot(N, sunHalf), 0.0);
        float broadExponent = 24.0 * lobeScale;
        float glintExponent = 72.0 * lobeScale;
        float broadSunLobe = pow(sunNdh, broadExponent) * 0.16 * ((broadExponent + 2.0) / 26.0);
        float sharpGlint = pow(sunNdh, glintExponent) * 0.65 * ((glintExponent + 2.0) / 74.0);

        /* Smooth terminator on GGX BRDF (ndl) + stylized dielectric sparkle glint. */
        vec3 sunBrdf = WaterSpecularBRDF(N, V, L, roughness, specularF0) * ndl;
        vec3 sunStylized = vec3((broadSunLobe + sharpGlint) * blinnGate) * (0.20 + 0.80 * ndl) * smoothstep(0.0, 0.08, ndl);
        specular = u_sunColor * (sunBrdf + sunStylized);

        /* Secondary Qi rim / opposing glint specular highlight (Dual Wet GGX effect). */
        if (!conductor && !emissive) {
            vec3 qiLightView = normalize(vec3(-L.x * 0.85, 0.68, -L.z * 0.85));
            vec3 qiHalf = normalize(V + qiLightView);
            float qiNdh = max(dot(N, qiHalf), 0.0);
            float qiGlint = (pow(qiNdh, 56.0 * lobeScale) * 0.35 + pow(qiNdh, 120.0 * lobeScale) * 0.25)
                          * smoothstep(0.016, 0.085, kernelThickness);
            specular += materialGlow * qiGlint * (0.35 + 0.65 * illuminationEnergy);
        }

        base = conductor ? reflection * FresnelSchlick(ndv, specularF0) : dielectricBase + rimLight;
    }

    for (int i = 0; i < LIQUID_POINT_LIGHTS; i++) {
        if (i >= u_pointLightCount) break;
        vec3 toLight = u_pointLightPosRadius[i].xyz - positionView;
        float distSq = dot(toLight, toLight);
        float invRadius = 1.0 / max(u_pointLightPosRadius[i].w, 0.001);
        float radiusSq = u_pointLightPosRadius[i].w * u_pointLightPosRadius[i].w;
        if (distSq >= radiusSq) continue;
        float distanceToLight = sqrt(distSq);
        float attenuation = 1.0 - distanceToLight * invRadius;
        attenuation *= attenuation;
        vec3 pointL = toLight / max(distanceToLight, 0.001);
        float pointNdl = max(dot(N, pointL), 0.0);
        if (pointNdl <= 0.0) continue;
        vec3 pointHalf = normalize(V + pointL);
        float pointExponent = 44.0 * lobeScale;
        float broadPointLobe = pow(max(dot(N, pointHalf), 0.0), pointExponent)
                             * 0.070 * ((pointExponent + 2.0) / 46.0);
        specular += u_pointLightColor[i].rgb * (WaterSpecularBRDF(N, V, pointL, roughness, specularF0) * 1.12
                                                + vec3(broadPointLobe * blinnGate)) * pointNdl * attenuation * 1.55;
    }

    /* Shoreline wetness & wave crest foam: completely skipped for lava/liquid metal,
     * and skips 2x FBM noise evaluation on calm interior pixels where foamWeight == 0. */
    vec3 foam = vec3(0.0);
    if (!emissive && crustGain > 0.001) {
        float shoreline = 0.0;
        // No shoreline can form beyond the near-contact band. Keep the
        // four gradient reads out of the airborne and deep-water paths.
        if (sceneGap < 0.070 && kernelThickness > 0.018) {
            float thicknessL = DecodeOpticalThickness(textureLod(u_thicknessTex, fragTexCoord - vec2(u_texel.x, 0.0), 0.0).r);
            float thicknessR = DecodeOpticalThickness(textureLod(u_thicknessTex, fragTexCoord + vec2(u_texel.x, 0.0), 0.0).r);
            float thicknessD = DecodeOpticalThickness(textureLod(u_thicknessTex, fragTexCoord - vec2(0.0, u_texel.y), 0.0).r);
            float thicknessU = DecodeOpticalThickness(textureLod(u_thicknessTex, fragTexCoord + vec2(0.0, u_texel.y), 0.0).r);
            float thicknessGradient = length(vec2(thicknessR - thicknessL, thicknessU - thicknessD)) * 0.5;
            shoreline = smoothstep(0.004, 0.030, thicknessGradient)
                      * (1.0 - smoothstep(0.010, 0.070, sceneGap))
                      * smoothstep(0.018, 0.080, kernelThickness);
        }

        /* Mirror invalid/disjoint neighbours using the exact post-jump valid flags
         * so silhouettes never create fake curvature foam rings. */
        float zC = centerDistTexel;
        float zL = validL ? -zLeft : (validR ? (2.0 * zC - (-zRight)) : zC);
        float zR = validR ? -zRight : (validL ? (2.0 * zC - (-zLeft)) : zC);
        float zD = validD ? -zDown : (validU ? (2.0 * zC - (-zUp)) : zC);
        float zU = validU ? -zUp : (validD ? (2.0 * zC - (-zDown)) : zC);
        float surfaceLaplacian = abs(zL + zR + zD + zU - 4.0 * zC);

        float curvature = smoothstep(0.0012, 0.010, surfaceLaplacian);
        float crest = curvature * smoothstep(0.025, 0.085, kernelThickness)
                    * (1.0 - smoothstep(0.16, 0.30, kernelThickness)) * 0.62
                    * mix(1.0, 0.16, airborneWeight);
        float rawFoam = max(shoreline, crest);
        if (rawFoam > 0.001) {
            float foamPattern = LiquidFoamPattern(worldPosition, u_time, u_qualityTier);
            float foamMask = clamp(rawFoam * foamPattern, 0.0, 0.78);
            if (clearWater) {
                base = mix(base, LiquidFoamColor(materialSoft, dot(N, L)), clamp(foamMask * crustGain, 0.0, 1.0));
            } else {
                vec3 foamColor = mix(materialSoft, vec3(1.0), 0.20);
                foam = foamColor * foamMask * (0.38 + 0.62 * dot(ambient, vec3(0.333333))) * crustGain;
            }
        }
    }

    vec3 emission = vec3(0.0);
    float crustMask = 0.0;
    if (emissive && emissionStrength > 0.0) {
        float emissionDepth = 1.0 - exp(-(0.693147 / LIQUID_REFERENCE_DEPTH_M) * opticalPath);
        float crustPlates = fbm3(worldPosition * 7.0 + vec3(0.0, u_time * 0.18, 0.0));
        float crustDetail = (u_qualityTier >= 1)
                          ? fbm3(worldPosition * 19.0 - vec3(0.0, u_time * 0.11, 0.0))
                          : crustPlates;
        crustMask = smoothstep(0.40, 0.57, crustPlates * 0.78 + crustDetail * 0.22) * crustGain;

        float heat = emissionDepth * (1.0 - 0.92 * crustMask);
        float core = smoothstep(0.42, 0.88, heat);
        float whiteHot = smoothstep(0.76, 0.98, heat);
        vec3 emissionColor = mix(mix(materialBody, materialGlow, core), materialSoft, whiteHot * 0.65);
        emission = emissionColor * heat * emissionStrength;
    } else if (liquidClass == LIQUID_CLASS_DIELECTRIC && emissionStrength > 0.0) {
        /* Volumetric bioluminescent / toxic glow for Poison and glowing dielectrics. */
        float bioDepth = 1.0 - exp(-(1.15 / LIQUID_REFERENCE_DEPTH_M) * opticalPath);
        float bioPulse = 0.88 + 0.12 * sin(u_time * 2.6 + surfaceNoise * 4.5);
        emission = materialGlow * (bioDepth * emissionStrength * bioPulse * (0.45 + 0.55 * oneMinusNdv));
    }

    if (emissive) specular *= (1.0 - 0.80 * crustMask);

    vec3 water = base + specular + foam + emission;
    finalColor = VFX_ResolveBody(water, 1.0, surfaceCoverage);
}
