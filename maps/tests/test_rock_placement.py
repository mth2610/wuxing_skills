"""Exercise the production rock meshes, terrain contact and stacked supports without a GPU."""
from pathlib import Path
import subprocess
import tempfile

KIT = Path(__file__).resolve().parents[1] / "toolkit"
ROCKS = (KIT / "map_props_rocks.inl").read_text()
HEADER = (KIT / "map_props.h").read_text()


def section(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i)]


STUBS = r"""
#include <assert.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#define RL_MALLOC malloc
#define RL_CALLOC calloc
#define RL_FREE free
#define MemAlloc malloc
#define MemRealloc realloc
#define MemFree free
#define PI 3.14159265358979f
#define DEG2RAD (PI / 180.0f)
#define RAD2DEG (180.0f / PI)
typedef struct {float x,y;} Vector2;
typedef struct {float x,y,z;} Vector3;
typedef struct {float x,y,z,w;} Quaternion;
typedef Quaternion Matrix, Vector4;
typedef struct {
    int vertexCount,triangleCount,vaoId;
    float *vertices,*texcoords,*normals,*texcoords2,*tangents;
    unsigned short *indices;
    unsigned char *colors;
    void *vboId,*animVertices,*animNormals,*boneWeights;
} Mesh;
typedef struct { int meshCount; Mesh *meshes; } Model;
typedef struct { bool ready; } MapGroundSurface;
static void UploadMesh(Mesh *mesh, bool dynamic) { assert(mesh && !dynamic); }
static Vector3 Vector3Subtract(Vector3 a,Vector3 b){return (Vector3){a.x-b.x,a.y-b.y,a.z-b.z};}
static Quaternion QuaternionFromAxisAngle(Vector3 a,float t){
    float s=sinf(t/2);
    return (Quaternion){a.x*s,a.y*s,a.z*s,cosf(t/2)};
}
static Quaternion QuaternionMultiply(Quaternion a,Quaternion b){
    return (Quaternion){a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,a.w*b.y+a.y*b.w+a.z*b.x-a.x*b.z,
                        a.w*b.z+a.z*b.w+a.x*b.y-a.y*b.x,a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
}
static void QuaternionToAxisAngle(Quaternion q,Vector3 *axis,float *angle){
    float s=sqrtf(q.x*q.x+q.y*q.y+q.z*q.z);
    *axis=(Vector3){q.x/s,q.y/s,q.z/s}; *angle=2*atan2f(s,q.w);
}
#define MatrixRotate QuaternionFromAxisAngle
static Matrix MatrixRotateY(float a){return MatrixRotate(((Vector3){0,1,0}),a);}
static Vector3 Vector3Transform(Vector3 p,Matrix q){
    Quaternion v=QuaternionMultiply(q,(Quaternion){p.x,p.y,p.z,0});
    v=QuaternionMultiply(v,(Quaternion){-q.x,-q.y,-q.z,q.w});
    return (Vector3){v.x,v.y,v.z};
}
static void Nature_FastSinCos(float t,float *s,float *c){*s=sinf(t);*c=cosf(t);}
static void RockSupp_Reset(void){}
static bool MapProp_SampleGroundSurface(const MapGroundSurface *g,Vector3 c,float x,float z,Vector3 *p,Vector3 *n){
    *p=(Vector3){x,c.y,z}; return g && g->ready;
}
"""

