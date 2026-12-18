#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec3 v_viewNormal;
in float v_weight;
flat in int v_surface;

uniform vec3 u_bodyColor;
uniform vec3 u_glowColor;
uniform vec4 u_wave; // lifetime, seed phase, intensity, swirl
uniform vec2 u_cruise; // (flow time, cruise enabled); flow replaces t only for noise advection

// Match MSC_Surface. The integer is constant across each quad.
const int BOW = 0;
const int COLLAR = 1;
const int HELIX = 2;
const int DUST = 3;
const int STREAK = 4;

float polarNoise(vec2 p, float period)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 w = f * f * (3.0 - 2.0 * f);
    float a = mod(i.x, period);
    float b = mod(i.x + 1.0, period);
    return mix(mix(hash2(vec2(a, i.y)), hash2(vec2(b, i.y)), w.x),
               mix(hash2(vec2(a, i.y + 1.0)), hash2(vec2(b, i.y + 1.0)), w.x), w.y);
}

float ridge(float dist, float width, float pixel)
{
    return (1.0 - smoothstep(0.0, width + pixel, abs(dist))) * width / (width + pixel);
}

void main()
{
    vec2 uv = vec2(fract(fragTexCoord.x) * 2.0, fragTexCoord.y);
    float u = uv.x;
    float v = uv.y;
    float t = u_wave.x;
    float ft = u_cruise.y > 0.5 ? u_cruise.x : t;
    float seed = u_wave.y;
    // Compute derivatives outside the primitive-specific branches.
    vec2 pixel = clamp(fwidth(uv) * 0.62, vec2(0.002), vec2(0.14));
    vec3 normal = normalize(v_viewNormal);
    float facing = abs(dot(normal, normalize(-fragPosition)));
    float key = 0.5 + 0.5 * dot(normal, vec3(-0.38, 0.76, 0.53));
    float column = mix(1.10, 0.76, facing);
    float density;
    float scatter;
    float emission;
    float hot;
    float soot = 0.0;

    if (v_surface == STREAK) {
        float across = abs(u * 2.0 - 1.0);
        float taper = mix(0.82, 0.16, v);
        float filament = ridge(across, taper, pixel.x * 2.0);
        float ends = smoothstep(0.0, 0.12, v) * (1.0 - smoothstep(0.16, 1.0, v));
        density = ends * filament * 0.84;
        scatter = 0.39;
        emission = density * ridge(across, taper * 0.32, pixel.x) * (1.0 - v) * 0.94;
        hot = 0.42;
    } else {
        bool closed = v_surface == BOW || v_surface == COLLAR;
        float twist = closed ? v * (0.12 + 0.10 * v) * u_wave.w : 0.0;
        float coarse = polarNoise(vec2(u * 7.0 - ft * 0.44, v * 3.5 + seed), 7.0);
        float folds = polarNoise(vec2((u + twist + 0.17 * coarse) * 17.0,
                                     v * 7.5 - ft * 3.8 + seed * 2.6), 17.0);
        folds = mix(folds, 0.5, smoothstep(0.23, 0.65, pixel.x * 17.0));
        float vapour = smoothstep(0.22, 0.79, coarse * 0.48 + folds * 0.52);
        float flash = 1.0 - smoothstep(0.19, 0.76, t);

        if (v_surface == BOW) {
            // A sharp condensation front follows a broad, broken, expanding wake.
            float crest = v - (0.17 + 0.12 * t + 0.15 * (coarse - 0.5));
            float compressed = ridge(crest, 0.12 + t * 0.032, pixel.y);
            float wakeEnd = 0.56 + 0.38 * coarse;
            float wake = smoothstep(-0.02, 0.21, crest) *
                         (1.0 - smoothstep(wakeEnd - 0.28, wakeEnd, v));
            float rim = ridge(crest + 0.026 + 0.050 * (folds - 0.5), 0.043, pixel.y);
            float nose = smoothstep(0.0, 0.095, v);
            density = nose * column * (compressed * (0.61 + 0.32 * vapour) + wake * vapour * 0.61);
            scatter = key * 0.55 + 0.27 * compressed + 0.25 * folds;
            emission = nose * rim * (0.18 + 0.82 * smoothstep(0.32, 0.90, folds)) * (0.40 + 0.63 * flash);
            hot = 0.23 + 0.28 * rim;
        } else if (v_surface == COLLAR) {
            float lip = v - (0.39 + 0.18 * (coarse - 0.5));
            float compressed = ridge(lip, 0.20, pixel.y);
            float roll = smoothstep(0.02, 0.34, v) * (1.0 - smoothstep(0.54, 1.0, v));
            float breaks = smoothstep(0.15, 0.69, coarse * 0.62 + folds * 0.38);
            density = (compressed * 0.59 + roll * vapour * 0.52) * breaks * column;
            scatter = key * 0.74 + compressed * 0.22 + folds * 0.18;
            emission = ridge(lip + 0.028, 0.055, pixel.y) * breaks * (0.30 + 0.25 * flash);
            hot = 0.22;
        } else if (v_surface == HELIX) {
            // The corkscrew is real geometry. Subtle pigment rides inside the curling edge.
            float band = u - (0.40 + 0.22 * (coarse - 0.5));
            float taper = smoothstep(0.0, 0.13, v) *
                          (1.0 - smoothstep(0.70 - 0.18 * coarse, 1.0, v));
            float cloth = ridge(band, 0.37, pixel.x);
            float seam = ridge(band + 0.09 + 0.09 * (folds - 0.5), 0.080, pixel.x);
            density = taper * cloth * (0.28 + 0.72 * vapour) * column;
            scatter = 0.18 + key * 0.65 + folds * 0.16;
            emission = taper * seam * (0.24 + 0.60 * smoothstep(0.22, 0.86, folds));
            hot = 0.13 + 0.16 * seam;
        } else { // DUST
            // A thick rolling head shades its own trailing apron.
            float front = v - (0.34 + 0.26 * (coarse - 0.5) + 0.12 * (folds - 0.5));
            float billow = ridge(front, 0.25, pixel.y);
            float reach = 0.65 + 0.35 * coarse;
            float apron = smoothstep(0.16, 0.40, v) * (1.0 - smoothstep(reach - 0.30, reach, v));
            float tips = smoothstep(0.0, 0.16, u) * (1.0 - smoothstep(0.78, 1.0, u));
            density = tips * (billow * (0.31 + 0.62 * vapour) + apron * vapour * 0.50);
            scatter = key * (0.21 + 0.52 * billow) + 0.38 * vapour;
            emission = tips * ridge(front + 0.11, 0.075, pixel.y) *
                       smoothstep(0.36, 0.84, folds) * flash * 0.20;
            hot = 0.12;
            soot = 0.44;
        }
    }

    float lifetime = v_weight * u_wave.z;
    float alpha = clamp(density * lifetime * 0.94, 0.0, 0.87);
    vec3 shade = mix(u_bodyColor * 0.15, vec3(0.062, 0.052, 0.042), soot);
    vec3 lit = mix(u_bodyColor * 0.77, u_glowColor * 0.58, 0.46);
    lit = mix(lit, vec3(dot(lit, vec3(0.299, 0.587, 0.114))), soot * 0.70);
    vec3 carrier = mix(shade, lit, clamp(scatter, 0.0, 1.0));
    vec3 color = mix(u_glowColor, vec3(1.0, 0.98, 0.93), hot);
    float strength = 1.65 * emission * lifetime;
    // The shared HDR remap is identity below a peak of 1.
    vec3 glow = strength <= 1.0 ? color * strength : VFX_TonemapSafeEmission(color, strength, 1.0);
    finalColor = VFX_ResolvePremultiplied(carrier, 1.0, alpha, glow, 1.0, 1.0);
}
