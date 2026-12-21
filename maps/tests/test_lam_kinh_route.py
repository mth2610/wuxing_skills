"""Exercise the production road and river meshes and walkable spans without a GPU."""
from pathlib import Path
import json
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
#include <string.h>
#include <stdio.h>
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
static float Smooth(float a,float b,float x) {float t=Clamp((x-a)/(b-a),0,1);return t*t*(3-2*t);}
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

COURT_STUBS = r"""
#define RAD2DEG (180.0f/PI)
#define MapZoneData_ApplyHeightStamps(data,x,z,h) (h)
#define MapZoneData_IsFoliageExcluded(data,x,z) false
static float Lerp(float a,float b,float t){return a+(b-a)*t;}
static float Vector3Distance(Vector3 a,Vector3 b){return hypotf(a.x-b.x,a.z-b.z);}
static Vector3 Vector3Lerp(Vector3 a,Vector3 b,float t){
    return (Vector3){Lerp(a.x,b.x,t),Lerp(a.y,b.y,t),Lerp(a.z,b.z,t)};
}
static float LamKinh_ShapeHeight(float,float,float,void*);
static float GetGroundHeightLamKinhMap(float x,float z){return LamKinh_ShapeHeight(x,z,31,NULL);}
static Vector3 Grounded(float x,float z){return (Vector3){x,GetGroundHeightLamKinhMap(x,z),z};}
typedef struct {float x,z,rx,rz;} Wall;
typedef struct {int count; Wall walls[LAM_KINH_MAX_SOLIDS];} Court;
static Court s_lamKinhSolids;
static void MapProp_AddSolidCollider(Court *set,float x,float z,float rx,float rz,float top,bool round){
    assert(set->count < LAM_KINH_MAX_SOLIDS);
    set->walls[set->count++]=(Wall){x,z,rx,rz};
}
static void clearOfWalls(float x,float z){
    for(int j=0;j<s_lamKinhSolids.count;++j){
        Wall w=s_lamKinhSolids.walls[j];
        assert(fabsf(x-w.x)>w.rx+0.35f || fabsf(z-w.z)>w.rz+0.35f);
    }
}
"""

COURT_TEST = r"""
    // All three portals admit a 70 cm diameter player. Quest destinations
    // must stay outside even conservative bounds on the rotated buildings.
    for(int lane=-1;lane<=1;++lane)
        for(int z=179;z<=196;++z) clearOfWalls(2970+4.05f*lane,z);
    for(int z=125;z<180;++z) clearOfWalls(2970,z);
    clearOfWalls(2944,177);
    clearOfWalls(2970,56);
    for(int x=2930;x<=3010;++x) for(int z=120;z<=181;++z)
        assert(fabsf(GetGroundHeightLamKinhMap(x,z)-12.8f)<0.001f);
    Vector3 previous={0};
    for(int i=0;i<9;++i){
        float yaw;
        Vector3 p=ThaiMieuLocation(i,&yaw);
        float c=cosf(yaw*DEG2RAD),s=sinf(yaw*DEG2RAD);
        assert((2970-p.x)*s+(110.5f-p.z)*c>64.4f);
        if(i) assert(Vector3Distance(previous,p)>18);
        previous=p;
        for(int side=-1;side<=1;side+=2) for(int end=-1;end<=1;end+=2){
            float x=p.x+side*6.8f*c+end*5.3f*s;
            float z=p.z-side*6.8f*s+end*5.3f*c;
            assert(fabsf(GetGroundHeightLamKinhMap(x,z)-14.6f)<0.001f);
            assert(LamKinhCitadel_IsFoliageExcluded(x,z,NULL));
            assert(fabsf(x-2970)<72 && z>36);
        }
    }
}
"""

