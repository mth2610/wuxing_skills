#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/noise.glsl"
#include "core/shaders/common/liquid_water.glsl"
#include "core/shaders/common/vfx_composite.glsl"

in vec3 v_worldPos;
in vec3 v_worldNormal;
in vec4 v_data;      // r = foam (or finger profile for kind 7), g = kind/15, b = fade, a = encoded diameter or sheet weight
in vec2 v_sheetData; // age ratio, stock per texture period

uniform sampler2D texture0;     // Scene color snapshot supplied by the draw batch
uniform sampler2D u_waveTex;    // 256x256 tileable 6-octave wave normal/height/hash map
uniform vec2 u_invRes;          // 1.0 / sceneTargetResolution
uniform int u_hasSceneSnap;     // 1 when scene snapshot is valid for refraction
uniform vec3 u_deepColor;
uniform vec3 u_shallowColor;
uniform vec3 u_foamColor;
uniform vec3 u_sunColor;
uniform vec3 u_skyAmbient;
uniform vec3 u_groundAmbient;
uniform vec2 u_waterOptics;     // opacity per metre and roughness scale
uniform vec3 u_camRight;
uniform vec3 u_camUp;
uniform vec4 u_matParams;       // x=transmission(0..1), y=roughness, z=ior, w=emission

void main()
{
    float fade = clamp(v_data.b, 0.0, 1.0);
    if (fade <= 0.004) discard;

    int kind = int(v_data.g * 15.0 + 0.5);

    // Incandescent amber-gold dragon iris (kind == 3) and wet crystalline fangs (kind == 4)
    if (kind == 3) {
        vec3 eyeGlow = VFX_TonemapSafeEmission(vec3(0.96, 0.72, 0.20), 1.35, 1.0);
        finalColor = VFX_ResolveBody(eyeGlow, 1.0, fade);
        return;
    }
    if (kind == 4) {
        vec3 fang = mix(vec3(0.76, 0.84, 0.88), vec3(0.94, 0.97, 0.99), 0.55);
        finalColor = VFX_ResolveBody(fang, 1.0, fade);
        return;
    }

    vec3 V = normalize(viewPos - v_worldPos);
    vec3 L = dot(u_lightDir, u_lightDir) > 0.0001 ? normalize(u_lightDir) : vec3(0.0, 1.0, 0.0);
    vec3 n;
    float column;
    float foam;
    float coverage = fade;
    float bubbles;

    // Kind 7: Thuy-Anh Lagrangian Ballistic Water Sheet — screen-space Jacobian thickness (h = dV/dA),
    // drifting material-coordinate rupture holes, beaded rupture rims, and true Snell refraction.
    if (kind == 7) {
        vec3 dx = dFdx(v_worldPos);
        vec3 dy = dFdy(v_worldPos);
        vec2 du = dFdx(fragTexCoord);
        vec2 dv = dFdy(fragTexCoord);
        vec3 area = cross(dx, dy);
        float invArea = inversesqrt(max(dot(area, area), 1.0e-22));
        float ageRatio = v_sheetData.x;
        float stock    = v_sheetData.y;
        float fingerL  = v_data.r;
        float weight   = clamp(v_data.a, 0.0, 1.0);

        // Exact physical film thickness h = dV / dA independent of camera distance or angle
        float thickness = stock * abs(du.x * dv.y - du.y * dv.x) * invArea;
        float mass = thickness / (thickness + 0.0018);

        vec2 suv = vec2(fragTexCoord.x, fragTexCoord.y * 1.52) + vec2(0.031, 0.161) * fingerL * 3.0;
        vec4 folds = texture(u_waveTex, suv);
        vec4 veins = texture(u_waveTex, suv * vec2(2.63, 1.33) + (folds.rg - 0.5) * 0.18);
        float noise = folds.b * 0.39 + veins.b * 0.31 + veins.a * 0.30;

        // Rupture in material coordinates — holes open naturally as film stretches thin and drift WITH the liquid
        float holes = noise + 0.125 * mass + 0.072 * fingerL
                    - 0.155 * ageRatio - 0.220 * smoothstep(0.84, 1.44, ageRatio)
                    + 0.144 * (veins.g - 0.5) + 0.080 * (folds.a - 0.5);
        float rim = smoothstep(0.915, 1.0, fragTexCoord.y);
        float support = smoothstep(0.365, 0.475, holes - rim * 0.062)
                      * (1.0 - smoothstep(1.12, 1.52, ageRatio));
        float birthFade = smoothstep(0.0, 0.055, ageRatio);
        float sheetMask = birthFade * support * weight * fade;
        if (sheetMask <= 0.006) discard;

        vec3 baseN = area * invArea;
        if (dot(baseN, V) < 0.0) baseN = -baseN;
        vec3 perturb = vec3(folds.r - 0.5, veins.g - 0.5, folds.g - 0.5) * 0.62;
        perturb -= baseN * dot(perturb, baseN);
        n = normalize(baseN + perturb);
        float holeEdge = max(rim, 1.0 - smoothstep(0.385, 0.535, holes));
        bubbles = noise + 0.17 * veins.a;
        foam = smoothstep(0.56, 0.87, bubbles + 0.14 * holeEdge) * 0.64 + holeEdge * 0.20;
        // Folded lamellae carry a thicker lip than the stretched centre.
        column = 0.025 + 0.32 * mass + 0.055 * holeEdge;
        coverage = sheetMask * min(1.0, 0.38 + 0.48 * mass + foam);
    } else {
        vec3 base = normalize(v_worldNormal + vec3(0.00001));
        if (dot(V, base) < 0.0) base = -base;
        float facing = clamp(dot(base, V), 0.0, 1.0);
        vec2 uv = fragTexCoord;
        float t = mod(u_time, 3600.0);
        vec4 folds = texture(u_waveTex, uv * vec2(0.55, 1.15) - t * vec2(0.354, 0.06));
        vec2 flow = v_worldPos.xz + v_worldPos.y * vec2(0.37, -0.41);
        vec4 detail = texture(u_waveTex, flow * 0.42 + t * vec2(0.13, -0.09)
                                        + 0.055 * (folds.rg - 0.5));
        vec3 wave = vec3(detail.r - 0.5, folds.g - 0.5, detail.g - 0.5) * 0.24;
        n = normalize(base + wave - base * dot(base, wave));

        // 255 is reserved for open slashes and crown walls. Closed tubes
        // narrow towards the silhouette, like the measured SSF front/back chord.
        float diameter = v_data.a * (255.0 / 127.0);
        column = v_data.a > 0.998 ? 0.16 : diameter * diameter * max(0.12, facing);
        bubbles = mix(folds.b, detail.b, 0.45);
        float drive = 0.74 * v_data.r + 0.32 * bubbles + 0.12 * (1.0 - facing)
                    - 0.20 * (1.0 - detail.a);
        if (kind == 6) {
            float lip = clamp(uv.y * 2.45, 0.0, 1.2);
            float erode = lip * 0.72 + (folds.b - 0.5) * 0.72 + (detail.b - 0.5) * 0.58;
            coverage *= 1.0 - smoothstep(0.54, 0.86, erode);
            drive += smoothstep(0.14, 0.34, uv.y) * 0.28;
        }
        if (kind == 1) drive += 0.08;
        foam = 0.74 * smoothstep(0.44, 0.78, drive) * smoothstep(0.16, 0.70, bubbles + detail.a * 0.38);
        if (kind == 1) coverage *= smoothstep(0.05, 0.38, facing + foam * 0.45);
    }

    if (dot(n, V) < 0.0) n = -n;
    float ior = max(u_matParams.z, 1.05);
    float transmission = clamp(u_matParams.x / 0.92, 0.0, 1.0);
    float roughScale = u_waterOptics.y * (u_matParams.y / 0.055);
    LiquidWaterLight water = LiquidWaterShade(n, V, L, u_sunColor, u_skyAmbient, u_groundAmbient,
        u_deepColor, u_shallowColor, u_foamColor, column, ior, u_waterOptics.x, roughScale);
    if (coverage <= 0.006) discard;

    vec3 scene = mix(u_groundAmbient, u_skyAmbient, 0.5 + 0.5 * n.y);
    if (u_hasSceneSnap > 0 && transmission > 0.05) {
        mat3 toView = transpose(mat3(u_camRight, u_camUp, cross(u_camRight, u_camUp)));
        float path = column / max(dot(n, V), 0.22);
        vec2 offset = LiquidRefractOffset(toView * V, toView * n, ior, path, u_invRes);
        vec2 uv = clamp(gl_FragCoord.xy * u_invRes + offset, u_invRes, vec2(1.0) - u_invRes);
        scene = textureLod(texture0, uv, 0.0).rgb;
    }
    vec3 c = water.radiance + water.transmission * scene;
    // Retain opaque, conductive and emissive material controls on non-water casts.
    if (transmission < 1.0) {
        float ndl = max(dot(n, L), 0.0);
        vec3 diffuse = mix(u_deepColor, u_shallowColor, 0.25 + 0.55 * ndl + 0.20 * bubbles)
                     * (u_skyAmbient * 0.72 + u_sunColor * (0.24 + 0.76 * ndl));
        vec3 opaque = mix(diffuse, water.reflection, ior > 2.0 ? 0.76 : water.fresnel);
        c = mix(opaque + u_sunColor * ndl * WaterSpecularBRDF(n, V, L, water.roughness,
                ior > 2.0 ? u_deepColor : vec3(IorToF0(ior))), c, transmission);
    }
    if (u_matParams.w > 0.001) {
        float hot = smoothstep(0.18, 0.78, bubbles);
        c += VFX_TonemapSafeEmission(mix(u_deepColor, u_shallowColor, hot), u_matParams.w, 1.0) * hot;
    }
    c = mix(c, LiquidFoamColor(u_foamColor, dot(n, L)), foam);
    if (kind == 2 || kind == 5) c = u_deepColor * 0.20 + c * (kind == 2 ? 0.18 : 0.24);
    finalColor = VFX_ResolveBody(c, 1.0, coverage);
}
