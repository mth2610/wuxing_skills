// Shared P2 Volumetric & Height Fog media helpers:
//   - Mali-safe non-sin 3D value noise with distance LOD
//   - P2.1 Analytical Density Carving (sphere, capsule, box, directional wave) + rim compression
//   - P2.2 Dual-Phase Inverse Domain Warping (curl, vortex, toroidal, thermal plume, shear wake)
//   - P2.3 Exact Beer-Lambert transfer factor Phi(tau) & emission profile ramps

float FogHash31(vec3 p) {
    vec3 p3 = fract(p * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float FogValueNoise3D(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    vec3 u = f * f * (3.0 - 2.0 * f);
    float n000 = FogHash31(i + vec3(0.0, 0.0, 0.0));
    float n100 = FogHash31(i + vec3(1.0, 0.0, 0.0));
    float n010 = FogHash31(i + vec3(0.0, 1.0, 0.0));
    float n110 = FogHash31(i + vec3(1.0, 1.0, 0.0));
    float n001 = FogHash31(i + vec3(0.0, 0.0, 1.0));
    float n101 = FogHash31(i + vec3(1.0, 0.0, 1.0));
    float n011 = FogHash31(i + vec3(0.0, 1.0, 1.0));
    float n111 = FogHash31(i + vec3(1.0, 1.0, 1.0));
    float nx00 = mix(n000, n100, u.x);
    float nx10 = mix(n010, n110, u.x);
    float nx01 = mix(n001, n101, u.x);
    float nx11 = mix(n011, n111, u.x);
    return mix(mix(nx00, nx10, u.y), mix(nx01, nx11, u.y), u.z);
}

float FogFbm3D(vec3 p, float detailWeight) {
    float n = FogValueNoise3D(p);
    if (detailWeight > 0.05) {
        n = mix(n, n * 0.65 + FogValueNoise3D(p * 2.07 + vec3(11.3, 5.7, 17.9)) * 0.35, detailWeight);
    }
    return n;
}

// Exact Beer-Lambert segment factor (1 - exp(-tau)) / tau with Taylor limit near 0
// so pure emissive media (sigma_t == 0) never produce 0/0 NaN.
float FogPhiTau(float tau) {
    float t = max(tau, 0.0);
    return (t < 0.001) ? (1.0 - 0.5 * t + (t * t) * (1.0 / 6.0)) : ((1.0 - exp(-t)) / t);
}

// P2.2 Dual-Phase Inverse Domain Warping — coherent temporal evolution without stretching or flicker.
float FogAdvectModulation(vec3 worldPos, vec3 volCenter, vec3 volExtents, vec4 advParams, float volTime, float distToCam) {
    int mode = int(advParams.x + 0.5);
    if (mode <= 0 || advParams.w <= 0.001) return 1.0;

    float speed = advParams.y;
    float scale = max(advParams.z, 0.05);
    float strength = clamp(advParams.w, 0.0, 1.0);
    float lod = 1.0 - smoothstep(18.0, 55.0, distToCam);

    vec3 rel = worldPos - volCenter;
    vec3 flowVel = vec3(0.0);
    if (mode == 1) {
        // Curl-like divergence-free swirl
        vec3 s = rel * (scale * 0.55);
        flowVel = vec3(cos(s.y + s.z), sin(s.z - s.x) * 0.65, -sin(s.x + s.y)) * speed;
    } else if (mode == 2) {
        // Vortex azimuthal circulation around Y
        float r = max(length(rel.xz), 0.15);
        vec2 tang = vec2(-rel.z, rel.x) / r;
        flowVel = vec3(tang.x, 0.18, tang.y) * speed;
    } else if (mode == 3) {
        // Toroidal poloidal + azimuthal circulation
        float majorR = max(volExtents.x * 0.55, 0.25);
        float rho = max(length(rel.xz), 0.05);
        vec2 radXZ = rel.xz / rho;
        float dr = rho - majorR;
        vec3 poloidal = vec3(radXZ.x * rel.y, -dr, radXZ.y * rel.y);
        flowVel = normalize(poloidal + vec3(-radXZ.y, 0.0, radXZ.x) * 0.35 + vec3(0.0, 0.001, 0.0)) * speed;
    } else if (mode == 4) {
        // Thermal plume buoyancy + inward entrainment
        float hNorm = clamp((rel.y + volExtents.y) / max(2.0 * volExtents.y, 0.2), 0.0, 1.0);
        vec2 radXZ = rel.xz / max(length(rel.xz), 0.25);
        flowVel = vec3(-radXZ.x * (1.0 - hNorm) * 0.45, 1.0, -radXZ.y * (1.0 - hNorm) * 0.45) * speed;
    } else {
        // Shear / directional wake
        flowVel = vec3(1.0, 0.22 * sin(rel.x * scale), 0.35 * cos(rel.z * scale)) * speed;
    }

    float cycle = max(abs(speed), 0.1) * 0.28;
    float p0 = fract(volTime * cycle);
    float p1 = fract(volTime * cycle + 0.5);
    float blend = abs(2.0 * p0 - 1.0);
    float n0 = FogFbm3D((worldPos - flowVel * p0) * scale, lod);
    float n1 = FogFbm3D((worldPos - flowVel * p1) * scale + vec3(13.7, 29.3, 47.1), lod);
    float n = mix(n0, n1, blend);
    float wisp = smoothstep(0.18, 0.88, n);
    return mix(1.0, 0.08 + 1.65 * wisp, strength);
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
        return baseEmit * clamp(localWeight * advMod, 0.0, 1.5);
    } else if (profile == 3) {
        return baseEmit * (0.35 + 0.95 * clamp(advMod, 0.0, 1.5));
    } else if (profile == 4) {
        // Temperature ramp: hot white-gold core -> amber/crimson edge
        float temp = clamp(localWeight * advMod, 0.0, 1.0);
        vec3 hot = mix(baseEmit * 0.45, baseEmit * 1.45 + vec3(0.45, 0.32, 0.12) * temp, temp * temp);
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
            // Directional wave / corridor
            vec3 axis = u_carvB[i].xyz;
            vec3 rel = pos - u_carvA[i].xyz;
            float z = dot(rel, axis);
            float front = max(u_carvC[i].w, 0.1);
            float halfW = max(u_carvB[i].w, 0.15);
            float u = clamp(z / front, 0.0, 1.0);
            float coneR = mix(max(u_carvD[i].x, 0.1), max(u_carvD[i].y, 0.1), u);
            float rRad = length(rel - axis * z);
            float dAxial = max(-z, z - (front + halfW));
            sd = max(dAxial, rRad - coneR);
        }
        float softBand = max(soft * max(u_carvB[i].w, 0.55), 0.55);
        float edgeNoise = (FogValueNoise3D(pos * 0.52 + vec3(3.1, 1.7, 5.3)) - 0.5) * max(softBand * 1.45, 0.65);
        float sdOrg = sd + edgeNoise;
        float carveMask = 1.0 - smoothstep(-softBand, softBand, sdOrg);
        keepFactor = min(keepFactor, 1.0 - carveMask * strength);
        if (rimAmp > 0.001 && sdOrg > -softBand && sdOrg < rimWidth * 3.0) {
            float rCenter = rimWidth * 0.65;
            float rSigma = max(rimWidth * 0.65, 0.35);
            float rNorm = (sdOrg - rCenter) / rSigma;
            float outerMask = smoothstep(-softBand * 0.6, rCenter, sdOrg);
            rimBoost += exp(-rNorm * rNorm) * outerMask * rimAmp * strength * 0.65;
        }
    }
    return max(0.0, baseDensity * keepFactor + baseDensity * min(rimBoost, 1.25));
}
