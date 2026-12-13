"""Execute production DrawGround with raylib enum aliases and capturing stubs."""
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
source = (ROOT/'maps/toolkit/map_props_ground.inl').read_text()
start = source.index('void MapProp_DrawGround(')
end = source.index('\nvoid MapProp_SetGroundHabitat(', start)
draw = source[start:end]
# Texture units are initialized at material creation. DrawGround binds resources.
setup = source[source.index('BeginShaderMode(groundShader);', source.index('ground.tiling =')):
               source.index('if (locGroundTiling >= 0)', source.index('ground.tiling ='))]
state = source[source.index('static int locIslandRect'):source.index('static inline int Ground_GetTerrainFilterMode')]
header = (ROOT/'maps/toolkit/map_props.h').read_text()
end_profile = header.index('} MapGroundBiomeProfile;') + len('} MapGroundBiomeProfile;')
profile = header[header.rindex('typedef struct', 0, end_profile):end_profile]
STUBS = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
typedef struct {float x,y;} Vector2;
typedef struct {float x,y,z;} Vector3;
typedef struct {float x,y,z,w;} Vector4;
typedef struct {unsigned char r,g,b,a;} Color;
typedef struct {unsigned id;} Texture2D;
typedef struct {unsigned id;} Shader;
/* Raylib enum truth: names are aliases, never independent texture slots. */
enum {MATERIAL_MAP_DIFFUSE=0, MATERIAL_MAP_SPECULAR=1, MATERIAL_MAP_METALNESS=1,
      MATERIAL_MAP_NORMAL=2, MATERIAL_MAP_ROUGHNESS=3, MATERIAL_MAP_OCCLUSION=4,
      MATERIAL_MAP_EMISSION=5, MATERIAL_MAP_HEIGHT=6, MATERIAL_MAP_BRDF=10};
