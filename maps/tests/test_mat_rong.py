"""Exercise the production cave sections, collision, terrain blend and steps without a GPU."""
from pathlib import Path
import json
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
MAPS = ROOT / "maps"
KIT = MAPS / "toolkit"
STORY = MAPS / "worlds/bai_dau"


def section(src, start, end):
    first = src.index(start)
    return src[first:src.index(end, first)]


STUBS = r"""
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#define PI 3.14159265359f
typedef struct { float x,y; } Vector2;
typedef struct { float x,y,z; } Vector3;
typedef struct { unsigned char r,g,b,a; } Color;
typedef struct { int id; } Texture2D;
enum { VK_TEX_KARST=1, VK_TEX_EARTH };
static float Clamp(float x,float a,float b){return fminf(fmaxf(x,a),b);}
static float Lerp(float a,float b,float t){return a+(b-a)*t;}
static Vector3 Vector3Lerp(Vector3 a,Vector3 b,float t){
    return (Vector3){Lerp(a.x,b.x,t),Lerp(a.y,b.y,t),Lerp(a.z,b.z,t)};
}
static Color ColorLerp(Color a,Color b,float t){return a;}
static Color ColorBrightness(Color a,float f){return a;}
static Color ColorTint(Color a,Color b){return a;}
static Texture2D VillageKit_GetTexture(int id){return (Texture2D){id};}
static bool shadow;
static bool VillageBake_IsShadow(void){return shadow;}
static int quads, stairSurfaces;
static bool stairs;
static float NmrWalkHeight(float x,float z);
static void triangle(Vector3 a,Vector3 b,Vector3 c){
    float x=b.x-a.x,y=b.y-a.y,z=b.z-a.z,u=c.x-a.x,v=c.y-a.y,w=c.z-a.z;
    float area=hypotf(hypotf(y*w-z*v,z*u-x*w),x*v-y*u);
    assert(isfinite(area) && area>1e-7f);
}
static void VillageBake_EmitTri(Texture2D tex,bool blend,Vector3 a,Vector2 u,Color ca,
        Vector3 b,Vector2 v,Color cb,Vector3 c,Vector2 w,Color cc){
    triangle(a,b,c);
}
static void VillageBake_EmitQuad(Texture2D tex,bool blend,Vector3 a,Vector2 u,Color ca,
        Vector3 b,Vector2 v,Color cb,Vector3 c,Vector2 w,Color cc,Vector3 d,Vector2 t,Color cd){
    assert(isfinite(u.x+u.y+v.x+v.y+w.x+w.y+t.x+t.y));
    triangle(a,b,c); triangle(a,c,d); ++quads;
    if(stairs && a.y==b.y && a.y==c.y && a.y==d.y){
        Vector3 mid=Vector3Lerp(a,c,0.5f);
        assert(fabsf(mid.y-NmrWalkHeight(mid.x,mid.z))<.001f);
        ++stairSurfaces;
    }
}
"""

BLEND = r"""
#define Smooth NmrSmooth
static int s_worldStream,s_matRongPatchData,s_baiDauPatchData;
static float PointSegmentDistance(Vector2 p,Vector2 a,Vector2 b){
    float dx=b.x-a.x,dz=b.y-a.y;
    float t=Clamp(((p.x-a.x)*dx+(p.y-a.y)*dz)/(dx*dx+dz*dz),0,1);
    return hypotf(p.x-a.x-dx*t,p.y-a.y-dz*t);
}
static float MapZoneData_ApplyHeightStamps(int *p,float x,float z,float y){return y;}
static float RoadGrade(float x,float z,float y){return y;}
static float TerrainHeight(float x,float z){return 1;}
static float MapProp_SampleRegionHeight(void *r,float x,float z){return 7;}
static float RicePaddyBasinMask(float x,float z){return 0;}
static struct {bool heights;} s_region={true};
"""

