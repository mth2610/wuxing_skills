// One immutable RGBA32F atlas shared by all LODs, 256 descriptors per row.
// Four columns use relative packed offsets; five columns are the float fallback.
uniform sampler2D u_bladeParameters;
uniform int u_bladeParameterColumns;
uniform int u_bladeOffset;
uniform int u_bladesPerTuft;

uniform int u_canonicalBladeData;
uniform int u_canonicalBlades;
uniform int u_geometryLod;
uniform int u_chunkTuftOffset;

#ifdef NATURE_VISIBLE_TUFT_LOD
uniform vec4 u_tuftLodBands;
uniform int u_tuftLodLevel;
uniform vec3 u_tuftLodCamera;
uniform vec2 u_tuftFadeRange;
uniform int u_compactTuftSubmission;
uniform sampler2D u_visibleTuftIds;
uniform int u_visibleTuftOffset;
#ifdef NATURE_GPU_INDIRECT_CAPABLE
layout(std430, binding = 0) readonly buffer VisibleTuftSsbo {
    uint b_visibleTuftIds[];
};
uniform int u_gpuIndirect;
// World-space distance multiplier and habitat, keyed by atlas ID.
vec2 s_tuftFields = vec2(0.0);
#endif
#endif

// Per-vertex cache to avoid duplicate texture fetches and distance sqrt() calls
// between NatureTuftUsesCurrentLod(), NatureEvaluateBlade(), and the vertex shader.
int s_cachedTuftId = -1;
float s_cachedDistToCam = -1.0;
vec4 s_cachedClumpTexel = vec4(0.0);
bool s_hasCachedClumpTexel = false;
vec3 s_cachedTangent = vec3(0.0, 1.0, 0.0);
vec3 s_cachedSide = vec3(1.0, 0.0, 0.0);
float s_cachedHalfWidth = 0.0;
int s_cachedGrassTier = 0;

int NatureTuftId()
{
    if (s_cachedTuftId >= 0) return s_cachedTuftId;
#ifdef NATURE_VISIBLE_TUFT_LOD
#ifdef NATURE_GPU_INDIRECT_CAPABLE
    if (u_gpuIndirect != 0) {
        s_cachedTuftId = int(b_visibleTuftIds[u_visibleTuftOffset + gl_InstanceID]);
        int base = 2 * s_cachedTuftId;
        s_tuftFields = uintBitsToFloat(uvec2(b_visibleTuftIds[base], b_visibleTuftIds[base + 1]));
        return s_cachedTuftId;
    }
#endif
    if (u_compactTuftSubmission != 0) {
        int index = u_visibleTuftOffset + gl_InstanceID;
        int texel = index >> 2;
        vec4 ids = texelFetch(u_visibleTuftIds, ivec2(texel & 255, texel >> 8), 0);
        s_cachedTuftId = int(ids[index & 3]);
        return s_cachedTuftId;
    }
#endif
    s_cachedTuftId = u_chunkTuftOffset + gl_InstanceID;
    return s_cachedTuftId;
}

int NatureBladeId(int localBlade)
{
    int tuft = NatureTuftId();
    if (u_canonicalBladeData != 0) {
        // Reduced templates use two blades (endpoints) or three (plus
        // the integer midpoint). Keep the general mapping for larger sets.
        int botanicalBlade = localBlade;
        if (u_bladesPerTuft < u_canonicalBlades && u_bladesPerTuft > 1) {
            int last = u_canonicalBlades - 1;
            if (u_bladesPerTuft == 2) botanicalBlade = localBlade * last;
            else if (u_bladesPerTuft == 3) botanicalBlade = (localBlade * last) >> 1;
            else botanicalBlade = (localBlade * last) / (u_bladesPerTuft - 1);
        }
        return tuft * u_canonicalBlades + botanicalBlade;
    }
    return u_bladeOffset + (tuft - u_chunkTuftOffset) * u_bladesPerTuft + localBlade;
}

