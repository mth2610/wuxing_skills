"""Run the production placement loops without allocating any GPU resources."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
world = ROOT / "maps/worlds/bai_dau"
village = (world / "bai_dau.c").read_text()
flora = (world / "bai_dau_flora.inl").read_text()


def function(source, signature):
    start = source.index(signature)
    if source.find(";", start) < source.find("{", start):
        start = source.index(signature, source.index(";", start) + 1)
    return source[start:source.index("\n}", start) + 2] + "\n"


header = r"""
#include <assert.h>
#include <stdbool.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { float x,y; } Vector2;
typedef struct { float x,y,z; } Vector3;
typedef struct { Vector2 a,b; float halfWidth; } Path;
typedef struct {
    float x,z,width,depth,wallHeight,doorX,doorWidth,windowX,windowWidth,groundY;
    bool tiled;
} Hall;
typedef struct { Vector3 position; float radius,height,rotationDeg,phase; } MapMeadowPlacement;
static float Lerp(float a,float b,float t) { return a + (b-a)*t; }
static float Clamp(float a,float lo,float hi) { return fmaxf(lo,fminf(a,hi)); }
static Vector2 Vector2Subtract(Vector2 a,Vector2 b) { return (Vector2){a.x-b.x,a.y-b.y}; }
static Vector2 Vector2Add(Vector2 a,Vector2 b) { return (Vector2){a.x+b.x,a.y+b.y}; }
static Vector2 Vector2Scale(Vector2 v,float t) { return (Vector2){v.x*t,v.y*t}; }
static float Vector2DotProduct(Vector2 a,Vector2 b) { return a.x*b.x+a.y*b.y; }
static float Vector2LengthSqr(Vector2 v) { return Vector2DotProduct(v,v); }
static float Vector2Distance(Vector2 a,Vector2 b) { return hypotf(a.x-b.x,a.y-b.y); }
static Vector3 Grounded(float x,float z) { return (Vector3){x,x-z,z}; }
"""
production = next(line for line in village.splitlines() if line.startswith("#define YARD_Y ")) + "\n"
production += village[village.index("static const Hall kHome"):village.index("static const Path kApproach")]
production += function(village, "static float PointSegmentDistance(")
production += function(village, "static float UnitHash(")
production += function(village, "static const Vector2 kBroadleafPosition").rstrip() + ";\n"
production += flora[:flora.index("static const Vector3 kVillageRocks")]
for signature in ("static float Smooth(", "static float RiverBank(", "static float StreamZ(",
                  "static float VillageStreamMask("):
    production += function(village, signature)
toolkit = (ROOT / "maps/toolkit/map_props_flora.inl").read_text()
for signature in ("float MapFlora_MeadowPatch(", "float MapFlora_MeadowCover("):
    production += function(toolkit, signature)
for signature in ("static bool InYard(", "static float VillageRoadClearance(",
                  "static MapMeadowPlacement VillageTuft(", "static float VillageRectDistance(",
                  "static bool VillageInDripRing(", "static bool VillageFoliageClear(",
                  "static float VillageMoisture(", "static float VillageGrassDensity(",
                  "static float VillageGrassCover(", "static float VillageUnderstoreyCover("):
    production += function(flora, signature)
production += flora[flora.index("enum { RICE_ROWS"):flora.index("static void CreateRice(")]
checks = r"""
int main(void) {
    int infill = 0;
    for (int ix = -188; ix <= 143; ix++) {
        for (int iz = -186; iz <= 200; iz++) {
            const float x = ix * 0.5f, z = iz * 0.5f;
            const float cover = VillageGrassCover(x,z,NULL);
            const float extra = VillageUnderstoreyCover(x,z,NULL);
            assert(extra >= 0.0f && extra <= 1.0f);
            if (cover <= 0.0f || cover >= 1.0f) assert(extra == 0.0f);
            if (extra > 0.0f) {
                assert(x >= RiverBank(z) && VillageRoadClearance(x,z) >= 0.30f);
                assert(!InYard(x,z,73.5f,16.0f,7.5f,153.0f));
                assert(VillageStreamMask(x,z) < 0.95f);
                infill++;
            }
        }
    }
    assert(infill > 0);
    static MapMeadowPlacement a[RICE_FIELDS*RICE_ROWS*RICE_COLUMNS];
    static MapMeadowPlacement b[RICE_FIELDS*RICE_ROWS*RICE_COLUMNS];
    const int n = PlaceRice(a);
    assert(n == 10279 && PlaceRice(b) == n);
    assert(memcmp(a, b, sizeof(a)) == 0);
    int i = 0;
    float minMargin = 100.0f, minSpacing = 100.0f;
    for (int f = 0; f < RICE_FIELDS; ++f) {
        float previous[RICE_COLUMNS] = {0};
        for (int r = 0; r < RICE_ROWS; ++r) {
            for (int c = 0; c < RICE_COLUMNS; ++c) {
                const uint32_t seed = f*769 + r*RICE_COLUMNS + c + 85104;
                if (UnitHash(seed) < 0.04f) continue;
                const float x = 77.1f + 0.575f*c + 0.12f*UnitHash(seed + 315u);
                if (fabsf(x - 96.2f) < 1.05f || x < 77.0f || x > 115.3f) continue;
                assert(i < n);
                const Vector3 p = a[i++].position;
                assert(p.x == x && fabsf(p.x - 96.2f) >= 1.05f);
                assert(p.z > RiceFieldStart(f) && p.z < RiceFieldStart(f+1));
                assert(p.y == p.x - p.z);
                minMargin = fminf(minMargin, VillageRoadClearance(p.x,p.z));
                if (previous[c] != 0) minSpacing = fminf(minSpacing, p.z - previous[c]);
                previous[c] = p.z;
            }
        }
    }
    // The 28-row parcels compress beside the road. Pin both measured
    // minima for this layout to within a millimetre.
    assert(i == n && fabsf(minMargin - 0.561f) < 0.001f);
    assert(fabsf(minSpacing - 0.401f) < 0.001f);
    const Hall halls[] = {kHome,kWorkshop};
    for (int h = 0; h < 2; ++h) {
        const Hall hall = halls[h];
        for (float x = -hall.width/2; x <= hall.width/2; x += 0.125f)
            for (float z = -hall.depth/2; z <= hall.depth/2; z += 0.125f)
                assert(!VillageInDripRing(hall.x+x,hall.z+z));
        assert(!VillageInDripRing(hall.doorX,hall.z + hall.depth/2 + 0.8f));
        assert(VillageInDripRing(hall.x,hall.z - hall.depth/2 - 1.0f));
    }
    assert(!VillageInDripRing(14.6f,39.0f));
    assert(!VillageInDripRing(17.0f,-19.5f));
    printf("Bai Dau: %d rice roots, %.3f m road clearance, clear floors and doors\n",n,minMargin);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / "test.c").write_text(header + production + checks)
    subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", str(path / "test.c"),
                    "-lm", "-o", str(path / "test")], check=True)
    subprocess.run([str(path / "test")], check=True)