CASES = r"""
static Mesh meshes[MAP_ROCK_ARCHETYPE_COUNT][4];
static MapRockSystem sys;
static float hillside(float x,float z,void *ctx){return 2.0f + 0.45f*x - 0.18f*z;}
static float edge(float x,float z,void *ctx){return x < -0.4f ? -80 : z > 0.4f ? NAN : 2;}
static float missing(float x,float z,void *ctx){return NAN;}

static void checkMeshes(void) {
    for(int a=0;a<MAP_ROCK_ARCHETYPE_COUNT;a++) for(int v=0;v<4;v++){
        Mesh *m=&meshes[a][v];
        *m=Nature_BuildProceduralRockMeshVariantLod(a,v,0,false);
        Mesh far=Nature_BuildProceduralRockMeshVariantLod(a,v,2,false);
        MapRockSet *set=v ? &sys.variants[a][v-1] : &sys.models[a];
        set->model=(Model){1,m}; set->ready=true; set->boundsRadius=3;
        assert(far.triangleCount==320);
        assert(m->triangleCount==((a==MAP_ROCK_RIVER_STONE || a==MAP_ROCK_SCREE)?320:1280));
        for(int j=0;j<m->vertexCount;j++){
            const float *n=m->normals+3*j, *p=m->vertices+3*j;
            assert(fabsf(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]-1)<1e-4f);
            set->localMinY=fminf(set->localMinY,p[1]); set->localMaxY=fmaxf(set->localMaxY,p[1]);
            set->localRadiusXZ=fmaxf(set->localRadiusXZ,hypotf(p[0],p[2]));
        }
        for(int lod=0;lod<2;lod++){
            const Mesh *mesh=lod ? &far : m;
            for(int i=0;i<mesh->triangleCount*3;i+=3){
                const float *p[3];
                for(int j=0;j<3;j++){
                    int k=mesh->indices ? mesh->indices[i+j] : i+j;
                    assert(k<mesh->vertexCount); p[j]=mesh->vertices+3*k;
                }
                const float *x=p[0], *y=p[1], *z=p[2];
                float volume=x[0]*(y[1]*z[2]-y[2]*z[1])+x[1]*(y[2]*z[0]-y[0]*z[2])+x[2]*(y[0]*z[1]-y[1]*z[0]);
                assert(isfinite(volume) && volume>1e-7f);
            }
        }
        for(int j=0;j<far.vertexCount;j++){
            int k=0;
            while(k<m->vertexCount && memcmp(far.vertices+j*3,m->vertices+k*3,3*sizeof(float))) k++;
            assert(k<m->vertexCount);
        }
        free(far.vertices);free(far.normals);free(far.indices);
    }
}

static void checkSurface(void){
    for(int a=0;a<MAP_ROCK_ARCHETYPE_COUNT;a++) {
        sys.count=0;
        for(int v=0;v<4;v++){
            assert(MapProp_AddGroundedRock(&sys,(Vector3){0,90,0},1.3f,0.92f,77*v,a,hillside,NULL));
            MapRockItem *p=&sys.items[v];
            float lo,hi;
            assert(Rock_Section(&sys,v,0,0,&lo,&hi));
            assert(p->position.y+lo<2 && p->position.y+hi>2);
            MapRockPose pose=sys.poses[v];
            Vector3 up=Vector3Transform((Vector3){0,1,0},MatrixRotate(pose.axis,pose.degrees*DEG2RAD));
            assert(up.x<0 && up.z>0 && up.y>0.86f);
            assert(pose.minY<=lo+1e-4f && pose.maxY>=hi-1e-4f);
        }
    }
    sys.count=0;
    assert(MapProp_AddGroundedRock(&sys,(Vector3){0},1,1,0,MAP_ROCK_GRANITE,edge,NULL));
    assert(sys.items[0].position.y>1.4f && sys.poses[0].axis.y==1);
    assert(MapProp_AddGroundedRock(&sys,(Vector3){0,9,0},1,1,0,MAP_ROCK_SLATE,missing,NULL));
    assert(sys.items[1].position.y==9);
    sys.count=0;
    assert(MapProp_AddGroundedRock(&sys,(Vector3){0},1,.45f,87,MAP_ROCK_RIVER_STONE,hillside,NULL));
    float lo,hi;
    assert(Rock_Section(&sys,0,0,0,&lo,&hi));
    Vector3 agent={0,sys.items[0].position.y+hi+.01f,0};
    float floor=0;
    MapProp_ResolveRockSystemCollision(&sys,&agent,.2f,.3f,&floor);
    assert(fabsf(floor-agent.y+.01f)<.015f);
}

static bool clearPath(float x,float z,float r,void *ctx){return x-r>=-1.1f;}
static void checkClusters(void){
    MapRockItem anchor={{0},1,.7f,15,MAP_ROCK_GRANITE}, first[5];
    sys.count=0;
    assert(MapProp_AddGroundedRockCluster(&sys,anchor,5,2,35,missing,NULL,NULL)==0);
    for(int pass=0;pass<2;pass++){
        sys.count=0;
        int n=MapProp_AddGroundedRockCluster(&sys,anchor,5,2,35,hillside,clearPath,NULL);
        assert(n==5 && sys.count==n);
        for(int i=0;i<n;i++){
            MapRockItem p=sys.items[i];
            float x=p.position.x,z=p.position.z;
            assert(clearPath(x,z,p.radiusScale,NULL) && x*x+z*z<=4);
            assert(fabsf(p.position.y-hillside(x,z,NULL))<p.heightScale);
            for(int j=0;j<i;j++){
                MapRockItem q=sys.items[j];
                assert(hypotf(x-q.position.x,z-q.position.z)>=.739f*(p.radiusScale+q.radiusScale));
            }
            if(pass==0) first[i]=p;
            else assert(first[i].position.x==x && first[i].position.z==z &&
                        first[i].position.y==p.position.y && first[i].rotationDeg==p.rotationDeg);
        }
    }
    anchor.position.x=-3;
    assert(!MapProp_AddGroundedRockCluster(&sys,anchor,5,2,35,hillside,clearPath,NULL));
    assert(MapProp_AddGroundedRockCluster(&sys,anchor,5,2,35,hillside,NULL,NULL)==3);
    assert(sys.count==sys.capacity);
}
static void checkGroups(float sx,float sy){
    MapGroundSurface ground={true};
    Vector3 center={0,7.34f*sy,0};
    MapRockItem arch[]={
        {{161.95f,7.34f,114.21f},1.8f,3.6f,20,MAP_ROCK_SLATE},
        {{167.95f,7.34f,116.41f},1.8f,3.6f,200,MAP_ROCK_SLATE},
        {{163.75f,10.44f,114.91f},2.3f,1.1f,18,MAP_ROCK_GRANITE},
        {{166.15f,10.44f,115.71f},2.3f,1.1f,198,MAP_ROCK_GRANITE}};
    MapRockScaleConfig cfg={sx,sy,.35f,.25f,MAP_ROCK_SEATING_ARCH_LINTELS,2,3};
    sys.count=0;
    MapProp_PopulateScaledRockItems(&sys,&ground,center,arch,4,cfg);
    assert(sys.count==4);
    float lo,hi,bottom,top;
    for(int j=0;j<2;j++){
        MapRockItem *pier=&sys.items[j], *beam=pier+2;
        float x=Rock_Mix(pier->position.x,beam->position.x,.2f);
        float z=Rock_Mix(pier->position.z,beam->position.z,.2f);
        assert(Rock_Section(&sys,j,x,z,&lo,&hi) && Rock_Section(&sys,j+2,x,z,&bottom,&top));
        assert(pier->position.y+hi>beam->position.y+bottom);
        assert(Rock_Section(&sys,j+2,164.95f*sx,115.31f*sx,&lo,&hi));
        assert(beam->position.y+lo-center.y>=2);
    }
    MapRockItem tor[]={
        {{56,2.61f,186},5.6f,4.32f,211.3f,MAP_ROCK_GRANITE},
        {{53.73f,4.08f,185.38f},3.80f,4.05f,269.3f,MAP_ROCK_GRANITE},
        {{58.13f,4,185.96f},2.30f,3.61f,353.3f,MAP_ROCK_CRAG}};
    sys.count=0;
    cfg.seatingMode=MAP_ROCK_SEATING_STACKED_TORS;
    MapProp_PopulateScaledRockItems(&sys,&ground,center,tor,3,cfg);
    for(int j=1;j<=2;j++){
        Vector3 p=sys.items[j].position;
        assert(Rock_Section(&sys,0,p.x,p.z,&lo,&hi) && Rock_Section(&sys,j,p.x,p.z,&bottom,&top));
        assert(p.y+bottom<sys.items[0].position.y+hi && p.y+top>sys.items[0].position.y+hi);
    }
}
int main(void){
    sys=MapProp_CreateRockSystem(NULL,NULL,NULL,8);
    checkMeshes(); checkSurface(); checkClusters(); checkGroups(1,1); checkGroups(4,2.2f);
    puts("PASS: 40 variants, LOD nesting, orientation, slope seating, collision, rims, clusters, arch and tor contacts");
}
"""


