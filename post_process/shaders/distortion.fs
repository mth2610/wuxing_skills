#version 330

in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform vec4 colDiffuse;

// Must match MAX_DISTORTION_SOURCES in screen_distort.h.
const int MAX_SOURCES = 16;
uniform vec2 u_centers[16];
uniform float u_radii[16];
uniform float u_strengths[16];
uniform float u_progress[16];
uniform int u_count;
uniform float u_aspectRatio;
out vec4 finalColor;

void main() {
    vec2 uv = fragTexCoord;
    float aspect = max(u_aspectRatio, 0.0001);
    vec2 metric = vec2(1.0, 1.0 / aspect); // distances in screen-width units
    vec2 totalOffset = vec2(0.0);
    int count = clamp(u_count, 0, MAX_SOURCES);
    for (int i = 0; i < count; ++i) {
        float radius = u_radii[i];
        float p = clamp(u_progress[i], 0.0, 1.0);
        float outer = radius * p;
        if (outer <= 0.000001 || radius <= 0.0) continue;
        float width = min(outer, radius * 0.15);
        float inner = outer - width;
        vec2 delta = (uv - u_centers[i]) * metric;
        float d2 = dot(delta, delta);
        if (d2 >= outer * outer || d2 <= inner * inner) continue;
        float d = sqrt(d2);
        float t = clamp((d - inner) / width, 0.0, 1.0);
        // Bipolar wave with zero value AND zero slope at both boundaries.
        float bell = 4.0 * t * (1.0 - t);
        float wave = (1.0 - 2.0 * t) * bell * bell;
        // A new wave starts smoothly instead of immediately warping its centre.
        float life = smoothstep(0.0, 0.10, p) * (1.0 - p);
        float origin = smoothstep(0.0, width * 0.5, d);
        totalOffset += delta * (wave * life * origin * u_strengths[i] * 0.12 / max(d, 1e-8));
    }
    // Bound overlapping waves in isotropic screen-width units, not per channel.
    float len2 = dot(totalOffset, totalOffset);
    const float limit = 0.055;
    if (len2 > limit * limit) totalOffset *= limit * inversesqrt(len2);
    vec2 offsetUV = totalOffset / metric;
    vec2 halfTexel = 0.5 / vec2(textureSize(texture0, 0));
    // Fade according to available room in the displacement direction.
    vec2 room = max(mix(uv - halfTexel, 1.0 - halfTexel - uv,
                        step(vec2(0.0), offsetUV)), vec2(0.0));
    vec2 guard = mix(vec2(1.0), smoothstep(vec2(0.0), max(abs(offsetUV) * 1.5, halfTexel), room),
                     step(halfTexel * 0.01, abs(offsetUV)));
    offsetUV *= min(guard.x, guard.y);
    vec2 sampleUV = clamp(uv + offsetUV, halfTexel, 1.0 - halfTexel);
    vec3 hdr = texture(texture0, sampleUV).rgb;
    // No arbitrary 64-unit clamp: the HDR scene is tone mapped downstream.
    finalColor = vec4(hdr * colDiffuse.rgb, 1.0);
}
