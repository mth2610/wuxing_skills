#version 330

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;
uniform vec2 u_texel;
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
    if (u_useOccupancy != 0) {
        ivec2 tile = ivec2(fragTexCoord * vec2(textureSize(texture0, 0))) / 8;
        if (texelFetch(u_occupancyTex, tile, 0).r < 0.5) {
            finalColor = vec4(1.0, 0.0, 0.0, 1.0);
            return;
        }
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
    // Compact bilateral kernel. Both spatial and range weights go smoothly
    // to zero, so crossing an integer radius never adds a ring of finite weight.
    float projScale = abs(u_projection[1][1]) * (0.5 / max(u_texel.y, 1e-6));
    float clipW = max(abs(-u_projection[2][3] * centerDistance + u_projection[3][3]), 0.05);
    float kernelPixels = kernelRadius * projScale / clipW;
    float reach = clamp(1.65 * kernelPixels, 2.5, float(clamp(u_filterRadius, 3, LIQUID_FILTER2D_MAX_RADIUS)));
    int radius = int(floor(reach));
    float invReachSq = 1.0 / (reach * reach);
    float invRange = 1.0 / max(2.8 * kernelRadius, 0.001);
    // Accumulate differences to retain small gradients at gameplay distance.
    float deltaSum = 0.0;
    float weightSum = 1.0;
    for (int y = -radius; y <= radius; ++y) {
        // Enclose the disk, keeping the original radial weight and tap order.
        int span = int(sqrt(max(0.0, reach * reach - float(y*y))) + 0.0001);
        for (int x = -span; x <= span; ++x) {
            float r2 = float(x * x + y * y);
            float radial = 1.0 - r2 * invReachSq;
            if (radial <= 0.0 || r2 == 0.0) continue;
            float raw = DepthForMaterial(fragTexCoord + vec2(x, y) * u_texel, material);
            if (raw >= 0.99999) continue;
            float dz = ViewDistance(raw) - centerDistance;
            float q = dz * invRange;
            float w = radial * max(0.0, 1.0 - q * q);
            deltaSum += dz * w * w;
            weightSum += w * w;
        }
    }
    float filteredDistance = centerDistance + deltaSum / weightSum;
    finalColor = vec4(clamp(DeviceDepth(filteredDistance), 0.0, 1.0), 0.0, 0.0, 1.0);
}
