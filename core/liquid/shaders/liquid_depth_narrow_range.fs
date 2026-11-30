#version 330

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;
uniform vec2 u_texel;
uniform vec2 u_direction;
uniform float u_kernelRadius;
uniform sampler2D u_materialIdTex;
uniform float u_materialKernels[6];
uniform int u_multipleMaterials;

/* 1 when texture0 is the RAW capture (RGBA32F carrying material slot in .b).
 * Round 0 pass 0 reads the capture; later passes read single-channel smoothed depth. */
uniform int u_sourceCarriesMaterial;
uniform int u_filterRadius;
uniform int u_fillHoles;
uniform sampler2D u_occupancyTex;
uniform int u_useOccupancy;
/* 0 = separable 1D Narrow-Range pass (run H + V by host), 1 = true 2D kernel. */
uniform int u_filter2D;
#define LIQUID_FILTER2D_MAX_RADIUS 10
uniform mat4 u_projection;
uniform mat4 u_inverseProjection;

/* Analytical Z/W evaluation (2 MADs instead of full mat4*vec4). */
float ViewDistance(float deviceDepth) {
    float ndcZ = deviceDepth * 2.0 - 1.0;
    float viewZ = u_inverseProjection[2][2] * ndcZ + u_inverseProjection[3][2];
    float viewW = u_inverseProjection[2][3] * ndcZ + u_inverseProjection[3][3];
    float invW = (viewW >= 0.0 ? 1.0 : -1.0) / max(abs(viewW), 1e-7);
    return max(0.0001, -viewZ * invW);
}

float DeviceDepth(float viewDistance) {
    float clipZ = -u_projection[2][2] * viewDistance + u_projection[3][2];
    float clipW = -u_projection[2][3] * viewDistance + u_projection[3][3];
    float invW = (clipW >= 0.0 ? 1.0 : -1.0) / max(abs(clipW), 1e-7);
    return clipZ * invW * 0.5 + 0.5;
}

/* Filled interior pixels borrow the nearest actual capture fragment's material slot. */
int MaterialAt(vec2 uv) {
    vec4 sampleValue = textureLod(u_materialIdTex, uv, 0.0);
    if (sampleValue.r >= 0.99999) {
        float nearest = 1.0;
        for (int y = -1; y <= 1; y++) {
            for (int x = -1; x <= 1; x++) {
                if (x == 0 && y == 0) continue;
                vec4 candidate = textureLod(u_materialIdTex, uv + vec2(x, y) * u_texel, 0.0);
                if (candidate.r < nearest) {
                    nearest = candidate.r;
                    sampleValue = candidate;
                }
            }
        }
    }
    return clamp(int(sampleValue.b + 0.5), 0, 5);
}

float DepthForMaterial(vec2 uv, int material) {
    if (u_multipleMaterials == 0) return textureLod(texture0, uv, 0.0).r;
    if (u_sourceCarriesMaterial != 0) {
        vec4 raw = textureLod(texture0, uv, 0.0);
        if (raw.r < 0.99999 && int(raw.b + 0.5) != material) return 1.0;
        return raw.r;
    }
    vec4 idSample = textureLod(u_materialIdTex, uv, 0.0);
    if (idSample.r < 0.99999 && int(idSample.b + 0.5) != material) return 1.0;
    return textureLod(texture0, uv, 0.0).r;
}

/* Interior pinhole filler: only bridges genuine gaps bracketed by fluid on opposite
 * sides (or surrounded by >= 3 neighbours) so exterior silhouettes never bloat or
 * form flat stepped rims. */
