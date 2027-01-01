"""A limited foliage budget must represent both ends of the habitat domain."""
from pathlib import Path
import subprocess,tempfile
ROOT=Path(__file__).resolve().parents[2]
props=(ROOT/'maps/toolkit/map_props.c').read_text()
header=(ROOT/'maps/toolkit/map_props.h').read_text()
a=props.index('static inline unsigned int Nature_NextRandom')
b=props.index('\n}',props.index('static inline float Nature_Random01',a))+2
rng=props[a:b]
a=props.index('static inline void Nature_FastSinCos')
rng+='\n'+props[a:props.index('\n}',a)+2]
a=header.index('static inline float MapMath_SmoothStep01')
smooth=header[a:header.index('\n}',a)+2]
b=header.index('} MapMeadowDistribution;')+len('} MapMeadowDistribution;')
distribution=header[header.rindex('typedef struct',0,b):b]
meadow_path = ROOT/'maps/toolkit/map_props_meadow.inl' if (ROOT/'maps/toolkit/map_props_meadow.inl').exists() else ROOT/'maps/toolkit/map_props_nature.inl'
s=meadow_path.read_text()
a=s.index('void MapProp_BakeMeadowCoverage');b=s.index('static inline Vector3 Nature_EvalCubicBezier',a)
production=s[a:b]
flora=(ROOT/'maps/toolkit/map_props_flora.inl').read_text()
for signature in ('float MapFlora_MeadowPatch(', 'float MapFlora_MeadowCover(', 'static MapGrassTier Flora_DefaultGrassTier('):
 a=flora.index(signature)
 production+='\n'+flora[a:flora.index('\n}',a)+2]
b=header.index('} MapGrassTier;')+len('} MapGrassTier;')
grass_tier=header[header.rindex('typedef enum',0,b):b]
stub=r'''
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
typedef struct {float x,y;} Vector2;
typedef struct {float x,y,z;} Vector3;
typedef struct {float x,y,z,w;} Vector4;
typedef struct {unsigned char r,g,b,a;} Color;
typedef struct {bool ready;} MapGroundSurface;
typedef struct {Vector3 position;float radius,height,rotationDeg,phase;} MapMeadowPlacement;
typedef float (*MapFoliageDensityFn)(float,float,void *);
static float MapProp_SampleGroundHeight(const MapGroundSurface *g,Vector3 c,float x,float z) {(void)g;(void)c;return x+z;}
static float density(float x,float z,void *data) {(void)z;(void)data;return x>5.0f && x<15.0f ? 0 : 1;}
'''
main=r'''
static bool Land(float x,float z,Vector3 *p) {
 *p=(Vector3){x,z>15 ? NAN : x-z,z};
 return x>14;
}
int main(void) {
 MapMeadowPlacement a[32],b[32];
 MapMeadowDistribution d={.minBounds={0,0},.maxBounds={20,20},.spacing=0.5f,.jitter=0.5f,
 .minRadius=.2f,.maxRadius=.3f,.minHeight=.4f,.maxHeight=.7f,.seed=123};
 assert(MapProp_GenerateMeadowPlacements(a,32,NULL,(Vector3){0},d,density,NULL)==32);
 assert(MapProp_GenerateMeadowPlacements(b,32,NULL,(Vector3){0},d,density,NULL)==32);
 assert(memcmp(a,b,sizeof(a))==0);
 int north=0,south=0;float sum=0;
 for(int i=0;i<32;i++) {float x=a[i].position.x,z=a[i].position.z;
  assert(x<=5 || x>=15);if(z<5)north++;if(z>15)south++;sum+=z;
 }
 assert(north>=3 && south>=3 && sum/32>7 && sum/32<13);
 // A callback can reject water or invalid heights before reservoir selection.
 d.sampleGround=Land;d.yOffset=0.125f;
 assert(MapProp_GenerateMeadowPlacements(a,32,NULL,(Vector3){0},d,NULL,NULL)==32);
 for(int i=0;i<32;i++){
  Vector3 p=a[i].position;
  assert(p.x>14 && p.z<=15 && p.y==p.x-p.z+0.125f);
 }
 // Offset, anisotropic field. The corner root must never wrap to another edge.
 Color packed[60];
 for(int i=0;i<60;i++) packed[i]=(Color){112,37,0,219};
 MapMeadowPlacement roots[]={{{-4.5f,0,10.25f},.5f,0,0,0},{{NAN,0,11},.1f,0,0,0},
                            {{-1,0,11},0,0,0,0},{{1e30f,0,11},.1f,0,0,0}};
 Vector4 bounds={-5,10,10,3};
 MapProp_BakeMeadowCoverage(packed,10,6,bounds,roots,4);
 assert(packed[0].b>packed[10].b && packed[10].b>0);
 unsigned int first=packed[0].b;
 MapProp_BakeMeadowCoverage(packed,10,6,bounds,roots,4);
 assert(packed[0].b>first);
 for(int i=0;i<60;i++){
  assert(packed[i].r==112 && packed[i].g==37 && packed[i].a==219);
  if(i!=0 && i!=10) assert(packed[i].b==0);
 }
 printf("budgeted meadow: north=%d south=%d mean_z=%.2f deterministic and habitat-safe\n",north,south,sum/32);

 int tiers[4]={0}, denseCores=0, sparseCores=0, sparseGaps=0;
 for(int iz=0;iz<128;iz++) for(int ix=0;ix<128;ix++){
  const float x=ix*0.5f,z=iz*0.5f;
  const float sparse=MapFlora_MeadowCover(x,z,0.20f);
  const float dense=MapFlora_MeadowCover(x,z,0.95f);
  assert(MapFlora_MeadowCover(x,z,0.0f)==0.0f);
  assert(0.0f<sparse && sparse<dense && dense<=1.0f);
  sparseCores+=sparse>0.33f;
  sparseGaps+=sparse<0.12f;
  denseCores+=dense>0.90f;
  const MapGrassTier interior=Flora_DefaultGrassTier(x,z,0.65f,1.0f,0.50f);
  const MapGrassTier edge=Flora_DefaultGrassTier(x,z,0.65f,0.28f,0.50f);
  assert(edge<=interior && edge!=MAP_GRASS_TIER_TALL);
  tiers[interior]++;
 }
 assert(tiers[MAP_GRASS_TIER_SHORT]>900 && tiers[MAP_GRASS_TIER_MEDIUM]>6500 && tiers[MAP_GRASS_TIER_TALL]>1800);
 assert(sparseCores>1800 && sparseGaps>2500 && denseCores>6500);
 printf("meadow tiers: short=%d medium=%d tall=%d; sparse cores=%d gaps=%d dense cores=%d\n",
        tiers[1],tiers[2],tiers[3],sparseCores,sparseGaps,denseCores);
}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d);(p/'test.c').write_text('\n'.join((stub,distribution,grass_tier,smooth,rng,production,main)))
 subprocess.run(['cc','-std=c99','-Wall','-Wextra','-Werror',str(p/'test.c'),'-lm','-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True)
