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
    float mineral = vnoise3(turn * p + vec3(2.8, 17.1, 5.2));
    float wear = vnoise3(transpose(turn) * p * 3.73 + vec3(12.4, 7.8, 31.6));
    // Fade unresolved variation towards its mean, including on grazing faces.
    float visibility = 1.0 - smoothstep(0.0064, 0.046, footprintSq);
    return RockWeather(mix(mineral, 0.5, smoothstep(0.09, 0.64, footprintSq)),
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

// Limit precious metal to broken seams in mineral-rich patches. Filter the
// signed field before taking its absolute value so narrow veins fade cleanly.
float RockOreSeam(RockWeather stone, float grain)
{
    float field = stone.wear - 0.52 + (stone.mineral - 0.5) * 0.32;
    float width = fwidth(field);
    float deposit = smoothstep(0.40, 0.71, stone.mineral + (grain - 0.5) * 0.35);
    float seam = 1.0 - smoothstep(0.008, 0.045 + min(0.04, width * 0.5),
                                  abs(field) + (0.5 - grain) * 0.042);
    // The filtered mean alone lies inside the seam threshold at a distance.
    return seam * deposit * stone.wearVisibility * (1.0 - smoothstep(0.035, 0.18, width));
}