CHECK = r"""
static void passage(const MapKarst *c){
    float narrow=100,wide=0,high=0;
    for(int j=0;j<=600;++j){
        float a=c->length*(j/600.f-.5f);
        KarstSection s=KarstAt(c,a);
        narrow=fminf(narrow,2*s.halfWidth); wide=fmaxf(wide,2*s.halfWidth);
        high=fmaxf(high,s.height);
        Vector3 start=MapKarst_Point(c,a,s.center,0),pos=start;
        MapKarst_Resolve(c,&pos,.38f);
        assert(hypotf(pos.x-start.x,pos.z-start.z)<.001f);
        if(j<10 || j>590) continue;
        for(int side=-1;side<=1;side+=2){
            Vector3 wall=MapKarst_WallPoint(c,a,side,1,0);
            pos=wall;
            MapKarst_Resolve(c,&pos,.38f);
            assert(fabsf(hypotf(pos.x-wall.x,pos.z-wall.z)-.38f)<.001f);
            assert(hypotf(pos.x-start.x,pos.z-start.z)<s.halfWidth);
        }
    }
    assert(narrow>1.7f && narrow<2 && wide>4.6f && wide<=5.01f);
    if(c==&kLongQuang) assert(c->length==30 && high>10);
    Color white={255,255,255,255};
    quads=0; MapKarst_Draw(c,white,false); int full=quads;
    quads=0; MapKarst_Draw(c,white,true); assert(quads>0 && quads<full/5);
    shadow=true; quads=0; MapKarst_Draw(c,white,false); shadow=false;
    assert(quads>=4800 && quads<=full);
    printf("%.0f m through passage, %.2f..%.2f m width, %.2f m section height, %d quads\n",
           c->length,narrow,wide,high,full);
}
int main(void){
    passage(&kLongQuang); passage(&kMatRongCave);
    assert(NMR_GRID_N*NMR_GRID_N<=65535);
    for(int r=0;r<NMR_GRID_N;++r){
        assert(fabsf(NmrGridIndex(NmrCoordinate(r))-r)<.001f);
        for(int c=0;c<NMR_GRID_N;++c)
            s_heights[r][c]=NmrBed(NmrCoordinate(c),NmrCoordinate(r));
    }
    s_heightsReady=true;
    stairs=true;
    DrawHangMatRongStairs();
    assert(stairSurfaces==NMR_STEPS);
    stairs=false;
    DrawHangMatRongVault();
    float y=4.235f;
    for(int i=0;i<NMR_STEPS;++i){
        float a=-68+44*(i+.5f)/NMR_STEPS;
        Vector3 p=MapKarst_Point(&kLongQuang,a,NmrTrail(a),0);
        float tread=NmrWalkHeight(p.x,p.z);
        assert(tread>y && tread-y<.21f && NmrHeight(p.x,p.z)<tread);
        y=tread;
    }
    for(int i=-15;i<=15;++i){
        Vector3 p=MapKarst_Point(&kLongQuang,i,0,0);
        assert(fabsf(NmrHeight(p.x,p.z)-p.y)<.001f);
        assert(!GetWaterInfoNuiMatRongMap(p.x,p.z,NULL,NULL));
    }
    for(int b=-90;b<=90;b+=5){
        for(int a=20;a<=180;a+=80){
            Vector3 p=MapKarst_Point(&kLongQuang,a,b,0);
            float h,d;
            bool wet=GetWaterInfoNuiMatRongMap(p.x,p.z,&h,&d);
            assert(wet==(a==100));
            if(wet) assert(d>0 && fabsf(h-d-NmrHeight(p.x,p.z))<.001f);
        }
    }
    for(int z=-187;z<=-170;z++)
        for(int x=-23;x<=-17;x++) assert(fabsf(BlendedHeight(x,z)-kMatRongCave.center.y)<.001f);
    for(size_t i=0;i<sizeof(anchors)/sizeof(*anchors);++i){
        Vector3 p=anchors[i];
        MapKarst_Resolve(&kMatRongCave,&p,.38f);
        assert(p.x==anchors[i].x && p.z==anchors[i].z);
    }
    init_solids();
    // Turn west in the gap between the exit and the rock divide, then
    // return to the centre before crossing the open side of the shelter.
    Vector3 path[]={{-20,0,-184},{-20,0,-187.46f},{-23.5f,0,-187.46f},
                    {-23.5f,0,-195},{-23.5f,0,-215},{-20,0,-218},{-20,0,-222}};
    for(size_t i=1;i<sizeof(path)/sizeof(*path);i++){
        for(int j=0;j<=200;j++){
            Vector3 q=Vector3Lerp(path[i-1],path[i],j/200.f);
            q.y=BlendedHeight(q.x,q.z);
            Vector3 pos=q;
            float ground=q.y;
            MatRong_ResolveCollisionZone(&pos,.38f,.31f,&ground,NULL);
            assert(hypotf(pos.x-q.x,pos.z-q.z)<.001f);
        }
    }
    puts("Both mouths grounded, steps, water, anchors and route to Am Da passed");
}
"""