enum {SHADER_UNIFORM_INT,SHADER_UNIFORM_VEC2,SHADER_UNIFORM_VEC3,SHADER_UNIFORM_VEC4,SHADER_UNIFORM_FLOAT};
typedef enum {GFX_MED=2,GFX_HIGH=3,GFX_ULTRA=4} GfxQuality;
static GfxQuality quality = GFX_HIGH;
typedef struct {Texture2D texture;} MaterialMap;
typedef struct {MaterialMap *maps;} Material;
typedef struct {Material *materials;int materialCount;} Model;
typedef struct {bool ready;Vector4 rect;Texture2D habitatTexture,distanceTexture;bool hasMeadowCoverage;} MapEcology;
typedef struct {Vector4 rect;float cornerRadius,mistWidth,cloudLift,cloudBankWidth,groundInset;} MapIslandBoundary;
enum { MAP_GROUND_MAX_CHUNKS=4 };
typedef int Matrix;
typedef int MapPropViewFrustum;
typedef struct { Vector3 center, halfExtents; int mesh; } MapGroundChunk;
typedef struct {bool ready;Model model;Vector3 drawOffset;Vector2 tiling;const MapEcology *ecology;Texture2D reliefTexture;Texture2D debrisTexture;MapIslandBoundary boundary;Texture2D rockTexture,rockNormalTexture;int chunkCount;MapGroundChunk chunks[4];} MapGroundSurface;
typedef struct {Texture2D noiseTexture;Vector4 uvTransform,shape;Vector2 projection;} EnvCloudShadowFrame;
static const Color WHITE={255,255,255,255};
// PRODUCTION_STATE
static int detail, ecologyMode;
static float thinBoost;
static double MapProp_GetRenderTime(void){return 0;}
static float MapProp_GetWetness(void){return 0;}
static void MapManager_GetGroundWaveParams(Vector4 *a, Vector4 *b, Vector4 *c){(void)a;(void)b;(void)c;}
#define MapProp_BuildViewFrustum(f) ((void)(f),false)
#define MatrixTranslate(x,y,z) 0
#define MapProp_FrustumCullsAABB(f,c,h) ((void)(f),(void)(c),(void)(h),false)
#define DrawMesh(mesh,material,transform) ((void)(mesh),(void)(material),(void)(transform),assert(0))
static struct {Vector3 position;} camera;
static unsigned textures[16],expectedMaterialIds[11];
static int activeProgram,activeSlot,cloudSampler,reliefSampler,reliefEnabled,debrisSampler,debrisEnabled,tilingUploads,drawCalls;
static unsigned expectedReliefId;
static Vector2 expectedTiling;
static EnvCloudShadowFrame cloudFrame={{456},{1,2,3,.12f},{.48f,.16f,80,0},{0,0}};
static void BeginShaderMode(Shader s) {assert(!activeProgram);activeProgram=s.id;}
static void EndShaderMode(void) {assert(activeProgram==123);activeProgram=0;}
static EnvCloudShadowFrame Environment_GetCloudShadowFrame(void) {return cloudFrame;}
static void rlActiveTextureSlot(int s) {assert(s>=0 && s<16);activeSlot=s;}
static void rlEnableTexture(unsigned id) {textures[activeSlot]=id;}
static void rlDisableTexture(void) {textures[activeSlot]=0;}
static unsigned rlGetTextureIdDefault(void) {return 999;}
static Vector3 Environment_GetSunDirection(void) {return (Vector3){0,-1,0};}
static float Environment_GetSunIntensity(void) {return 3.0f;}
static Color Environment_GetSunColor(void) {return WHITE;}
static Color Environment_GetAmbientColor(void) {return WHITE;}
static void SetShaderValue(Shader s,int loc,const void *p,int type) {
 assert(activeProgram==123 && s.id==123);
 if(loc==locGroundDetail) {assert(type==SHADER_UNIFORM_INT);detail=*(const int *)p;}
 if(loc==locEcologyEnabled) {assert(type==SHADER_UNIFORM_INT);ecologyMode=*(const int *)p;}
 if(loc==locThinShadowBoost) {assert(type==SHADER_UNIFORM_FLOAT);thinBoost=*(const float *)p;}
 if(loc==locLightColor) {assert(type==SHADER_UNIFORM_VEC4);const float *v=p;for(int i=0;i<3;++i) assert(fabsf(v[i]-3.0f)<1e-6f);assert(v[3]==1);}
 if(loc==locGroundReliefSampler) {assert(type==SHADER_UNIFORM_INT);reliefSampler=*(const int *)p;}
 if(loc==locGroundReliefEnabled) {assert(type==SHADER_UNIFORM_INT);reliefEnabled=*(const int *)p;}
 if(loc==locGroundDebrisSampler) {assert(type==SHADER_UNIFORM_INT);debrisSampler=*(const int *)p;}
 if(loc==locGroundDebrisEnabled) {assert(type==SHADER_UNIFORM_INT);debrisEnabled=*(const int *)p;}
 if(loc==locGroundCloudNoise) {assert(type==SHADER_UNIFORM_INT);cloudSampler=*(const int *)p;}
 if(loc==locGroundTiling) {assert(type==SHADER_UNIFORM_VEC2);Vector2 t=*(const Vector2 *)p;
   assert(t.x==expectedTiling.x && t.y==expectedTiling.y);tilingUploads++;}
}
static void SetShaderValueV(Shader s,int l,const void *p,int t,int n) {(void)n;SetShaderValue(s,l,p,t);}
static void MapShadow_AttachMaterial(Material *material) {assert(material != NULL);}
static void MapShadow_UpdateShader(Shader s) {assert(activeProgram==(int)s.id); thinBoost=0.18f;}
static GfxQuality GfxQuality_Get(void) {return quality;}
static void DrawModel(Model m,Vector3 pos,float scale,Color color) {
 (void)pos;(void)scale;(void)color;
 assert(activeProgram==123 && tilingUploads==drawCalls+1);
 assert(cloudSampler==GROUND_CLOUD_TEXTURE_SLOT && textures[cloudSampler]==(cloudFrame.noiseTexture.id?456:999));
 assert(reliefSampler==GROUND_RELIEF_TEXTURE_SLOT && textures[reliefSampler]==(expectedReliefId?expectedReliefId:999));
 assert(reliefEnabled==(expectedReliefId!=0));
 assert(activeSlot==0);
 assert(detail==(quality>=GFX_HIGH));
 assert(thinBoost==(quality>=GFX_HIGH?0.04f:0.02f));
 assert(ecologyMode==(drawCalls?2:1));
 assert(debrisSampler==GROUND_DEBRIS_TEXTURE_SLOT && !debrisEnabled);
 assert(textures[GROUND_ROCK_TEXTURE_SLOT]==999 && textures[GROUND_ROCK_NORMAL_SLOT]==999);
 for(int i=0;i<11;i++) assert(m.materials[0].maps[i].texture.id==expectedMaterialIds[i]);
 assert(m.materials[0].maps[MATERIAL_MAP_SPECULAR].texture.id==101);
 assert(m.materials[0].maps[MATERIAL_MAP_ROUGHNESS].texture.id==103);
 drawCalls++;
}
'''
MAIN = r'''
int main(void) {
 s_groundShaderId=groundShader.id=123;
 locLightColor=1;locGroundTiling=2;locGroundCloudNoise=3;locGroundReliefSampler=4;
 locGroundReliefEnabled=5;locGroundDebrisSampler=6;locGroundDebrisEnabled=7;
 locGroundDetail=8;locThinShadowBoost=9;locEcologyEnabled=10;
 // PRODUCTION_SETUP
 EndShaderMode();
 MaterialMap maps[11]={0};
 for(int i=0;i<11;i++) {maps[i].texture.id=100+i;expectedMaterialIds[i]=100+i;}
 Material material={maps};MapEcology ecology={true,{0,0,100,75},{888},{889},false};
 MapGroundSurface g={.ready=true,.model={&material,1},.tiling={27.777f,20.833f},.ecology=&ecology,.reliefTexture={670}};
 expectedReliefId=670;
 expectedTiling=g.tiling;MapProp_DrawGround(&g,(Vector3){50,0,37.5f});
 assert(!activeProgram && activeSlot==0 && textures[GROUND_CLOUD_TEXTURE_SLOT]==0 && textures[GROUND_RELIEF_TEXTURE_SLOT]==0 && textures[GROUND_DEBRIS_TEXTURE_SLOT]==0 && textures[GROUND_ECOLOGY_TEXTURE_SLOT]==0 && textures[GROUND_ECOLOGY_DIST_TEXTURE_SLOT]==0);
 ecology.hasMeadowCoverage=true;
 g.tiling=(Vector2){7,9};expectedTiling=g.tiling;cloudFrame.noiseTexture.id=0;
 g.reliefTexture.id=0;expectedReliefId=0;
 MapProp_DrawGround(&g,(Vector3){0});assert(drawCalls==2 && tilingUploads==2);
 assert(!activeProgram && activeSlot==0 && textures[GROUND_CLOUD_TEXTURE_SLOT]==0 && textures[GROUND_RELIEF_TEXTURE_SLOT]==0 && textures[GROUND_DEBRIS_TEXTURE_SLOT]==0 && textures[GROUND_ECOLOGY_TEXTURE_SLOT]==0 && textures[GROUND_ECOLOGY_DIST_TEXTURE_SLOT]==0);
 quality=GFX_MED;expectedTiling=g.tiling=(Vector2){2,3};
 MapProp_DrawGround(&g,(Vector3){0});
 quality=GFX_ULTRA;expectedTiling=g.tiling=(Vector2){3,4};
 MapProp_DrawGround(&g,(Vector3){0});
 g.ready=false;MapProp_DrawGround(&g,(Vector3){0});assert(drawCalls==4);
 puts("ground: alias-safe terrain textures, reserved cloud unit, active per-ground tiling and cleanup passed");
}
'''
with tempfile.TemporaryDirectory(prefix='wuxing-ground-binding-') as directory:
    work = pathlib.Path(directory)
    prefix = STUBS.replace('// PRODUCTION_STATE', profile + '\n' + state)
    main = MAIN.replace('// PRODUCTION_SETUP', setup)
    def compile_and_run(body, name):
        c = work/(name+'.c')
        exe = work/name
        c.write_text(prefix+body+main)
        subprocess.run(['cc','-std=c99','-O2','-Wall','-Wextra','-Werror',str(c),'-o',str(exe)],check=True)
        return subprocess.run([str(exe)],capture_output=True,text=True)
    result = compile_and_run(draw,'ground')
    if result.returncode:
        raise RuntimeError(result.stderr)
    print(result.stdout.strip())
    # Verify sensitivity to the actual former regression using real alias values.
    bad = draw.replace('EnvCloudShadowFrame cloud = Environment_GetCloudShadowFrame();',
                       'EnvCloudShadowFrame cloud = Environment_GetCloudShadowFrame();\n'
                       'ground->model.materials[0].maps[MATERIAL_MAP_METALNESS].texture = cloud.noiseTexture;')
    result = compile_and_run(bad,'bad_alias')
    assert result.returncode != 0, 'Regression test failed to reject METALNESS overwriting SPECULAR'
    print('ground: former METALNESS cloud-overwrite mutation rejected')
