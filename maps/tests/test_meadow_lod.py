"""Execute production tuft selection and CPU sphere eligibility with captured roots."""
import pathlib
import re
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]

def function(source, name):
    start = re.search(r'^[\w ]+ ' + name + r'\([^;{}]*\)\s*\{', source, re.M).start()
    opening = source.index('{', start)
    depth = 1
    end = opening+1
    while depth:
        depth += (source[end] == '{')-(source[end] == '}')
        end += 1
    return source[start:end]

shader = (ROOT/'maps/toolkit/shaders/nature_parametric.glsl').read_text()
glsl = '\n'.join(function(shader, name) for name in
                 ('NatureHybridDist', 'NatureLodWeight', 'NatureTuftUsesCurrentLod'))
# Adapt only GLSL vector I/O and language syntax; hash, thresholds and selection
# remain copied directly from the production shader.
glsl = re.sub(r'int columns = NatureBladeColumns\(\);.*?vec3 root = s_cachedClumpTexel.xyz;',
              'Vector3 root = FetchRoot(blade);', glsl, flags=re.S)
glsl = glsl.replace('worldRoot - camPos', '(Vector3){worldRoot.x-camPos.x,worldRoot.y-camPos.y,worldRoot.z-camPos.z}')
glsl = glsl.replace('vec3(', 'MakeVector(').replace('vec3 ', 'Vector3 ')
glsl = glsl.replace('dot(hd, hd)', 'hd.x*hd.x + hd.y*hd.y + hd.z*hd.z')
glsl = re.sub(r'\b(sqrt|sin|cos|max)\(', lambda m: ('fmax' if m[1]=='max' else m[1])+'f(', glsl)
glsl = re.sub(r'\b\d+(?:\.\d+|e-\d+)\b', r'\g<0>f', glsl)
glsl = re.sub(r'Vector3 worldRoot = root \+ u_worldOffset;',
              'Vector3 worldRoot = TransformRoot(root);', glsl, flags=re.S)
glsl = re.sub(r'\buint\b', 'uint32_t', glsl)
glsl = re.sub(r'\bfloat\(', '(float)(', glsl)
compact_source = (ROOT/'maps/toolkit/map_props_meadow_parametric.inl').read_text()
view_type = re.search(r'typedef struct\s*\{[^}]*\} NatureMeadowView;', compact_source).group()
view_function = function(compact_source, 'NatureParametric_View')
props = (ROOT/'maps/toolkit/map_props.c').read_text()
cpu_selection = '\n'.join(function(props,name) for name in ('Nature_HashU32','Nature_Hash01'))
cpu_selection += '\n' + '\n'.join(function(compact_source,name) for name in ('NatureParametric_Rank','NatureParametric_Smoothstep','NatureParametric_SelectLod'))
culling = function(compact_source, 'NatureParametric_LodIntersectsSphere')
STUBS = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {float x,y,z;} Vector3;
typedef struct {float x,y,z,w;} Vector4;
typedef struct {float midLodDistance,lodDistance,drawDistance; bool noFocalLod;} MapMeadowSurface;
typedef struct {Vector3 position,target;float fovy;} Camera3D;
static Camera3D camera;
static int quality=3;
static int GfxQuality_Get(void) {return quality;}
#define GFX_HIGH 3
#define GFX_MED 2
#define GFX_LOW 1
#define DEG2RAD 0.017453292519943295f
#define NATURE_LOD_NEAR_BLEND_HALF_WIDTH 2.0f
#define NATURE_LOD_FAR_BLEND_HALF_WIDTH 5.0f
static Vector4 u_tuftLodBands;
static Vector4 u_tuftFadeRange;
static int s_cachedTuftId;
static float s_cachedDistToCam;
static bool s_hasCachedClumpTexel;
static int u_compactTuftSubmission;
static int u_tuftLodLevel,u_bladeOffset,gl_InstanceID,u_bladesPerTuft,expectedBlade,addressBias;
static Vector3 u_tuftLodCamera,rootInput,worldOffset;
static int NatureBladeId(int localBlade) {return u_bladeOffset+gl_InstanceID*u_bladesPerTuft+localBlade;}
static Vector3 FetchRoot(int blade) {assert(blade==expectedBlade);return rootInput;}
static Vector3 TransformRoot(Vector3 r) {return (Vector3){r.x+worldOffset.x,r.y+worldOffset.y,r.z+worldOffset.z};}
static uint32_t floatBitsToUint(float f) {uint32_t u;memcpy(&u,&f,sizeof(u));return u;}
static Vector3 MakeVector(float x,float y,float z) {return (Vector3){x,y,z};}
static float fract(float x) {return x-floorf(x);}
static float smoothstep(float a,float b,float x) {float t=fmaxf(0,fminf(1,(x-a)/(b-a)));return t*t*(3-2*t);}
'''
TEST = r'''
/* Mirror the world-space scale used by the CPU tuft cache independently
   of the translated vertex shader. */
