// Solve for the surface gradient in the supplied coordinate space. Keep the geometric normal
// for shadow bias, and limit the slope near silhouettes and degenerate UVs.
vec3 TerrainRelief(vec3 position, vec3 n, vec2 heights, float microWeight, float slopeLimit)
{
    vec3 dx = dFdx(position);
    vec3 dy = dFdy(position);
    vec3 r1 = cross(dy, n);
    vec3 r2 = cross(n, dx);
    float det = dot(dx, r1);
    vec2 weights = vec2(1.0, microWeight);
    vec3 gradient = (dot(dFdx(heights), weights) * r1 + dot(dFdy(heights), weights) * r2) * sign(det);
    float scale = max(abs(det), 1e-10);
    return normalize(n - gradient / max(scale, length(gradient) / slopeLimit));
}
