// Shared cỏ lau deformation before view- and light-facing ribbon expansion.
uniform sampler2D u_interactionMap;
uniform vec2 u_interactionCenter;
uniform float u_interactionWorldSize;
uniform float u_interactionMaxBend;
uniform int u_interactionEnabled;

vec3 CoLauWindOffsetAt(vec3 rootWorld, float seed, float stemH, float height,
                       float strandU, float radialNoise, float scale, float isStrand,
                       float evalTime, sampler2D interMap, vec2 interCenter, int interEnabled)
{
    // Meso-clump (~2.2m cell) stiffness and phase lag so neighboring reed clusters sway with
    // shared macro wind direction yet distinct compliance and rolling wave delay (Mali-safe IGN hash).
    vec2 clumpCell = floor(rootWorld.xz * 0.45);
    float clumpHash = fract(52.9829189 * fract(dot(clumpCell, vec2(0.06711056, 0.00583715))));
    float clumpStiffness = mix(0.58, 1.32, clumpHash);
    float clumpLag = (clumpHash - 0.5) * 1.45;
    float stemCompliance = 0.84 + 0.32 * fract(seed * 3.17);
    float effTime = evalTime - clumpLag * step(0.0001, u_windStrength);

    float maxAllowedBend = min(max(u_interactionMaxBend * 0.85, 0.05), stemH * 0.44);
    vec2 windBend = NatureVegetationWindBend(
        rootWorld, vec2(seed, 0.85), effTime, u_windStrength * clumpStiffness * stemCompliance, maxAllowedBend);
    windBend += NatureDominantWindImpact(rootWorld) * (0.85 * stemCompliance);

    // Player / skill interaction push
    if (interEnabled != 0 && u_interactionWorldSize > 0.0001) {
        vec2 uvOffset = (rootWorld.xz - interCenter) / u_interactionWorldSize;
        float maxAxis = max(abs(uvOffset.x), abs(uvOffset.y));
        if (maxAxis < 0.5) {
            vec2 interactionUV = uvOffset + 0.5;
            vec3 sampleValue = textureLod(interMap, interactionUV, 0.0).rgb;
            vec2 pushDirection = sampleValue.rg * 2.0 - 1.0;
            float edgeFeather = clamp((0.50 - maxAxis) * 12.5, 0.0, 1.0);
            edgeFeather *= edgeFeather * (3.0 - 2.0 * edgeFeather);
            windBend += pushDirection * (sampleValue.b * edgeFeather * maxAllowedBend);
        }
    }

    float bendSq = dot(windBend, windBend);
    float bendMag = 0.0;
    if (bendSq > maxAllowedBend * maxAllowedBend) {
        windBend *= maxAllowedBend * inversesqrt(bendSq);
        bendMag = maxAllowedBend;
    } else if (bendSq > 1e-10) {
        bendMag = sqrt(bendSq);
    }

    vec3 offset = vec3(windBend.x, -0.08 * bendMag, windBend.y) * (height * height);
    if (isStrand > 0.5 && bendMag > 1e-5) {
        float phase = evalTime * 5.2 + radialNoise * 40.0;
        float s = sin(phase);
        float c = cos(phase * 0.94);
        float strength = smoothstep(0.0, 0.04, bendMag) *
                         mix(0.6, 1.0, clamp(u_windStrength, 0.0, 1.0));
        offset += vec3(s, 0.35 * s * c, c) * (0.016 * pow(strandU, 1.4) * strength * scale);
    }
    return offset;
}

vec3 CoLauWindOffset(vec3 rootWorld, float seed, float stemH, float height,
                    float strandU, float radialNoise, float scale, float isStrand)
{
    return CoLauWindOffsetAt(rootWorld, seed, stemH, height, strandU, radialNoise, scale, isStrand,
                             u_time, u_interactionMap, u_interactionCenter, u_interactionEnabled);
}
