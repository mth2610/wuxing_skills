// One 256px tile per MapTreeBarkStyle. RG stores tangent normal XY,
// B perceptual roughness, A the signed variation in bark reflectance.
// Gradients come from uniform control flow before any foliage discard.
vec3 TreeBarkSurface(sampler2D atlas, inout vec3 albedo, vec2 uv, vec2 dx, vec2 dy,
                     vec3 px, vec3 py, vec3 n, out float roughness)
{
    roughness = 1.0;
    // 16 wrapped texels surround each 224px tile. Fade before mip 5 can
    // blend its neighbours, even when the limb is viewed nearly edge-on.
    float width = max(dot(dx, dx), dot(dy, dy));
    float detail = 1.0 - smoothstep(0.00042, 0.0049, width);
    if (detail <= 0.0 || textureSize(atlas, 0).x < 2) return n;

    int style = int(floor((-uv.x - 1.0) * 0.125));
    int cell = style - 1;
    vec2 origin = vec2(cell % 3, cell / 3);
    const vec2 grid = vec2(1.0/3.0, 0.5);
    const vec2 scale = grid * 0.875;
    vec2 st = (origin + 0.0625) * grid + fract(uv) * scale;
    vec4 material = textureGrad(atlas, st, dx * scale, dy * scale);
    // Resolve pores and chipped edges only within a few metres. The second
    // lookup shares the atlas and repeats an integer number of times around U.
    float fine = 1.0 - smoothstep(0.000012, 0.00015, width);
    if (fine > 0.0 && style != 6) {
        vec2 fineUV = fract(uv * 5.0 + vec2(0.37, 0.71));
        vec4 grain = textureGrad(atlas, (origin + 0.0625) * grid + fineUV * scale,
                                 dx * (5.0 * scale), dy * (5.0 * scale));
        material.rg += (grain.rg - 0.5) * (fine * 0.72);
        material.b = mix(material.b, grain.b, fine * 0.28);
        material.a += (grain.a - 0.5) * (fine * 0.60);
    }
    float tone = material.a - 0.5;
    // Break up tile repeats with a coarser, circumferentially periodic field.
    float angle = 6.2831853 * uv.x;
    float patchiness = vnoise3(vec3(vec2(cos(angle), sin(angle)) * 1.7, uv.y * 2.3)) - 0.5;
    vec3 tint = vec3(1.04 + tone + 0.28 * patchiness);
    if (style == 1) {
        float lichen = smoothstep(0.21, 0.49, patchiness + tone * 0.64);
        tint = mix(tint, vec3(1.29, 1.38, 1.10), lichen * 0.68);
    }
    if (style == 3) tint *= mix(vec3(0.92, 0.85, 0.78), vec3(1.06, 1.09, 1.12), material.a);
    if (style == 5) tint *= mix(vec3(1.17, 1.03, 1.06), vec3(0.76, 1.11, 0.61),
                               smoothstep(-0.2, 0.36, patchiness + tone * 0.85));
    albedo *= mix(vec3(1.0), max(tint, vec3(0.16)), detail);
    roughness = mix(1.0, material.b, detail);

    // Invert the UV Jacobian up to scale. Orthogonalize against the smooth
    // sweep normal and preserve the sign of both axes on mirrored faces.
    float det = dx.x * dy.y - dx.y * dy.x;
    vec3 tangent = px * dy.y - py * dx.y;
    tangent -= n * dot(n, tangent);
    float len2 = dot(tangent, tangent);
    if (len2 < 1e-20 || abs(det) < 1e-12) return n;
    tangent *= sign(det) * inversesqrt(len2);
    vec3 bitangent = cross(n, tangent);
    bitangent *= sign(dot(bitangent, py * dx.x - px * dy.x) * det);
    vec2 xy = (material.rg * 2.0 - 1.0) * (detail * 1.14);
    xy *= inversesqrt(max(1.0, dot(xy,xy) * 1.18));
    return normalize(n * sqrt(max(0.01, 1.0 - dot(xy, xy))) + tangent * xy.x + bitangent * xy.y);
}

// Bounded dielectric GGX lobe with Schlick masking. Includes N.L.
float TreeBarkSpecular(vec3 n, vec3 v, vec3 l, float roughness)
{
    float nl = max(dot(n, l), 0.0);
    if (nl <= 0.0 || roughness >= 1.0) return 0.0;
    vec3 h = v + l;
    float nh = clamp(dot(n, h) * inversesqrt(max(dot(h,h), 1e-6)), 0.0, 1.0);
    float nv = max(dot(n, v), 0.0);
    float a = max(0.10, roughness * roughness);
    float d = 1.0 + nh * nh * (a * a - 1.0);
    float k = (roughness + 1.0) * (roughness + 1.0) * 0.125;
    float g = mix(nl, 1.0, k) * mix(nv, 1.0, k);
    return min(0.20, 0.010 * nl * a * a / (d * d * g)) * (1.0 - smoothstep(0.88, 1.0, roughness));
}
