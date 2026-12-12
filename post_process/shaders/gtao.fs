#version 330

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0; // Positive linear view-Z, matching the AO grid
uniform vec2 u_texelSize;
uniform vec2 u_projScale;   // tan(fovY/2) * scene aspect, tan(fovY/2)
uniform float u_radius;
uniform float u_bias;
uniform float u_maxSteps;

const float PI = 3.14159265359;
const float HALF_PI = 1.57079632679;

bool ValidDepth(float z)
{
    // Comparisons also reject NaN and infinities. Keep far/sky out of horizon search.
    return z > 0.01 && z < 220.0;
}

vec2 SnapUV(vec2 uv)
{
    vec2 pixel = floor(uv / u_texelSize) + 0.5;
    return clamp(pixel * u_texelSize, 0.5 * u_texelSize,
                 1.0 - 0.5 * u_texelSize);
}

vec3 ReconstructViewPos(vec2 uv, float z)
{
    return vec3((uv * 2.0 - 1.0) * u_projScale * z, -z);
}

// One-sided derivatives select the depth-continuous side of a silhouette.
// Return a view-facing fallback if either derivative is degenerate.
vec3 ReconstructViewNormal(vec2 uv, vec3 p, float z, vec3 viewDir)
{
    vec2 l = SnapUV(uv - vec2(u_texelSize.x, 0.0));
    vec2 r = SnapUV(uv + vec2(u_texelSize.x, 0.0));
    vec2 d = SnapUV(uv - vec2(0.0, u_texelSize.y));
    vec2 u = SnapUV(uv + vec2(0.0, u_texelSize.y));
    float zl = texture(texture0, l).r, zr = texture(texture0, r).r;
    float zd = texture(texture0, d).r, zu = texture(texture0, u).r;
    float el = (l.x < uv.x && ValidDepth(zl)) ? abs(zl-z) : 1e20;
    float er = (r.x > uv.x && ValidDepth(zr)) ? abs(zr-z) : 1e20;
    float ed = (d.y < uv.y && ValidDepth(zd)) ? abs(zd-z) : 1e20;
    float eu = (u.y > uv.y && ValidDepth(zu)) ? abs(zu-z) : 1e20;
    if (min(el, er) >= 1e19 || min(ed, eu) >= 1e19) return viewDir;
    vec3 dx = er < el ? ReconstructViewPos(r, zr)-p : p-ReconstructViewPos(l, zl);
    vec3 dy = eu < ed ? ReconstructViewPos(u, zu)-p : p-ReconstructViewPos(d, zd);
    // Normalize derivatives independently to avoid an absolute epsilon that
    // incorrectly rejects normals at high resolution / close range.
    dx *= inversesqrt(max(dot(dx,dx), 1e-20));
    dy *= inversesqrt(max(dot(dy,dy), 1e-20));
    vec3 n = cross(dx, dy);
    float n2 = dot(n,n);
    if (!(n2 > 1e-6)) return viewDir;
    n *= inversesqrt(n2);
    return dot(n,viewDir) < 0.0 ? -n : n;
}

float SearchHorizon(vec2 uv, vec2 offset, vec3 p, vec3 n, vec3 v,
                    float invR2, float bias, float baseCos, float horizon)
{
    vec2 q = uv + offset;
    // Missing off-screen information is unoccluded, not a repeated edge sample.
    if (any(lessThan(q, vec2(0.0))) || any(greaterThanEqual(q, vec2(1.0)))) return horizon;
    q = SnapUV(q);
    float z = texture(texture0, q).r;
    if (!ValidDepth(z)) return horizon;
    vec3 delta = ReconstructViewPos(q,z)-p;
    float d2 = dot(delta,delta);
    if (!(d2 > 1e-8 && d2*invR2 < 1.0)) return horizon;
    float invD = inversesqrt(d2);
    // Reject samples on/below the local tangent plane, including quantized
    // offsets that would otherwise self-shadow a tilted planar surface.
    if (dot(delta,n)*invD <= bias) return horizon;
    float falloff = 1.0-d2*invR2;
    float candidate = clamp(dot(delta,v)*invD-bias, -1.0, 1.0);
    return max(horizon, mix(baseCos,candidate,falloff));
}

float ArcIntegral(float h, float n, float cosN, float sinN)
{
    return 0.25*(cosN + 2.0*h*sinN - cos(2.0*h-n));
}

