// Continuous in world space, including across triplanar blend zones. The
// caller supplies derivatives taken before any terrain material branches.
struct RockWeather {
    float mineral;
    float wear;
    float wearVisibility;
};

RockWeather RockSampleWeather(vec3 p, vec3 dx, vec3 dy)
{
    // Different orientations keep the two noise lattices out of alignment.
    const mat3 turn = mat3(0.80, -0.36, -0.48,
                           0.00,  0.80, -0.60,
                           0.60,  0.48,  0.64);
    float footprintSq = max(dot(dx, dx), dot(dy, dy));
    float mineralVis = 1.0 - smoothstep(0.09, 0.64, footprintSq);
    float visibility = 1.0 - smoothstep(0.0064, 0.046, footprintSq);
    float mineral = (mineralVis > 0.001) ? vnoise3(turn * p + vec3(2.8, 17.1, 5.2)) : 0.5;
    float wear = (visibility > 0.001) ? vnoise3(transpose(turn) * p * 3.73 + vec3(12.4, 7.8, 31.6)) : 0.5;
    // Fade unresolved variation towards its mean, including on grazing faces.
    return RockWeather(mix(0.5, mineral, mineralVis),
                       mix(0.5, wear, visibility), visibility);
}

// Tilt the cliff bedding and elongate its mineral patches along the ledges.
RockWeather RockBedWeather(vec3 world, vec3 dx, vec3 dy)
{
    const mat3 bedding = mat3(0.22, 0.16, 0.0,
                             0.00, 0.50, 0.0,
                             0.00, 0.10, 0.22);
    return RockSampleWeather(bedding * world, bedding * dx, bedding * dy);
}

// Pick isolated peaks of a fine, layered field. Tracing a constant value
// through the smooth weather field drew closed contours across tall faces.
float RockOreSeam(RockWeather stone, float grain, vec3 world)
{
    vec3 layer = vec3(world.x * 8.7, dot(world, vec3(-4.2, 17.0, 3.1)), world.z * 8.7);
    layer.y += 1.6 * stone.wear;
    vec3 pixel = fwidth(layer);
    float visibility = 1.0 - smoothstep(0.20, 1.25, max(pixel.x, max(pixel.y, pixel.z)));
    float deposit = smoothstep(0.40, 0.74, stone.mineral * 0.65 + stone.wear * 0.35);
    float flakes = vnoise3(layer) + (grain - 0.5) * 0.55;
    return 0.52 * smoothstep(0.61, 0.85, flakes) * deposit * visibility * stone.wearVisibility;
}
