#version 330
in vec2 fragTexCoord;
in vec4 v_clipPos;
uniform sampler2D texture0; // compatibility for standalone shader users
uniform sampler2D u_flowTex; // independent of DrawMesh material texture0
uniform int u_hasFlowMap; // 0 legacy texture0, 1 explicit map, -1 no map
uniform sampler2D u_sceneTex;
uniform int u_hasScene;
uniform float u_distortionStrength;
uniform vec2 u_flowSpeed;
uniform vec4 u_tintColor;
uniform float u_edgeFade;
uniform float u_time;
uniform vec2 u_resolution;
out vec4 finalColor;

void main() {
    // Calculate derivatives before any non-uniform discard.
    vec2 uvDx = dFdx(fragTexCoord), uvDy = dFdy(fragTexCoord);
    vec2 grad = vec2(uvDx.y, uvDy.y);
    vec2 screenUV = v_clipPos.xy / max(v_clipPos.w, 1e-6) * 0.5 + 0.5;
    // Preserve the original clip-space texture convention, including an inverted
    // framebuffer Y axis if the backend changes the sign of this derivative.
    grad *= vec2(dFdx(screenUV.x) < 0.0 ? -1.0 : 1.0,
                 dFdy(screenUV.y) < 0.0 ? -1.0 : 1.0);
    float g2 = dot(grad, grad);
    vec2 forward = g2 > 1e-12 ? grad * inversesqrt(g2) : vec2(0.0, 1.0);
    vec2 side = vec2(-forward.y, forward.x);
    float x = clamp(fragTexCoord.x, 0.0, 1.0);
    float y = clamp(fragTexCoord.y, 0.0, 1.0);
    float tips = smoothstep(0.0, 0.08, x) * (1.0 - smoothstep(0.92, 1.0, x));
    float ends = smoothstep(0.0, 0.045, y) * (1.0 - smoothstep(0.955, 1.0, y));
    float strength = clamp(u_distortionStrength, 0.0, 0.25);
    float coverage = tips * ends * clamp(u_edgeFade, 0.0, 1.0) * smoothstep(0.0, 0.002, strength);
    if (u_hasScene == 0 || v_clipPos.w <= 1e-6 || coverage <= 0.0001) discard;
    float sinY = sin(y * 3.14159265);
    float wave = sinY * (0.45 + 0.55 * y);
    float ripple = sin(x * 4.0 - u_time * 8.0 + y * 2.5) * 0.12 * sinY;
    vec2 lens = forward * (wave + ripple) + side * ((x * 2.0 - 1.0) * wave * 0.22);
    if (u_hasFlowMap >= 0) {
        vec2 flowUV = fragTexCoord + (u_hasFlowMap == 1 ? u_flowSpeed : u_flowSpeed * u_time);
        vec4 flow = u_hasFlowMap == 1 ? textureGrad(u_flowTex, flowUV, uvDx, uvDy) : textureGrad(texture0, flowUV, uvDx, uvDy);
        vec2 flowVector = flow.rg * 2.0 - 1.0;
        // Flow components are expressed in the ribbon's local cutting basis.
        lens += (side * flowVector.x + forward * flowVector.y) * (0.20 * flow.a * sinY);
    }
    vec2 resolution = max(u_resolution, vec2(1.0));
    // Distances measured in screen-height units, preserving direction in pixels.
    vec2 disp = lens * strength * vec2(resolution.y / resolution.x, 1.0);
    disp *= mix(0.75, 1.0, sin(x * 3.14159265));
    vec2 halfTexel = 0.5 / resolution;
    vec2 room = max(mix(screenUV - halfTexel, 1.0 - halfTexel - screenUV,
                        step(vec2(0.0), disp)), vec2(0.0));
    vec2 guard = mix(vec2(1.0), smoothstep(vec2(0.0), max(abs(disp) * 1.6, halfTexel), room),
                     step(halfTexel * 0.01, abs(disp)));
    disp *= min(guard.x, guard.y);
    vec2 uv = clamp(screenUV + disp, halfTexel, 1.0 - halfTexel);
    vec3 scene = textureLod(u_sceneTex, uv, 0.0).rgb;
    // Avoid two extra reads if chromatic separation is subpixel.
    vec2 chroma = disp * 0.025;
    if (dot(chroma * resolution, chroma * resolution) > 0.0625) {
        scene.r = textureLod(u_sceneTex, clamp(uv + chroma, halfTexel, 1.0 - halfTexel), 0.0).r;
        scene.b = textureLod(u_sceneTex, clamp(uv - chroma, halfTexel, 1.0 - halfTexel), 0.0).b;
    }
    float y2 = y * y, y4 = y2 * y2;
    float caustic = y4 * y4 * y2 * 0.65;
    float iy = 1.0 - y, iy2 = iy * iy;
    float wake = iy2 * iy2 * iy2 * 0.12;
    float optical = clamp(strength / 0.11, 0.0, 1.5);
    vec3 tint = u_tintColor.rgb * (clamp(u_tintColor.a, 0.0, 1.0) * 0.10 * sinY);
    // Straight alpha: blend into live scene, not the stale snapshot, at edges.
    finalColor = vec4(scene * (1.0 - wake * optical) +
                      optical * (vec3(0.95, 0.98, 1.0) * caustic + tint), coverage);
}
