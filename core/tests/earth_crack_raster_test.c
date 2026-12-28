// Compare the production scanline union with an exhaustive scalar projection.
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define VC_EARTH_CRACK_FIELD_RES 64
#define VC_EARTH_CRACK_MAX_BAKE_SEGS 512
typedef struct { float x0, z0, x1, z1, w0, w1, t0, t1, plate; } EarthCrackBakeSeg;
static inline float Clamp(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
#include "core/composition/earth/earth_crack_raster.inl"

static unsigned char pack(float value)
{
    return (unsigned char)Clamp(value * 255.0f + 0.5f, 0, 255);
}

static int checkField(const EarthCrackBakeSeg *segments, int count, float pad)
{
    enum { res = VC_EARTH_CRACK_FIELD_RES };
    unsigned char pixels[res*res*4];
    const float cx = -0.625f, cz = 0.75f, halfSpan = 2.0f, maxW = 0.25f;
    EarthCrack_RasterField(segments, count, cx, cz, halfSpan, pad, maxW, pixels);
    for (int y = 0; y < res; ++y) {
        for (int x = 0; x < res; ++x) {
            float px = ((x+0.5f)/res-0.5f)*2*halfSpan;
            float pz = ((y+0.5f)/res-0.5f)*2*halfSpan;
            float best = 1e9f;
            unsigned char expected[4] = {255, 255, 0, 128};
            for (int i = 0; i < count; ++i) {
                const EarthCrackBakeSeg *s = &segments[i];
                float ax = s->x0-cx, az = s->z0-cz;
                float dx = px-ax, dz = pz-az;
                float bx = (s->x1-cx)-ax, bz = (s->z1-cz)-az;
                float l2 = bx*bx + bz*bz;
                float h = l2 > 1e-7f ? Clamp((dx*bx + dz*bz)*(1.0f/l2), 0, 1) : 0;
                dx -= h*bx;
                dz -= h*bz;
                float d2 = dx*dx + dz*dz;
                if (d2 >= pad*pad) continue;
                float d = sqrtf(d2);
                float w = s->w0 + (s->w1-s->w0)*h;
                if (d-w >= best) continue;
                best = d-w;
                expected[0] = pack(d*(1.0f/pad));
                expected[1] = pack(s->t0 + (s->t1-s->t0)*h);
                expected[2] = pack(w/maxW);
                expected[3] = pack(s->plate);
            }
            if (memcmp(pixels + 4*(y*res+x), expected, 4)) {
                fprintf(stderr, "Crack field mismatch at %d,%d count=%d\n", x,y,count);
                return 1;
            }
        }
    }
    return 0;
}

int main(void)
{
    EarthCrackBakeSeg segs[512] = {
        {-4,0, 2,1, 0.15f,0.03f, 0,1, 0.3f},
        {-4,0, 2,1, 0.15f,0.03f, 1,0, 0.9f}, // exact tie, first wins
        {-1,3, -1,-2, 0.02f,0.24f, 1,0, 0.2f},
        {0,0, 0,0, 0.20f,0.05f, 0.5f,1, 0.8f}, // zero length
    };
    for (int n = 0; n <= 4; ++n)
        if (checkField(segs, n, 0.28f)) return 1;
    for (int i = 4; i < 512; ++i) {
        float x = sinf(i*0.8f), z = cosf(i*2.3f);
        segs[i] = (EarthCrackBakeSeg){x,z, x+0.3f,z-0.1f, 0.12f,0.04f, 0,1, i/512.0f};
    }
    if (checkField(segs, 512, 0.68f)) return 1;
    puts("Earth crack field matches reference for empty, tapered, overlapping and full fields");
    return 0;
}
