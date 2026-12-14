"""Exercise every production tree builder and LOD, bark bands and landmark placement without a GPU."""
from pathlib import Path
import subprocess
import tempfile

kit = Path(__file__).resolve().parents[1] / "toolkit"
trees = (kit / "map_props_trees.inl").read_text()
props = (kit / "map_props.c").read_text()
api = (kit / "map_props.h").read_text()


def between(src, start, end):
    a = src.index(start)
    return src[a:src.index(end, a)] + "\n"


stubs = r"""
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define PI 3.14159265358979323846f
#define DEG2RAD (PI/180)
#define CAMERA_ORTHOGRAPHIC 1
#define WHITE ((Color){255,255,255,255})
#define MemAlloc malloc
#define MemRealloc realloc
#define MemFree free
#define TraceLog(...) ((void)0)
#define UploadMesh(...) ((void)0)
#define Clamp(x,a,b) fminf(b,fmaxf(a,x))
typedef struct {float x,y;} Vector2;
typedef struct {float x,y,width,height;} Rectangle;
typedef struct {int id;} Texture2D;
static Texture2D Tree_BarkMaterial(void){return (Texture2D){1};}
typedef struct {float x,y,z;} Vector3;
typedef struct {Vector3 min,max;} BoundingBox;
typedef struct {Vector3 position;float fovy;int projection;} Camera3D;
typedef struct {unsigned char r,g,b,a;} Color;
typedef struct {
    int vertexCount,triangleCount;
    float *vertices,*normals,*texcoords;
    unsigned char *colors;
    unsigned short *indices;
} Mesh;
typedef struct {int meshCount;Mesh mesh;} Model;
static Model LoadModelFromMesh(Mesh m){return (Model){1,m};}
static void UnloadModel(Model model){
    Mesh m=model.mesh;
    free(m.vertices); free(m.normals); free(m.texcoords); free(m.colors); free(m.indices);
}
static Color ColorBrightness(Color c,float f){return (Color){c.r*(1+f),c.g*(1+f),c.b*(1+f),255};}
static Vector3 Vector3Add(Vector3 a,Vector3 b){return (Vector3){a.x+b.x,a.y+b.y,a.z+b.z};}
static Vector3 Vector3Subtract(Vector3 a,Vector3 b){return (Vector3){a.x-b.x,a.y-b.y,a.z-b.z};}
static Vector3 Vector3Scale(Vector3 a,float s){return (Vector3){a.x*s,a.y*s,a.z*s};}
static Vector3 Vector3Min(Vector3 a,Vector3 b){return (Vector3){fminf(a.x,b.x),fminf(a.y,b.y),fminf(a.z,b.z)};}
static Vector3 Vector3Max(Vector3 a,Vector3 b){return (Vector3){fmaxf(a.x,b.x),fmaxf(a.y,b.y),fmaxf(a.z,b.z)};}
static Vector3 Vector3Lerp(Vector3 a,Vector3 b,float s){return Vector3Add(a,Vector3Scale(Vector3Subtract(b,a),s));}
static Vector3 Vector3CrossProduct(Vector3 a,Vector3 b){return (Vector3){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static float Vector3DotProduct(Vector3 a,Vector3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static float Vector3LengthSqr(Vector3 a){return Vector3DotProduct(a,a);}
static float Vector3Length(Vector3 a){return sqrtf(Vector3LengthSqr(a));}
static float Vector3Distance(Vector3 a,Vector3 b){return Vector3Length(Vector3Subtract(a,b));}
static Vector3 Vector3Normalize(Vector3 a){return Vector3Scale(a,1/Vector3Length(a));}
static BoundingBox GetModelBoundingBox(Model m){
    Vector3 *p=(Vector3 *)m.mesh.vertices;
    BoundingBox b={p[0],p[0]};
    for(int i=1;i<m.mesh.vertexCount;++i) {
        b.min=Vector3Min(b.min,p[i]); b.max=Vector3Max(b.max,p[i]);
    }
    return b;
}
"""
production = between(api, "static inline float MapMath_SmoothStep01", "\n}") + "}\n"
production += between(api, "typedef enum\n{\n    MAP_TREE_ANCIENT_PINE", "// Returns the number written")
production += between(api, "typedef enum\n{\n    MAP_LANDMARK_TREE_BANYAN", "// Begin the MAP_SURFACE_TREE")
production += between(props, "static inline unsigned int Nature_NextRandom", "static inline float Nature_Hash01")
production += between(props, "static inline void Nature_FastSinCos", "\n}") + "}\n"
production += between(trees, "typedef struct\n{\n    Vector3 *pos;", "// Bit-exact")
production += between(trees, "#define TREE_ATLAS_W", "static inline void TreeAtlas_BlendPixel")
production += between(trees, "static Rectangle TreeAtlas_LeafRect", "static void TreeAtlas_FillLeafRGB")
production += between(trees, "#define TREE_MAX_TWIG_ANCHORS", "static Texture2D Tree_BarkMaterial")
production += between(trees, "static float Tree_UnitHash", "void MapProp_DrawLandmarkTree(")