float FillInteriorPinhole(vec2 uv, out int filledSlot) {
    filledSlot = -1;
    vec4 sL = textureLod(texture0, uv - vec2(u_texel.x, 0.0), 0.0);
    vec4 sR = textureLod(texture0, uv + vec2(u_texel.x, 0.0), 0.0);
    vec4 sD = textureLod(texture0, uv - vec2(0.0, u_texel.y), 0.0);
    vec4 sU = textureLod(texture0, uv + vec2(0.0, u_texel.y), 0.0);

    bool hL = sL.r < 0.99999;
    bool hR = sR.r < 0.99999;
    bool hD = sD.r < 0.99999;
    bool hU = sU.r < 0.99999;

    int cardinalCount = int(hL) + int(hR) + int(hD) + int(hU);
    bool bracketedCardinal = (hL && hR) || (hD && hU);

    if (bracketedCardinal || cardinalCount >= 3) {
        float nearest = 1.0;
        float nearestSlot = 0.0;
        if (hL && sL.r < nearest) { nearest = sL.r; nearestSlot = sL.b; }
        if (hR && sR.r < nearest) { nearest = sR.r; nearestSlot = sR.b; }
        if (hD && sD.r < nearest) { nearest = sD.r; nearestSlot = sD.b; }
        if (hU && sU.r < nearest) { nearest = sU.r; nearestSlot = sU.b; }
        if (u_sourceCarriesMaterial != 0) filledSlot = clamp(int(nearestSlot + 0.5), 0, 5);
        return nearest;
    }

    /* Check diagonal brackets for 1-texel pinholes on diagonal particle ridges. */
    vec4 sDL = textureLod(texture0, uv + vec2(-u_texel.x, -u_texel.y), 0.0);
    vec4 sDR = textureLod(texture0, uv + vec2( u_texel.x, -u_texel.y), 0.0);
    vec4 sUL = textureLod(texture0, uv + vec2(-u_texel.x,  u_texel.y), 0.0);
    vec4 sUR = textureLod(texture0, uv + vec2( u_texel.x,  u_texel.y), 0.0);

    bool hDL = sDL.r < 0.99999;
    bool hDR = sDR.r < 0.99999;
    bool hUL = sUL.r < 0.99999;
    bool hUR = sUR.r < 0.99999;

    int totalCount = cardinalCount + int(hDL) + int(hDR) + int(hUL) + int(hUR);
    if ((hDL && hUR) || (hDR && hUL) || totalCount >= 3) {
        float nearest = 1.0;
        float nearestSlot = 0.0;
        if (hL  && sL.r  < nearest) { nearest = sL.r;  nearestSlot = sL.b;  }
        if (hR  && sR.r  < nearest) { nearest = sR.r;  nearestSlot = sR.b;  }
        if (hD  && sD.r  < nearest) { nearest = sD.r;  nearestSlot = sD.b;  }
        if (hU  && sU.r  < nearest) { nearest = sU.r;  nearestSlot = sU.b;  }
        if (hDL && sDL.r < nearest) { nearest = sDL.r; nearestSlot = sDL.b; }
        if (hDR && sDR.r < nearest) { nearest = sDR.r; nearestSlot = sDR.b; }
        if (hUL && sUL.r < nearest) { nearest = sUL.r; nearestSlot = sUL.b; }
        if (hUR && sUR.r < nearest) { nearest = sUR.r; nearestSlot = sUR.b; }
        if (u_sourceCarriesMaterial != 0) filledSlot = clamp(int(nearestSlot + 0.5), 0, 5);
        return nearest;
    }

    return 1.0;
}

