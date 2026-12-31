"""Run production debris placement, geometry and wake logic without a GPU."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
TOOLKIT = ROOT / "maps/toolkit"
header = (TOOLKIT / "map_props.h").read_text()
source = (TOOLKIT / "map_props_debris.inl").read_text()
types = header[header.index("// --- Debris System"):header.index("MapDebrisSystem MapProp_CreateDebrisSystemEx")]
placement = source[source.index("static float Debris_Random"):source.index("MapDebrisSystem MapProp_CreateDebrisSystem(")]
creation = source[source.index("MapDebrisSystem MapProp_CreateDebrisSystemEx"):source.index("    Shader shader = Nature_GetShader")]
wake = source[source.index("static void Debris_Wake"):source.index("#endif",source.index("static void Debris_Wake"))]

gather = source[source.index("enum { DEBRIS_BATCH_SIZE"):source.index("static void Debris_DrawVisible")]
assert "ivec4 u_debrisIds[64]" in (TOOLKIT / "shaders/debris_instanced.vs").read_text()

stubs = r"""
#include "raylib.h"
#include <assert.h>
#include <stdbool.h>
#include <math.h>
#include <stdint.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#define PI 3.14159265359f
#define DEG2RAD (PI/180.f)
#define MemAlloc malloc
#define MemFree free
#define MAP_SKIP_DEBRIS 4
typedef int MapPropViewFrustum;
static bool MapProp_FrustumCullsSphere(const MapPropViewFrustum *f, Vector3 p, float radius) {
    return f && p.x < -radius;
}
typedef int Model;
typedef int MapGroundSurface;
typedef struct { int vertexCount, written, vertices; Vector3 p[600],normal[600]; } Mesh;
static int skip, uploads;
static int MapProp_GetSkipMask(void) { return skip; }
static void UpdateTexture(Texture2D tex, float *data) { assert(data && tex.id); uploads++; }
static bool MapDem_GetWaterInfo(const void *dem,const void *g,float x,float z,float *h,float *d) {
    return x > 10;
}
static bool MapProp_SampleGroundSurface(const void *g,Vector3 center,float x,float z,Vector3 *p,Vector3 *n) {
    *p=(Vector3){x,0.5f*x-0.25f*z,z};
    if(n) *n=(Vector3){0,1,0};
    return x>=0;
}
static float Clamp(float x,float a,float b) { return fminf(b,fmaxf(a,x)); }
static Color ColorLerp(Color a,Color b,float k) { return k<0.5f?a:b; }
static Vector3 Vector3Scale(Vector3 a,float s) { return (Vector3){s*a.x,s*a.y,s*a.z}; }
static Vector3 Vector3Negate(Vector3 a) { return Vector3Scale(a,-1); }
static Vector3 Vector3Add(Vector3 a,Vector3 b) { return (Vector3){a.x+b.x,a.y+b.y,a.z+b.z}; }
static Vector3 Vector3Subtract(Vector3 a,Vector3 b) { return Vector3Add(a,Vector3Negate(b)); }
static Vector3 Vector3Lerp(Vector3 a,Vector3 b,float k) { return Vector3Add(a,Vector3Scale(Vector3Subtract(b,a),k)); }
static float Vector3DotProduct(Vector3 a,Vector3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
static Vector3 Vector3CrossProduct(Vector3 a,Vector3 b) { return (Vector3){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
static Vector3 Vector3Normalize(Vector3 a) { return Vector3Scale(a,1/sqrtf(Vector3DotProduct(a,a))); }
static Mesh Nature_AllocMesh(int count) { return (Mesh){.vertexCount=count,.vertices=1}; }
static void Nature_SetVertex(Mesh *m,int i,Vector3 p,Vector3 n,float type,float wind,Color c) {
    assert(i>=0 && i<m->vertexCount && i<600 && wind==0);
    m->p[i]=p; m->normal[i]=n; m->written++;
}
static void Nature_SetUv2(Mesh *m,int i,float u,float v) { assert(isfinite(u+v)); }
"""

checks = r"""
#include "maps/toolkit/map_debris_mesh.inl"
static bool sampleVillage(float x,float z,Vector3 *p,Vector3 *n) {
    *p=(Vector3){x,0.2f*x+0.1f*z,z};
    *n=(Vector3){-0.2f,1,-0.1f};
    return x>0;
}
static void checkMesh(Mesh m) {
    assert(m.written==m.vertexCount && m.vertexCount%3==0);
    float low=10, high=-10;
    for(int i=0;i<m.vertexCount;i++) {
        assert(Vector3DotProduct(m.p[i],m.p[i])*1.18f*1.18f <= 0.20f*0.20f);
        assert(fabsf(Vector3DotProduct(m.normal[i],m.normal[i])-1)<1e-4f);
        low=fminf(low,m.p[i].y); high=fmaxf(high,m.p[i].y);
        if (i%3==2) {
            Vector3 a=Vector3Subtract(m.p[i-1],m.p[i-2]), b=Vector3Subtract(m.p[i],m.p[i-2]);
            Vector3 n=Vector3CrossProduct(a,b);
            assert(Vector3DotProduct(n,n)>1e-16f);
            assert(Vector3DotProduct(n,Vector3Add(m.normal[i],Vector3Add(m.normal[i-1],m.normal[i-2])))>0);
        }
    }
    assert(low<=0.0011f && high>0.005f);
}
int main(void) {
    MapPropViewFrustum view=1;
    MapDebrisPlacement items[520]={0};
    int cursor=0, ids[DEBRIS_BATCH_SIZE];
    assert(DEBRIS_BATCH_SIZE==256);
    for (int i=0; i<520; ++i) items[i].scale=1;
    items[0].scale=0;
    items[1].position.x=-0.19f;
    items[2].position.x=-0.30f;
    items[3].position.x=22.0f;
    items[4].position.x=22.1f;
    items[5].position.y=81.0f;
    assert(Debris_GatherIds(items,520,&cursor,(Vector3){0},484,&view,0,ids)==256);
    assert(ids[0]==1 && ids[1]==3 && ids[2]==6 && ids[255]==259);
    assert(Debris_GatherIds(items,520,&cursor,(Vector3){0},484,&view,0,ids)==256);
    assert(ids[0]==260 && ids[255]==515);
    assert(Debris_GatherIds(items,520,&cursor,(Vector3){0},484,&view,0,ids)==4);
    assert(ids[0]==516 && ids[3]==519);
    assert(!Debris_GatherIds(items,520,&cursor,(Vector3){0},484,&view,0,ids));
    cursor=0;
    assert(Debris_GatherIds(items,6,&cursor,(Vector3){0},75*75,&view,0.2f,ids)==4);
    cursor=0;
    assert(Debris_GatherIds(items,6,&cursor,(Vector3){0},75*75,NULL,0,ids)==4);
    checkMesh(Debris_BuildLeafMesh());
    checkMesh(Debris_BuildTwigMesh());
    checkMesh(Debris_BuildDomeMesh(MAP_DEBRIS_PEBBLE));
    checkMesh(Debris_BuildDomeMesh(MAP_DEBRIS_MOSS));
    MapGroundSurface g=1;
    MapDebrisConfig cfg={.scaleXZ=4,.ground=&g,.dem=(void*)&g};
    MapDebrisPlacement p[]={
        {{1,99,2},20,1.5f,{242,192,69,255},MAP_DEBRIS_PEBBLE},
        {{1,42,1},40,1,{255,255,255,255},MAP_DEBRIS_LEAF},
        {{3,0,1},12,1,{0},MAP_DEBRIS_TWIG},
        {{-1,0,1},12,1,{0},MAP_DEBRIS_TWIG},
        {{1,0,1},12,NAN,{0},MAP_DEBRIS_PEBBLE},
        {{1,0,1},12,1,{0},99}};
    skip=MAP_SKIP_DEBRIS;
    assert(!MapProp_CreateDebrisSystemEx(p,6,cfg).placementCount);
    skip=0;
    MapDebrisSystem d=MapProp_CreateDebrisSystemEx(p,6,cfg);
    assert(d.placementCount==2 && d.placements[0].color.r!=255);
    MapDebrisPlacement stone=d.placements[1];
    assert(stone.position.x==4 && stone.position.z==8 && stone.position.y==0 && stone.scale==1.5f);
    assert(memcmp(&stone.color,&p[0].color,sizeof(Color))==0);
    Vector3 n=Vector3Normalize((Vector3){-0.5,1,0.25});
    assert(fabsf(d.normalXZ[1].x-n.x)<1e-4f && fabsf(d.normalXZ[1].y-n.z)<1e-4f);
    float record[8]={0,0,0,0,1.5f};
    d.instanceCounts[0]=1; d.instanceCounts[1]=1;
    d.instanceData[1]=record; d.instanceTextures[1].id=1;
    Debris_Wake(&d,(int[]){-1,1,2},3);
    assert(uploads==1 && record[4]==0 && d.placements[0].scale==1 && d.placements[1].scale==0);
    free(d.placements); free(d.normalXZ);
    MapDebrisPlacement bank[32];
    for(int i=0;i<32;i++) {
        bank[i]=p[0];
        bank[i].position.x=0.05f+i;
    }
    cfg=(MapDebrisConfig){.scatterChips=true,.sampleSurface=sampleVillage};
    d=MapProp_CreateDebrisSystemEx(bank,32,cfg);
    assert(d.placementCount>32 && d.placementCount<=128);
    int parents=0;
    for(int i=0;i<d.placementCount;i++) {
        Vector3 v=d.placements[i].position;
        assert(v.x>0 && fabsf(v.y-0.2f*v.x-0.1f*v.z)<1e-5f);
        if(d.placements[i].scale==1.5f) parents++;
        else assert(d.placements[i].scale<0.8f);
    }
    assert(parents==32);
    free(d.placements); free(d.normalXZ);
}
"""

def test_debris():
    program = stubs + types + placement + creation + "    return debris;\n}\n" + wake + gather + checks
    with tempfile.TemporaryDirectory(prefix="debris-test-") as tmp:
        exe = Path(tmp) / "test"
        subprocess.run(["cc", "-std=c99", "-Icore/tests/stubs", "-I.", "-x", "c", "-",
                        "-lm", "-o", exe], input=program, text=True, cwd=ROOT, check=True)
        subprocess.run([exe], cwd=tmp, check=True)

if __name__ == "__main__":
    test_debris()
    print("Debris geometry, placement, material and wake checks passed")
