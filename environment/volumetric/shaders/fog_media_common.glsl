// Shared P2 Volumetric & Height Fog media helpers:
//   - Mali-safe non-sin 3D value noise with distance LOD
//   - P2.1 Analytical Density Carving (sphere, capsule, box, directional wave) + rim compression
//   - P2.2 Dual-Phase Inverse Domain Warping (curl, vortex, toroidal, thermal plume, shear wake)
//   - P2.3 Exact Beer-Lambert transfer factor Phi(tau) & emission profile ramps

// Mean extinction (m^-1) of the low mist over a ray segment. Integrating
// the full vertical interval keeps a narrow bank visible even when a long
// raymarch step crosses it between two lighting samples.
float FogMeanLayerDensity(float startY, float endY, vec3 layer) {
    float thickness = max(layer.y, 0.001);
    float a = (startY - layer.x) / thickness;
    float b = (endY - layer.x) / thickness;
    float mid = 0.5 * (a + b);
    float mean = abs(b - a) < 0.001
        ? 1.0 / (1.0 + mid * mid)
        : (atan(b) - atan(a)) / (b - a);
    return max(layer.z, 0.0) * clamp(mean, 0.0, 1.0);
}

float FogHash31(vec3 p) {
    vec3 p3 = fract(p * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

vec4 FogHash31x4(vec4 px, vec4 py, vec4 pz) {
    vec4 x = fract(px * 0.1031);
    vec4 y = fract(py * 0.1031);
    vec4 z = fract(pz * 0.1031);
    vec4 d = x * (y + 33.33) + y * (z + 33.33) + z * (x + 33.33);
    x += d;
    y += d;
    z += d;
    return fract((x + y) * z);
}

#ifndef VOL_FOG_LEAN
float FogValueNoise3D(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    vec3 u = f * f * (3.0 - 2.0 * f);
    vec4 ix = i.xxxx + vec4(0.0, 1.0, 0.0, 1.0);
    vec4 iy = i.yyyy + vec4(0.0, 0.0, 1.0, 1.0);
    vec4 h0 = FogHash31x4(ix, iy, i.zzzz);
    vec4 h1 = FogHash31x4(ix, iy, i.zzzz + 1.0);
    vec4 h = mix(h0, h1, u.z);
    vec2 mx = mix(h.xz, h.yw, u.x);
    return mix(mx.x, mx.y, u.y);
}

float FogFbm3D(vec3 p, float detailWeight) {
    float n = FogValueNoise3D(p);
    if (detailWeight > 0.05) {
        n = mix(n, n * 0.65 + FogValueNoise3D(p * 2.07 + vec3(11.3, 5.7, 17.9)) * 0.35, detailWeight);
    }
    return n;
}
#endif

// Exact Beer-Lambert segment factor (1 - exp(-tau)) / tau with Taylor limit near 0
// so pure emissive media (sigma_t == 0) never produce 0/0 NaN.
float FogPhiTau(float tau) {
    float t = max(tau, 0.0);
    return (t < 0.001) ? (1.0 - 0.5 * t + (t * t) * (1.0 / 6.0)) : ((1.0 - exp(-t)) / t);
}

uniform vec2 u_fogWindTravel;
uniform float u_layerVariation;

// Fast 4-corner 2D value noise for horizontal-only mist layers (half the hash cost of 3D).
float FogValueNoise2D(vec2 p, float seed) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    vec4 ix = i.xxxx + vec4(0.0, 1.0, 0.0, 1.0);
    vec4 iy = i.yyyy + vec4(0.0, 0.0, 1.0, 1.0);
    vec4 h = FogHash31x4(ix, iy, vec4(seed));
    vec2 mx = mix(h.xz, h.yw, u.x);
    return mix(mx.x, mx.y, u.y);
}

// Preserve the analytic vertical integral and vary only the horizontal
// density. A fixed midpoint avoids jittering the bank when shadow rays move.
float FogLayerModulation(vec3 a, vec3 b) {
    vec2 xz = 0.5 * (a.xz + b.xz) - 0.18 * u_fogWindTravel;
    float width = length(b.xz - a.xz);
    // Unresolved bands converge to their mean on long segments.
    float broad = 1.0 - smoothstep(16.0, 55.0, width);
    if (broad <= 0.0) return 1.0;
    float fine = 1.0 - smoothstep(4.0, 16.0, width);
    vec2 q = mat2(0.8, 0.6, -0.6, 0.8) * xz;
    float banks = FogValueNoise2D(q * vec2(0.028, 0.049), 5.37);
    float wisps = (fine > 0.02) ? FogValueNoise2D(q * vec2(0.082, 0.182), 17.8) : 0.5;
    float field = banks + 0.48 * fine * (wisps - 0.5);
    return max(0.0, 1.0 + u_layerVariation * broad * (1.8 * smoothstep(0.19, 0.81, field) - 0.9));
}

// Shared world-space wind-mist wisp field (mode == 6): 4-corner 2D noise with
// diagonal height shear halves hash ALU vs 3D noise on thin horizontal mist banks.
float FogWindWisp3D(vec3 worldPos, float speed, float scale, float distToCam) {
    vec2 p = worldPos.xz - u_fogWindTravel * speed + vec2(worldPos.y * 0.45, -worldPos.y * 0.35);
    return smoothstep(0.25, 0.75, FogValueNoise2D(p * scale, 11.7));
}

#ifndef VOL_FOG_LEAN
// P2.2 Dual-Phase Inverse Domain Warping — coherent temporal evolution without stretching or flicker.
float FogAdvectModulation(vec3 worldPos, vec3 volCenter, vec3 volExtents, vec4 advParams, float volTime, float distToCam) {
    int mode = int(advParams.x + 0.5);
    if (mode <= 0 || advParams.w <= 0.001) return 1.0;

    float speed = advParams.y;
    float scale = max(advParams.z, 0.05);
    float strength = clamp(advParams.w, 0.0, 1.0);
    float lod = 1.0 - smoothstep(14.0, 42.0, distToCam);
    if (mode == 6) {
        // One world-space field shared by the entire bank, regardless of
        // which overlapping ellipsoid is currently being integrated.
        float wisps = FogWindWisp3D(worldPos, speed, scale, distToCam);
        return mix(1.0, 0.35 + 1.30 * wisps, strength);
    }

    vec3 rel = worldPos - volCenter;
    vec3 flowVel = vec3(0.0);
    float shapeMask = 1.0;
    vec3 samplePos = worldPos;

    if (mode == 1) {
        // Curl-like divergence-free swirl + crisp creeping mist tendrils
        vec3 s = rel * (scale * 0.55);
        flowVel = vec3(cos(s.y + s.z), sin(s.z - s.x) * 0.65, -sin(s.x + s.y)) * speed;
        float rNorm = length(rel.xz) / max(volExtents.x, 0.25);
        float yNorm = clamp((rel.y + volExtents.y) / max(2.0 * volExtents.y, 0.2), 0.0, 1.0);
        // Ground-hugging radial sprawl: denser near floor, ragged wisps rising off the edges
        float floorBias = mix(1.15, 0.35, smoothstep(0.15, 0.92, yNorm));
        float edgeSprawl = 1.0 - smoothstep(0.45, 1.05, rNorm);
        shapeMask = floorBias * (0.25 + 0.75 * edgeSprawl);
    } else if (mode == 2) {
        // Vortex azimuthal circulation around Y
        float r = max(length(rel.xz), 0.15);
        vec2 tang = vec2(-rel.z, rel.x) / r;
        flowVel = vec3(tang.x, 0.18, tang.y) * speed;
    } else if (mode == 3) {
        // Toroidal formation ring: sculpted hollow 3D qi torus with spiraling strands
        float radXZLen = max(length(rel.xz), 0.05);
        float rNorm = radXZLen / max(volExtents.x, 0.25);
        float yNorm = rel.y / max(volExtents.y, 0.25);
        vec2 radXZ = rel.xz / radXZLen;
        float majorR = max(volExtents.x * 0.68, 0.25);
        float dr = radXZLen - majorR;
        vec3 poloidal = vec3(radXZ.x * rel.y, -dr, radXZ.y * rel.y);
        flowVel = normalize(poloidal + vec3(-radXZ.y, 0.0, radXZ.x) * 0.85 + vec3(0.0, 0.001, 0.0)) * speed;

        // Hollow ring cross-section around rNorm = 0.68 so center eye is cleanly open
        float ringD = length(vec2((rNorm - 0.68) / 0.25, yNorm * 1.15));
        float torusShell = 1.0 - smoothstep(0.32, 1.08, ringD);
        float ang = atan(rel.z, rel.x);
        float spiral = 0.55 + 0.45 * sin(ang * 5.0 + yNorm * 4.5 - volTime * 3.2);
        shapeMask = torusShell * spiral;
    } else if (mode == 4) {
        // Thermal plume: narrow incandescent base flaring upward into twisting convective billows
        float hNorm = clamp((rel.y + volExtents.y) / max(2.0 * volExtents.y, 0.2), 0.0, 1.0);
        float radXZLen = max(length(rel.xz), 0.05);
        float rNorm = radXZLen / max(volExtents.x, 0.25);
        vec2 radXZ = rel.xz / max(radXZLen, 0.25);
        float swirl = 0.65 * (1.0 - 0.4 * hNorm);
        flowVel = vec3(-radXZ.x * (1.0 - hNorm) * 0.45 - radXZ.y * swirl, 1.25,
                       -radXZ.y * (1.0 - hNorm) * 0.45 + radXZ.x * swirl) * speed;

        // Helical twist of sample coordinates for rising flame-smoke tongues
        float twistAng = hNorm * 3.2 - volTime * 2.1;
        float ct = cos(twistAng), st = sin(twistAng);
        vec2 twistedXZ = vec2(rel.x * ct - rel.z * st, rel.x * st + rel.z * ct);
        samplePos = volCenter + vec3(twistedXZ.x, rel.y, twistedXZ.y);

        // Conical convective flare: pinched stem at base (0.34), billowing crown near top (0.94)
        float targetR = mix(0.34, 0.94, pow(hNorm, 0.62));
        float crownCap = 1.0 - smoothstep(0.82, 1.0, hNorm);
        shapeMask = (1.0 - smoothstep(targetR * 0.35, targetR + 0.12, rNorm)) * (0.25 + 0.75 * crownCap);
    } else {
        // Shear / directional wake
        flowVel = vec3(1.0, 0.22 * sin(rel.x * scale), 0.35 * cos(rel.z * scale)) * speed;
    }

    float cycle = max(abs(speed), 0.1) * 0.28;
    float p0 = fract(volTime * cycle);
    float p1 = fract(volTime * cycle + 0.5);
    float blend = abs(2.0 * p0 - 1.0);
    float n0 = FogFbm3D((samplePos - flowVel * p0) * scale, lod);
    float n1 = FogFbm3D((samplePos - flowVel * p1) * scale + vec3(13.7, 29.3, 47.1), lod);
    float n = mix(n0, n1, blend);
    float wisp = smoothstep(0.22, 0.84, n);
    float modVal = mix(1.0, 0.04 + 1.85 * wisp, strength);
    return modVal * shapeMask;
}

// P2.3 Emission profile modulation (0=uniform, 1=radial, 2=density, 3=noise, 4=temperature ramp)
vec3 FogEvalEmission(vec3 baseEmit, int profile, vec3 worldPos, vec3 volCenter, vec3 volExtents, float localWeight, float advMod) {
    if (max(baseEmit.r, max(baseEmit.g, baseEmit.b)) <= 1e-5) return vec3(0.0);
    if (profile == 1) {
        vec3 q = (worldPos - volCenter) / max(volExtents, vec3(0.001));
        float r2 = dot(q, q);
        float core = exp(-r2 * 2.6);
        return baseEmit * core;
    } else if (profile == 2) {
        return baseEmit * clamp(localWeight * advMod, 0.0, 1.6);
    } else if (profile == 3) {
        return baseEmit * (0.35 + 0.95 * clamp(advMod, 0.0, 1.5));
    } else if (profile == 4) {
        // Temperature ramp: incandescent molten core in lower-mid plume cooling into dark smoke above
        float hNorm = clamp((worldPos.y - (volCenter.y - volExtents.y)) / max(2.0 * volExtents.y, 0.2), 0.0, 1.0);
        float heatZone = 1.0 - smoothstep(0.14, 0.72, hNorm);
        float temp = clamp(localWeight * advMod * (0.14 + 0.96 * heatZone), 0.0, 1.25);
        vec3 hot = mix(baseEmit * 0.35, baseEmit * 1.45 + vec3(0.55, 0.38, 0.14) * min(temp, 1.0), clamp(temp * temp, 0.0, 1.0));
        return hot * temp;
    }
    return baseEmit * localWeight;
}

// P2.1 Analytical Density Carving + rim compression (reads u_carverCount/u_carvA..D directly
// to avoid copying 4x vec4[8] arrays by value onto GPU registers).
float FogApplyCarvers(vec3 pos, float baseDensity) {
    if (u_carverCount <= 0 || baseDensity <= 1e-6) return max(baseDensity, 0.0);
    int n = clamp(u_carverCount, 0, 8);
    float keepFactor = 1.0;
    float rimBoost = 0.0;
    for (int i = 0; i < n; ++i) {
        float strength = clamp(u_carvC[i].x, 0.0, 1.0);
        if (strength <= 0.001) continue;
        float shape = u_carvA[i].w;
        float soft = clamp(u_carvC[i].y, 0.05, 1.0);
        float rimAmp = max(u_carvC[i].z, 0.0);
        float rimWidth = max(u_carvD[i].z, 0.12);
        float sd = 1e6;
        if (shape < 0.5) {
            // Sphere
            sd = length(pos - u_carvA[i].xyz) - max(u_carvB[i].w, 0.05);
        } else if (shape < 1.5) {
            // Capsule
            vec3 ab = u_carvB[i].xyz - u_carvA[i].xyz;
            float ab2 = dot(ab, ab);
            float h = ab2 > 1e-6 ? clamp(dot(pos - u_carvA[i].xyz, ab) / ab2, 0.0, 1.0) : 0.0;
            sd = length((pos - u_carvA[i].xyz) - ab * h) - max(u_carvB[i].w, 0.05);
        } else if (shape < 2.5) {
            // Axis-aligned Box
            vec3 q = abs(pos - u_carvA[i].xyz) - max(u_carvB[i].xyz, vec3(0.05));
            sd = length(max(q, vec3(0.0))) + min(max(q.x, max(q.y, q.z)), 0.0);
        } else {
            // Directional wave / tapered rounded shock corridor (no boxy 90-degree front cap)
            vec3 axis = u_carvB[i].xyz;
            vec3 rel = pos - u_carvA[i].xyz;
            float z = dot(rel, axis);
            float front = max(u_carvC[i].w, 0.1);
            float zClamped = clamp(z, 0.0, front);
            float u = zClamped / front;
            float coneR = mix(max(u_carvD[i].x, 0.1), max(u_carvD[i].y, 0.1), pow(u, 0.75));
            sd = length(rel - axis * zClamped) - coneR;
        }
        float softBand = max(soft * max(u_carvB[i].w, 0.32), 0.26);
        float edgeNoise = (FogValueNoise3D(pos * 0.78 + vec3(3.1, 1.7, 5.3)) - 0.5) * max(softBand * 0.95, 0.35);
        float sdOrg = sd + edgeNoise;
        float carveMask = 1.0 - smoothstep(-softBand, softBand, sdOrg);
        keepFactor = min(keepFactor, 1.0 - carveMask * strength);
        if (rimAmp > 0.001 && sdOrg > -softBand && sdOrg < rimWidth * 3.0) {
            float rCenter = rimWidth * 0.55;
            float rSigma = max(rimWidth * 0.55, 0.28);
            float rNorm = (sdOrg - rCenter) / rSigma;
            float outerMask = smoothstep(-softBand * 0.5, rCenter, sdOrg);
            rimBoost += exp(-rNorm * rNorm) * outerMask * rimAmp * strength * 0.95;
        }
    }
    return max(0.0, baseDensity * keepFactor + baseDensity * min(rimBoost, 2.2));
}
#endif