static float MacroScale(Vector3 r) {
    float noise=sinf(r.x*.085f+r.z*.062f)*.55f+cosf(r.z*.125f-r.x*.071f+1.4f)*.45f;
    return 1.0f+noise*.14f;
}
static int Selected(void) {
    int count=0,result=-1;
    for(int lod=0;lod<3;lod++) {
        /* LOD topology and chunk compaction may use different blade addresses. */
        gl_InstanceID=37+lod*17+addressBias;u_bladesPerTuft=5;
        u_bladeOffset=100+lod*153;expectedBlade=u_bladeOffset+gl_InstanceID*u_bladesPerTuft;
        u_tuftLodLevel=lod;
        if(NatureTuftUsesCurrentLod()) {count++;result=lod;}
    }
    assert(count==1);
    /* The reference selector takes Euclidean distance. Feed it the effective
       LOD distance after the shader's vertical compression and macro noise. */
    Vector3 r=TransformRoot(rootInput);
    float dx=r.x-u_tuftLodCamera.x,dy=(r.y-u_tuftLodCamera.y)*.35f,dz=r.z-u_tuftLodCamera.z;
    float d=sqrtf(dx*dx+dy*dy+dz*dz)*MacroScale(r);
    if(u_tuftLodBands.y>0) assert(fabsf(s_cachedDistToCam-d)<.0001f);
    assert(result==NatureParametric_SelectLod((Vector3){d,0,0},NatureParametric_Rank(rootInput),(Vector3){0},u_tuftLodBands));
    return result;
}
static void SetDistance(float d) {
    Vector3 r=TransformRoot(rootInput);
    u_tuftLodCamera=(Vector3){r.x+d/MacroScale(r),r.y,r.z};
    assert(fabsf(NatureHybridDist(r,u_tuftLodCamera)-d)<0.0001f);
}
static void CheckSphere(int selected,float rootDistance,float radius,float offset) {
    /* A root within a chunk sphere may lie anywhere between its nearest and
       farthest camera distances; selected passes must never be CPU-culled. */
    float centerDistance=rootDistance+offset;
    float nearest=fmaxf(0,centerDistance-radius),farthest=centerDistance+radius;
    assert(rootDistance>=nearest-1e-4f && rootDistance<=farthest+1e-4f);
    assert(NatureParametric_LodIntersectsSphere(selected,nearest,farthest,u_tuftLodBands));
}
static void Close(float a,float b) {assert(fabsf(a-b)<0.0001f);}
static void CheckView(void) {
    MapMeadowSurface meadow={.midLodDistance=9,.lodDistance=23,.drawDistance=60};
    camera=(Camera3D){.position={0,8,10},.target={0,0,0},.fovy=45};
    for(quality=0;quality<=GFX_HIGH;quality++) {
        camera.position.z=10;camera.fovy=45;
        NatureMeadowView baseline=NatureParametric_View(&meadow);
        camera.position.z=30;
        NatureMeadowView orbit=NatureParametric_View(&meadow);
        const float shift=20*.95f, focal=30*.95f;
        Close(orbit.lodDistance,baseline.lodDistance+shift);
        Close(orbit.bands.x,baseline.bands.x+shift);Close(orbit.bands.y,baseline.bands.y+shift);
        Close(orbit.bands.z,baseline.bands.z);Close(orbit.bands.w,baseline.bands.w);
        Close(orbit.zoomFactor,baseline.zoomFactor);
        Close(orbit.drawDistance-baseline.drawDistance,shift);
        // Narrower FOV retains more geometric detail and visible range.
        camera.fovy=30;
        NatureMeadowView zoom=NatureParametric_View(&meadow);
        assert(zoom.zoomFactor>orbit.zoomFactor);
        assert(zoom.bands.x>orbit.bands.x && zoom.bands.y>orbit.bands.y);
        assert(zoom.drawDistance>orbit.drawDistance);
        Close((zoom.bands.x-focal)/(orbit.bands.x-focal),sqrtf(zoom.zoomFactor/orbit.zoomFactor));
        Close((zoom.bands.y-focal)/(orbit.bands.y-focal),sqrtf(zoom.zoomFactor/orbit.zoomFactor));
        Close((zoom.drawDistance-focal)/(orbit.drawDistance-focal),1.2f);
        // Extreme zoom remains bounded; broad FOV retains a conservative floor.
        camera.fovy=1;NatureMeadowView narrow=NatureParametric_View(&meadow);
        camera.fovy=120;NatureMeadowView wide=NatureParametric_View(&meadow);
        assert(narrow.zoomFactor<=2.5f && narrow.zoomFactor>=zoom.zoomFactor);
        assert(wide.zoomFactor>=.8f && wide.zoomFactor<=orbit.zoomFactor);
        assert(wide.drawDistance>30 && narrow.drawDistance>=zoom.drawDistance);
        meadow.drawDistance=0;meadow.midLodDistance=0;
        NatureMeadowView automatic=NatureParametric_View(&meadow);
        Close(automatic.bands.x-focal,(automatic.bands.y-focal)*.48f);
        meadow.lodDistance=0;
        NatureMeadowView disabled=NatureParametric_View(&meadow);
        assert(disabled.drawDistance==0 && disabled.bands.x==0);
        meadow.drawDistance=60;meadow.midLodDistance=9;meadow.lodDistance=23;
    }
    printf("meadow view: focal offset, automatic mid band, FOV scaling and bounded zoom passed\n");
}
int main(void) {
    CheckView();
    int total=0;
    const Vector4 modes[]={{9,23,2,5},{0,23,2,5},{0,0,0,0}};
    for(int mode=0;mode<3;mode++) {
        u_tuftLodBands=modes[mode];
        for(int i=0;i<128;i++) {
            rootInput=(Vector3){7.13f+i*.317f,.03f+(i%7)*.007f,4.29f+(i%23)*.271f};
            int previous=-1;
            for(int j=0;j<=800;j++) {
                float d=j*.1f;SetDistance(d);int selected=Selected();
                assert(selected>=previous);previous=selected;
                if(mode==1)assert(selected!=1);
                if(mode==2)assert(selected==0);
                CheckSphere(selected,d,8,4);
                CheckSphere(selected,d,8,-fminf(4,d));
                total++;
            }
        }
    }
    u_tuftLodBands=modes[0];int nearCounts[3]={0},farCounts[3]={0},tinyChanges=0;
    for(int i=0;i<8192;i++) {
        rootInput=(Vector3){7.123f+i*.0031f,0.037f,11.337f+(i%137)*.0107f};
        SetDistance(9);int base=Selected();nearCounts[base]++;
        for(int frame=0;frame<4;frame++) {addressBias=frame*127;assert(Selected()==base);}
        addressBias=0;
        /* A world offset changes macro noise. Hold effective LOD distance
           fixed to isolate the immutable authoring-space rank. */
        worldOffset=(Vector3){100,-3,200};SetDistance(9);assert(Selected()==base);
        worldOffset=(Vector3){0};SetDistance(9.00001f);tinyChanges+=(Selected()!=base);
        SetDistance(23);farCounts[Selected()]++;
        u_tuftLodCamera.y+=12;Selected();
    }
    assert(nearCounts[2]==0 && nearCounts[0]>3500 && nearCounts[1]>3500);
    assert(farCounts[0]==0 && farCounts[1]>3500 && farCounts[2]>3500);
    assert(tinyChanges<8);
    /* Mixed LOD must occupy an extended band rather than a chunk boundary. */
    for(int step=0;step<=8;step++) {
        float d=7.4f+step*.4f;int counts[3]={0};
        for(int i=0;i<2048;i++) {
            rootInput=(Vector3){31.731f+i*.0013f,.031f,12.837f+(i%53)*.0061f};
            SetDistance(d);counts[Selected()]++;
        }
        assert(counts[0]>0 && counts[1]>0 && counts[2]==0);
    }
    assert(!NatureParametric_LodIntersectsSphere(0,12,13,modes[0]));
    assert(!NatureParametric_LodIntersectsSphere(1,30,31,modes[0]));
    assert(!NatureParametric_LodIntersectsSphere(2,4,6,modes[0]));
    assert(!NatureParametric_LodIntersectsSphere(1,0,100,modes[1]));
    printf("meadow LOD: %d selections; uniqueness, monotonicity, immutable rank, bands, two-tier/disabled and conservative CPU culling passed\n",total);
}
'''
with tempfile.TemporaryDirectory(prefix='wuxing-meadow-lod-') as directory:
    work = pathlib.Path(directory)
    c = work/'lod.c'
    exe = work/'lod'
    c.write_text(STUBS+view_type+'\n'+view_function+'\n'+cpu_selection+'\n'+glsl+'\n'+culling+'\n'+TEST)
    subprocess.run(['cc','-std=c99','-O2','-Wall','-Wextra','-Werror',str(c),'-lm','-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
