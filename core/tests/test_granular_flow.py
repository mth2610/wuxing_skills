"""Exercise the production composer against a bounded shared DEM and particle sink."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
STUBS = r"""
#define CORE_GRANULAR_HEADLESS_TEST 1
#define VISUAL_COMPOSER_H
#define CORE_MOTION_FIELDS_H
#define CORE_MAP_MANAGER_H
#include "core/granular/granular_sim.h"
#include "core/composition/common/vc_params.h"
#include <assert.h>
#include <string.h>
#define PI 3.14159265f
static float Clamp(float x,float a,float b){return fminf(b,fmaxf(x,a));}
static Vector3 Vector3Add(Vector3 a,Vector3 b){return (Vector3){a.x+b.x,a.y+b.y,a.z+b.z};}
static Vector3 Vector3Scale(Vector3 a,float s){return (Vector3){a.x*s,a.y*s,a.z*s};}
static Vector3 Vector3Subtract(Vector3 a,Vector3 b){return Vector3Add(a,Vector3Scale(b,-1));}
static float Vector3Length(Vector3 a){return sqrtf(a.x*a.x+a.y*a.y+a.z*a.z);}
static Vector3 Vector3Normalize(Vector3 a){return Vector3Scale(a,1/Vector3Length(a));}
static Vector3 Vector3CrossProduct(Vector3 a,Vector3 b){
    return (Vector3){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static Vector3 Vector3Lerp(Vector3 a, Vector3 b,float t){
    return Vector3Add(a,Vector3Scale(Vector3Subtract(b,a),t));}
static int terrain, available=20, waveOwner, cleared, stopped, dust, particles;
static unsigned generation;
typedef int ForceField;
#define ForceField_Clear(...) ((void)0)
#define ForceField_AddLayer(...) ((void)0)
enum {VFX_BLEND_ALPHA,VFX_BLEND_PREMULTIPLIED,VFX_FACING_CAMERA,VFX_FACING_VELOCITY};
typedef struct {
    Vector3 position,velocity;
    Color colorStart,colorEnd;
    float radius,lifetime,rotation,angularVelocity,windInfluence,drag;
    ForceField *forceField;
    struct {bool collisionEnabled;} physics;
    struct {
        Texture2D texture;
        int blendMode,unlit,facingMode,trailLength;
        float emissiveBoost,stretchStrength,stretchMinSpeed;
    } render;
} ParticleConfig;
static const GranularMaterialProfile snow={.airDrag=1.4f};
const GranularMaterialProfile *GranularSim_GetMaterialProfile(GranularMaterialId id){
    assert(id<GRANULAR_MAT_COUNT);return &snow;
}
#define ParticleSystem_ElementSparkSprite() ((Texture2D){0})
#define ColorLerp(a,b,t) (a)
static ParticleConfig last;
static void SpawnParticle(ParticleConfig pc){
    assert(Granular_IsFiniteVec(pc.position) && Granular_IsFiniteVec(pc.velocity));
    assert(pc.position.y>0 && !pc.physics.collisionEnabled && pc.lifetime>0);
    last=pc; particles++;
}
static GranularGrainState batch[4096];
static float MapManager_GetGroundHeightAt(float x,float z){terrain++;return 0;}
#define MapManager_SampleGroundSurfaceAt(...) false
bool GranularSim_Init(void){return true;}
int GranularSim_GetActiveCount(void){return 20-available;}
int GranularSim_GetAvailableCount(void){return available;}
unsigned GranularSim_GetGeneration(void){return generation;}
void GranularSim_RemoveOwner(int id){cleared=id;}
void GranularSim_ClearWaves(void){cleared=-1;}
void GranularSim_Reset(void){cleared=-1;}
int GranularSim_SpawnWave(const GranularWaveDesc *w){waveOwner=w->owner;return 0;}
void GranularSim_ApplyForceImpulse(Vector3 a,float b,Vector3 c,float d){}
int GranularSim_AppendCluster(const GranularGrainState*g,int n,Vector3 p,Vector3 normal){
    if(n>available)n=available;
    memcpy(batch,g,n*sizeof(*g)); available-=n;return n;
}
#define GranularSim_SpawnCluster GranularSim_AppendCluster
typedef int VC_MaterialId, MotionFieldHandle, MotionPath;
#define MotionPath_Build(...) true
#define MotionFields_SpawnMovingGuide(...) 5
#define MotionFields_SpawnStaticVortex(...) 6
#define MotionFields_Stop(h) (stopped=(h))
#define VFX_ComposeImpactDustVariant(...) (++dust)
enum {VC_MAT_EARTH,VC_MAT_ICE,VC_MAT_WOOD,VC_MAT_METAL};
"""
CHECKS = r"""
int main(void){
    Vector3 p={0}, q={1,0,0};
    VFX_GranularSandConfig cfg=VFX_GranularSand_DefaultConfig();
    cfg.grainCount=8;
    int a=VFX_ComposeGranularSandEx(p,q,&cfg);
    assert(a>0 && !cleared && "a cast must not clear other waves");
    assert(terrain<=9 && "generate only accepted grains");
    int b=VFX_ComposeGranularSandEx(q,p,&cfg);
    assert(b>0 && a!=b && waveOwner==b && batch[0].owner==b);
    VFX_KillGranularSand(a);
    assert(cleared==a);
    waveOwner=0;
    for(int i=0;i<50;i++) VC_Granular_Update(1.f/60);
    assert(waveOwner==b);
    VFX_KillGranular(b);
    assert(cleared==b && stopped==5);
    cfg=VFX_Granular_Make(VFX_GRANULAR_JET,GRANULAR_MAT_METAL_SHARD,256);
    cfg.secondaryRatio=1; cfg.secondaryMaterialId=GRANULAR_MAT_SNOW_POWDER;
    cfg.seed=42;
    int c=VFX_ComposeGranularEx(p,(Vector3){0,8,0},&cfg);
    assert(c>0 && available==0 && !cfg.dustIntensity);
    assert(batch[3].materialId==GRANULAR_MAT_SNOW_POWDER && batch[3].velocity.y>8);
    Vector3 vel=batch[3].velocity;
    int before=terrain;
    assert(!VFX_ComposeGranularEx(q,p,&cfg) && terrain==before && cleared==b);
    cfg.airborneFree=true;
    int drift=VFX_ComposeGranularEx(p,q,&cfg);
    assert(drift<0 && particles==256 && last.drag==1.4f);
    cfg.ringDistribution=true;cfg.grainCount=999;
    VFX_ComposeGranularEx(p,p,&cfg);
    assert(particles==256+512);
    float ring=hypotf(last.position.x,last.position.z);
    assert(ring>=0.89f*cfg.spreadRadius && ring<=1.11f*cfg.spreadRadius);
    cfg.ringDistribution=false;
    VFX_KillGranular(drift);
    assert(cleared==b);
    generation++;
    available=4; // same accepted count for seeded nozzle geometry
    cfg.airborneFree=false;
    cfg.inheritedVelocity.x=3;
    int d=VFX_ComposeGranularEx(p,(Vector3){0,8,0},&cfg);
    assert(d>0 && d!=c && batch[3].velocity.x==vel.x+3);
    VFX_KillGranular(c);
    assert(cleared==b);
    VFX_KillGranular(d);
    assert(cleared==d);
    available=20;
    cfg.lifetime=NAN;
    assert(!VFX_ComposeGranularEx(p,q,&cfg) && available==20);
    for(int i=0;i<VFX_GRANULAR_PRESET_COUNT;i++){
        cfg=VFX_Granular_FromPreset(i);
        assert(cfg.preset==i && cfg.motion>0 && cfg.motion<VFX_GRANULAR_MOTION_COUNT);
        assert(Granular_Prepare(&cfg));
        VFX_ParamDef params[32];
        int n=VFX_Granular_GetParams(&cfg,params,32);
        assert(n>12 && n<32 && VFX_Granular_GetParams(&cfg,params,3)==3);
        available=20;
        int h=VFX_ComposeGranularEx(p,q,&cfg);
        assert(h!=0);
        VFX_KillGranular(h);
    }
    for(int jet=0;jet<2;jet++){
        cfg=VFX_Granular_FromPreset(jet ? VFX_GRANULAR_PRESET_SAND_BLAST_JET
                                        : VFX_GRANULAR_PRESET_SAND_GEYSER);
        available=4096;
        int h=VFX_ComposeGranularEx(p,q,&cfg);
        assert(h>0 && available==4096-cfg.grainCount);
        // Prevent explosive contact spring impulses on the first substep.
        for(int i=0;i<cfg.grainCount;i++) for(int j=0;j<i;j++){
            float d=Vector3Length(Vector3Subtract(batch[i].position,batch[j].position));
            assert(d>0.9f*(batch[i].radius+batch[j].radius));
        }
        VFX_KillGranular(h);
    }
    return 0;
}
"""

def test_granular_flow():
    header = (ROOT/'core/composition/visual_composer.h').read_text()
    start = header.rindex('typedef enum', 0, header.index('VFX_GRANULAR_PRESET_SAND_GEYSER'))
    end = header.index('typedef ', header.index('VFX_ComposeGranular', start))
    src = '\n#include "core/composition/common/vc_granular.inl"\n'
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp)/'flow'
        subprocess.run(['cc','-std=c99','-I.','-Icore/tests/stubs','-x','c','-','-lm','-o',exe],
                       input=STUBS+header[start:end]+src+CHECKS, text=True, cwd=ROOT, check=True)
        subprocess.run([exe], cwd=tmp, check=True)

if __name__ == '__main__':
    test_granular_flow()
    print("Granular cast isolation, seeded launches, free flight and presets passed")
