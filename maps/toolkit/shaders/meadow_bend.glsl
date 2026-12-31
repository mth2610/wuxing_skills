// Shared meadow deformation for visible ribbon, shadow caster, and TAA velocity pass.
// Uses asymmetric wind-gust wave LUT (u_windWaveMap) and arc-length-conserved circular-arc
// vertical projection ported from Bach-Lau-Song.html. Strictly zero when Core Wind is zero.
void MeadowBendAt(inout vec3 spineCenter, vec3 rootLocal, vec3 rootWorld, vec2 bladeWindUV,
                  float evalTime, sampler2D interMap, vec2 interCenter, int interEnabled,
                  out vec2 windBend, out float dispLen, out float maxAllowedBend,
                  out float waveShimmer)
{
    float h = bladeWindUV.y;
    waveShimmer = 0.0;
    float windCompliance = 1.0;
#ifndef NATURE_NO_GRASS_STATE
    if ((u_grassStateParams.x + u_grassStateParams.y) > 0.0001 || u_grassBurnZoneCount > 0) {
        vec2 grassState = GrassEvaluateLocalState(rootWorld);
        if (dot(grassState, grassState) > 1e-5) {
            GrassApplyVertexMorphology(spineCenter, rootLocal, h, grassState, windCompliance);
        }
    }
#endif

    float bladeSpanY = max(spineCenter.y - rootLocal.y, 0.0);
    float bladeHeightEst = max(bladeSpanY / max(h, 0.25), 0.10);
    // Keep basal stems rooted in their 360-deg rosette while upper blades flex supplely.
    float rootMask = h * h * (0.68 + 0.32 * h);
    vec2 clumpCell = floor(rootWorld.xz * 0.65);
    float clumpStiffHash = fract(52.9829189 * fract(dot(clumpCell, vec2(0.06711056, 0.00583715))));
    float bladeStiffHash = fract(bladeWindUV.x * 13.37 + rootWorld.x * 0.17 + rootWorld.z * 0.11);
    float bladeStiffness = mix(0.56, 1.32, clumpStiffHash * 0.62 + bladeStiffHash * 0.38);
    maxAllowedBend = min(
        max(u_interactionMaxBend * u_natureWindResponse.w * windCompliance, 0.001),
        bladeHeightEst * 0.48);

    windBend = NatureVegetationWindBend(
        rootWorld, bladeWindUV, evalTime, u_windStrength * windCompliance * bladeStiffness, maxAllowedBend);

    // Modulate rolling gust waves strictly along live Core Wind (zero motion & shimmer when wind is zero).
    float rawWindSq = dot(windBend, windBend);
    if (rawWindSq > 1e-8) {
        float rawWindLen = sqrt(rawWindSq);
        vec2 wDir = windBend / rawWindLen;
        vec2 wPerp = vec2(-wDir.y, wDir.x);
        if (u_windWaveEnabled != 0) {
            float waveSpeed = clamp(length(u_windBaseVelocity.xz), 1.8, 7.5);
            vec4 gust = MeadowSampleGustWave(rootWorld.xz, wDir, evalTime, waveSpeed);
            // Stalk responds with R, tips trail behind with G, leeward eddies swirl with A.
            float lag = clamp(0.10 + 0.73 * h, 0.0, 1.0);
            float pressure = mix(gust.r, gust.g, lag);
            float gustGain = mix(0.22, 1.38, pressure);
            float eddy = (gust.a - 0.5) * 0.52 + (clumpStiffHash - 0.5) * 0.24;
            windBend = (wDir * gustGain + wPerp * eddy) * rawWindLen;
            // Drive crest shimmer from physical deflection ratio so gentle maps (windStrength~0.09)
            // still show sweeping Bach-Lau-Song wave ribbons while zero wind gives strictly 0.
            float physWindAct = clamp(rawWindLen / max(bladeHeightEst * 0.16, 0.05), 0.0, 1.15);
            waveShimmer = clamp((gust.b - 0.24) * 1.35 * physWindAct, -0.24, 1.10);
        } else {
            float waveCoord = dot(rootWorld.xz, wDir) * 0.22 - evalTime * (0.85 + 0.30 * min(u_windStrength, 2.0))
                            + (clumpStiffHash - 0.5) * 1.15;
            float crossCoord = dot(rootWorld.xz, wPerp) * 0.13;
            float gustWave = 0.5 + 0.5 * sin(waveCoord + 1.35 * sin(crossCoord + 0.6));
            float crossFlutter = (clumpStiffHash - 0.5) * 0.44;
            windBend = (windBend + wPerp * (rawWindLen * crossFlutter)) * mix(0.14, 0.82, gustWave * gustWave);
            waveShimmer = (gustWave * gustWave - 0.22) * clamp(u_windStrength * windCompliance, 0.0, 1.0);
        }
    }

    float trampleAmt = 0.0;
    if (u_geometryLod < 2) {
        windBend += NatureDominantWindImpact(rootWorld) * (u_natureWindResponse.w * windCompliance);

        if (interEnabled != 0 && u_interactionWorldSize > 0.0001) {
            vec2 uvOffset = (rootWorld.xz - interCenter) / u_interactionWorldSize;
            float maxAxis = max(abs(uvOffset.x), abs(uvOffset.y));
            if (maxAxis < 0.5) {
                vec2 interactionUV = uvOffset + 0.5;
                vec3 interactionSample = textureLod(interMap, interactionUV, 0.0).rgb;
                vec2 pushDirection = interactionSample.rg * 2.0 - 1.0;
                float edgeFeather = clamp((0.50 - maxAxis) * 12.5, 0.0, 1.0);
                edgeFeather *= edgeFeather * (3.0 - 2.0 * edgeFeather);
                trampleAmt = interactionSample.b * edgeFeather;
                windBend += pushDirection * (trampleAmt * maxAllowedBend * 1.45);
            }
        }
    }

    float effectiveMaxBend = maxAllowedBend * (1.0 + 0.30 * trampleAmt);
    float rawBendSq = dot(windBend, windBend);
    float rawBendLen = 0.0;
    if (rawBendSq > effectiveMaxBend * effectiveMaxBend) {
        windBend *= effectiveMaxBend * inversesqrt(rawBendSq);
        rawBendLen = effectiveMaxBend;
    } else if (rawBendSq > 1e-10) {
        rawBendLen = sqrt(rawBendSq);
    }

    // Arc-length-conserved circular-arc projection (zero trig, prevents linear blade stretching).
    vec2 dispXZ = windBend * rootMask;
    dispLen = rawBendLen * rootMask;
    float bendAngle = clamp(rawBendLen / bladeHeightEst, 0.0, 1.05) * (1.0 + 0.32 * trampleAmt);
    float hScale, zScale;
    MeadowCircularArcFactors(h, bendAngle * bendAngle, hScale, zScale);
    spineCenter.xz += dispXZ * mix(1.0, zScale / max(h * 0.5, 0.05), 0.35);
    spineCenter.y   = rootLocal.y + bladeSpanY * clamp(hScale * (1.0 - 0.16 * trampleAmt * h), 0.42, 1.0);
}

void MeadowBend(inout vec3 spineCenter, vec3 rootLocal, vec3 rootWorld, vec2 bladeWindUV,
                out vec2 windBend, out float dispLen, out float maxAllowedBend,
                out float waveShimmer)
{
    MeadowBendAt(spineCenter, rootLocal, rootWorld, bladeWindUV,
                 u_time, u_interactionMap, u_interactionCenter, u_interactionEnabled,
                 windBend, dispLen, maxAllowedBend, waveShimmer);
}
