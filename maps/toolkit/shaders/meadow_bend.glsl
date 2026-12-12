// Both the visible ribbon and its shadow use this deformed centreline.
void MeadowBend(inout vec3 spineCenter, vec3 rootLocal, vec3 rootWorld, vec2 bladeWindUV,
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
    float bladeHeightEst = max(bladeSpanY / max(h, 0.25), 0.22);
    float rootMask = h * (0.42 + 0.58 * h);
    maxAllowedBend = min(
        max(u_interactionMaxBend * u_natureWindResponse.w * windCompliance, 0.001),
        bladeHeightEst * 0.58);

    windBend = NatureVegetationWindBend(
        rootWorld, bladeWindUV, u_time, u_windStrength * windCompliance, maxAllowedBend);

    // Local blast impulses and trample map only apply to close/mid grass (LOD 0 & LOD 1)
    if (u_geometryLod < 2) {
        windBend += NatureDominantWindImpact(rootWorld) * (u_natureWindResponse.w * windCompliance);

        if (u_interactionEnabled != 0 && u_interactionWorldSize > 0.0001) {
            vec2 uvOffset = (rootWorld.xz - u_interactionCenter) / u_interactionWorldSize;
            float maxAxis = max(abs(uvOffset.x), abs(uvOffset.y));
            if (maxAxis < 0.5) {
                vec2 interactionUV = uvOffset + 0.5;
                vec3 interactionSample = textureLod(u_interactionMap, interactionUV, 0.0).rgb;
                vec2 pushDirection = interactionSample.rg * 2.0 - 1.0;
                float edgeFeather = clamp((0.50 - maxAxis) * 12.5, 0.0, 1.0);
                edgeFeather *= edgeFeather * (3.0 - 2.0 * edgeFeather);
                windBend += pushDirection * (interactionSample.b * edgeFeather * maxAllowedBend);
            }
        }
    }

    float rawBendSq = dot(windBend, windBend);
    float rawBendLen = 0.0;
    if (rawBendSq > maxAllowedBend * maxAllowedBend) {
        // Clamp using squared length; no sqrt + separate division.
        windBend *= maxAllowedBend * inversesqrt(rawBendSq);
        rawBendLen = maxAllowedBend;
    } else if (rawBendSq > 1e-10) {
        rawBendLen = sqrt(rawBendSq);
    }

    vec2 dispXZ = windBend * rootMask;
    dispLen = rawBendLen * rootMask;
    float bendRatio = clamp(dispLen / bladeHeightEst, 0.0, 0.60);
    spineCenter.xz += dispXZ;
    spineCenter.y   = rootLocal.y + bladeSpanY * (1.0 - 0.32 * bendRatio * h);
}
