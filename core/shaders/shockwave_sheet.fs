#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"

#ifdef GL_ES
precision highp int;
#endif

// Single sampler bound to texture0 via rlSetTexture() (avoids multi-sampler
// binding rebase hazards under rlvk). Holds 512x512 periodic multi-octave noise.
uniform sampler2D texture0;

in vec3 v_unitDir;

uniform int u_mesh;       // 0 flat, 1 ridged, 2 crescent, 3 cylinder, 4 sphere, 5 cone
uniform int u_style;      // 0 original, 1 fire, 2 thunder, 3 wind
uniform vec2 u_grid;      // lattice subdivisions (x, y) for debug wireframe
uniform vec4 u_clock;     // flow seconds, normalized lifetime q, expanding radius, intensity
uniform vec4 u_shape;     // width, height, crest, tip
uniform vec4 u_rangeV;    // azimuth rad, polar rad, distortion, wireframe
uniform vec4 u_optics;    // bloomBoost, echoAmpScale, swirlMul, unused
uniform vec4 u_echo;      // lag1, amp1, lag2, amp2 (extra trailing echo bands)
uniform vec3 u_primary;   // main HDR wave chroma
uniform vec3 u_highlight; // bright rim / crest / hot core HDR chroma
uniform vec3 u_shadow;    // deep shadow / ember base chroma
uniform vec3 u_carrier;   // sub-1.0 saturated carrier tint for bright-background readability

const float SW_PI = 3.14159265359;

float sw_sq(float x) { return x * x; }
float sw_bell(float x, float k) { return exp2(-sw_sq(x * k)); }
vec2 sw_rot(float a) { return vec2(cos(a), sin(a)); }
vec2 sw_spin(vec2 p, float a) { vec2 r = sw_rot(a); return mat2(r, -r.y, r.x) * p; }

float sw_line(float x, float k)
{
    float d = fwidth(x) * 0.54;
    float r = inversesqrt(1.0 + sw_sq(d * k));
    return r * exp2(-sw_sq(x * k * r));
}

float sw_endFade(float x, float w)
{
    return smoothstep(0.0, w, min(x, 1.0 - x));
}

vec3 sw_triplanar(vec3 p, vec3 n)
{
    vec3 w = n * n;
    w *= w;
    w /= max(0.0001, w.x + w.y + w.z);
    return texture(texture0, p.yz).rgb * w.x +
           texture(texture0, p.zx).rgb * w.y +
           texture(texture0, p.xy).rgb * w.z;
}

vec3 sw_flame(float f)
{
    return mix(u_shadow, u_primary, smoothstep(0.14, 0.74, f)) +
           u_highlight * (0.42 * smoothstep(0.80, 1.48, f));
}

