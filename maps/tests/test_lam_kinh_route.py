"""Exercise the production road and river meshes and walkable spans without a GPU."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
KIT = ROOT / "maps/toolkit"
WORLD = ROOT / "maps/worlds/bai_dau"


def section(source, start, end):
    a = source.index(start)
    return source[a:source.index(end, a)]


STUBS = r"""
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdint.h>
#include <assert.h>
#define PI 3.14159265358979323846f
#define DEG2RAD (PI/180.0f)
typedef struct { float x,y; } Vector2;
typedef struct { float x,y,z; } Vector3;
typedef struct { Vector2 a,b; float halfWidth; } MapSurfacePathSegment;
typedef MapSurfacePathSegment Path;
typedef struct { unsigned char r,g,b,a; } Color;
typedef struct { unsigned int id; } Texture2D;
typedef struct {
    int vertexCount,triangleCount;
    float *vertices,*texcoords;
    unsigned char *colors;
    unsigned short *indices;
} Mesh;
typedef struct { Mesh mesh; int materialCount; int *materials; } Model;
#define MemAlloc malloc
#define MemFree free
#define UploadMesh(m,d) ((void)0)
#define SetMaterialTexture(m,i,t) ((void)0)
#define LoadModelFromMesh(m) ((Model){.mesh=(m)})
#define ColorBrightness(c,b) (c)
static float Clamp(float v,float a,float b){return fmaxf(a,fminf(b,v));}
static Vector2 Vector2Add(Vector2 a,Vector2 b){return (Vector2){a.x+b.x,a.y+b.y};}
static Vector2 Vector2Subtract(Vector2 a,Vector2 b){return (Vector2){a.x-b.x,a.y-b.y};}
static Vector2 Vector2Scale(Vector2 a,float t){return (Vector2){a.x*t,a.y*t};}
static float Vector2Length(Vector2 a){return hypotf(a.x,a.y);}
static float Vector2Distance(Vector2 a,Vector2 b){return Vector2Length(Vector2Subtract(a,b));}
static float Vector2DotProduct(Vector2 a,Vector2 b){return a.x*b.x+a.y*b.y;}
static Vector2 Vector2Normalize(Vector2 a){return Vector2Scale(a,1/Vector2Length(a));}
static Vector2 Vector2Lerp(Vector2 a,Vector2 b,float t){return Vector2Add(a,Vector2Scale(Vector2Subtract(b,a),t));}
static Color ColorLerp(Color a,Color b,float t){return t<0.5f?a:b;}
static float bed(float x,float z,void *ctx){return 9.1f;}
static void release(Mesh m){free(m.vertices);free(m.texcoords);free(m.colors);free(m.indices);}
"""

MAIN = r"""
int main(void) {
    Vector3 p, n;
    // Walk the full covered span, sampling each joint as well as both banks.
    for (int i=0; i<=260; ++i) {
        float z=212.0f + i*0.1f;
        assert(LamKinhCitadel_SampleBridge(2970,z,&p,&n));
        assert(p.y>=12.49f && p.y<=14.36f && n.y>0.96f);
        if (i==130) assert(fabsf(p.y-14.35f)<0.001f);
        if (i==0 || i==260) assert(fabsf(p.y-12.5f)<0.001f);
    }
    assert(!LamKinhCitadel_SampleBridge(2967,225,NULL,NULL));
    assert(!LamKinhCitadel_SampleBridge(2970,238.1f,NULL,NULL));
    assert(LamKinhCitadel_SampleBridge(2835,250,&p,&n) && fabsf(p.y-16.37f)<0.001f);
    assert(!LamKinhCitadel_SampleBridge(2837,248,NULL,NULL));
    MapBridge rotated=MapBridge_Arched((Vector3){0},90,12,2,1,2);
    assert(MapBridge_Sample(&rotated,5,0,&p,&n) && n.x>0 && n.y>0);
    assert(!MapBridge_Sample(&rotated,0,2,NULL,NULL));
    MapBridge slope=MapBridge_Foot((Vector3){1,2,3},(Vector3){4,3,7},2,0.4f);
    assert(MapBridge_Sample(&slope,2.5f,5,&p,&n) && fabsf(p.y-3.02f)<0.001f);
    const int count=sizeof(kApproach)/sizeof(kApproach[0]);
    Mesh road=MapProp_CreateRoadRibbon(kApproach,count,bed,NULL,2.45f,0.075f,
                                      (Color){0},(Color){0},8,(Texture2D){0}).mesh;
    assert(road.triangleCount>0 && road.vertexCount/7-road.triangleCount/12==3);
    for(int i=0;i<road.triangleCount*3;++i) {
        assert(road.indices[i]<road.vertexCount);
        const float *v=&road.vertices[3*road.indices[i]];
        assert(fabsf(v[0]-2970)>5 || fabsf(v[2]-225)>=12.99f);
        const int j=(i/3)*3+(i+1)%3;
        const float *w=&road.vertices[3*road.indices[j]];
        assert(hypotf(v[0]-w[0],v[2]-w[2])<7);
    }
    release(road);
    const Vector2 river[]={{2950,225},{2970,224},{2990,225}};
    Mesh water=MapProp_CreateRiverRibbon(river,3,14.5f,11.4f,15,(Color){0},(Color){0},1.8f,bed,NULL).mesh;
    assert(water.triangleCount==56);
    for (int i=0;i<3*water.triangleCount;i+=3) {
        const float *a=&water.vertices[3*water.indices[i]];
        const float *b=&water.vertices[3*water.indices[i+1]];
        const float *c=&water.vertices[3*water.indices[i+2]];
        assert((b[2]-a[2])*(c[0]-a[0])-(b[0]-a[0])*(c[2]-a[2])>0);
        assert(fabsf(water.texcoords[2*water.indices[i]]-2.3f)<0.001f);
    }
    release(water);
}
"""


def test_lam_kinh_route():
    surface = (KIT / "map_props_surface.inl").read_text()
    village = (WORLD / "bai_dau.c").read_text()
    citadel = (WORLD / "lam_kinh_citadel.inl").read_text()
    source = "\n".join([
        STUBS, (KIT / "map_bridge.h").read_text().replace('#include "raylib.h"', ''),
        section(surface, "static float MapSurface_Smooth", "static float MapSurface_PointSegmentDist"),
        section(surface, "static Vector2 MapSurface_PathNormal", "Model MapProp_CreateBankRiver"),
        section(village, "static const Path kApproach", "static const Vector3 kPondStart"),
        section(citadel, "#define LAM_KINH_RIVER_Y", "static VillageScene s_lamKinhScene"),
        MAIN,
    ])
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "route"
        subprocess.run(["cc", "-std=c99", "-x", "c", "-", "-lm", "-o", str(exe)],
                       input=source, text=True, check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    test_lam_kinh_route()
    print("Lam Kinh bridge profiles, road breaks and river winding passed")