int NatureBladeColumns()
{
    return u_bladeParameterColumns == 4 ? 4 : 5;
}

vec2 NatureUnpackOffsetPair(float lane)
{
    uint bits = uint(lane);
    return vec2(float(bits & 4095u), float(bits >> 12u)) - vec2(2047.0);
}

#ifdef NATURE_VISIBLE_TUFT_LOD
float NatureHybridDist(vec3 worldRoot, vec3 camPos)
{
    vec3 diff = worldRoot - camPos;
    vec3 hd = vec3(diff.x, diff.y * 0.35, diff.z);
    float rawDist = sqrt(dot(hd, hd));
#ifdef NATURE_GPU_INDIRECT_CAPABLE
    if (u_gpuIndirect != 0) return rawDist * s_tuftFields.x;
#endif
    // Match meadow_cull.comp rather than shifting the cosine phase.
    float macroNoise = sin(worldRoot.x * 0.085 + worldRoot.z * 0.062) * 0.55 +
                       cos(worldRoot.z * 0.125 - worldRoot.x * 0.071 + 1.4) * 0.45;
    return max(0.0, rawDist * (1.0 + macroNoise * 0.14));
}

float NatureLodWeight(float center, float halfWidth, float d)
{
    float lo = center - halfWidth;
    float hi = center + halfWidth;
    if (!(hi - lo > 1e-5)) return d >= hi ? 1.0 : 0.0;
    return smoothstep(lo, hi, d);
}

bool NatureTuftUsesCurrentLod()
{
    s_cachedTuftId = -1;
    s_cachedDistToCam = -1.0;
    s_hasCachedClumpTexel = false;

    if (u_compactTuftSubmission != 0) return true;
    if (u_tuftLodBands.y <= 0.0) return u_tuftLodLevel == 0;

    int blade = NatureBladeId(0);
    int columns = NatureBladeColumns();
    s_cachedClumpTexel = texelFetch(u_bladeParameters,
        ivec2((blade & 255) * columns + columns - 1, blade >> 8), 0);
    s_hasCachedClumpTexel = true;
    vec3 root = s_cachedClumpTexel.xyz;
    vec3 worldRoot = root + u_worldOffset;
    float d = NatureHybridDist(worldRoot, u_tuftLodCamera);

    if (u_tuftFadeRange.y > 0.0 && d >= u_tuftFadeRange.y) return false;

    s_cachedDistToCam = d;

    float farWeight = NatureLodWeight(u_tuftLodBands.y, u_tuftLodBands.w, d);
    float midWeight = u_tuftLodBands.x > 0.0
        ? NatureLodWeight(u_tuftLodBands.x, u_tuftLodBands.z, d) : 0.0;
    // Interior bands have deterministic LOD; do not evaluate a rank there.
    if (farWeight >= 1.0) return u_tuftLodLevel == 2;
    if (farWeight <= 0.0) {
        if (midWeight >= 1.0) return u_tuftLodLevel == 1;
        if (midWeight <= 0.0) return u_tuftLodLevel == 0;
    }
    uint x = floatBitsToUint(root.x);
    uint z = floatBitsToUint(root.z);
    uint h = (x * 0x8da6b343u) ^ (z * 0xd8163841u);
    h ^= h >> 16u; h *= 0x7feb352du; h ^= h >> 15u; h *= 0x846ca68bu; h ^= h >> 16u;
    float hashRank = float(h & 0x00ffffffu) * (1.0 / 16777216.0);
    float ign = fract(52.9829189 * fract(0.06711056 * root.x + 0.00583715 * root.z));
    float rank = fract(hashRank * 0.65 + ign * 0.35);

    int selected = rank < farWeight ? 2 : (rank < midWeight ? 1 : 0);
    return selected == u_tuftLodLevel;
}
#endif

// Exact 24-bit integer unpack from unfiltered RGBA32F texelFetch (no +0.5 float32 ULP overflow on white)
vec3 NatureUnpackRGB(float packedColor)
{
    uint p = uint(max(packedColor, 0.0));
    return vec3(float(p & 255u), float((p >> 8u) & 255u), float((p >> 16u) & 255u)) * (1.0 / 255.0);
}

