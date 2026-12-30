#version 330

in vec3 vertexPosition;
in vec2 vertexTexCoord;

uniform mat4 mvp;
uniform vec3 u_modelPos;
uniform vec2 u_lakeRadii;
uniform float u_time;
uniform float u_waveHeight;
uniform float u_waveScale;
uniform float u_waveSpeed;
uniform vec2 u_flowVelocity;
uniform int u_waterShape;    // 0 = Radial, 1 = Rect, 2 = Strip, 3 = Custom Depth
uniform float u_oceanMode;   // 0 = inland wave trains, 1 = Gerstner swells
uniform vec3 u_waterInteractor;
uniform vec3 u_waterVelocity;
uniform float u_waterRadius;
uniform sampler2D u_waveFieldTex;
uniform int u_waveFieldEnabled;
uniform vec4 u_sweBounds;    // xy = global SWE centerXZ, zw = invHalfSizeXZ (0 = legacy local coord)
uniform int u_flowFieldEnabled;
uniform float u_rainRise;    // storm swell (m) applied to deep terrain-water vertices

out vec3 fragPosition;
out vec2 fragLakeCoord;
out vec2 fragWorldXZ;
out float fragShoreFade;
out float fragWaterDepth;
out float fragOceanCrest;
out vec3 fragOceanNormal;

// Expects pre-normalized unit direction `d`
vec3 addOceanGerstner(vec2 xz, vec2 d, float steepness, float wavelength, float speedMul, float tVal,
                      inout vec3 tangent, inout vec3 binormal, inout float crestAccum)
{
    float k = 6.2831853 / wavelength;
    float c = sqrt(9.81 / k) * speedMul;
    float f = k * (dot(d, xz) - c * tVal);
    float a = steepness / k;
    float s = sin(f);
    float co = cos(f);
    float dxs = d.x * steepness * s;
    float dys = d.y * steepness * s;
    tangent  += vec3(-d.x * dxs, d.x * steepness * co, -d.y * dxs);
    binormal += vec3(-d.x * dys, d.y * steepness * co, -d.y * dys);
    float sPos = max(0.0, s);
    crestAccum += steepness * (sPos * sqrt(sPos)); // NaN-safe fast approximation of pow(sPos, 1.4)
    return vec3(d.x * a * co, a * s, d.y * a * co);
}

