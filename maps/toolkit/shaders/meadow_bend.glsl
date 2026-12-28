// Both the visible ribbon, its shadow, and the TAA velocity pass use this deformed centreline.
void MeadowBendAt(inout vec3 spineCenter, vec3 rootLocal, vec3 rootWorld, vec2 bladeWindUV,
                  float evalTime, sampler2D interMap, vec2 interCenter, int interEnabled,
                  out vec2 windBend, out float dispLen, out float maxAllowedBend)
{
    float h = bladeWindUV.y;
    float windCompliance = 1.0;
    if ((u_grassStateParams.x + u_grassStateParams.y) > 0.0001 || u_grassBurnZoneCount > 0) {
        vec2 grassState = GrassEvaluateLocalState(rootWorld);
        if (dot(grassState, grassState) > 1e-5) {
            GrassApplyVertexMorphology(spineCenter, rootLocal, h, grassState, windCompliance);
        }
    }

    float bladeSpanY = max(spineCenter.y - rootLocal.y, 0.0);
    float bladeHeightEst = max(bladeSpanY / max(h, 0.25), 0.10);
    float rootMask = h * (0.42 + 0.58 * h);
    // Natural per-blade stiffness diversity so neighboring blades sweep organically instead of like rigid combs.
    float bladeStiffness = 0.72 + 0.44 * fract(bladeWindUV.x * 13.37 + rootWorld.x * 0.17 + rootWorld.z * 0.11);
    maxAllowedBend = min(
        max(u_interactionMaxBend * u_natureWindResponse.w * windCompliance, 0.001),
        bladeHeightEst * 0.58);

    windBend = NatureVegetationWindBend(
        rootWorld, bladeWindUV, evalTime, u_windStrength * windCompliance * bladeStiffness, maxAllowedBend);

    // Sculpt broad rolling wind-gust waves along the live Core Wind vector so calm troughs relax upright
    // while sweeping crests bow into luminous waves. Strictly zero when Core Wind is zero.
    float rawWindSq = dot(windBend, windBend);
    if (rawWindSq > 1e-8) {
        vec2 wDir = windBend * inversesqrt(rawWindSq);
        float waveCoord = dot(rootWorld.xz, wDir) * 0.22 - evalTime * (0.85 + 0.30 * min(u_windStrength, 2.0));
        float crossCoord = dot(rootWorld.xz, vec2(-wDir.y, wDir.x)) * 0.13;
        float gustWave = 0.5 + 0.5 * sin(waveCoord + 1.35 * sin(crossCoord + 0.6));
        windBend *= mix(0.36, 1.12, gustWave * gustWave);
    }

    float trampleAmt = 0.0;
    // Local blast impulses and trample map only apply to close/mid grass (LOD 0 & LOD 1)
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

    float effectiveMaxBend = maxAllowedBend * (1.0 + 0.28 * trampleAmt);
    float rawBendSq = dot(windBend, windBend);
    float rawBendLen = 0.0;
    if (rawBendSq > effectiveMaxBend * effectiveMaxBend) {
        // Clamp using squared length; no sqrt + separate division.
        windBend *= effectiveMaxBend * inversesqrt(rawBendSq);
        rawBendLen = effectiveMaxBend;
    } else if (rawBendSq > 1e-10) {
        rawBendLen = sqrt(rawBendSq);
    }

    vec2 dispXZ = windBend * rootMask;
    dispLen = rawBendLen * rootMask;
    float bendRatio = clamp(dispLen / bladeHeightEst, 0.0, 0.72);
    spineCenter.xz += dispXZ;
    spineCenter.y   = rootLocal.y + bladeSpanY * (1.0 - (0.32 + 0.26 * trampleAmt) * bendRatio * h);
}

void MeadowBend(inout vec3 spineCenter, vec3 rootLocal, vec3 rootWorld, vec2 bladeWindUV,
                out vec2 windBend, out float dispLen, out float maxAllowedBend)
{
    MeadowBendAt(spineCenter, rootLocal, rootWorld, bladeWindUV,
                 u_time, u_interactionMap, u_interactionCenter, u_interactionEnabled,
                 windBend, dispLen, maxAllowedBend);
}
