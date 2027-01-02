struct RibbonNode {vec4 positionRest,velocity,previous;};
layout(std430,binding=0) readonly buffer RibbonNodes {RibbonNode nodes[];};
in vec3 vertexPosition;
uniform mat4 mvp;
uniform vec3 u_camera;
uniform vec3 u_right;
uniform int u_slot;
uniform int u_count;
uniform float u_width;
uniform vec4 u_color;
out vec2 fragTexCoord;
out vec4 fragColor;
#if TRAIL_RIBBON_STYLED
#include "core/trails/shaders/trail_width.glsl"
uniform float u_time;
out vec4 vColor;
out vec2 vSegUV;
out float vPathMetres;
out float vPathDistance;
out vec3 fragPosition;
out vec3 fragNormal;
uniform int u_ribbonMode;
uniform vec3 u_fixedNormal;
uniform vec4 u_nodeColor[60];
uniform float u_nodeWidth[60];
#endif
void main() {
    int count = clamp(u_count, 2, 60);
    int segment = gl_InstanceID;
    int node = clamp(segment + (vertexPosition.y > 0.0 ? 1 : 0), 0, count - 1);
    int base = u_slot * 60;

    float headM = nodes[base].previous.w;
    float arc = node > 0 ? nodes[base + node].previous.w : 0.0;
    float nodeM = headM - arc;
    float total = nodes[base + count - 1].previous.w;

    // Preserve camera-dependent sign continuity across hairpins. Stop at the
    // requested knot. A sign test needs no normalization of intermediate sides.
    vec3 prevPos = nodes[base].positionRest.xyz;
    vec3 nodePos = prevPos;
    vec3 side = dot(u_right, u_right) > 1e-12 ? u_right : vec3(1.0, 0.0, 0.0);
    #if TRAIL_RIBBON_STYLED
    vec3 plane = (u_ribbonMode == 1) ? vec3(0.0, 1.0, 0.0) : u_fixedNormal;
    #endif
    for (int i = 0; i <= node; ++i) {
        vec3 nextPos = nodes[base + min(i+1, count-1)].positionRest.xyz;
        vec3 tangent = nextPos - prevPos;
        vec3 normal = u_camera - nodePos;
        #if TRAIL_RIBBON_STYLED
        if (u_ribbonMode != 0 && dot(plane, plane) > 1e-12) normal = plane;
        #endif
        vec3 candidate = cross(tangent, normal);
        if (dot(candidate, candidate) > 1e-12)
            side = dot(candidate, side) < 0.0 ? -candidate : candidate;
        if (i < node) {
            prevPos = nodePos;
            nodePos = nextPos;
        }
    }
    side *= inversesqrt(max(1e-12, dot(side, side)));

    #if TRAIL_RIBBON_STYLED
    float seg = float(node) / float(count - 1);
    float widthScale = u_nodeWidth[node] * trailRoll(nodeM, u_time) * trailWidthProfile(seg, arc, nodeM);
    #else
    float widthScale = 1.0;
    #endif

    vec3 p = nodePos + side * (vertexPosition.x * u_width * 0.5 * widthScale);
    gl_Position = mvp * vec4(p, 1.0);
    fragTexCoord = vec2(vertexPosition.x * 0.5 + 0.5, total > 1e-6 ? arc / total : 0.0);
    fragColor = u_color;
    #if TRAIL_RIBBON_STYLED
    vSegUV = vec2(fragTexCoord.x, seg);
    vPathMetres = nodeM;
    vPathDistance = arc;
    vColor = u_nodeColor[node];
    fragPosition = p;
    fragNormal = side;
    #endif
}