void main()
{
    vec2 uv = SnapUV(fragTexCoord);
    float z = texture(texture0, uv).r;
    if (!ValidDepth(z) || z >= 70.0 || !(u_radius > 0.0)) {
        finalColor = vec4(1.0); return;
    }
    float distFade = 1.0-smoothstep(28.0,70.0,z);
    // Radius in depth pixels. 0.5 converts NDC to UV. Equal pixel
    // offsets in x/y correspond to equal angular offsets, even on ultrawide.
    float radiusPx = min(0.5*u_radius/max(z*u_projScale.y,0.0001)/u_texelSize.y,
                         0.065/u_texelSize.y);
    float pixelFade = smoothstep(0.75,2.0,radiusPx);
    if (radiusPx <= 0.75) { finalColor = vec4(1.0); return; }
    int maxSteps = (u_maxSteps > 0.5) ? int(u_maxSteps + 0.5) : 3;
    int steps = min(maxSteps, radiusPx < 2.5 ? 1 : (radiusPx < 5.0 ? 2 : int(ceil(radiusPx * 0.5))));
    // Search unoriented axes over half a turn. Extra directions reduce the
    // noise near fine contact lines without changing the world-space radius.
    int slices = maxSteps >= 6 ? 4 : (maxSteps >= 4 ? 3 : 2);
    float angle = PI / float(slices);
    vec2 rotation = vec2(cos(angle), sin(angle));
    vec3 p = ReconstructViewPos(uv,z);
    vec3 v = normalize(-p);
    vec3 normal = ReconstructViewNormal(uv,p,z,v);
    float invR2 = 1.0/max(u_radius*u_radius,1e-6);
    float bias = clamp(u_bias,0.0,0.25);

    // Stable screen-space noise: no extra history texture or frame-dependent noise.
    float ign = fract(52.9829189*fract(dot(floor(gl_FragCoord.xy),vec2(0.06711056,0.00583715))));
    float jitter = fract(ign*7.31+0.37);
    float a = ign*PI;
    vec2 direction = vec2(cos(a),sin(a));
    float visible = 0.0, unoccluded = 0.0;
    for (int slice = 0; slice < 4; ++slice) {
        if (slice >= slices) break;
        // Slice plane contains the view ray and the screen-space search axis.
        // Include exact full-scene aspect correction for odd target sizes.
        vec3 axis = vec3(direction*u_texelSize*u_projScale,0.0);
        axis *= inversesqrt(max(dot(axis,axis),1e-20));
        vec3 t = normalize(axis-v*dot(axis,v));
        float nv = max(dot(normal,v),0.0), nt = dot(normal,t);
        float projectedLength = sqrt(nv*nv+nt*nt);
        if (projectedLength > 1e-5) {
            float cosN = nv/projectedLength, sinN = nt/projectedLength;
            float n = atan(sinN,cosN);
            // Unoccluded tangent limits of the projected normal hemisphere.
            float basePos = -sinN, baseNeg = sinN;
            float hp = basePos, hn = baseNeg;
            for (int st = 0; st < 6; ++st) {
                if (st >= steps) break;
                float f = (float(st)+0.65+0.35*jitter)/float(steps);
                // More coverage near contact points for large radii.
                float r = min(radiusPx, 1.0+max(radiusPx-1.0,0.0)*(radiusPx >= 5.0 ? f*f : f));
                vec2 offset = direction*u_texelSize*r;
                hp = SearchHorizon(uv, offset,p,normal,v,invR2,bias,basePos,hp);
                hn = SearchHorizon(uv,-offset,p,normal,v,invR2,bias,baseNeg,hn);
            }
            float hPos = min(acos(clamp(hp,-1.0,1.0)), n+HALF_PI);
            float hNeg = max(-acos(clamp(hn,-1.0,1.0)), n-HALF_PI);
            float baseline = cosN+n*sinN;
            float integral = ArcIntegral(hPos,n,cosN,sinN)+ArcIntegral(hNeg,n,cosN,sinN);
            // Normalize by the unoccluded slice integral. In particular a
            // tilted, unobstructed plane remains white at every tier.
            visible += projectedLength*clamp(integral,0.0,baseline);
            unoccluded += projectedLength*baseline;
        }
        direction = direction * rotation.x + vec2(-direction.y,direction.x) * rotation.y;
    }
    float ao = unoccluded > 1e-5 ? visible/unoccluded : 1.0;
    ao = mix(1.0,clamp(ao,0.25,1.0),distFade*pixelFade);
    finalColor = vec4(ao,ao,ao,1.0);
}
