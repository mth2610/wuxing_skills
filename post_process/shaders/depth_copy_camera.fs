#version 330

in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform float u_near;
uniform float u_far;
uniform float u_orthographic;

// Conventional perspective depth [0,1], near=0 and far=1.
// Output is positive view-space Z distance in world units (R32F).
// Supports conventional perspective and orthographic, not reversed-Z/logarithmic.
void main() {
    float z = texture(texture0, fragTexCoord).r;
    float n = (u_near > 0.0 && !isinf(u_near)) ? u_near : 1.0;
    float f = u_far;
    if (!(f > n) || isinf(f)) { n = 1.0; f = 1000.0; }
    if (isnan(z) || isinf(z)) z = 1.0;
    z = clamp(z, 0.0, 1.0);
    // Algebraically equivalent to 2*n*f/(f+n-(2*z-1)*(f-n)),
    // without a subtract of two ~far-sized numbers near the far plane.
    float denom = (1.0 - z) + z * (n / f);
    float linear = u_orthographic > 0.5 ? mix(n, f, z) :
        (z >= 1.0 ? f : clamp(n / max(denom, 1e-30), n, f));
    finalColor = vec4(min(linear, 65504.0), 0.0, 0.0, 1.0);
}