def test_rocks():
    source = "\n".join((
        STUBS,
        section(HEADER, "// --- Rock props", "MapRockSet MapProp_CreateRocks"),
        section(HEADER, "// --- Unified Rock & Crag", "MapRockSystem MapProp_CreateRockSystem"),
        section(HEADER, "// Rock shelter broadphase", "// Signed shore sampler"),
        section((KIT / "map_props.c").read_text(), "static inline unsigned int Nature_HashU32",
                "// Simultaneous sine/cosine"),
        section((KIT / "map_props_mesh_index.inl").read_text(), "bool MapProp_IndexStaticMesh", "static bool Nature_IndexBladeMesh"),
        section(ROCKS, "#include <float.h>", "static MapRockSet Rock_CreateTypedSetVariantLod"),
        "static void Rock_EnsureArchetypeLoaded(MapRockSystem *sys,MapRockArchetype a){}",
        section(ROCKS, "typedef struct MapRockPose", "static void Rock_DrawItem"),
        section(ROCKS, "MapRockSystem MapProp_CreateRockSystem", "int MapProp_AddRockCluster"),
        section(ROCKS, "static inline int Rock_HashVariant", "// Visible rock batching"),
        section(ROCKS, "// Geometry and terrain queries", "void MapProp_AddCragPlacements"),
        section(ROCKS, "static inline Vector2 Rock_ClosestPoint", "void MapProp_UnloadRockSystem"),
        section(ROCKS, "void MapProp_ResolveRockSystemCollision", "// Generalized rock-shelter"),
        ROCKS[ROCKS.index("// Intersect a vertical line"):],
        CASES))
    with tempfile.TemporaryDirectory(prefix="rock-contact-") as tmp:
        path = Path(tmp) / "rock.c"
        path.write_text(source)
        subprocess.run(["cc", "-std=c99", "-O2", str(path), "-lm", "-o", str(path.with_suffix(""))], check=True)
        subprocess.run([str(path.with_suffix(""))], check=True)


if __name__ == "__main__":
    test_rocks()
