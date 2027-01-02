#version 330
#include "maps/toolkit/shaders/nature_wind_impact.glsl"
#include "maps/toolkit/shaders/nature_wind_field.glsl"
#include "maps/toolkit/shaders/seismic_displacement.glsl"

in vec3 vertexPosition;
in vec2 vertexTexCoord; // x = normalized height/radial progress [0..1], y = part mask (0=bark, 0.5=accent/thorn, 1.0=foliage)
in vec3 vertexNormal;
in vec4 vertexColor;    // rgb = vertex botanical color, a = wind compliance (0=root/wood, 1=leaf tip)

uniform mat4 mvp;
uniform vec3 u_worldOffset;
uniform mat4 u_lightVP;
uniform mat4 u_staticLightVP;
uniform float u_time;
uniform float u_windStrength;
uniform vec3 u_viewPos;
uniform sampler2D u_interactionMap;
uniform vec2 u_interactionCenter;
uniform float u_interactionWorldSize;
uniform float u_interactionMaxBend;
uniform int u_interactionEnabled;
uniform sampler2D u_shrubInstanceTex;

out vec3 fragPosition;
out vec3 fragNormal;
out vec4 fragColor;     // rgb = tinted vertex color, a = part mask (vertexTexCoord.y)
out vec4 v_shrubParams; // x = rootHeight, y = dryness, z = scorch, w = frost
out vec4 v_lightSpace;
out vec4 v_staticLightSpace;

vec4 FetchShrubTexel(int texelIdx)
{
    return texelFetch(u_shrubInstanceTex, ivec2(texelIdx & 511, texelIdx >> 9), 0);
}

void main()
{
    int base = gl_InstanceID * 2;
    vec4 t0 = FetchShrubTexel(base);
    vec4 t1 = FetchShrubTexel(base + 1);

    vec3 instPos = t0.xyz + u_worldOffset;
    float rotRad = t0.w;
    float scaleXZ = t1.x;
    float scaleY = t1.y;

    float packedState = max(t1.z, 0.0);
    uint stateInt = uint(floor(packedState));
    float dryness = float((stateInt >> 4u) & 15u) * (1.0 / 15.0);
    float scorch  = float((stateInt >> 8u) & 15u) * (1.0 / 15.0);
    float frost   = float((stateInt >> 12u) & 15u) * (1.0 / 15.0);
    float phase   = fract(packedState);

    float c = cos(rotRad);
    float s = sin(rotRad);
    vec3 lp = vec3(vertexPosition.x * scaleXZ, vertexPosition.y * scaleY, vertexPosition.z * scaleXZ);
    vec3 world = vec3(
        instPos.x + lp.x * c + lp.z * s,
        instPos.y + lp.y,
        instPos.z - lp.x * s + lp.z * c
    );

    // Inverse-transpose scale for non-uniform scaleXZ != scaleY (preserves accurate frost N.y & lighting)
    vec3 sn = vec3(vertexNormal.x * scaleY, vertexNormal.y * scaleXZ, vertexNormal.z * scaleY);
    vec3 wn = vec3(
        sn.x * c + sn.z * s,
        sn.y,
        -sn.x * s + sn.z * c
    );

    float hNorm = clamp(vertexTexCoord.x, 0.0, 1.0);
    float compliance = vertexColor.a;
    if (compliance > 0.001) {
        float maxAllowedBend = min(max(u_interactionMaxBend * 0.72, 0.04), max(scaleY * 0.45, 0.18));
        vec2 windBend = NatureVegetationWindBend(
            instPos, vec2(phase, hNorm), u_time, u_windStrength * compliance * (1.0 - scorch * 0.5), maxAllowedBend);
        windBend += NatureDominantWindImpact(instPos) * (0.75 * compliance);

        if (u_interactionEnabled != 0 && u_interactionWorldSize > 0.0001) {
            vec2 uvOffset = (instPos.xz - u_interactionCenter) / u_interactionWorldSize;
            float maxAxis = max(abs(uvOffset.x), abs(uvOffset.y));
            if (maxAxis < 0.5) {
                vec2 interactionUV = uvOffset + 0.5;
                vec3 sampleValue = textureLod(u_interactionMap, interactionUV, 0.0).rgb;
                vec2 pushDirection = sampleValue.rg * 2.0 - 1.0;
                float edgeFeather = clamp((0.50 - maxAxis) * 12.5, 0.0, 1.0);
                edgeFeather *= edgeFeather * (3.0 - 2.0 * edgeFeather);
                windBend += pushDirection * (sampleValue.b * edgeFeather * maxAllowedBend * compliance);
            }
        }

        float bendSq = dot(windBend, windBend);
        if (bendSq > maxAllowedBend * maxAllowedBend) {
            windBend *= maxAllowedBend * inversesqrt(bendSq);
            bendSq = maxAllowedBend * maxAllowedBend;
        }

        float flutter = sin(mod(u_time * 4.5, 6283.185307) + phase * 6.2831853 + lp.x * 3.1 + lp.z * 2.7) *
                        (0.014 * min(u_windStrength, 0.25) + 0.004) * compliance;
        float bendFactor = hNorm * (0.35 + 0.65 * hNorm);
        world.xz += windBend * bendFactor + vec2(flutter, flutter * 0.7);
        world.y  -= bendSq * (0.14 * bendFactor);
        wn.xz    += windBend * (0.45 * bendFactor);
    }

    // Ride ground seismic wave deformation so shrubs stay rooted during earth/boss impacts
    vec2 seismicSlope = vec2(0.0);
    float seismicDY = EvaluateSeismicDisplacement(instPos.xz, seismicSlope);
    // Use the same root translation as the shadow pass. Keep the existing
    // artistic slope-dependent normal adjustment for lighting only.
    world.y += seismicDY;
    if (dot(seismicSlope, seismicSlope) > 1e-8) {
        wn = PerturbNormalWithSeismicWave(wn, seismicSlope);
    }

    float partMask = vertexTexCoord.y;
    vec3 tintedCol = vertexColor.rgb;
    if (partMask > 0.55) {
        // Exact 24-bit integer unpack (no +0.5 float32 ULP overflow turning WHITE into BLACK)
        uint packedRGB = uint(max(t1.w, 0.0));
        vec3 foliageTint = vec3(
            float((packedRGB >> 16u) & 255u),
            float((packedRGB >> 8u) & 255u),
            float(packedRGB & 255u)
        ) * (1.0 / 255.0);
        tintedCol = mix(tintedCol, tintedCol * foliageTint, smoothstep(0.55, 1.0, partMask));
    }

    fragPosition = world;
    fragNormal = wn * inversesqrt(max(dot(wn, wn), 1e-8));
    fragColor = vec4(tintedCol, partMask);
    v_shrubParams = vec4(hNorm, dryness, scorch, frost);

    vec3 toCam = instPos - u_viewPos;
    if (dot(toCam, toCam) <= 2304.0) { // 48m shadow receiver cutoff
        vec4 world4 = vec4(world, 1.0);
        v_lightSpace = u_lightVP * world4;
        v_staticLightSpace = u_staticLightVP * world4;
    } else {
        v_lightSpace = vec4(0.0, 0.0, 0.0, -1.0);
        v_staticLightSpace = vec4(0.0, 0.0, 0.0, -1.0);
    }

    gl_Position = mvp * vec4(world, 1.0);
}