void main()
{
    vec3 local = vertexPosition;
    vec3 world = (u_waterShape == 3) ? local : (local + u_modelPos);
    bool oceanWaves = (u_oceanMode > 0.5);

    vec2 coord = vertexTexCoord * 2.0 - 1.0;
    float shoreFade = 1.0;

    if (u_waterShape == 0) {
        shoreFade = 1.0 - smoothstep(0.75, 0.98, length(coord));
    } else if (u_waterShape == 1) {
        vec2 edge = smoothstep(vec2(0.80), vec2(0.98), abs(coord));
        shoreFade = (1.0 - edge.x) * (1.0 - edge.y);
    } else if (u_waterShape == 2) {
        shoreFade = 1.0 - smoothstep(0.72, 0.98, abs(coord.y));
    } else if (u_waterShape == 3) {
        shoreFade = smoothstep(0.0, 0.25, vertexTexCoord.x);
        if (u_lakeRadii.x > 0.001 && u_lakeRadii.y > 0.001) {
            coord = (world.xz - u_modelPos.xz) / u_lakeRadii;
        }
    }

    float oceanCrestOut = 0.0;
    vec3 oceanNormalOut = vec3(0.0, 1.0, 0.0);
    if (oceanWaves) {
        float t = mod(u_time * u_waveSpeed, 6283.185307);
        float owWaveScale = (u_lakeRadii.x > 500.0) ? (u_lakeRadii.x * (1.0 / 420.0)) : 1.0;
        float horizonCalm = 1.0 - smoothstep(0.55, 0.90, max(abs(coord.x), abs(coord.y)));
        float amp = u_waveHeight * 1.45 * shoreFade * horizonCalm;
        if (amp > 0.0001) {
            vec3 tangent = vec3(1.0, 0.0, 0.0);
            vec3 binormal = vec3(0.0, 0.0, 1.0);
            float crest = 0.0;
            vec3 disp = vec3(0.0);
            // 4 Golden-Ratio Gerstner swells with pre-normalized unit directions
            disp += addOceanGerstner(world.xz, vec2(-0.9600000,  0.2800000), 0.24 * amp, 54.0 * owWaveScale, 1.15, t, tangent, binormal, crest);
            disp += addOceanGerstner(world.xz, vec2(-0.9117339, -0.4107812), 0.20 * amp, 34.0 * owWaveScale, 1.08, t, tangent, binormal, crest);
            disp += addOceanGerstner(world.xz, vec2(-0.9869329,  0.1611319), 0.16 * amp, 22.0 * owWaveScale, 1.02, t, tangent, binormal, crest);
            disp += addOceanGerstner(world.xz, vec2(-0.8411785,  0.5407576), 0.13 * amp, 14.0 * owWaveScale, 0.96, t, tangent, binormal, crest);
            local += disp;
            world += disp;
            vec3 rawN = cross(binormal, tangent);
            vec3 nAnalytic = rawN * inversesqrt(max(dot(rawN, rawN), 1e-8));
            if (nAnalytic.y < 0.0) nAnalytic = -nAnalytic;
            oceanNormalOut = nAnalytic;
            oceanCrestOut = clamp(crest * 1.05, 0.0, 1.6);
        }
    } else if (shoreFade > 0.001 && u_waveHeight > 0.0001) {
        float t = mod(u_time * u_waveSpeed, 6283.185307);
        float effFlowLenSq = dot(u_flowVelocity, u_flowVelocity);
        vec2 normFlowDir = (effFlowLenSq > 1e-6) ? (u_flowVelocity * inversesqrt(effFlowLenSq)) : vec2(0.55, 0.83);
        vec2 perpFlow = vec2(-normFlowDir.y, normFlowDir.x);

        // Pre-normalized combinations of orthonormal (normFlowDir, perpFlow)
        vec2 d0 = normFlowDir * 0.9805807 + perpFlow * 0.1961161;
        vec2 d1 = normFlowDir * 0.9805807 - perpFlow * 0.1961161;
        vec2 d2 = normFlowDir * 0.9955424 + perpFlow * 0.0943145;

        vec2 warp = vec2(sin(world.z * 0.45 + t * 0.55), cos(world.x * 0.45 - t * 0.45)) * 0.35;
        vec2 pw = world.xz + warp;
        vec3 waves = sin(vec3(
            dot(pw, d0) * (u_waveScale * 1.1) - t * 2.8,
            dot(pw, d1) * (u_waveScale * 1.6) - t * 3.5,
            dot(pw, d2) * (u_waveScale * 2.2) - t * 4.4));
        float dispY = dot(waves, vec3(0.45, 0.35, 0.20)) * u_waveHeight * shoreFade;
        local.y += dispY;
        world.y += dispY;
    }

    if (u_waterShape == 3 && u_rainRise > 0.0001) {
        float lift = u_rainRise * smoothstep(0.08, 0.50, vertexTexCoord.x);
        local.y += lift;
        world.y += lift;
    }

    // Real 3D geometric surface wave displacement from the sliding 128x128 2D SWE heightfield
    if (u_waveFieldEnabled > 0 && u_sweBounds.z > 0.0001 && shoreFade > 0.001) {
        vec2 sweRel = (world.xz - u_sweBounds.xy) * u_sweBounds.zw;
        float sweMax = max(abs(sweRel.x), abs(sweRel.y));
        if (sweMax < 0.98) {
            float sweEdge = 1.0 - smoothstep(0.76, 0.98, sweMax);
            float sweH = (textureLod(u_waveFieldTex, sweRel * 0.5 + 0.5, 0.0).b - (128.0 / 255.0)) * 0.645;
            float dispSwe = sweH * sweEdge * shoreFade;
            local.y += dispSwe;
            world.y += dispSwe;
        }
    }

    fragPosition    = world;
    fragLakeCoord   = coord;
    fragWorldXZ     = world.xz;
    fragShoreFade   = shoreFade;
    fragWaterDepth  = max(0.0, vertexTexCoord.x);
    fragOceanCrest  = oceanCrestOut;
    fragOceanNormal = oceanNormalOut;

    gl_Position = mvp * vec4(local, 1.0);
}