vec3 sw_shell(out float outDensity)
{
    float t = u_clock.x;
    float q = u_clock.y;
    vec3 nView = normalize(fragNormal);
    vec3 ray = normalize(-fragPosition + vec3(0.0, 0.0, 0.000001));
    float view = dot(nView, ray);
    float r = abs(view);

    vec3 d = normalize(v_unitDir);
    d.xz = sw_spin(d.xz, -t * (u_style == 3 ? 1.96 : 0.32));
    vec3 n1 = sw_triplanar(d * 0.67 + vec3(0.06 * t, -0.25 * t, 0.11 * t), d);
    vec3 n2 = sw_triplanar(d * 1.24 + 0.33 * n1 + vec3(-t * 0.28, 0.08 * t, 0.18 * t), d);
    float f = n1.x + 0.41 * (n2.y - 0.5);
    float rough = n2.x - 0.5 + 0.52 * (n1.g - 0.5);
    float rim = sw_bell(r, 3.95);
    float glint = sw_bell(r, 14.0);
    float inside = step(0.0, view);
    float cut = u_rangeV.y < SW_PI - 0.001 ? 1.0 : 0.0;
    float lip = cut * sw_line(fragTexCoord.y, 82.0);
    float face = mix(0.22, 1.0, inside);
    float edge = glint + 0.54 * lip;
    vec3 c;
    if (u_style == 0) {
        float veil = smoothstep(0.26, 0.69, f);
        float caustic = sw_line(f - 0.53, 54.0) + 0.38 * sw_line(n2.x - 0.55, 48.0);
        float ripples = 0.5 + 0.5 * cos(54.0 * r + 7.0 * n1.r - 7.0 * t);
        c = u_primary * (0.016 + 0.17 * veil * veil + 0.14 * caustic) * face * (0.3 + 0.7 * rim);
        c += u_primary * rim * (0.12 + 0.82 * veil + 0.45 * ripples * veil);
        c += u_highlight * (edge * 0.85 + sw_line(r - 0.25 - 0.18 * rough, 27.0) * 0.74) * (0.13 + 1.4 * veil);
        c += u_highlight * caustic * rim * 0.39;
        outDensity = (0.14 * veil + 0.85 * rim * veil + 0.45 * caustic + 0.90 * edge);
    } else if (u_style == 1) {
        float fuel = smoothstep(0.20, 0.81, f + 0.32 * rough);
        float crack = sw_line(n2.g + 0.56 * n1.r - 0.86, 23.0);
        float heat = (0.054 + rim * 0.94 + lip * 0.48) * (0.08 + 1.39 * fuel) + edge * 0.29;
        c = sw_flame(heat + 0.24 * fuel) * heat;
        c += sw_flame(fuel) * (0.093 + 1.37 * rim) * (0.13 + crack) * fuel;
        c += u_primary * (0.74 * sw_sq(fuel) * face * (0.17 + rim * 1.35));
        outDensity = 0.35 * fuel * face + 0.95 * heat + 0.40 * crack * fuel;
    } else if (u_style == 2) {
        float flicker = 0.6 + 0.36 * sin(t * 32.0 + 5.0 * nView.y + 5.0 * f);
        float net = sw_line(n2.g + 0.39 * n1.g - 0.703, 72.0);
        c = u_primary * (0.018 + net * 0.11 + sw_sq(f) * 0.10) * face;
        c += u_primary * rim * (0.19 + 0.66 * f + 0.56 * net) * flicker;
        c += u_highlight * (0.63 * edge + sw_line(r - 0.22 - 0.29 * rough, 36.0) * 0.37) * (0.22 + f) * flicker;
        outDensity = (0.18 * sw_sq(f) + 0.65 * net + 0.85 * rim * (0.3 + f) + 0.75 * edge) * flicker;
    } else {
        float sweep = d.y + 0.14 * d.x + 0.081 * d.z + 0.052 * rough + 0.031 * sin(5.0 * d.x - t * 6.0 + n2.z);
        float silk = sw_bell(sweep - 0.16 * sin(t * 3.2), 3.8);
        float gust = smoothstep(0.32, 0.75, n1.g + 0.28 * rough + 0.16 * n2.g);
        float shear = 0.5 + 0.5 * sin(sweep * 16.0 + 3.6 * n1.r - t * 3.8);
        float haze = smoothstep(0.28, 0.72, n1.y + 0.18 * rough);
        c = u_primary * face * (0.004 + 0.077 * sw_sq(f)) * (0.12 + 0.88 * haze);
        c += u_highlight * face * 0.044 * silk * sw_sq(gust) * shear;
        c += u_primary * rim * (0.055 + 0.38 * haze + 0.31 * shear * haze);
        c += u_highlight * (edge * 0.54 + rim * 0.26 * sw_sq(shear)) * haze;
        outDensity = (0.22 * silk * gust + 0.55 * rim * haze + 0.62 * edge) * haze;
    }
    float erode = smoothstep(0.59, 1.0, q);
    float fadeMask = mix(1.0, smoothstep(0.04, 0.73, f + 0.43 * rough + 0.29 * rim), erode);
    outDensity *= fadeMask;
    return c * fadeMask;
}

