// Shared cỏ lau deformation before view- and light-facing ribbon expansion.
uniform sampler2D u_interactionMap;
uniform vec2 u_interactionCenter;
uniform float u_interactionWorldSize;
uniform float u_interactionMaxBend;
uniform int u_interactionEnabled;

vec3 CoLauWindOffset(vec3 rootWorld, float seed, float stemH, float height,
                    float strandU, float radialNoise, float scale, float isStrand)
{
    float maxAllowedBend = min(max(u_interactionMaxBend * 0.85, 0.05), stemH * 0.42);
    vec2 windBend = NatureVegetationWindBend(
        rootWorld, vec2(seed, 0.85), u_time, u_windStrength, maxAllowedBend);
    windBend += NatureDominantWindImpact(rootWorld) * 0.85;

    // Player / skill interaction push
    if (u_interactionEnabled != 0 && u_interactionWorldSize > 0.0001) {
        vec2 uvOffset = (rootWorld.xz - u_interactionCenter) / u_interactionWorldSize;
        float maxAxis = max(abs(uvOffset.x), abs(uvOffset.y));
        if (maxAxis < 0.5) {
            vec2 interactionUV = uvOffset + 0.5;
            vec3 sampleValue = textureLod(u_interactionMap, interactionUV, 0.0).rgb;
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
        float phase = u_time * 5.2 + radialNoise * 40.0;
        float s = sin(phase);
        float c = cos(phase * 0.94);
        float strength = smoothstep(0.0, 0.04, bendMag) *
                         mix(0.6, 1.0, clamp(u_windStrength, 0.0, 1.0));
        offset += vec3(s, 0.35 * s * c, c) * (0.016 * pow(strandU, 1.4) * strength * scale);
    }
    return offset;
}