void NatureApplyCanonicalLod(vec4 p0, inout vec4 p1, inout vec4 p2, inout vec4 p3)
{
    if (u_canonicalBladeData != 0 && u_geometryLod > 0) {
        // Area-preserving width compensation so LOD 1/2 hold identical coverage & tonal density to LOD 0
        float bladeRatio = max(float(max(u_canonicalBlades, 1)) / float(max(u_bladesPerTuft, 1)), 1.0);
        float widthBoost = (u_geometryLod == 2) ? 1.24 : 1.14;
        p1.w *= pow(bladeRatio, 0.52) * widthBoost;
    }
}

#ifdef NATURE_BLADE_POSITION_ONLY
float NatureShadowHeightScale(int grassTier)
{
    return (grassTier == 1) ? 0.44 : ((grassTier == 3) ? 0.36 : 0.40);
}
#endif

void NatureEvaluateBlade(out vec3 position, out vec3 normal,
                         out vec4 color, out vec2 windUV, out vec2 surfaceUV)
{
    int localBlade = int(floor(vertexPosition.z));
    int blade = NatureBladeId(localBlade);

    int columns = NatureBladeColumns();
    ivec2 baseCoord = ivec2((blade & 255) * columns, blade >> 8);
#ifdef NATURE_BLADE_POSITION_ONLY
    // A tip has zero ribbon offset and arch. Decode its endpoints and the
    // packed atlas's height scale, then let the caller apply wind and seismic motion.
    if (vertexPosition.y == 1.0 && vertexPosition.x == 0.0) {
        vec4 root = texelFetch(u_bladeParameters, baseCoord, 0);
        vec4 tip = texelFetch(u_bladeParameters, baseCoord + ivec2(3, 0), 0);
        if (columns == 4) {
            vec4 upper = texelFetch(u_bladeParameters, baseCoord + ivec2(1, 0), 0);
            float quantum = texelFetch(u_bladeParameters, baseCoord + ivec2(2, 0), 0).z;
            vec3 rootOffset = vec3(NatureUnpackOffsetPair(root.x), NatureUnpackOffsetPair(root.y).x);
            vec3 tipOffset = vec3(NatureUnpackOffsetPair(upper.y).y, NatureUnpackOffsetPair(upper.z));
            root.xyz = tip.xyz + rootOffset * quantum;
            vec3 tipPosition = tip.xyz + tipOffset * quantum;
            int grassTier = int((uint(max(tip.w, 0.0)) >> 16u) & 3u);
            position = root.xyz + (tipPosition - root.xyz) * NatureShadowHeightScale(grassTier);
        } else {
            position = tip.xyz;
        }
        s_cachedClumpTexel = vec4(root.xyz, 0.0);
        normal = vec3(0.0, 1.0, 0.0);
        color = vec4(1.0);
        windUV = vec2(root.w, 1.0);
        surfaceUV = vec2(0.0, 1.0);
        return;
    }
#endif
    // The final texel stores the exact tuft center shared by its blades.
    // Only blade zero can reuse the legacy LOD probe's metadata (other blades
    // have their own lean angle and flags).
    vec4 clump = (s_hasCachedClumpTexel && localBlade == 0)
        ? s_cachedClumpTexel
        : texelFetch(u_bladeParameters, baseCoord + ivec2(columns - 1, 0), 0);
#ifdef NATURE_VISIBLE_TUFT_LOD
    float distToCam;
    if (s_cachedDistToCam >= 0.0) {
        distToCam = s_cachedDistToCam;
    } else {
        distToCam = NatureHybridDist(clump.xyz + u_worldOffset, u_tuftLodCamera);
        s_cachedDistToCam = distToCam;
    }

    // Reject a whole tuft coherently, before reading its four control points.
    if (u_tuftFadeRange.y > 0.0 && distToCam >= u_tuftFadeRange.y) {
        position = clump.xyz;
        normal = vec3(0.0, 1.0, 0.0);
        color = vec4(0.0);
        windUV = vec2(0.0);
        surfaceUV = vec2(0.0);
        return;
    }
#endif
    vec4 p0 = texelFetch(u_bladeParameters, baseCoord, 0);
    vec4 p1 = texelFetch(u_bladeParameters, baseCoord + ivec2(1, 0), 0);
    // At root vertices (t == 0), Bezier position is p0.xyz and tangent is p1.xyz - p0.xyz;
    // in 4-column packed mode p2 already carries both root/tip packed colors (.x/.y), so
    // skip unpacking p2.xyz and p3.xyz (saves 6 bit-unpacks on 2/3 of LOD 2 vertices).
    bool needUpper = (vertexPosition.y > 0.0);
#ifndef NATURE_BLADE_POSITION_ONLY
    if (columns != 4) needUpper = true;
#endif
    vec4 p2 = (needUpper || columns == 4) ? texelFetch(u_bladeParameters, baseCoord + ivec2(2, 0), 0) : vec4(0.0);
    vec4 p3;
    if (columns == 4) {
        float quantum = p2.z;
        vec2 a = NatureUnpackOffsetPair(p0.x);
        vec2 b = NatureUnpackOffsetPair(p0.y);
        vec2 c = NatureUnpackOffsetPair(p0.z);
        p0.xyz = clump.xyz + vec3(a, b.x) * quantum;
        vec3 control1 = clump.xyz + vec3(b.y, c) * quantum;
        if (needUpper) {
            vec2 d = NatureUnpackOffsetPair(p1.x);
            vec2 e = NatureUnpackOffsetPair(p1.y);
            vec2 f = NatureUnpackOffsetPair(p1.z);
            p3 = vec4(clump.xyz + vec3(e.y, f) * quantum, p2.y);
            p2 = vec4(clump.xyz + vec3(d, e.x) * quantum, p2.x);
        } else {
            p3 = vec4(0.0, 0.0, 0.0, p2.y);
            p2 = vec4(0.0, 0.0, 0.0, p2.x);
        }
        p1.xyz = control1;
    } else {
        p3 = needUpper ? texelFetch(u_bladeParameters, baseCoord + ivec2(3, 0), 0) : vec4(0.0);
    }
#ifdef NATURE_VISIBLE_TUFT_LOD
    // View assistance still uses the individual blade root, not the tuft center.
    vec3 toCamVec = p0.xyz + u_worldOffset - u_tuftLodCamera;
#endif
    s_cachedClumpTexel = vec4(p0.xyz, clump.w);
    s_hasCachedClumpTexel = true;

    uint packedMeta = uint(max(clump.w, 0.0));
    int metaInt = int(packedMeta >> 12u);
    bool isReed = (metaInt & 1) != 0;
    bool isSeedhead = (metaInt & 2) != 0;
    int biomeForm = (metaInt >> 2) & 3; // 0=default, 1=xeric tussock, 2=alpine mat, 3=metallic sedge
    int grassTier = (metaInt >> 4) & 3; // 0=auto/legacy, 1=short turf, 2=medium meadow, 3=tall tussock
    s_cachedGrassTier = grassTier;

    NatureApplyCanonicalLod(p0, p1, p2, p3);

    float t = clamp(vertexPosition.y, 0.0, 1.0);
    float sideSign = vertexPosition.x;
    float u = 1.0 - t;
    float u2 = u * u;
    float t2 = t * t;
    float ut = u * t;

    vec3 center;
    vec3 rawTangent;
    if (u_geometryLod == 2) {
        center = (t > 0.5) ? p3.xyz : p0.xyz;
        rawTangent = (t > 0.5) ? (p3.xyz - p2.xyz) : (p1.xyz - p0.xyz);
    } else {
        center = p0.xyz * (u2 * u) + p1.xyz * (3.0 * u2 * t) +
                 p2.xyz * (3.0 * ut * t) + p3.xyz * (t2 * t);
        rawTangent = u2 * (p1.xyz - p0.xyz) +
                     (2.0 * ut) * (p2.xyz - p1.xyz) +
                     t2 * (p3.xyz - p2.xyz);
    }
    float rawTanLenSq = dot(rawTangent, rawTangent);
    vec3 tangent = (rawTanLenSq > 1e-8) ? (rawTangent * inversesqrt(rawTanLenSq)) : vec3(0.0, 1.0, 0.0);

    vec3 side = vec3(-tangent.z, 0.0, tangent.x);
    float sideLenSq = dot(side, side);
    if (sideLenSq > 1e-6) {
        side *= inversesqrt(sideLenSq);
    } else {
        float leanAngle = float(packedMeta & 4095u) * (6.2831853 / 4096.0);
        side = vec3(-sin(leanAngle), 0.0, cos(leanAngle));
    }

#ifdef NATURE_VISIBLE_TUFT_LOD
    vec3 viewSide3D = cross(tangent, toCamVec);
    float vsLenSq = dot(viewSide3D, viewSide3D);
    if (vsLenSq > 1e-5) {
        viewSide3D *= inversesqrt(vsLenSq);
        if (dot(side, viewSide3D) < 0.0) viewSide3D = -viewSide3D;
        if (u_geometryLod < 2) {
            vec3 naturalNormal = cross(side, tangent);
            vec3 viewDir = toCamVec * inversesqrt(max(dot(toCamVec, toCamVec), 1e-6));
            float edgeOn = 1.0 - abs(dot(naturalNormal, viewDir));
            float distScale = clamp((distToCam - 4.0) * 0.05, 0.0, 1.0);
            float tipAssist = smoothstep(0.35, 0.92, t);
            // Restrained view-facing assist preserves organic 360-deg tuft diversity from high cameras
            // instead of aligning blades into diagonal cross-hatch louvers.
            float viewAssist = mix(0.10, 0.36, distScale);
            float edgeAssist = mix(mix(0.32, 0.62, distScale), 0.70, tipAssist);
            viewAssist = mix(viewAssist, edgeAssist, edgeOn * edgeOn);
            vec3 mixedSide = mix(side, viewSide3D, viewAssist);
            side = mixedSide * inversesqrt(max(dot(mixedSide, mixedSide), 1e-8));
        } else {
            vec3 mixedSide = mix(side, viewSide3D, 0.42);
            side = mixedSide * inversesqrt(max(dot(mixedSide, mixedSide), 1e-8));
        }
    }
#elif defined(NATURE_BLADE_POSITION_ONLY)
    // Gentle sun-facing assist (0.35 instead of 0.88) keeps tuft rosette diversity so low-sun
    // grass shadows dapple organically instead of stamping parallel horizontal stripes.
    vec3 lightRay = vec3(mvp[0][2], mvp[1][2], mvp[2][2]);
    vec3 sunSide = cross(tangent, lightRay);
    float ssLenSq = dot(sunSide, sunSide);
    if (ssLenSq > 1e-8) {
        sunSide *= inversesqrt(ssLenSq);
        if (dot(side, sunSide) < 0.0) sunSide = -sunSide;
        vec3 alignedSide = mix(side, sunSide, 0.35);
        side = alignedSide * inversesqrt(max(dot(alignedSide, alignedSide), 1e-8));
    }
#endif

    vec3 geometricNormal = cross(side, tangent);
    if (geometricNormal.y < 0.0) geometricNormal = -geometricNormal;
    if (geometricNormal.y < 0.28) {
        geometricNormal.y = 0.28;
        geometricNormal *= inversesqrt(max(dot(geometricNormal, geometricNormal), 1e-8));
    }

    float sinPiT = 4.0 * ut;
    float profile;
    if (isReed) {
        profile = (0.82 + 0.36 * sinPiT) * max(0.18, 1.0 - t2 * (0.64 + 0.20 * t));
    } else if (isSeedhead) {
        float stalk = min(1.0, 0.54 + 1.35 * t);
        float tasselTaper = (t > 0.75) ? max(0.24, 1.0 - (t - 0.75) * 3.0) : 1.0;
        profile = stalk * tasselTaper;
    } else if (biomeForm == 1) {
        float sheath = 0.90 + 0.06 * (1.0 - smoothstep(0.0, 0.16, t));
        float taper = max(0.05, 1.0 - 0.30 * t - 0.44 * t2 - 0.21 * t2 * t);
        profile = sheath * taper;
    } else if (biomeForm == 2) {
        float sheath = 0.96 + 0.06 * (1.0 - smoothstep(0.0, 0.16, t));
        float taper = max(0.06, 1.0 - 0.26 * t - 0.46 * t2 - 0.22 * t2 * t);
        profile = sheath * taper;
    } else if (biomeForm == 3) {
        float lancet = 0.92 + 0.12 * sinPiT;
        float taper = max(0.05, 1.0 - 0.28 * t - 0.45 * t2 - 0.22 * t2 * t);
        profile = lancet * taper;
    } else if (grassTier == 1) {
        // Short turf (low creeping lawn grass): fuller broad-leaf blade that holds
        // width past mid-leaf before rounding smoothly into a soft lance tip.
        float leafBody = 1.04 + 0.14 * sinPiT;
        float softTip = max(0.10, 1.0 - 0.10 * t - 0.34 * t2 - 0.46 * t2 * t);
        profile = leafBody * softTip;
    } else if (grassTier == 3) {
        // Tall wild tussock: sturdy lower ribbon culm tapering into a long whip-slender tip.
        float culm = 0.94 + 0.18 * sinPiT * (1.0 - 0.35 * t);
        float whipTaper = max(0.04, 1.0 - 0.24 * t - 0.52 * t2 - 0.20 * t2 * t);
        profile = culm * whipTaper;
    } else {
        float sheath = 0.98 + 0.05 * (1.0 - smoothstep(0.0, 0.16, t));
        float taper = max(0.05, 1.0 - 0.18 * t - 0.50 * t2 - 0.27 * t2 * t);
        profile = sheath * taper;
    }
    float halfWidth = p1.w * 0.50 * profile;
    float archScale = (biomeForm == 3) ? 0.145 : ((grassTier == 1) ? 0.085 : ((grassTier == 3) ? 0.145 : 0.115));
    float spineArch = p1.w * archScale * sinPiT;

    float fadeAlpha = 1.0;
    float fadeProgress = 0.0;
#ifdef NATURE_VISIBLE_TUFT_LOD
    // Pitch-adaptive ribbon fullness + subtle distance optical-coverage compensation (Bach-Lau-Song.html)
    // so thinning midground blades coalesce into velvety silk waves instead of prickly stipple.
    if (!isReed && !isSeedhead) {
        vec3 camViewDir = toCamVec * inversesqrt(max(dot(toCamVec, toCamVec), 1e-6));
        float steepPitch = smoothstep(0.32, 0.82, abs(camViewDir.y));
        halfWidth *= mix(1.0, 1.16 - 0.16 * t, steepPitch);
        float gap = max(0.0, distToCam - 4.0);
        float distFill = min(1.52, 0.92 + 0.08 * (1.0 + 0.025 * gap * gap));
        halfWidth *= distFill;
    }
    // Preserve slender, cleanly tapered grass silhouettes at distance without
    // letting narrow shoots snap into subpixel wires or broad square fans.
    float minHalfWidth = distToCam * 0.00080;
    if (!isReed && !isSeedhead) {
        float support = min(distToCam * 0.00068, p1.w * 1.32);
        minHalfWidth = support * (1.0 - 0.58 * smoothstep(0.42, 1.0, t));
    }
    halfWidth = max(halfWidth, minHalfWidth);

    // Apply perimeter fade consistently to spine and halfWidth BEFORE assembling position
    // so s_cachedHalfWidth matches position exactly (eliminates wind-reconstructed spine shear).
    if (u_tuftFadeRange.y > 0.0 && distToCam > u_tuftFadeRange.x) {
        float perimeterFade = clamp((u_tuftFadeRange.y - distToCam) /
                                    max(u_tuftFadeRange.y - u_tuftFadeRange.x, 0.001), 0.0, 1.0);
        fadeProgress = 1.0 - perimeterFade;
        float scaleFade = smoothstep(0.0, 1.0, perimeterFade);
        float widthBoost = mix(1.22, 1.0, perimeterFade);
        center = p0.xyz + (center - p0.xyz) * scaleFade;
        spineArch *= scaleFade;
        halfWidth = max(halfWidth * scaleFade * widthBoost,
                        minHalfWidth * smoothstep(0.0, 0.24, perimeterFade));
        fadeAlpha = smoothstep(0.0, 0.95, perimeterFade);
    }
#elif defined(NATURE_BLADE_POSITION_ONLY)
    // Grounded basal tuft shadow mass: taper slender upper tips (semi-translucent in real grass)
    // and compress vertical reach (~0.38x) so low-angle morning sun grounds tuft roots softly
    // without projecting long horizontal black barcode stripes across bare soil gaps.
    center = p0.xyz + (center - p0.xyz) * NatureShadowHeightScale(grassTier);
    float tipShadowTaper = 1.0 - smoothstep(0.28, 0.86, t);
    float tierShadowBase = (grassTier == 1) ? 0.0075 : ((grassTier == 3) ? 0.0110 : 0.0092);
    halfWidth = max(halfWidth * 0.86, tierShadowBase * max(profile, 0.30)) * tipShadowTaper;
#endif

    s_cachedTangent = tangent;
    s_cachedSide = side;
    s_cachedHalfWidth = halfWidth;
    position = center + side * (halfWidth * sideSign) + geometricNormal * spineArch;

#if defined(NATURE_BLADE_POSITION_ONLY) || defined(NATURE_BLADE_VELOCITY_ONLY)
    normal = vec3(0.0, 1.0, 0.0);
#ifdef NATURE_BLADE_VELOCITY_ONLY
    // The velocity pass uses coverage alpha and the same blade geometry.
    color = vec4(0.0, 0.0, 0.0, fadeAlpha);
#else
    color = vec4(1.0);
#endif
    windUV = vec2(p0.w, t);
    surfaceUV = vec2(sideSign, t);
#else
    if (u_geometryLod < 2) {
        vec3 rawSphere = position - vec3(clump.x, clump.y - 0.04, clump.z);
        vec3 sphereDirection = rawSphere * inversesqrt(max(dot(rawSphere, rawSphere), 1e-8));
        float upBlend = mix(0.32, 0.48, t);
        vec3 rawTarget = mix(sphereDirection, vec3(0.0, 1.0, 0.0), upBlend);
        vec3 target = rawTarget * inversesqrt(max(dot(rawTarget, rawTarget), 1e-8));
        float edgeTilt = sideSign * (0.18 * (1.0 - 0.35 * t));
        vec3 meshNormal = (geometricNormal + side * edgeTilt) * inversesqrt(1.0 + edgeTilt * edgeTilt);
        vec3 rawFinalN = mix(meshNormal, target, mix(0.44, 0.56, t));
        normal = rawFinalN * inversesqrt(max(dot(rawFinalN, rawFinalN), 1e-8));
    } else {
        vec3 rawFastN = mix(geometricNormal, vec3(0.0, 1.0, 0.0), 0.58);
        normal = rawFastN * inversesqrt(max(dot(rawFastN, rawFastN), 1e-8));
    }

    float bladeHash = fract(float(localBlade) * 0.6180339 + p0.w * 1.73205);
    float tierShade = (localBlade < 2) ? 1.03 : ((localBlade < 4) ? 1.00 : 0.96);
    float nearBladeTone = (0.95 + 0.10 * bladeHash) * tierShade;
    // Coalesce high-frequency per-blade tonal chatter smoothly starting at 5m.
    float midCohesion = 0.0;
#ifdef NATURE_VISIBLE_TUFT_LOD
    midCohesion = smoothstep(5.0, 18.0, distToCam);
#endif
    float bladeTone = mix(nearBladeTone, 1.0, midCohesion * 0.86);

    vec3 rootNorm = NatureUnpackRGB(p2.w);
    vec3 tipNorm  = NatureUnpackRGB(p3.w);
    vec3 hueVar = mix(vec3(0.94, 1.01, 0.98), vec3(1.05, 1.01, 0.90), bladeHash);
    hueVar = mix(hueVar, vec3(1.00, 1.01, 0.96), midCohesion * 0.80);
    bool green = biomeForm == 0 && tipNorm.g > tipNorm.b;
    if (green) tipNorm *= hueVar;
    vec3 viridianMid = mix(rootNorm, tipNorm, 0.54);
    if (green) viridianMid *= vec3(0.98, 1.01, 0.94);

    float lowerMix = smoothstep(0.0, 0.42, t);
    float upperMix = smoothstep(0.30, 0.90, t);
    vec3 gradCol = mix(mix(rootNorm, viridianMid, lowerMix), tipNorm, upperMix);

    // Softer root darkening keeps lush shaded jade troughs instead of dark muddy speckles,
    // plus subtle sunlit chartreuse-gold tip warmth inspired by Bach-Lau-Song.html.
    float baseOcclusion = mix(mix(0.90, 0.96, midCohesion), 1.0, smoothstep(0.0, 0.34, t));
    baseOcclusion = mix(baseOcclusion, 1.0, smoothstep(0.05, 0.75, fadeProgress));
    vec3 smoothCol = gradCol * (baseOcclusion * bladeTone);
    if (green && !isReed) {
        smoothCol += vec3(0.068, 0.074, 0.036) * (t * t) * (0.45 + 0.55 * bladeHash);
    }
    smoothCol = clamp(smoothCol, 0.0, 1.0);
#ifdef NATURE_VISIBLE_TUFT_LOD
    // Harmonize fading outer blades directly onto the shared MeadowCanopyColor ground value
    // so LOD2 -> terrain handoff is seamless with zero dark isolated speckles at the meadow rim.
    if (green && !isReed) {
        vec2 habitatXZ = (clump.xyz + u_worldOffset).xz;
        float habitat;
#ifdef NATURE_GPU_INDIRECT_CAPABLE
        if (u_gpuIndirect != 0) habitat = s_tuftFields.y;
        else
#endif
            habitat = MeadowHabitat(habitatXZ);
        vec3 groundCanopyMatch = clamp(MeadowCanopyColor(habitat) * 1.18, 0.0, 1.0);
        float groundMatchW = clamp(midCohesion * 0.22 + smoothstep(0.08, 0.85, fadeProgress) * 0.78, 0.0, 0.92);
        smoothCol = mix(smoothCol, groundCanopyMatch, groundMatchW);
    }
#endif
    if (biomeForm == 2 && t > 0.58) {
        float rimeT = smoothstep(0.58, 0.96, t);
        smoothCol = mix(smoothCol, vec3(0.84, 0.90, 0.96), rimeT * 0.40);
    } else if (biomeForm == 3 && t > 0.65) {
        float minT = smoothstep(0.65, 0.96, t);
        smoothCol = mix(smoothCol, tipNorm * vec3(1.12, 1.08, 0.92), minT * 0.32);
    }
    if (isSeedhead && biomeForm != 2 && t > 0.70) {
        float plumeT = smoothstep(0.70, 0.88, t);
        vec3 plumeSilk = mix(tipNorm, vec3(0.84, 0.82, 0.65), 0.58);
        smoothCol = mix(smoothCol, plumeSilk * bladeTone, plumeT * 0.68);
    }

    color = vec4(smoothCol, fadeAlpha);
    windUV = vec2(p0.w, t);
    surfaceUV = vec2(sideSign, t);
#endif
}
