#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/vfx_composite.glsl"

// Premultiplied metal hoops, narrow links and contact sparks.
// Ribbon-trail wake pass removed: solid hoops, surge wave and sparks carry the motion.
in vec4 v_color;

uniform int  u_pass;
uniform vec4 u_phase; // x = t01, y = timeSec, z = intensity, w = bloomBoost
uniform vec3 u_body;  // dark gunmetal / bronze-iron carrier (bright-bg darken%)
uniform vec3 u_mid;   // saturated lam-ngan / hoang-kim / han-thiet glow
uniform vec3 u_core;  // incandescent inner spine
uniform float u_surge; // WebGL Tu Luc strength 0..1 (decayed on CPU)

// Pixel-integrated coverage of a narrow engraved line. The
// projected width controls the transition even for an oblique, distant hoop.
float RingStroke(float distanceToAxis, float radius, float footprint)
{
    return max(0.0, min(distanceToAxis + footprint, radius)
                  - max(distanceToAxis - footprint, -radius)) / (2.0 * footprint);
}

// A soft filament widened by the projected pixel footprint. Keep its energy
// proportional to the authored width as the camera pulls away.
float RingFilament(float offset, float radius, float footprint)
{
    float invWidth = inversesqrt(radius * radius + 0.67 * footprint * footprint);
    float z = offset * invWidth;
    return radius * invWidth * exp(-z * z);
}