vec3 sw_bandSurface(out float outDensity)
{
    float t = u_clock.x;
    float q = u_clock.y;
    float u = fragTexCoord.x;
    float v = fragTexCoord.y;
    float a = (u - 0.5) * u_rangeV.x;
    float front = u_mesh == 0 ? 0.59 : (u_mesh == 3 ? 0.27 : (u_mesh == 5 ? 0.926 : u_shape.z));
    float x = v - front;
    float dx = u_mesh == 5 ? x * 1.48 : x;
    vec2 p = vec2((u_mesh == 2 ? 1.54 : 3.0) * u - 0.19 * t, 0.41 * v - 0.34 * t);
    if (u_style == 3) p = vec2((u_mesh == 2 ? 0.85 : 2.0) * u - 0.78 * t, 0.81 * v + 0.038 * sin(4.0 * a - 4.5 * t));
    if (u_style == 1) p = vec2(p.x + 0.14 * t, 0.31 * v - 0.84 * t);
    if (u_mesh == 5) p.y -= 0.51 * t;
    vec3 m = texture(texture0, p).rgb;
    vec3 n = texture(texture0, p * vec2(2.0, 1.76) + 0.188 * m.rg + vec2(0.12 * t, 0.03 * t)).rgb;
    float f = m.x + 0.55 * (n.g - 0.5);
    float noise = n.x - 0.5 + 0.38 * (m.g - 0.5);
    float g = smoothstep(0.17, 0.76, f);
    float y = dx + noise * 0.104;
    float w = sw_bell(y, 3.6);
    float bodyFade = sw_endFade(v, 0.127);
    float arc = u_mesh == 2 ? sw_endFade(u, 0.042) : 1.0;
    float lip = u_mesh == 3 ? sw_line(v - 0.92 - 0.033 * noise, 63.0)
              : (u_mesh == 5 ? sw_line(v - 0.982, 62.0) : 0.0);
    float trail = u_mesh == 5 ? (0.24 + 0.76 * v) : 1.0;

    // Optional extra lagged echoes along the band behind the leading front.
    float echo1 = sw_line(y + u_echo.x, 42.0) * u_echo.y * (0.25 + 0.75 * g);
    float echo2 = sw_line(y + u_echo.z, 52.0) * u_echo.w * (0.25 + 0.75 * g);
    float extraEcho = echo1 + echo2;

    vec3 c;
    if (u_style == 0) {
        float fold = 0.42 + 0.58 * cos(49.0 * x + 3.0 * m.g - t * 6.0);
        float threads = sw_line(y + 0.143 + 0.027 * sin(9.0 * a - t * 4.0), 43.0) + 0.7 * sw_line(y - 0.104, 60.0);
        float ridge = sw_line(y, 53.0);
        c = u_primary * (0.08 + 0.67 * w + 0.24 * fold * g) * g * g;
        c += u_highlight * (ridge * 1.54 + 0.64 * threads + 0.58 * lip + 0.80 * extraEcho) * (0.13 + g);
        c += u_primary * 0.42 * sw_line(f - 0.53, 41.0) * w;
        outDensity = (0.70 * w * g + 1.15 * ridge + 0.55 * threads + 0.55 * lip + 0.75 * extraEcho);
    } else if (u_style == 1) {
        float plume = u_mesh == 3 ? (0.83 - v) : (u_mesh == 5 ? v : 0.94 - abs(x));
        float f1 = 0.57 * m.x + 0.43 * n.g;
        float burn = smoothstep(0.15, 0.73, f1 + 0.28 * noise + 0.32 * (plume - 0.66));
        float fire = sw_bell(dx + (0.12 + 0.58 * abs(dx)) * noise, 4.54);
        float heat = 0.05 * burn + fire * (0.12 + 1.40 * burn) + sw_sq(burn) * (0.16 + plume * 0.32);
        heat *= 0.63 + 0.52 * smoothstep(0.26, 0.61, n.r);
        float lineY = sw_line(y, 17.0);
        c = sw_flame(heat + 0.22 * f) * heat;
        c += mix(u_primary, u_highlight, 0.52) * (0.12 + 1.34 * burn) * (lineY + 0.54 * lip + 0.65 * extraEcho);
        c += u_shadow * 0.62 * sw_line(f - 0.57, 24.0) * burn;
        float scale = u_mesh == 0 ? 0.73 : (u_mesh == 1 ? 0.49 : (u_mesh == 2 ? 0.60 : (u_mesh == 5 ? 0.50 : 0.57)));
        c *= scale;
        outDensity = (0.85 * heat + 0.85 * lineY * burn + 0.50 * lip + 0.60 * extraEcho) * (0.65 + 0.35 * scale);
    } else if (u_style == 2) {
        float contact = sw_line(y + 0.04 * noise, 40.0);
        c = u_primary * (w * 0.59 + 0.11 + 0.14 * sw_line(f - 0.5, 48.0)) * sw_sq(g);
        c += u_highlight * (contact * 0.46 + 0.35 * lip + 0.70 * extraEcho) * (0.07 + 0.75 * g);
        outDensity = 0.68 * w * g + 0.72 * contact + 0.45 * lip + 0.70 * extraEcho;
    } else {
        float wind = sin(3.0 * a - 4.0 * t);
        float curl = 0.065 * wind + 0.03 * sin(5.0 * a - 6.5 * t);
        float v0 = dx + 0.048 * noise + curl;
        if (u_mesh == 2) v0 = x - 0.08 + 0.42 * curl + 0.023 * noise;
        vec3 wisps = texture(texture0, vec2(u - 0.56 * t + 0.041 * m.x, 1.22 * v0 + 0.14 * m.r - 0.12 * t)).rgb;
        float open = smoothstep(0.22, 0.76, wisps.r + 0.47 * (f - 0.44));
        float draft = sw_bell(v0 + 0.09, 3.45);
        float thread = sw_line(v0, 44.0) + 0.31 * sw_line(v0 + 0.083 - 0.049 * m.g, 58.0);
        float feather = sw_bell(wisps.y - 0.54, 9.0);
        c = u_primary * (0.037 + 0.26 * draft + 0.13 * feather * draft) * open;
        c += u_highlight * (thread * 0.85 + 0.29 * lip + 0.62 * extraEcho) * (0.16 + 0.89 * open);
        c += u_primary * 0.31 * sw_bell(v0 - 0.044, 8.0) * sw_sq(g);
        outDensity = (0.48 * draft * open + 0.75 * thread * (0.25 + open) + 0.35 * lip + 0.58 * extraEcho);
        if (u_mesh == 2) {
            float head = sw_line(v - 0.924 - 0.009 * noise, 57.0);
            float loose = sw_bell(v0 + 0.38, 4.0);
            float veil = smoothstep(0.27, 0.80, wisps.r + 0.54 * noise + 0.35 * (n.b - 0.5));
            c += u_primary * loose * (0.19 + 0.74 * feather) * veil;
            c *= 0.74 + 0.22 * veil;
            c += u_highlight * head * (0.26 + 0.76 * open + 0.51 * sw_bell(u - 0.18 - 0.71 * q, 5.0));
            c += u_primary * sw_bell(v - 0.89, 7.0) * (0.07 + 0.22 * open);
            outDensity += 0.55 * head + 0.28 * loose * veil;
        }
    }

    if ((u_mesh == 5 || u_mesh == 3) && u_style != 3) {
        float tr = u_mesh == 5 ? (0.67 + 0.29 * v) : 1.0;
        float ripple = 0.53 * sw_sq(0.5 + 0.5 * cos((u_mesh == 5 ? 59.0 : 29.0) * v - 0.96 * m.x - 3.3 * t));
        c += c * ripple * tr;
        outDensity *= 1.0 + 0.35 * ripple * tr;
    }
    if (u_mesh == 2 && u_style != 3) {
        // Continuous beveled cutting edge; the animated body can erode independently.
        float bevel = sw_line(v - 0.909 - 0.014 * noise, 43.0) + 0.38 * sw_line(v - 0.963, 87.0);
        float flash = sw_bell(u - 0.11 - 0.87 * q, 6.0);
        c += u_highlight * bevel * (0.56 + 0.77 * g + flash);
        c += u_highlight * 0.25 * sw_line(v - 0.084, 59.0) * (0.17 + g);
        outDensity += 0.92 * bevel + 0.28 * sw_line(v - 0.084, 59.0);
    }
    float breakup = mix(1.0, smoothstep(0.08, 0.79, f + 0.37 * noise), smoothstep(0.6, 1.0, q));
    float mask = bodyFade * arc * trail * breakup;
    outDensity *= mask;
    return c * mask;
}

