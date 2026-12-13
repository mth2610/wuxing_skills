#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

#ifdef GL_ES
precision highp int;
#endif

in vec3 fragSphereDir;
uniform vec4 u_wave;   // age, seed, swirl, current radius
uniform vec4 u_optics; // life and intensity, bloom boost, thickness, partial arc flag
uniform int u_variant;
uniform vec3 u_primary;
uniform vec3 u_highlight;
uniform vec3 u_shadow;
uniform vec3 u_arcAxis;
uniform vec3 u_arcNormal;
uniform vec2 u_arcCos;

void main()
{
    vec3 n = normalize(fragSphereDir);
    float t = u_wave.x;
    float seed = u_wave.y;
    float arc = 1.0;
    if (u_optics.w > 0.5) {
        vec3 projected = n - u_arcNormal * dot(n, u_arcNormal);
        float len = length(projected);
        float side = dot(projected, u_arcAxis) / max(len, 0.0001);
        arc = smoothstep(u_arcCos.x, u_arcCos.y, side) * smoothstep(0.0, 0.14, len);
    }

    float spin = u_wave.z * t * 0.36 + seed;
    vec2 turn = mat2(cos(spin), -sin(spin), sin(spin), cos(spin)) * n.xz;
    vec3 q = vec3(turn.x, n.y, turn.y);
    vec3 drift = vec3(seed, -t * 1.6, seed * 0.32 + t);
    float billow = vnoise3(q * 3.9 + drift);
    float flow = vnoise3(q * 7.6 + drift + vec3(billow * 1.7));
    float footprint = length(fwidth(q));
    float fine = vnoise3(q * 19.0 + drift - vec3(t * 1.1, flow, 0.0));
    fine = mix(fine, 0.5, smoothstep(0.2, 0.65, footprint * 19.0));
    float film = smoothstep(0.23, 0.81, flow * 0.54 + billow * 0.26 + fine * 0.2);

    float bands = 0.5 + 0.5 * cos(q.y * 18.0 + billow * 5.0 - t * 6.0);
    // A tilted brush stroke curls across the shell without a longitude seam.
    float spine = q.y + 0.42 * q.x * q.z + 0.22 * q.x
                + 0.065 * (flow - 0.5) + 0.16 * sin(t * 4.0);
    float brush = abs(spine) - 0.26 - 0.14 * q.z;
    float aa = min(0.11, fwidth(brush) * 0.55);
    float width = (0.016 + 0.049 * abs(q.x)) * sqrt(u_optics.z);
    float edge = (1.0 - smoothstep(0.0, width + aa, abs(brush))) * width / (width + aa);
    float veins = 0.0;
    float modulation = 1.0;
    if (u_variant == 0) {
        float taper = 0.25 + 0.75 * smoothstep(-0.55, 0.9, q.x * smoothstep(-0.15, 0.15, spine) * 2.0 - q.x);
        float tail = 1.0 - smoothstep(0.0, 0.022 + aa, abs(brush + 0.10 + 0.05 * billow));
        veins = (1.5 * edge + 0.62 * tail * film) * taper;
        modulation = 0.61 + 0.39 * taper;
        film *= 1.0 - 0.76 * smoothstep(0.04, 0.36, abs(brush));
    } else if (u_variant == 1) {
        veins = pow(film, 2.2) * (0.65 + 0.35 * bands) + edge * (0.28 + 0.65 * film);
    } else if (u_variant == 2) {
        veins = (1.0 - smoothstep(0.035, 0.18, abs(billow - 0.48))) * film;
        modulation = 0.60 + 0.55 * billow;
    } else if (u_variant == 3) {
        veins = 2.1 * pow(fine, 4.5) * (0.54 + 0.46 * bands);
    } else if (u_variant == 4) {
        vec3 warp = vec3(billow, flow, fine) * 1.65 + vec3(0.0, t * 1.45, seed);
        float braid = vnoise3(q * 8.7 + warp);
        veins = (1.0 - smoothstep(0.021, 0.105 + 0.6 * footprint, abs(braid - 0.5))) *
                smoothstep(0.28, 0.68, flow);
        modulation = 0.65 + 0.35 * flow;
    } else if (u_variant == 5) {
        vec2 axis = q.xz;
        float len = max(length(axis), 1e-4);
        vec2 p = axis / len;
        vec2 p2 = vec2(p.x * p.x - p.y * p.y, 2.0 * p.x * p.y);
        vec2 p4 = vec2(p2.x * p2.x - p2.y * p2.y, 2.0 * p2.x * p2.y);
        float lobes = (p4.x * p4.x - p4.y * p4.y) * smoothstep(0.0, 0.42, len);
        modulation = 0.70 + 0.30 * lobes;
        veins = pow(bands, 3.0) * modulation;
    } else {
        // Fractured solar crust with a narrow, luminous boundary.
        float crust = 0.64 * flow + 0.36 * fine - 0.49;
        float seam = 1.0 - smoothstep(0.0, 0.038 + 0.38 * footprint, abs(crust));
        veins = (seam + 0.45 * smoothstep(0.0, 0.22, crust)) * (0.32 + billow);
        modulation = 0.84 + 0.24 * billow;
        film = smoothstep(-0.16, 0.09, -crust);
    }

    vec3 normal = normalize(fragNormal);
    vec3 face = cross(dFdx(fragPosition), dFdy(fragPosition));
    float faceLengthSq = dot(face, face);
    if (faceLengthSq > 1e-18) {
        vec3 displacedNormal = face * inversesqrt(faceLengthSq);
        if (dot(displacedNormal, normal) < 0.0) displacedNormal = -displacedNormal;
        normal = normalize(mix(normal, displacedNormal, 0.26));
    }
    vec3 eye = normalize(-fragPosition + vec3(0.0, 0.0, 1e-6));
    float ndv = clamp(abs(dot(normal, eye)), 0.0, 1.0);
    float grazing = 1.0 - ndv;
    // A translucent shell has a longer optical path at grazing angles.
    float thickness = u_optics.z;
    float opticalPath = inversesqrt(ndv * ndv + 0.075 * thickness);
    float horizon = pow(grazing, 4.2 / sqrt(thickness));
    float core = pow(grazing, 8.2 / sqrt(thickness)) * (0.26 + 0.74 * film);
    float density = (0.038 + 0.37 * film + 0.34 * veins) * opticalPath * modulation
                  + horizon * (0.32 + 0.53 * film);
    float life = u_optics.x * arc;
    float coverage = 1.0 - exp2(-1.9 * density * life * sqrt(thickness));

    vec3 body = mix(u_shadow * 0.47, u_primary * 0.54,
                    clamp(0.24 * film + 0.34 * horizon + 0.14 * veins, 0.0, 1.0));
    vec3 light = u_primary * (0.40 * horizon * modulation + 0.16 * film * grazing + 0.32 * veins)
               + u_highlight * (0.68 * core * modulation + 0.21 * veins * veins);
    vec3 glow = VFX_TonemapSafeEmission(light, 1.0 + 1.45 * u_optics.y, life);
    finalColor = VFX_ResolvePremultiplied(body, 1.0, coverage, glow, 1.0, 1.0);
}
