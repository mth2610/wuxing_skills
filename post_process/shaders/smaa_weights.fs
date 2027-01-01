#version 330

#ifdef GL_ES
precision highp float;
#endif

// SMAA 1x Pass 2 — Exact Edge-Endpoint Search + Analytical Jimenez Trapezoid Area.
// Zero external LUT textures: computes exact subpixel staircase coverage directly for
// L-, Z-, U-shaped edges and 45-degree diagonals, with 90-degree corner preservation.
// Straight non-staircased edges (thatch straws, brick mortar, vertical poles) output
// weight 0.0 so interior textures retain 100% native sharpness.

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0; // Edges texture (.r = left vertical, .g = bottom horizontal)
uniform vec2 u_texel;

const int   SMAA_MAX_SEARCH_STEPS = 16;
const float SMAA_CORNER_ROUNDING  = 0.25; // Keep 75% crispness on true 90-degree corners

vec2 SampleEdge(vec2 uv)
{
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return vec2(0.0);
    return textureLod(texture0, uv, 0.0).rg;
}

vec2 IntegrateLinear(float y0, float y1, float width)
{
    if (y0 * y1 >= 0.0) {
        float a = 0.5 * (y0 + y1) * width;
        return vec2(max(a, 0.0), max(-a, 0.0));
    }
    float denom = max(abs(y0) + abs(y1), 1e-5);
    float p = max(y0, y1);
    float n = max(-y0, -y1);
    return vec2(0.5 * p * p / denom, 0.5 * n * n / denom) * width;
}

// Analytical Jimenez SMAA Area function for pixel index d1 in span [0, L].
// c1Pos/c1Neg: crossing edges at start endpoint toward (+ / -) side.
// c2Pos/c2Neg: crossing edges at end endpoint toward (+ / -) side.
// Returns (areaPos, areaNeg) in [0, 0.5].
vec2 SmaaArea(float d1, float L, float c1Pos, float c1Neg, float c2Pos, float c2Neg)
{
    float e1 = c1Pos - c1Neg;
    float e2 = c2Pos - c2Neg;
    if (abs(e1) < 0.25 && abs(e2) < 0.25) return vec2(0.0);

    if (e1 * e2 > 0.25) {
        // U-shape (curved arch / roof): two symmetric wedges meeting at midpoint L/2
        float halfL = max(0.5 * L, 0.5);
        float sgn = sign(e1);
        vec2 area = vec2(0.0);
        if (d1 < halfL) {
            float x0 = d1;
            float x1 = min(d1 + 1.0, halfL);
            float y0 = sgn * 0.5 * (1.0 - x0 / halfL);
            float y1 = sgn * 0.5 * (1.0 - x1 / halfL);
            area += IntegrateLinear(y0, y1, x1 - x0);
        }
        if (d1 + 1.0 > halfL) {
            float x0 = max(d1, halfL);
            float x1 = d1 + 1.0;
            float y0 = sgn * 0.5 * ((x0 - halfL) / halfL);
            float y1 = sgn * 0.5 * ((x1 - halfL) / halfL);
            area += IntegrateLinear(y0, y1, x1 - x0);
        }
        return clamp(area, vec2(0.0), vec2(0.5));
    }

    // L-shape (single step) or Z-shape (diagonal staircase)
    float yL = 0.5 * e1;
    float yR = 0.5 * e2;
    float invL = 1.0 / max(L, 1.0);
    float y0 = mix(yL, yR, d1 * invL);
    float y1 = mix(yL, yR, (d1 + 1.0) * invL);
    vec2 area = IntegrateLinear(y0, y1, 1.0);

    // 45-degree diagonal 1-pixel Z-step boost: approximates diagonal subpixel coverage
    if (L <= 1.01 && e1 * e2 < -0.25) {
        area *= 2.4;
    }
    return clamp(area, vec2(0.0), vec2(0.5));
}

