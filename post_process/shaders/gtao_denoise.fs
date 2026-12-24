#version 330

in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;
uniform sampler2D u_depthTex;
uniform vec2 u_texelSize;
uniform float u_contactRadius;

bool ValidDepth(float z) { return z > 0.01 && z < 220.0; }
float SafeAO(float a) { return (a >= 0.0 && a <= 1.0) ? max(a,0.25) : 1.0; }

void main()
{
    vec2 lo = 0.5*u_texelSize, hi = 1.0-lo;
    vec2 uv = clamp((floor(fragTexCoord/u_texelSize)+0.5)*u_texelSize,lo,hi);
    float z = textureLod(u_depthTex,uv,0.0).r;
    if (!ValidDepth(z) || z >= 140.0) { finalColor = vec4(1.0); return; }

    // Reuse the center depth. Compact bilateral kernel: zero influence across
    // large depth discontinuities, no exp(), and no AO read for rejected taps.
    // Separable 1-2-1 spatial weights evaluated together so diagonal taps
    // also reject unrelated surfaces before any AO filtering.
    float sum = SafeAO(textureLod(texture0,uv,0.0).r)*4.0;
    float total = 4.0;
    float tolerance = max(0.10,z*0.025);
    // Do not blur the short-range contact lobe across a neighbouring wall
    // or a railing separated from its background by more than that radius.
    if (u_contactRadius > 0.0)
        tolerance = min(u_contactRadius, max(0.06, z*0.009));
    float invTolerance = 1.0/tolerance;
    const vec2 offsets[8] = vec2[8](vec2(-1,0),vec2(1,0),vec2(0,-1),vec2(0,1),
                                     vec2(-1,-1),vec2(-1,1),vec2(1,-1),vec2(1,1));
    for (int i=0;i<8;++i) {
        vec2 q = uv+offsets[i]*u_texelSize;
        if (any(lessThan(q,lo-0.1*u_texelSize)) || any(greaterThan(q,hi+0.1*u_texelSize))) continue;
        q = clamp(q,lo,hi);
        float d = textureLod(u_depthTex,q,0.0).r;
        if (!ValidDepth(d)) continue;
        float x = abs(d-z)*invTolerance;
        if (x >= 1.0) continue;
        float w = 1.0-x*x;
        w = (i < 4 ? 2.0 : 1.0)*w*w;
        sum += SafeAO(textureLod(texture0,q,0.0).r)*w;
        total += w;
    }
    float ao = clamp(sum/total,0.25,1.0);
    finalColor = vec4(ao,ao,ao,1.0);
}