MAIN = r"""
int main(void) {
    checkCourt();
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
    BuildRoadPath();
    const int count=ROAD_TOTAL;
    for (int j=0;j<ROAD_LEGS;++j) {
        assert(Vector2Distance(s_road[j].b,s_road[j+1].a)<0.001f);
        assert(s_road[j].halfWidth>=2.6f);
    }
    int bends=0;
    for(int x=150;x<2760;++x) {
        RoadStation r=RoadAt(x), next=RoadAt(x+1);
        assert(fabsf(next.y-r.y)<0.24f);
        assert(r.y>-7 && r.y<14);
        if(fabsf(next.z-r.z)>.18f) ++bends;
        if(x>=175 && x<=2730) {
            assert(fabsf(RoadGrade(x,r.z,-15)-r.y)<.06f);
            assert(fabsf(RoadGrade(x,r.z+3.6f,15)-r.y)<.06f);
        }
        int patches=0;
        for (size_t i=0; i<sizeof(zones)/sizeof(zones[0]); ++i)
            if (x>=zones[i][0] && x<zones[i][2] && r.z-5>zones[i][1] && r.z+5<zones[i][3]) ++patches;
        assert(patches==1);
        for (size_t i=0; i<sizeof(solids)/sizeof(solids[0]); ++i) {
            const float *c=solids[i];
            float dx=fmaxf(0,fabsf(x-c[0])-c[2]), dz=fmaxf(0,fabsf(r.z-c[1])-c[3]);
            if (hypotf(dx,dz)<r.halfWidth+.5f) {
                fprintf(stderr,"obstructed lane x=%d z=%f solid %f,%f\n",x,r.z,c[0],c[1]);
                return 2;
            }
        }
    }
    assert(bends>800);
    assert(RoadWoodland(1930,120)<RoadWoodland(1610,65));
    Mesh road=MapProp_CreateRoadRibbon(s_road,count,bed,NULL,0.95f,0.065f,
                                      (Color){0},(Color){0},8,(Texture2D){0}).mesh;
    assert(road.triangleCount>0 && road.vertexCount/9-road.triangleCount/16==3);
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
    assets = ROOT/"assets/worlds/lam_kinh"
    zones = [json.loads((assets / e["file"]).read_text()) for e in
             json.loads((assets/"world_manifest.json").read_text())["zones"] if not e["builder"]]
    def table(name, objects, keys):
        rows = [",".join(str(o[k]) for k in keys) for o in objects]
        return "static const float " + name + "[][4]={{" + "},{".join(rows) + "}};"
    source = "\n".join([
        STUBS, (KIT / "map_bridge.h").read_text().replace('#include "raylib.h"', ''),
        section(surface, "static float MapSurface_Smooth", "static float MapSurface_PointSegmentDist"),
        section(surface, "static Vector2 MapSurface_PathNormal", "Model MapProp_CreateBankRiver"),
        section(village, "static const Path kApproach", "static const Vector3 kPondStart"),
        (WORLD/"lam_kinh_road.inl").read_text(),
        table("zones",zones,("minX","minZ","maxX","maxZ")),
        table("solids",[c for z in zones for c in z["colliders"]],("x","z","rx","rz")),
        section(citadel, "#define LAM_KINH_RIVER_Y", "static VillageScene s_lamKinhScene"),
        COURT_STUBS,
        section(citadel, "static float LamKinhRectMask", "static void DrawLamKinhWoodBridge"),
        section(citadel, "static const Vector3 kPalace", "static void DrawLamKinhGallery"),
        section(citadel, "static Vector3 ThaiMieuLocation", "static void DrawLamKinhShrines"),
        section(citadel, "static const struct {", "static void DrawLamKinhInnerWall"),
        section(citadel, "static bool LamKinhCitadel_IsFoliageExcluded", "static bool LamKinhCitadel_LoadZone"),
        "static void checkCourt(void){",
        section(citadel, "s_lamKinhSolids.count = 0;", "MapZoneData_AddColliders("),
        COURT_TEST, MAIN,
    ])
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "route"
        subprocess.run(["cc", "-std=c99", "-x", "c", "-", "-lm", "-o", str(exe)],
                       input=source, text=True, check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    test_lam_kinh_route()
    print("Lam Kinh court, shrine pads, gate clearance, bridges, roads and river winding passed")