void main() {
    /* Fast early-out on empty 8x8 tiles when occupancy mask is enabled. */
    if (u_useOccupancy != 0 && textureLod(u_occupancyTex, fragTexCoord, 0.0).r < 0.5) {
        finalColor = vec4(1.0, 0.0, 0.0, 1.0);
        return;
    }

    vec4 centerRaw = textureLod(texture0, fragTexCoord, 0.0);
    float centerDevice = centerRaw.r;
    int material = -1;

    if (centerDevice < 0.99999) {
        if (u_sourceCarriesMaterial != 0) {
            material = clamp(int(centerRaw.b + 0.5), 0, 5);
        }
    } else if (u_fillHoles != 0) {
        centerDevice = FillInteriorPinhole(fragTexCoord, material);
    }

    if (centerDevice >= 0.99999) {
        finalColor = vec4(1.0, 0.0, 0.0, 1.0);
        return;
    }

    if (material < 0) {
        material = (u_multipleMaterials != 0) ? MaterialAt(fragTexCoord) : 0;
    }
    float kernelRadius = (u_multipleMaterials != 0 || u_sourceCarriesMaterial != 0)
                       ? (u_materialKernels[material] > 0.0 ? u_materialKernels[material] : u_kernelRadius)
                       : u_kernelRadius;

    float centerDistance = ViewDistance(centerDevice);
    float weightedDepth = centerDistance;
    float weightSum = 1.0;

    /* Unified perspective + orthographic screen-space projection scale. */
    float projScale = abs(u_projection[1][1]) * (0.5 / max(u_texel.y, 1e-6));
    float clipW = max(abs(-u_projection[2][3] * centerDistance + u_projection[3][3]), 0.05);
    float kernelPixels = kernelRadius * projScale / clipW;

    float reachPixels = max(kernelPixels * 1.35, 2.5);
    float sigmaS = max(reachPixels * 0.5, 1.15);
    int adaptiveRadius = clamp(int(ceil(sigmaS * 2.5)), 2, max(u_filterRadius, 2));

    float threshold = kernelRadius * 5.0;
    float disjointLimit = threshold * 2.5;
    float lowerClamp = max(centerDistance - kernelRadius, 0.0001);
    float invTwoSigmaSq = -0.5 / (sigmaS * sigmaS);
    float invTwoRangeSq = -0.5 / max(threshold * threshold * 0.35, 1e-6);

    if (u_filter2D != 0) {
        float threshold2D = kernelRadius * 10.5;
        float invTwoRangeSq2D = -0.5 / max(threshold2D * threshold2D * 0.25, 1e-6);
        vec4 upper = vec4(centerDistance + threshold2D);
        vec4 lower = vec4(centerDistance - threshold2D);
        int radius2D = min(adaptiveRadius, LIQUID_FILTER2D_MAX_RADIUS);
        float radiusSquared = float(radius2D * radius2D);
        for (int dy = 0; dy <= LIQUID_FILTER2D_MAX_RADIUS; dy++) {
            if (dy > radius2D) break;
            for (int m = 0; m <= LIQUID_FILTER2D_MAX_RADIUS; m++) {
                if (m > radius2D) break;
                if (dy == 0 && m == 0) continue;
                float r2 = float(m * m + dy * dy);
                if (r2 > radiusSquared) continue;
                float w = exp(r2 * invTwoSigmaSq);

                for (int pair = 0; pair < 2; pair++) {
                    if (pair == 1 && (m == 0 || dy == 0)) continue;
                    vec2 off = vec2((pair == 0 ? float(m) : -float(m)), float(dy)) * u_texel;
                    int iPos = pair * 2, iNeg = pair * 2 + 1;

                    float rawPos = DepthForMaterial(fragTexCoord + off, material);
                    float rawNeg = DepthForMaterial(fragTexCoord - off, material);
                    bool validPos = (rawPos < 0.99999);
                    bool validNeg = (rawNeg < 0.99999);
                    if (!validPos && !validNeg) continue;

                    float dPos = validPos ? ViewDistance(rawPos) : 1e6;
                    float dNeg = validNeg ? ViewDistance(rawNeg) : 1e6;
                    float wPos = validPos ? w : 0.0;
                    float wNeg = validNeg ? w : 0.0;

                    if (validPos) {
                        if (dPos > upper[iPos]) {
                            wPos = 0.0;
                        } else if (dPos < lower[iPos]) {
                            if (centerDistance - dPos > threshold2D * 2.5) wPos = 0.0;
                            else dPos = lowerClamp;
                        } else {
                            upper[iPos] = max(upper[iPos], dPos + threshold2D);
                            lower[iPos] = min(lower[iPos], dPos - threshold2D);
                        }
                    }
                    if (validNeg) {
                        if (dNeg > upper[iNeg]) {
                            wNeg = 0.0;
                        } else if (dNeg < lower[iNeg]) {
                            if (centerDistance - dNeg > threshold2D * 2.5) wNeg = 0.0;
                            else dNeg = lowerClamp;
                        } else {
                            upper[iNeg] = max(upper[iNeg], dNeg + threshold2D);
                            lower[iNeg] = min(lower[iNeg], dNeg - threshold2D);
                        }
                    }

                    if (wPos > 0.0 && wNeg == 0.0) {
                        float diff = dPos - centerDistance;
                        wPos *= 0.45 * exp(diff * diff * invTwoRangeSq2D);
                    } else if (wNeg > 0.0 && wPos == 0.0) {
                        float diff = dNeg - centerDistance;
                        wNeg *= 0.45 * exp(diff * diff * invTwoRangeSq2D);
                    }

                    weightedDepth += dPos * wPos + dNeg * wNeg;
                    weightSum += wPos + wNeg;
                }
            }
        }
        finalColor = vec4(clamp(DeviceDepth(weightedDepth / max(weightSum, 0.0001)), 0.0, 1.0),
                          0.0, 0.0, 1.0);
        return;
    }

    /* True separable 1D Narrow-Range Filter (Truong & Yuksel):
     * - Dense integer texels for i = 1..4 preserve fine local detail without aliasing.
     * - Trapezoid-weighted stride-2 outer taps reach full adaptiveRadius (up to 16 texels)
     *   in at most 10 pairs (20 taps), fusing sphere creases while rejecting disjoint sheets. */
    vec2 stepUV = u_direction * u_texel;
    float upperPos = centerDistance + threshold;
    float lowerPos = centerDistance - threshold;
    float upperNeg = centerDistance + threshold;
    float lowerNeg = centerDistance - threshold;

    int maxRadius = min(adaptiveRadius, 16);
    int offset = 1;
    for (int iter = 0; iter < 10; iter++) {
        if (offset > maxRadius) break;
        float stepWidth = (offset <= 4 || maxRadius <= 6) ? 1.0 : 2.0;
        float fi = float(offset);
        float wSpatial = exp(fi * fi * invTwoSigmaSq) * stepWidth;
        vec2 off = stepUV * fi;

        float rawPos = DepthForMaterial(fragTexCoord + off, material);
        float rawNeg = DepthForMaterial(fragTexCoord - off, material);
        bool validPos = (rawPos < 0.99999);
        bool validNeg = (rawNeg < 0.99999);

        float dPos = centerDistance;
        float dNeg = centerDistance;
        float wPos = 0.0;
        float wNeg = 0.0;

        if (validPos) {
            dPos = ViewDistance(rawPos);
            if (dPos <= upperPos) {
                if (dPos < lowerPos) {
                    if (centerDistance - dPos <= disjointLimit) {
                        dPos = lowerClamp;
                        wPos = wSpatial;
                    }
                } else {
                    upperPos = max(upperPos, dPos + threshold);
                    lowerPos = min(lowerPos, dPos - threshold);
                    wPos = wSpatial;
                }
            }
        }

        if (validNeg) {
            dNeg = ViewDistance(rawNeg);
            if (dNeg <= upperNeg) {
                if (dNeg < lowerNeg) {
                    if (centerDistance - dNeg <= disjointLimit) {
                        dNeg = lowerClamp;
                        wNeg = wSpatial;
                    }
                } else {
                    upperNeg = max(upperNeg, dNeg + threshold);
                    lowerNeg = min(lowerNeg, dNeg - threshold);
                    wNeg = wSpatial;
                }
            }
        }

        /* Symmetric silhouette protection: when one side crosses an edge, attenuate the
         * surviving interior tap by range similarity to prevent flat edge bevels. */
        if (wPos > 0.0 && wNeg == 0.0) {
            float diff = dPos - centerDistance;
            wPos *= 0.45 * exp(diff * diff * invTwoRangeSq);
        } else if (wNeg > 0.0 && wPos == 0.0) {
            float diff = dNeg - centerDistance;
            wNeg *= 0.45 * exp(diff * diff * invTwoRangeSq);
        }

        weightedDepth += dPos * wPos + dNeg * wNeg;
        weightSum += wPos + wNeg;

        offset += (offset < 4 || maxRadius <= 6) ? 1 : 2;
    }

    float filteredDistance = weightedDepth / max(weightSum, 0.0001);
    finalColor = vec4(clamp(DeviceDepth(filteredDistance), 0.0, 1.0), 0.0, 0.0, 1.0);
}