void main()
{
    if (u_rangeV.w > 0.0) {
        float skip = u_grid.x > 110.0 ? 4.0 : 2.0;
        float gy = u_grid.y > 40.0 ? u_grid.y / (u_grid.y > 60.0 ? 3.0 : 2.0) : u_grid.y;
        vec2 coord = fragTexCoord * vec2(u_grid.x / skip, max(1.0, gy));
        vec2 d = abs(fract(coord + 0.5) - 0.5) / max(vec2(0.0001), fwidth(coord));
        float e = 1.0 - smoothstep(0.26, 1.06, min(d.x, d.y));
        vec3 ray = normalize(-fragPosition + vec3(0.0, 0.0, 0.000001));
        float back = (u_mesh == 4 && dot(normalize(fragNormal), ray) < 0.0) ? 0.083 : 1.0;
        vec3 wireCol = u_primary * (0.04 + e * 0.85) * back;
        float cov = clamp((0.02 + e * 0.65) * back, 0.0, 0.85);
        finalColor = VFX_ResolvePremultiplied(u_carrier, 1.0, cov, wireCol, 1.0, 1.0);
        return;
    }

    float density = 0.0;
    vec3 radiance = u_mesh == 4 ? sw_shell(density) : sw_bandSurface(density);
    float power = u_clock.w;
    radiance = max(radiance, vec3(0.0)) * power;
    float d = max(density, 0.0) * power;
    float peak = max(radiance.r, max(radiance.g, radiance.b));
    float coverage = clamp(1.0 - exp2(-1.45 * (d + 0.40 * peak)), 0.0, 0.86);
    float glowGain = mix(0.75, 1.32, clamp(u_optics.x / 2.0, 0.0, 1.0));
    vec3 bodyCol = mix(u_carrier * 0.52, clamp(u_primary, 0.0, 1.0) * 0.48,
                       clamp(0.35 * peak, 0.0, 0.65));
    vec3 glow = VFX_TonemapSafeEmission(radiance, glowGain, 1.0);
    finalColor = VFX_ResolvePremultiplied(bodyCol, 1.0, coverage, glow, 1.0, 1.0);
}