void main()
{
    vec2 uv = fragTexCoord;
    vec2 e = textureLod(texture0, uv, 0.0).rg;
    if (e.r + e.g < 0.25) {
        finalColor = vec4(0.0);
        return;
    }

    vec4 weights = vec4(0.0);

    // 1. Horizontal edge e.g (between P(x,y) above [+] and S(x,y-1) below [-])
    if (e.g > 0.5) {
        float dL = 0.0;
        for (int i = 1; i <= SMAA_MAX_SEARCH_STEPS; ++i) {
            vec2 q = uv - vec2(float(i) * u_texel.x, 0.0);
            vec2 edge = SampleEdge(q);
            if (edge.g < 0.5) break;
            dL = float(i);
            // Stop at a crossing vertical edge inside the run
            if (edge.r > 0.5 || SampleEdge(q - vec2(0.0, u_texel.y)).r > 0.5) break;
        }
        float dR = 0.0;
        for (int i = 1; i <= SMAA_MAX_SEARCH_STEPS; ++i) {
            vec2 q = uv + vec2(float(i) * u_texel.x, 0.0);
            vec2 edge = SampleEdge(q);
            if (edge.g < 0.5) break;
            // Crossing vertical edge at q sits between (x+i-1) and (x+i), ending our run before q
            if (edge.r > 0.5 || SampleEdge(q - vec2(0.0, u_texel.y)).r > 0.5) break;
            dR = float(i);
        }

        float L = dL + dR + 1.0;
        vec2 leftEnd  = uv - vec2(dL * u_texel.x, 0.0);
        vec2 rightEnd = uv + vec2((dR + 1.0) * u_texel.x, 0.0);

        float c1Up = step(0.5, SampleEdge(leftEnd).r);
        float c1Dn = step(0.5, SampleEdge(leftEnd  - vec2(0.0, u_texel.y)).r);
        float c2Up = step(0.5, SampleEdge(rightEnd).r);
        float c2Dn = step(0.5, SampleEdge(rightEnd - vec2(0.0, u_texel.y)).r);

        vec2 area = SmaaArea(dL, L, c1Up, c1Dn, c2Up, c2Dn);

        // Preserve sharp 90-degree corners (where the crossing edge extends >= 2 px)
        if (dL < 0.5) {
            float extUp = step(0.5, SampleEdge(leftEnd + vec2(0.0, u_texel.y)).r);
            float extDn = step(0.5, SampleEdge(leftEnd - vec2(0.0, 2.0 * u_texel.y)).r);
            area.x *= mix(1.0, SMAA_CORNER_ROUNDING, c1Up * extUp);
            area.y *= mix(1.0, SMAA_CORNER_ROUNDING, c1Dn * extDn);
        }
        if (dR < 0.5) {
            float extUp = step(0.5, SampleEdge(rightEnd + vec2(0.0, u_texel.y)).r);
            float extDn = step(0.5, SampleEdge(rightEnd - vec2(0.0, 2.0 * u_texel.y)).r);
            area.x *= mix(1.0, SMAA_CORNER_ROUNDING, c2Up * extUp);
            area.y *= mix(1.0, SMAA_CORNER_ROUNDING, c2Dn * extDn);
        }

        // .r = blend P(x,y) toward S(x,y-1); .g = blend S(x,y-1) toward P(x,y)
        weights.rg = area;
    }

    // 2. Vertical edge e.r (between P(x,y) on right [+] and W(x-1,y) on left [-])
    if (e.r > 0.5) {
        float dD = 0.0;
        for (int i = 1; i <= SMAA_MAX_SEARCH_STEPS; ++i) {
            vec2 q = uv - vec2(0.0, float(i) * u_texel.y);
            vec2 edge = SampleEdge(q);
            if (edge.r < 0.5) break;
            dD = float(i);
            if (edge.g > 0.5 || SampleEdge(q - vec2(u_texel.x, 0.0)).g > 0.5) break;
        }
        float dU = 0.0;
        for (int i = 1; i <= SMAA_MAX_SEARCH_STEPS; ++i) {
            vec2 q = uv + vec2(0.0, float(i) * u_texel.y);
            vec2 edge = SampleEdge(q);
            if (edge.r < 0.5) break;
            if (edge.g > 0.5 || SampleEdge(q - vec2(u_texel.x, 0.0)).g > 0.5) break;
            dU = float(i);
        }

        float L = dD + dU + 1.0;
        vec2 botEnd = uv - vec2(0.0, dD * u_texel.y);
        vec2 topEnd = uv + vec2(0.0, (dU + 1.0) * u_texel.y);

        float c1Rt = step(0.5, SampleEdge(botEnd).g);
        float c1Lt = step(0.5, SampleEdge(botEnd - vec2(u_texel.x, 0.0)).g);
        float c2Rt = step(0.5, SampleEdge(topEnd).g);
        float c2Lt = step(0.5, SampleEdge(topEnd - vec2(u_texel.x, 0.0)).g);

        vec2 area = SmaaArea(dD, L, c1Rt, c1Lt, c2Rt, c2Lt);

        if (dD < 0.5) {
            float extRt = step(0.5, SampleEdge(botEnd + vec2(u_texel.x, 0.0)).g);
            float extLt = step(0.5, SampleEdge(botEnd - vec2(2.0 * u_texel.x, 0.0)).g);
            area.x *= mix(1.0, SMAA_CORNER_ROUNDING, c1Rt * extRt);
            area.y *= mix(1.0, SMAA_CORNER_ROUNDING, c1Lt * extLt);
        }
        if (dU < 0.5) {
            float extRt = step(0.5, SampleEdge(topEnd + vec2(u_texel.x, 0.0)).g);
            float extLt = step(0.5, SampleEdge(topEnd - vec2(2.0 * u_texel.x, 0.0)).g);
            area.x *= mix(1.0, SMAA_CORNER_ROUNDING, c2Rt * extRt);
            area.y *= mix(1.0, SMAA_CORNER_ROUNDING, c2Lt * extLt);
        }

        // .b = blend P(x,y) toward W(x-1,y); .a = blend W(x-1,y) toward P(x,y)
        weights.ba = area;
    }

    finalColor = weights;
}