void main()
{
    float intensity = max(0.0, u_phase.z);
    float bloomScale = clamp(u_phase.w, 0.0, 2.0);
    vec2 uv = clamp(fragTexCoord, 0.0, 1.0);
    float alphaIn = clamp(v_color.a, 0.0, 1.0);
    if (alphaIn <= 0.002) discard;

    // Cross-section coordinate: 0 at ribbon center, 1 at outer edge
    float d = abs(uv.y - 0.5) * 2.0;

    if (u_pass == 0) {
        // C sends finish, world-space sky exposure, impact heat and coverage.
        float wall = 1.0 - step(0.16, v_color.r);
        float bevel = step(0.16, v_color.r) - step(0.50, v_color.r);
        float bore = step(0.84, v_color.r);
        float heat = v_color.b;
        vec3 N = normalize(fragNormal);
        vec3 V = -fragPosition * inversesqrt(max(dot(fragPosition, fragPosition), 1e-6));
        float facing = clamp(abs(dot(N, V)), 0.0, 1.0);
        float fresnel = pow(1.0 - facing, 3.0);

        // Broad reflected sky and a narrow softbox in view space. The upper
        // facets retain a world-space sky fill even when the camera turns.
        vec3 R = reflect(-V, N);
        float sky = smoothstep(-0.40, 0.75, R.y);
        float key = max(dot(R, normalize(vec3(0.5, 0.8, 0.5))), 0.0);
        float spec = pow(key, mix(25.0, 54.0, bevel));
        float strip = 1.0 - smoothstep(0.02, 0.23, abs(R.y - 0.38));
        vec3 steel = mix(u_body, u_core * 0.14, 0.20);
        vec3 metal = steel * (0.66 + v_color.g * 0.84 + sky * 0.93);
        metal += u_core * (sky * 0.072 + fresnel * 0.22 + strip * 0.19 + spec * 0.78);
        metal *= 1.0 - 0.52 * bore;

        // Light catches the circular brush direction on the otherwise planar
        // end faces. Recover that direction from the projected band itself.
        float face = 1.0 - wall - bevel - bore;
        vec2 across = vec2(dFdx(uv.y), dFdy(uv.y));
        vec2 tangent = vec2(across.y, -across.x) * inversesqrt(max(dot(across, across), 1e-8));
        float sheen = abs(dot(tangent, normalize(vec2(0.78, 0.62))));
        float stroke = pow(sheen, 5.0) + 0.66 * pow(sheen, 38.0);
        float stepU = fwidth(uv.x);
        stroke *= 1.0 - smoothstep(0.025, 0.12, stepU);
        float footprint = max(fwidth(uv.y), 0.01);
        float brush = sin(uv.y * 50.26548 + sin(uv.x * 37.69911))
                    * (1.0 - smoothstep(0.025, 0.065, footprint));
        float warmth = 0.5 + 0.5 * cos(uv.x * 18.84956);
        vec3 polish = mix(u_core, vec3(1.0, 0.83, 0.63), 0.30 + 0.38 * warmth);
        metal += polish * (bevel * (0.10 + 0.08 * sky + 0.105 * stroke)
                         + face * (0.028 + 0.23 * stroke));
        metal *= 1.0 + 0.08 * brush;

        // Five alternating pairs of swept cuts. Each turns around a small
        // lozenge, then rejoins the next cut. Leave the steel bevels unlit.
        float phase = uv.x * 5.0;
        float ramp = abs(fract(phase) - 0.5) * 4.0 - 1.0;
        float detail = 1.0 - smoothstep(0.07, 0.30, 5.0 * stepU);
        float track = 0.34 * clamp(ramp * 2.6, -1.0, 1.0) * detail;
        float fork = 0.36 * max(0.0, (abs(ramp) - 0.44) / 0.56) * detail;
        float cut = abs(abs(uv.y * 2.0 - 1.0 - track) - fork);
        float pixel = max(footprint, 0.5 * fwidth(cut));
        float width = mix(0.112, 0.165, face) + 0.038 * (1.0 - detail);
        float line = (face + wall) * RingStroke(cut, width, pixel);
        float groove = (face + wall) * RingStroke(cut, width + 0.14, pixel);

        // 12-panel Hung Gar engraving (WebGL scroll/diamond motifs): a diamond
        // outline + centre knot per panel, carved into the same groove mask so
        // the rune glow lives only inside the cut. Fades with `detail` at range.
        float panelU = abs(fract(uv.x * 12.0) - 0.5) * 2.0; // 0 centre .. 1 seam
        float panelV = abs(uv.y * 2.0 - 1.0);
        float diaDist = abs(panelU * 0.78 + panelV * 0.92 - 0.92);
        float motifLine = RingStroke(diaDist, 0.10, pixel) * detail;
        float knotDist = length(vec2(panelU * 0.90, panelV * 1.15));
        float knot = (1.0 - smoothstep(0.16, 0.26, knotDist)) * detail;
        float motif = clamp(max(motifLine, knot * 0.85), 0.0, 1.0) * (face + wall);
        groove = max(groove, motif * 0.85);
        line = max(line, motif);

        metal *= 1.0 - 0.82 * groove;
        metal += mix(vec3(0.46, 0.25, 0.09), u_mid, 0.30) * (0.34 + 0.27 * stroke) * line;

        // The radiant pulse travels through the recess, never over bare steel.
        // A steady simmer keeps the inlay legible when the wrists are still; at
        // peak impact heat, let warm forge-light catch the chamfered bevels.
        float sweep = 0.5 + 0.5 * cos(6.2831853 * (2.0 * uv.x - u_phase.y * 1.65));
        // WebGL breath: two-lobe breathing of the rune charge around the hoop.
        float breath = 0.86 + 0.14 * sin(uv.x * 12.56637 - u_phase.y * 1.5);
        // WebGL surge wave: one incandescent pulse laps the groove per surge.
        // Square by multiplication: pow(negative, 2.0) is undefined in GLSL and
        // returned NaN on this backend, blacking out the whole hoop (surge=0 too).
        float surgeD = fract(uv.x - u_phase.y * 0.95) - 0.5;
        float surgeWave = exp(-surgeD * surgeD * 14.0)
                        * clamp(u_surge, 0.0, 1.0) * 1.4;
        float charge = clamp(heat * (0.67 + 0.58 * sweep * sweep) * breath
                             + surgeWave * (0.30 + 0.70 * heat), 0.0, 2.6);
        float hot = heat * heat;
        vec3 amber = mix(u_mid, u_core, 0.045 + 0.12 * charge);
        float rimCatch = (bevel * 0.20 + bore * 0.12) * hot;
        float power = intensity * (0.76 + (1.35 + bloomScale) * charge);
        vec3 glow = VFX_TonemapSafeEmission(amber, power, (line + 0.075 * groove + rimCatch) * alphaIn);
        finalColor = VFX_ResolvePremultiplied(metal, 1.0, alphaIn, glow, 1.0, 1.0);
        return;
    }

    if (u_pass == 1) {
        // Taut forged-energy filament threading the rings (open whip or closed iris/decagon).
        float closed = step(0.5, v_color.r);
        float segs = floor(v_color.g * 25.5 + 0.5);
        float heat = v_color.b;
        float ends = mix(smoothstep(0.0, 0.05, uv.x) * (1.0 - smoothstep(0.95, 1.0, uv.x)), 1.0, closed);
        float knot = (segs > 0.5) ? pow(0.5 + 0.5 * cos(6.2831853 * uv.x * segs), 6.0) : 0.0;
        float travel = 0.5 + 0.5 * cos(6.2831853 * (uv.x * 2.0 - u_phase.y * 2.4));
        float coreLine = exp(-d * d * 10.5);
        float bodyBand = exp(-d * d * 3.8);
        float cov = clamp((bodyBand * 0.78 + coreLine * 0.26) * ends * alphaIn, 0.0, 0.92);
        float energyMask = (coreLine * (0.78 + 0.52 * knot + 0.20 * travel) + bodyBand * 0.16) * ends * alphaIn;
        vec3 glint = mix(u_mid, u_core, clamp(0.24 + 0.36 * knot + 0.12 * heat, 0.0, 0.75));
        vec3 glow = VFX_TonemapSafeEmission(glint, intensity * (0.72 + 0.45 * bloomScale), energyMask);
        finalColor = VFX_ResolvePremultiplied(u_body, 1.0, cov, glow, 1.0, 1.0);
        return;
    }

    if (u_pass == 4) {
        // Native Ten-Rings acoustic/kinetic shock ring: razor-sharp forged leading
        // hairline + faint lagging harmonic echo in the rings' exact steel/amber palette.
        float inward = step(0.5, v_color.r);
        float q = v_color.g;
        float gain = v_color.b * 1.5;
        float pixel = max(0.014, fwidth(uv.y));
        float edgeMask = smoothstep(0.0, 0.08, uv.y) * (1.0 - smoothstep(0.92, 1.0, uv.y));
        float leadU = mix(0.84, 0.16, inward);
        float echoU = mix(0.38, 0.62, inward);
        float lead = RingFilament(uv.y - leadU, 0.038, pixel);
        float echo = RingFilament(uv.y - echoU, 0.026, pixel) * (0.40 * (1.0 - 0.55 * q));
        float harmonic = 0.85 + 0.15 * cos(6.2831853 * (10.0 * uv.x - u_phase.y * 1.4));
        float carrier = clamp((lead * 0.70 + echo * 0.32) * edgeMask * alphaIn, 0.0, 0.85);
        float radiance = (lead * 1.02 + echo * 0.44) * harmonic * edgeMask * alphaIn;
        vec3 tint = mix(u_mid, u_core, clamp(0.16 + 0.38 * lead * (1.0 - q), 0.0, 0.64));
        vec3 glow = VFX_TonemapSafeEmission(tint, gain * (0.84 + 0.36 * bloomScale), radiance);
        finalColor = VFX_ResolvePremultiplied(u_body, 1.0, carrier, glow, 1.0, 1.0);
        return;
    }

    // u_pass == 2 : Velocity-stretched spark streaks (uv.x = 0 head -> 1 tail)
    float along = 1.0 - uv.x;
    float taper = pow(max(0.0, along), 0.90);
    float core = exp(-d * d * 7.0);
    float rim  = 1.0 - smoothstep(0.45, 1.0, d);
    float cov = clamp((rim * 0.68 + core * 0.28) * taper * alphaIn, 0.0, 0.85);
    vec3 bodyCol = mix(u_body, u_mid * 0.45, clamp(core * 0.60, 0.0, 0.68));
    vec3 radiance = (u_mid * rim * 0.36 + u_core * core * 1.18) * (taper * intensity * alphaIn);
    vec3 glow = VFX_TonemapSafeEmission(radiance, bloomScale, 1.0);
    finalColor = VFX_ResolvePremultiplied(bodyCol, 1.0, cov, glow, 1.0, 1.0);
}
