// core/shaders/common/specular_aa.glsl
// Tokuyoshi & Kaplanyan (I3D 2019 / JCGT 2021) "Improved Geometric Specular Antialiasing".
// Filters sub-pixel microfacet normal variance using screen-space derivatives (dFdx/dFdy)
// to eliminate specular shimmering and fireflies on roofs, water, foliage, and rocks
// without softening diffuse texture crispness.

float SpecAA_NormalVariance(vec3 N, float varianceScale, float maxVariance)
{
    vec3 dndu = dFdx(N);
    vec3 dndv = dFdy(N);
    float variance = varianceScale * (dot(dndu, dndu) + dot(dndv, dndv));
    return min(variance, maxVariance);
}

// GGX/PBR roughness widening (alpha^2 = roughness^2 + kernelVariance).
float SpecAA_FilterRoughness(float roughness, vec3 N, float varianceScale, float maxVariance)
{
    float r = clamp(roughness, 0.04, 1.0);
    float a2 = r * r;
    float kernel = SpecAA_NormalVariance(N, varianceScale, maxVariance);
    return sqrt(clamp(a2 + kernel, 0.0016, 1.0));
}

// Blinn-Phong equivalent shininess filter (maps p <-> a^2 = 2 / (p + 2)).
float SpecAA_FilterPhongPower(float shininess, vec3 N, float varianceScale, float maxVariance)
{
    float a2 = 2.0 / max(shininess + 2.0, 2.0);
    float kernel = SpecAA_NormalVariance(N, varianceScale, maxVariance);
    float filteredA2 = clamp(a2 + kernel, 0.0016, 1.0);
    return max(2.0 / filteredA2 - 2.0, 2.0);
}

// Energy-conserving normalization scale when lowering Blinn-Phong exponent from oldPower -> newPower.
float SpecAA_EnergyRatio(float oldPower, float newPower)
{
    return (newPower + 2.0) / max(oldPower + 2.0, 2.0);
}
