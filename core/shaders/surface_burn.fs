#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec3 v_eye;
uniform sampler2D texture0; // periodic material noise, RG flow, B fissures, A grit
uniform sampler2D u_depth;
uniform sampler2D u_scene;
uniform vec3 u_camera;
uniform vec3 u_forward;
uniform vec3 u_right;
uniform vec3 u_up;
uniform vec4 u_screen;  // resolution, allow empty studio plane, scene available
uniform vec4 u_origin;  // center XZ and unit lane tangent
uniform vec4 u_bounds;  // half extents, segment length and radius
uniform vec4 u_timing;  // age, spread duration, remaining life and phase
uniform vec4 u_heat;    // climb height, seconds per metre, intensity and fallback plane
uniform vec4 u_ground0;
uniform vec4 u_ground1;
uniform vec4 u_ground2;
uniform vec4 u_ground3;

vec4 weights(float x)
{
    return max(vec4(0.0), 1.0 - abs(vec4(0.0, 1.0, 2.0, 3.0) - clamp(x, 0.0, 1.0) * 3.0));
}

float terrainY(vec2 uv)
{
    vec4 w = weights(uv.x);
    return dot(weights(uv.y), vec4(dot(w, u_ground0), dot(w, u_ground1),
                                   dot(w, u_ground2), dot(w, u_ground3)));
}

vec3 fireLight(float heat)
{
    float h = max(heat, 0.0);
    return vec3(1.00, 0.055, 0.006) * h
         + vec3(1.20, 0.50, 0.016) * h * h
         + vec3(1.15, 1.00, 0.43) * smoothstep(0.78, 1.46, h);
}

void main()
{
    vec2 screenUV = gl_FragCoord.xy / max(u_screen.xy, vec2(1.0));
    float sceneZ = textureLod(u_depth, screenUV, 0.0).r;
    bool valid = sceneZ > 0.06 && sceneZ < 450.0;
    vec3 ray = u_right * v_eye.x + u_up * v_eye.y - u_forward * v_eye.z;
    vec3 p;
    if (valid) {
        p = u_camera + ray * (sceneZ / max(-v_eye.z, 0.001));
    } else {
        if (u_screen.z < 0.5 || ray.y >= -0.001) discard;
        p = u_camera + ray * ((u_heat.w - u_camera.y) / ray.y);
    }
    vec2 tangent = u_origin.zw;
    vec2 offset = p.xz - u_origin.xy;
    vec2 local = vec2(dot(offset, tangent), dot(offset, vec2(-tangent.y,tangent.x)));
    vec2 uv = local / (2.0 * u_bounds.xy) + 0.5;
    if (any(greaterThan(abs(uv - 0.5), vec2(0.5)))) discard;

    // The nearest point on a zero-length segment gives the radial form.
    float len = u_bounds.z;
    float along = clamp(local.x + 0.5 * len, 0.0, len);
    vec2 delta = vec2(local.x + 0.5 * len - along, local.y);
    float radius = length(delta) / u_bounds.w;
    float above = p.y - terrainY(uv);
    if (radius > 1.19 || above < -0.48 || above > u_heat.x + 0.12) discard;

    float time = u_timing.x;
    float life = u_timing.z;
    float phase = u_timing.w;
    float height = max(above - 0.05, 0.0);
    // Height participates in both texture coordinates so vertical faces
    // carry the same glowing channels as the ground under them.
    vec2 coord = p.xz + height * vec2(0.58, -0.87);
    vec2 base = coord * 0.22 + vec2(phase, phase * 0.417);
    vec4 large = texture(texture0, base);
    vec4 small = texture(texture0, base * 2.83 + large.rg * 0.105);
    float fuel = clamp(large.r * 0.58 + small.g * 0.29 + small.a * 0.13, 0.0, 1.0);
    float distorted = radius + (fuel - 0.47) * 0.68 + (small.r - 0.45) * 0.22;
    float footprint = (1.0 - smoothstep(0.83, 1.06, distorted))
                    * (1.0 - smoothstep(1.10, 1.19, radius));
    footprint *= 1.0 - smoothstep(u_heat.x, u_heat.x + 0.07, height);
    footprint *= smoothstep(-0.48, -0.12, above);
    if (footprint < 0.002) discard;

    float reach = len > 0.001 ? 0.84 * along / len + 0.16 * radius * radius : radius;
    float arrival = clamp(reach * 0.96 + (fuel - 0.47) * 0.19, 0.0, 0.98) * u_timing.y;
    float age = time - arrival - height * u_heat.y * (0.94 + 0.26 * (small.g - 0.5));
    if (age < -0.045) discard;
    float ignition = smoothstep(-0.045, 0.065, age);
    float front = 1.0 - smoothstep(0.015, 0.29, age);
    float cooling = exp(-max(age, 0.0) * 0.89);
    float coverage = footprint * ignition * life;

    vec3 surface = vec3(0.09);
    if (u_screen.w > 0.5) surface = min(textureLod(u_scene, screenUV, 0.0).rgb, vec3(1.5));
    float luma = dot(surface, vec3(0.2126, 0.7152, 0.0722));
    // Brittle soot plates with drifting embers underneath. The source scene
    // remains visible through the carbon layer, including details on models.
    vec2 wind = vec2(-0.075, 0.156) * time;
    vec2 flow = texture(texture0, base * 1.41 + wind + large.gr * 0.15).rg;
    float pulse = texture(texture0, base * 3.2 - wind * 0.72 + flow * 0.18).r;
    float crack = 1.0 - smoothstep(0.01, 0.105, small.b);
    float flake = smoothstep(0.46, 0.81, fuel + 0.18 * (small.a - 0.5));
    vec3 coal = vec3(0.017, 0.011, 0.009) * (0.45 + 1.6 * flake);
    coal += surface * vec3(0.15, 0.095, 0.07) * (0.33 + fuel);
    float glow = smoothstep(0.36, 0.76, 0.47 * flow.r + 0.30 * pulse + 0.23 * fuel);
    float seams = crack * (0.15 + 0.91 * glow);
    float rim = smoothstep(0.64, 0.85, distorted) * (1.0 - smoothstep(0.87, 1.02, distorted));
    float heat = (0.11 + 0.96 * seams + glow * 0.60) * (0.30 + 0.70 * cooling);
    heat += front * (0.50 + 0.98 * glow) + rim * (0.09 + 0.86 * glow) * (0.45 + fuel);
    heat += smoothstep(0.91, 0.99, small.a) * pulse * 0.80;
    // Retain clothing and prop shading as the front climbs the surface.
    float raised = smoothstep(0.08, 0.48, height);
    heat = mix(heat, 0.10 + 0.46 * heat + 0.72 * glow, raised);
    coverage *= 1.0 - 0.24 * raised;
    float emission = coverage * life * u_heat.z;
    emission *= 1.0 - 0.52 * smoothstep(0.18, 0.90, luma);
    finalColor = VFX_ResolvePremultiplied(coal, 1.0, coverage * 0.96,
                                           fireLight(heat), 1.0, emission);
}