checks = r"""
static float slope(float x,float z,void *ctx){
    ++*(int *)ctx;
    return 0.07f*x - 0.04f*z;
}

static int validate(Mesh m, BoundingBox box) {
    assert(m.indices && m.vertexCount<65535 && m.vertexCount>0);
    for(int i=0;i<m.triangleCount*3;i++) assert(m.indices[i]<m.vertexCount);
    int leaves=0;
    for(int i=0;i<m.vertexCount;i++){
        Vector3 p=((Vector3 *)m.vertices)[i], n=((Vector3 *)m.normals)[i];
        assert(p.x>=box.min.x && p.x<=box.max.x && p.y>=box.min.y && p.y<=box.max.y);
        assert(p.z>=box.min.z && p.z<=box.max.z && fabsf(Vector3Length(n)-1)<0.001f);
        float u=m.texcoords[2*i],v=m.texcoords[2*i+1];
        assert(isfinite(u) && isfinite(v) && m.colors[4*i+3]==255);
        if(u>=0){
            assert(u<=1 && v>=0 && v<=1);
            if(v==1) ++leaves;
        }
    }
    return leaves;
}

static void compareTips(Mesh a, Mesh b) {
    int j=0;
    for(int i=0;i<a.vertexCount;i++) {
        if(a.texcoords[2*i]<0 || a.texcoords[2*i+1]!=1) continue;
        while(j<b.vertexCount && (b.texcoords[2*j]<0 || b.texcoords[2*j+1]!=1)) ++j;
        assert(j<b.vertexCount);
        assert(!memcmp(a.vertices+3*i,b.vertices+3*j,3*sizeof(float)));
        assert(!memcmp(a.colors+4*i,b.colors+4*j,4));
        ++j;
    }
}

static void checkBark(void) {
    MapLandmarkTreeConfig cfg={.seed=831,.barkColor={94,86,72,255}};
    Model reference=MapProp_BakeLandmarkTree((Vector3){0},cfg);
    Mesh a=reference.mesh;
    for(int style=MAP_BARK_FURROWED;style<MAP_BARK_COUNT;++style) {
        cfg.barkStyle=(MapTreeBarkStyle)style;
        MapLandmarkTree t=MapProp_BakeLandmarkTreeLods((Vector3){0},cfg);
        Mesh m=t.detail.mesh;
        assert(m.vertexCount==a.vertexCount && m.triangleCount==a.triangleCount);
        assert(!memcmp(a.vertices,m.vertices,m.vertexCount*3*sizeof(float)));
        assert(!memcmp(a.indices,m.indices,m.triangleCount*3*sizeof(unsigned short)));
        assert(!memcmp(a.colors,m.colors,m.vertexCount*4));
        int wood=0;
        for(int j=0;j<m.vertexCount;j++) {
            float u=m.texcoords[2*j];
            if(u < -2.5f) {
                assert((int)floorf((-u-1.0f)*0.125f)==style);
                ++wood;
            } else assert(u>=0 && u==a.texcoords[2*j]);
        }
        assert(wood>0);
        for(int j=0;j<t.distant.mesh.vertexCount;j++) assert(t.distant.mesh.texcoords[2*j]>=-2.5f);
        MapProp_UnloadLandmarkTree(&t);
    }
    UnloadModel(reference);
    cfg.barkStyle=MAP_BARK_COUNT;
    cfg.style=MAP_LANDMARK_TREE_FRUIT;
    assert(Landmark_BarkStyle(cfg,831)==MAP_BARK_PEELING);
}

static bool sample(float x, float z, Vector3 *p) {
    *p=(Vector3){x,0,z};
    return true;
}

static bool reject(float x, float z, Vector3 *p) {
    (void)x; (void)z; (void)p;
    return false;
}

static void checkForest(void) {
    MapTreePlacement grove[3]={0};
    assert(MapFlora_AppendBambooGrove(grove,1,(Vector2){6,39},5053,sample)==1);
    assert(grove[0].archetype==MAP_TREE_BAMBOO && grove[1].scaleY==0);
    Vector3 first=grove[0].position;
    assert(MapFlora_AppendBambooGrove(grove,3,(Vector2){6,39},5053,reject)==0);
    assert(MapFlora_AppendBambooGrove(grove,0,(Vector2){6,39},5053,sample)==0);
    assert(MapFlora_AppendBambooGrove(grove,3,(Vector2){6,39},5053,sample)==3);
    assert(Vector3Distance(first,grove[0].position)==0);
    for(int a=0;a<MAP_TREE_ARCHETYPE_COUNT;a++) {
        int previous=0;
        int band=Tree_SpeciesBark((MapTreeArchetype)a);
        if(band==MAP_BARK_AUTO) band=MAP_BARK_COUNT;
        for(int lod=0;lod<3;lod++) {
            Mesh m=Tree_BuildArchetypeMesh((MapTreeArchetype)a,lod);
            assert(m.vertexCount>0 && m.triangleCount>0);
            int wood=0,leaves=0,fruit=0;
            assert(m.indices && m.vertexCount<65535);
            for(int i=0;i<m.triangleCount*3;i++) assert(m.indices[i]<m.vertexCount);
            for(int i=0;i<m.vertexCount;i++) {
                float u=m.texcoords[2*i], v=m.texcoords[2*i+1];
                assert(isfinite(u) && isfinite(v));
                if(u>=0) { ++leaves; continue; }
                if(u==-1 && a==MAP_TREE_GUAVA) { ++fruit; continue; }
                assert((int)floorf((-u-1.0f)*0.125f)==band);
                assert(v>=0 && u>=-8*(band+1) && u<=-8*(band+1)+6);
                if((a==MAP_TREE_BANYAN || a==MAP_TREE_GUAVA) && m.vertices[3*i+1]<=0)
                    assert(m.colors[4*i+3]==0);
                ++wood;
            }
            assert(wood>0);
            if(a==MAP_TREE_GUAVA || a==MAP_TREE_BANYAN) {
                assert(!lod || m.triangleCount<previous);
                previous=m.triangleCount;
                assert(leaves>0 && m.indices && (a==MAP_TREE_BANYAN || fruit>0));
                printf("species=%d lod=%d wood=%d leaves=%d triangles=%d\n",a,lod,wood,leaves,m.triangleCount);
            }
            UnloadModel(LoadModelFromMesh(m));
        }
    }
}

int main(void) {
    checkForest();
    checkBark();
    const unsigned seeds[]={831,7251,2119,0,UINT32_MAX};
    for(int i=0;i<5;i++) {
        int calls=0;
        MapLandmarkTreeConfig cfg={.seed=seeds[i],.scale=i==1?0.74f:1,.style=i==2?MAP_LANDMARK_TREE_FRUIT:MAP_LANDMARK_TREE_BANYAN,
                                   .sampleGroundY=slope,.sampleCtx=&calls};
        MapLandmarkTree t=MapProp_BakeLandmarkTreeLods((Vector3){0},cfg);
        assert(i==2 ? calls==0 : calls>0);
        Mesh a=t.detail.mesh,b=t.distant.mesh;
        const int leaves=validate(a,t.bounds);
        assert(leaves>2000 && leaves==validate(b,t.bounds));
        compareTips(a,b);
        assert(b.triangleCount*2<a.triangleCount);
        Camera3D cam={.position={0,4,90},.fovy=45};
        MapProp_PrepareLandmarkTree(&t,cam); assert(t.useDistant);
        cam.fovy=12; MapProp_PrepareLandmarkTree(&t,cam); assert(!t.useDistant);
        cam.projection=CAMERA_ORTHOGRAPHIC;
        cam.fovy=120*t.leafLength; MapProp_PrepareLandmarkTree(&t,cam); assert(!t.useDistant);
        cam.fovy=135*t.leafLength; MapProp_PrepareLandmarkTree(&t,cam); assert(t.useDistant);
        cam.fovy=120*t.leafLength; MapProp_PrepareLandmarkTree(&t,cam); assert(t.useDistant);
        printf("seed=%u leaves=%d triangles=%d/%d\n",cfg.seed,leaves,a.triangleCount,b.triangleCount);
        MapProp_UnloadLandmarkTree(&t); MapProp_UnloadLandmarkTree(&t);
    }
}
"""

with tempfile.TemporaryDirectory() as scratch:
    path = Path(scratch)
    (path / "trees.c").write_text(stubs + production + checks)
    subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", str(path / "trees.c"),
                    "-lm", "-o", str(path / "test")], check=True)
    subprocess.run([str(path / "test")], check=True)
