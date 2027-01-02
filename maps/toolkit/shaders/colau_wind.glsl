// Shared Bach Lau circular-arc deformation & wind-gust wave sampling.
// Used identically by visible, shadow, and TAA velocity passes.
uniform sampler2D u_interactionMap;
uniform vec2 u_interactionCenter;
uniform float u_interactionWorldSize;
uniform float u_interactionMaxBend;
uniform int u_interactionEnabled;

struct CoLauArcState {
    vec3 pos;
    vec2 bendVec;
    float shimmer;
};

CoLauArcState CoLauEvalArcAt(vec3 rootLocal, vec3 rootWorld, float stemH, float sc,
                             float yaw, float seed, float shapeX, float yNorm,
                             float isPlume, float halfWidth, vec2 sideXZ,
                             float evalTime, sampler2D interMap, vec2 interCenter, int interEnabled)
{
    CoLauArcState outState;
    outState.shimmer = 0.0;

    // Resting botanical splay rotated by placement yaw so stands radiate organically.
    float cY = cos(yaw);
    float sY = sin(yaw);
    float leanMagX = 0.099 + 0.39 * (seed - 0.5);
    float leanMagZ = 0.34 * (fract(seed * 41.0) - 0.5);
    vec2 restLean = vec2(cY * leanMagX + sY * leanMagZ, -sY * leanMagX + cY * leanMagZ);

    // Sample live Core Wind (zero wave motion when Core Wind is zero).
    vec2 clumpCell = floor(rootWorld.xz * 0.45);
    float clumpHash = fract(52.9829189 * fract(dot(clumpCell, vec2(0.06711056, 0.00583715))));
    float clumpStiffness = mix(0.68, 1.24, clumpHash);
    float stemCompliance = (0.86 + 0.108 * seed) * clumpStiffness * mix(0.88, 1.0, isPlume);

    float maxAllowedBend = min(max(u_interactionMaxBend * 0.90, 0.08), stemH * 0.55);
    vec2 windBend = NatureVegetationWindBend(
        rootWorld, vec2(seed, 0.85), evalTime, u_windStrength * stemCompliance, maxAllowedBend);

    float rawWindSq = dot(windBend, windBend);
    vec2 arcBend = vec2(0.0);
    if (rawWindSq > 1e-8) {
        float rawWindLen = sqrt(rawWindSq);
        vec2 wDir = windBend / rawWindLen;
        vec2 wPerp = vec2(-wDir.y, wDir.x);
        float gustStrength = clamp(rawWindLen / max(stemH * 0.16, 0.18), 0.0, 1.45);
        if (u_windWaveEnabled != 0) {
            vec4 gust = MeadowSampleGustWave(rootWorld.xz, evalTime);
            // Stalk bends with R, silky plume trails behind with G, eddies swirl with A.
            float lag = mix(0.24, 0.96, yNorm);
            float pressure = mix(gust.r, gust.g, lag);
            arcBend = (wDir * (0.20 + 1.48 * pressure) + wPerp * (0.48 * (gust.a - 0.5)))
                    * (gustStrength * stemCompliance * 0.65);
            outState.shimmer = min(gustStrength, 1.15) * (gust.b - 0.24) * 1.25;
        } else {
            arcBend = windBend * (1.35 / max(stemH * 0.45, 0.35));
        }
    }

    // Add local blast impulses (Radial Blast / Vortex / Turbulence).
    vec2 impact = NatureDominantWindImpact(rootWorld) * (0.95 * stemCompliance);
    arcBend += impact / max(stemH * 0.45, 0.35);

    // Player / skill interaction push from the live interaction map.
    float tramplePress = 0.0;
    if (interEnabled != 0 && u_interactionWorldSize > 0.0001) {
        vec2 uvOffset = (rootWorld.xz - interCenter) / u_interactionWorldSize;
        float maxAxis = max(abs(uvOffset.x), abs(uvOffset.y));
        if (maxAxis < 0.5) {
            vec2 interactionUV = uvOffset + 0.5;
            vec3 sampleValue = textureLod(interMap, interactionUV, 0.0).rgb;
            vec2 pushDirection = sampleValue.rg * 2.0 - 1.0;
            float edgeFeather = clamp((0.50 - maxAxis) * 12.5, 0.0, 1.0);
            edgeFeather *= edgeFeather * (3.0 - 2.0 * edgeFeather);
            tramplePress = sampleValue.b * edgeFeather;
            arcBend += pushDirection * (tramplePress * 1.85);
        }
    }

    vec2 a = restLean + arcBend;
    // Softly bound max angular curvature so bent reeds arch gracefully without folding flat.
    float l2 = dot(a, a);
    a *= inversesqrt(max(1.0, l2 * 0.2025));

    float hScale, zScale;
    float sArc = yNorm * (0.88 + 0.12 * yNorm);
    MeadowCircularArcFactors(yNorm, dot(a, a) * sArc * sArc, hScale, zScale);
    float spanY = stemH * yNorm * (1.0 - 0.34 * tramplePress);
    float horizSpan = stemH * (1.0 - 0.34 * tramplePress);
    vec3 pos = rootLocal + vec3(a.x * zScale * horizSpan,
                                hScale * spanY,
                                a.y * zScale * horizSpan);

    // Roll ribbon width along the arc tangent so leaning plumes preserve full silky volume.
    float roll = clamp(dot(a, sideXZ) * sArc * 0.875, -1.48, 1.48);
    float m = roll * roll;
    float wOffset = shapeX * halfWidth * sc;
    pos.xz += sideXZ * (wOffset * (1.0 - m * (0.448 - 0.066 * m)));
    pos.y -= wOffset * roll * (0.906 - 0.122 * m);

    outState.pos = pos;
    outState.bendVec = a;
    return outState;
}

// Keep the visible ribbon and the velocity depth test on the same silhouette.
float CoLauRibbonWidth(float seed, float distToCam, float yNorm, float isPlume, float show)
{
    float plumeFullW = (0.145 + 0.080 * fract(seed * 31.0)) * (1.0 + 0.015 * distToCam);
    float stemFullW = (0.011 + 0.00050 * distToCam) * mix(1.0, 0.60, clamp(yNorm / 0.60, 0.0, 1.0));
    return mix(stemFullW, plumeFullW, isPlume) * show;
}