def main():
    standalone = (MAPS / "worlds/nui_mat_rong/nui_mat_rong.c").read_text()
    zone = (STORY / "nui_mat_rong.inl").read_text()
    world = (STORY / "bai_dau.c").read_text()
    anchors = json.loads((ROOT / "assets/worlds/lam_kinh/zones/hang_mat_rong.zone.json").read_text())["anchors"]
    solids = (KIT / "map_props_cull.inl").read_text()
    code = [STUBS]
    for file in ("map_karst.h", "map_karst.c"):
        code.append("\n".join(line for line in (KIT / file).read_text().splitlines()
                              if not line.startswith("#include")))
    code += [
        section(standalone, "#define NMR_GRID_MIN", "static const MapLightingPhase"),
        section(standalone, "static float NmrSmooth", "static float NmrHeightCb"),
        section(standalone, "bool GetWaterInfo", "void SetWaterInteractor"),
        "static struct { struct { Color propTint; } current; } s_lighting;",
        section(standalone, "static void NmrByline", "// Sample the downslope edge"),
        BLEND,
        section(zone, "static const MapKarst", "static VillageScene"),
        section(zone, "static float MatRong_ShapeHeight", "static void DrawMatRongTwinHollows"),
        "#define MapWorldStream_ShapeHeight(p,x,z,y) MatRong_ShapeHeight(x,z,y,NULL)",
        section(world, "static float DemWeight", "// Reaches"),
        section(world, "static float BlendedHeight(", "static float BlendedHeightCb"),
        section((KIT / "map_props.h").read_text(), "// Solid box / cylinder", "void MapProp_AddSolidCollider"),
        solids[solids.index("void MapProp_AddSolidCollider"):],
        section(zone, "static MapSolidCollider s_matRongSolidItems", "static bool s_matRongLoaded"),
        "static float LamKinhGroundHeightCb(float x,float z,void *p){return BlendedHeight(x,z);}",
        "static Vector3 Grounded(float x,float z){return (Vector3){x,BlendedHeight(x,z),z};}",
        "static void init_solids(void) {",
        section(zone, "    s_matRongSolids.count = 0;", "    MapZoneData_AddColliders"),
        "}",
        section(zone, "static void MatRong_ResolveCollisionZone", "static bool MatRong_GetWaterInfoZone"),
        "static const Vector3 anchors[]={" + ",".join("{%s,42.4,%s}" % (a["x"], a["z"]) for a in anchors) + "};",
        CHECK,
    ]
    with tempfile.TemporaryDirectory() as folder:
        binary = Path(folder) / "mat_rong"
        subprocess.run(["cc", "-std=c99", "-x", "c", "-", "-lm", "-o", binary],
                       input="\n".join(code), text=True, check=True)
        subprocess.run([binary], check=True)


if __name__ == "__main__":
    main()
