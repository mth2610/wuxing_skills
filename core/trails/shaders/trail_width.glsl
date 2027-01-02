// Shared silhouette only. Centerline simulation is independent of this profile.
uniform vec2 u_roll;
uniform vec4 u_widthProfile;
uniform vec2 u_shard;
uniform vec2 u_cap;

float trailRoll(float metres, float time) {
    if (u_roll.x == 0.0 && u_roll.y == 0.0) return 1.0;
    return 0.72 + 0.28 * cos(metres * u_roll.x + time * u_roll.y);
}

float trailWidthProfile(float seg, float dist, float metres) {
    if (all(lessThanEqual(abs(u_widthProfile), vec4(0.001))) &&
        u_shard.y <= 0.0 && u_cap.y <= 0.0) return 1.0;
    float left = clamp(1.0 - seg, 0.0, 1.0);
    float taper = u_widthProfile.x > 0.0 ? pow(left, u_widthProfile.x) : 1.0;
    taper *= mix(1.0, smoothstep(0.0, 0.4, left), clamp(u_cap.y, 0.0, 1.0));
    float head = 1.0;
    if (u_widthProfile.y > 0.0) {
        float h = clamp(dist / max(0.0001, u_widthProfile.y), 0.0, 1.0);
        head = mix(sin(h * 1.5707963), sqrt(h * (2.0 - h)), clamp(u_cap.x, 0.0, 1.0));
    }
    float grow = 1.0 + u_widthProfile.z * seg;
    float bulge = 1.0 + u_widthProfile.w * sin(3.14159265 * seg);
    float shard = u_shard.y > 0.0 ? mix(1.0, 0.2 + 0.8 * fract(-metres * u_shard.x),
                                         clamp(u_shard.y, 0.0, 1.0)) : 1.0;
    return max(0.0, taper * head * grow * bulge * shard);
}
