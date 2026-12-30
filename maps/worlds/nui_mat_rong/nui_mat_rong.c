// Động Long Quang. SW and NE portals follow the published orientation.
// The ridge, river, approach and wall profiles are inferred rather than surveyed.

#include "maps/worlds/nui_mat_rong/nui_mat_rong.h"

#include "environment/environment_system.h"
#include "environment/env_shadow.h"
#include "maps/map_manager.h"
#include "maps/toolkit/map_props.h"
#include "maps/toolkit/map_karst.h"
#include "maps/toolkit/map_village_kit.h"
#include "raymath.h"
#include "rlgl.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#define NMR_GRID_MIN    (-360.0f)
#define NMR_GRID_MAX    ( 360.0f)
#define NMR_GRID_N      241
#define HMR_CAVE_FLOOR  22.0f
#define HMR_RIVER_Y     1.60f

static const MapKarst kLongQuang = {{0,HMR_CAVE_FLOOR,0},{0.70710678f,-0.70710678f},30,11.4f,15.5f};
static float s_heights[NMR_GRID_N][NMR_GRID_N];
static bool s_heightsReady;

static const MapLightingPhase kNmrLighting[1] = {
    {
        .sky = {160, 192, 210, 255}, .propTint = {248, 242, 224, 255},
        .ambient = {164, 178, 192, 255}, .sun = {255, 236, 196, 255},
        .sunDirection = {0.55f, -0.62f, -0.56f}, .direct = 1.0f,
        .fogNear = 90.0f, .fogFar = 310.0f, .fogDensity = 0.0042f, .fogCoverage = 0.38f,
        .post = {.enabled = true, .exposure = 1.02f, .contrast = 1.05f, .saturation = 1.00f,
                 .bloomIntensity = 0.16f, .bloomThreshold = 1.24f, .bloomKnee = 0.34f, .bloomScatter = 0.54f,
                 .hueRestore = 0.18f, .highlightProtection = 0.54f, .gtaoStrength = 0.54f,
                 .shadowTint = {0.92f, 0.98f, 1.06f}, .highlightTint = {1.06f, 1.01f, 0.92f}, .gtaoTint = {0.72f, 0.76f, 0.64f}},
        .night = 0.0f, .moonOcclusion = 0.0f, .godRay = 0.68f, .cloud = 0.40f, .mist = 0.95f,
    },
};

static Model s_terrain;
static Texture2D s_terrainGrain;
static MapSurfaceShader s_terrainShader;
static MapSurfaceShader s_staticShader;
static MapSurfaceShader s_batchShader;
static MapSurfaceShader s_treeShader;
static MapRockSystem s_rocks;
static MapTreeSystem s_forest;
static MapShrubSystem s_brush;
static MapLandmarkTree s_landmarks[2];
static MapWaterSurface s_songMa;
static MapSkyDome s_sky;
static MapMistSystem s_mist;
static MapLightingController s_lighting;
static VillageScene s_scene;
static Vector3 s_focus;
static Camera3D s_camera;
static bool s_cameraValid;
static bool s_ready;
static float s_time;

static float NmrSmooth(float e0, float e1, float v)
{
    const float t = Clamp((v - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float NmrHash(uint32_t s)
{
    s ^= s >> 16; s *= 0x7feb352du; s ^= s >> 15; s *= 0x846ca68bu; s ^= s >> 16;
    return (float)(s & 0x00FFFFFFu) / 16777215.0f;
}

static inline void HmrCaveCoords(float x, float z, float *along, float *perp)
{
    *along = x*kLongQuang.axis.x + z*kLongQuang.axis.y;
    *perp  = z*kLongQuang.axis.x - x*kLongQuang.axis.y;
}

// Dense one-metre grid through the passage and stairway. Coarser samples
// beyond the foot of the ridge leave room for both banks and the skyline.
static float NmrCoordinate(int i)
{
    const float d = i-(NMR_GRID_N-1)*0.5f;
    return d + copysignf(fmaxf(0,fabsf(d)-70)*4.8f,d);
}

static float NmrGridIndex(float x)
{
    const float d = fabsf(x);
    return Clamp(120 + copysignf(fminf(d,70)+fmaxf(0,d-70)/5.8f,x),0,NMR_GRID_N-1);
}

enum { NMR_STEPS = 92 };
static float NmrTrail(float a)
{
    return 1.88f*sinf((a+68)*0.143f)*NmrSmooth(-68,-58,a)*(1-NmrSmooth(-36,-24,a));
}

static float NmrStairHeight(float a)
{
    return Lerp(4.2f,HMR_CAVE_FLOOR,Clamp((a+68)/44,0,1));
}

static float NmrBed(float x, float z)
{
    float a,b;
    HmrCaveCoords(x,z,&a,&b);
    const float wave = sinf(0.042f*b+0.8f)+0.3f*cosf(0.126f*b);
    const float nearBank = 44+5*wave;
    const float farBank = 145+12*sinf(0.027f*b)+7*wave;
    const float bank = NmrSmooth(nearBank-7,nearBank+10,a)*(1-NmrSmooth(farBank-9,farBank+8,a));
    const float river = bank*(1-NmrSmooth(235,270,fabsf(b)));
    const float plain = 3.8f + 0.6f*cosf(0.053f*a+0.024f*b) + 0.32f*sinf(0.16f*b);
    const float pearl = (47+4.2f*sinf(0.22f*b+0.11f*a)+2.7f*cosf(0.38f*a-0.17f*b))*
        (1-NmrSmooth(0.06f,1,hypotf((a-203)/53,(b+21+4*wave)/49)));
    const float distant = NmrSmooth(182,280,hypotf(a,b))*
        (27+12*sinf(0.035f*b)+8*cosf(0.075f*a)+3*sinf(0.15f*(b-a)));
    float y = plain + pearl + distant;
    const float head = 1-NmrSmooth(0.12f,1.02f,hypotf((a+10)/66,b/86));
    const float flank = 1-NmrSmooth(0.10f,1,hypotf((a+1)/27,(fabsf(b)-20)/25));
    const float rock = 0.78f*sinf(b*0.41f+a*0.27f)+0.50f*cosf(a*0.75f-b*0.17f);
    y += (head*(22+rock)+flank*(10.5f+rock))*(1-NmrSmooth(24,nearBank,a));
    y = Lerp(y,-2.4f,river);

    // The river-facing ledge breaks into a steep apron immediately beyond the eye.
    const float drop = NmrSmooth(16.5f,34+2*wave,a)*(1-NmrSmooth(5,16,fabsf(b)));
    y = Lerp(y,plain+rock*0.35f,drop*(1-NmrSmooth(34,nearBank,a)));
    const float bench = NmrSmooth(-33,-24,a)*(1-NmrSmooth(16.5f,23,a));
    y = Lerp(y,HMR_CAVE_FLOOR,bench*(1-NmrSmooth(4.4f,13.0f,fabsf(b))));
    const float trail = NmrSmooth(-75,-68,a)*(1-NmrSmooth(-24,-20,a));
    const float distance = fabsf(b-NmrTrail(a));
    // Recess the grid under treads, including the two approach transitions.
    const float sink = 0.22f*NmrSmooth(-69,-66,a)*(1-NmrSmooth(-26,-23,a));
    return Lerp(y,NmrStairHeight(a)-sink,trail*(1-NmrSmooth(3,10,distance)));
}

// Match the diagonal used by NmrCreateTerrain, including dry banks.
static float NmrHeight(float x, float z)
{
    if (!s_heightsReady) return NmrBed(x,z);
    const float u=NmrGridIndex(x), v=NmrGridIndex(z);
    const int i=(int)fminf(u,NMR_GRID_N-2), j=(int)fminf(v,NMR_GRID_N-2);
    const float dx=u-i, dz=v-j;
    const float a=s_heights[j][i], b=s_heights[j][i+1];
    const float d=s_heights[j+1][i], e=s_heights[j+1][i+1];
    return dx+dz<=1 ? a+dx*(b-a)+dz*(d-a) : e+(1-dx)*(d-e)+(1-dz)*(b-e);
}

static float NmrWalkHeight(float x,float z)
{
    float a,b;
    HmrCaveCoords(x,z,&a,&b);
    if (a>=-68 && a<=-24 && fabsf(b-NmrTrail(a))<1.46f) {
        float step = floorf((a+68)*NMR_STEPS/44);
        return NmrStairHeight(-68+(step+1)*44/NMR_STEPS)+0.035f;
    }
    if (fabsf(a)<=15 && fabsf(b)<3.1f) return HMR_CAVE_FLOOR+0.032f;
    return NmrHeight(x,z);
}

static float NmrHeightCb(float x, float z, void *ctx)
{
    (void)ctx;
    return NmrHeight(x, z);
}

bool SampleGroundSurfaceNuiMatRongMap(float x, float z, Vector3 *outPosition, Vector3 *outNormal)
{
    const float y = NmrWalkHeight(x,z);
    if (outPosition) *outPosition = (Vector3){x, y, z};
    if (outNormal) {
        const float dx = NmrHeight(x + 0.8f, z) - NmrHeight(x - 0.8f, z);
        const float dz = NmrHeight(x, z + 0.8f) - NmrHeight(x, z - 0.8f);
        *outNormal = Vector3Normalize((Vector3){-dx, 1.6f, -dz});
    }
    return true;
}

float GetGroundHeightNuiMatRongMap(float x, float z)
{
    return NmrWalkHeight(x,z);
}

static Vector3 NmrGrounded(float x, float z)
{
    return (Vector3){x, NmrHeight(x, z), z};
}

bool GetWaterInfoNuiMatRongMap(float x, float z, float *outSurfaceY, float *outWaterDepth)
{
    if (fabsf(x)>NMR_GRID_MAX || fabsf(z)>NMR_GRID_MAX) return false;
    const float depth = HMR_RIVER_Y-NmrHeight(x,z);
    if (depth<=0) return false;
    if (outSurfaceY) *outSurfaceY = HMR_RIVER_Y;
    if (outWaterDepth) *outWaterDepth = depth;
    return true;
}

void SetWaterInteractorNuiMatRongMap(Vector3 position, Vector3 velocity, float radius)
{
    if (!s_songMa.ready) return;
    float surfY = 0.0f, depth = 0.0f;
    float sub = (GetWaterInfoNuiMatRongMap(position.x, position.z, &surfY, &depth) && depth > 0.01f)
                    ? Clamp((surfY + 0.25f - position.y) / 0.60f, 0.0f, 1.0f)
                    : 0.0f;
    MapProp_SetWaterInteractor(&s_songMa, position, velocity, radius, sub);
}

void AddWaterRippleNuiMatRongMap(Vector3 position, float radius, float intensity)
{
    if (s_songMa.ready) MapProp_AddWaterRipple(&s_songMa, position, radius, intensity);
}

void NuiMatRong_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY)
{
    if (!pos) return;
    (void)stepHeight;
    MapKarst_Resolve(&kLongQuang,pos,agentRadius);
    if (inOutGroundY) *inOutGroundY=NmrWalkHeight(pos->x,pos->z);
}

static Color NmrTerrainColor(float x, float y, float z, Vector3 normal)
{
    float along, perp;
    HmrCaveCoords(x, z, &along, &perp);
    const float grain = Clamp(0.5f + 0.18f * sinf(x * 0.08f + z * 0.05f) + 0.14f * cosf(z * 0.09f - x * 0.06f), 0.0f, 1.0f);
    const float slope = 1.0f - normal.y;
    const float cliff = NmrSmooth(0.16f, 0.42f, slope);
    Color grass = ColorLerp((Color){66, 102, 56, 255}, (Color){104, 124, 70, 255}, grain);
    const Color limestone = ColorLerp((Color){114, 118, 110, 255}, (Color){154, 152, 140, 255}, grain);
    Color col = ColorLerp(grass, limestone, cliff * 0.90f);
    // Cave stone floor shading inside Động Long Quang
    const float wear=(1-NmrSmooth(1.8f,5.5f,fabsf(perp-NmrTrail(along))))*
                     NmrSmooth(-74,-66,along)*(1-NmrSmooth(17,24,along));
    col = ColorLerp(col, (Color){139,132,115,255}, wear);
    // Riverbank alluvial sand
    if (y < HMR_RIVER_Y + 0.9f) {
        col = ColorLerp(col, (Color){142, 132, 106, 255}, 0.65f);
    }
    return col;
}

static Model NmrCreateTerrain(void)
{
    for (int r=0; r<NMR_GRID_N; ++r)
        for (int c=0; c<NMR_GRID_N; ++c)
            s_heights[r][c] = NmrBed(NmrCoordinate(c),NmrCoordinate(r));
    s_heightsReady=true;
    Mesh mesh = {0};
    mesh.vertexCount = NMR_GRID_N * NMR_GRID_N;
    mesh.triangleCount = 2 * (NMR_GRID_N - 1) * (NMR_GRID_N - 1);
    mesh.vertices = MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.texcoords = MemAlloc((unsigned int)mesh.vertexCount * 2u * sizeof(float));
    mesh.normals = MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.colors = MemAlloc((unsigned int)mesh.vertexCount * 4u);
    mesh.indices = MemAlloc((unsigned int)mesh.triangleCount * 3u * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.texcoords || !mesh.normals || !mesh.colors || !mesh.indices) {
        MemFree(mesh.vertices);
        MemFree(mesh.texcoords);
        MemFree(mesh.normals);
        MemFree(mesh.colors);
        MemFree(mesh.indices);
        s_heightsReady=false;
        return (Model){0};
    }
    for (int r = 0; r < NMR_GRID_N; ++r) {
        for (int c = 0; c < NMR_GRID_N; ++c) {
            const int i = r * NMR_GRID_N + c;
            const float x = NmrCoordinate(c);
            const float z = NmrCoordinate(r);
            Vector3 pos, norm;
            SampleGroundSurfaceNuiMatRongMap(x, z, &pos, &norm);
            pos.y = s_heights[r][c];
            const Color col = NmrTerrainColor(x, pos.y, z, norm);
            mesh.vertices[i * 3] = pos.x; mesh.vertices[i * 3 + 1] = pos.y; mesh.vertices[i * 3 + 2] = pos.z;
            mesh.texcoords[i * 2] = (x - NMR_GRID_MIN) / (NMR_GRID_MAX - NMR_GRID_MIN);
            mesh.texcoords[i * 2 + 1] = (z - NMR_GRID_MIN) / (NMR_GRID_MAX - NMR_GRID_MIN);
            mesh.normals[i * 3] = norm.x; mesh.normals[i * 3 + 1] = norm.y; mesh.normals[i * 3 + 2] = norm.z;
            mesh.colors[i * 4] = col.r; mesh.colors[i * 4 + 1] = col.g; mesh.colors[i * 4 + 2] = col.b; mesh.colors[i * 4 + 3] = 255;
        }
    }
    unsigned short *idx = mesh.indices;
    for (int r = 0; r < NMR_GRID_N - 1; ++r) {
        for (int c = 0; c < NMR_GRID_N - 1; ++c) {
            const unsigned short a = (unsigned short)(r * NMR_GRID_N + c);
            const unsigned short b = (unsigned short)(a + 1);
            const unsigned short d = (unsigned short)(a + NMR_GRID_N);
            const unsigned short e = (unsigned short)(d + 1);
            *idx++ = a; *idx++ = d; *idx++ = b;
            *idx++ = b; *idx++ = d; *idx++ = e;
        }
    }
    UploadMesh(&mesh, false);
    return LoadModelFromMesh(mesh);
}

// ============================================================================
// Hang Mắt Rồng (Động Long Quang) — Walkable 3D Limestone Vaulted Through-Cave
// ============================================================================

// A hand-drawn reading of the recorded byline 天南洞主. Keep the strokes
// on a single planar bay of the left wall, without a separate plaque.
static void NmrByline(Color tint)
{
    static const unsigned char strokes[][5] = {
        {0,2,1,8,1},{0,1,4,9,4},{0,5,1,5,4},{0,5,4,4,7},{0,4,7,1,9},
        {0,5,4,7,7},{0,7,7,9,9},
        {1,1,1,9,1},{1,5,0,5,3},{1,1,3,1,9},{1,1,3,9,3},{1,9,3,9,9},
        {1,9,9,8,8},{1,3,4,4,5},{1,7,4,6,5},{1,3,5,7,5},{1,3,7,7,7},{1,5,5,5,9},
        {2,0,1,2,2},{2,0,4,2,5},{2,0,9,2,6},{2,3,1,3,9},{2,3,1,9,1},
        {2,9,1,9,9},{2,9,9,8,8},{2,4,3,8,3},{2,5,5,5,7},{2,5,5,7,5},{2,7,5,7,7},{2,5,7,7,7},
        {3,4,0,5,1},{3,2,2,8,2},{3,2,5,8,5},{3,5,2,5,9},{3,1,9,9,9}
    };
    const Vector2 uv = {0};
    for (size_t i=0; i<sizeof(strokes)/sizeof(strokes[0]); ++i) {
        const unsigned char *s=strokes[i];
        const float x=-8.89f+0.029f*s[1], y=2.10f-0.35f*s[0]-0.029f*s[2];
        const float dx=0.029f*(s[3]-s[1]), dy=0.029f*(s[2]-s[4]);
        const float w=(0.011f+0.004f*NmrHash(i))/hypotf(dx,dy);
        const float nx=-dy*w, ny=dx*w;
        for (int layer=0; layer<2; ++layer) {
            const float h=y-(layer ? 0 : 0.007f), inset=layer ? 0.006f : 0.003f;
            const Color col=ColorTint(layer ? (Color){42,39,34,255} : (Color){163,155,134,255},tint);
            Vector3 a=MapKarst_WallPoint(&kLongQuang,x-nx,-1,h-ny,inset);
            Vector3 b=MapKarst_WallPoint(&kLongQuang,x+dx-nx,-1,h+dy-ny,inset);
            Vector3 c=MapKarst_WallPoint(&kLongQuang,x+dx+nx,-1,h+dy+ny,inset);
            Vector3 d=MapKarst_WallPoint(&kLongQuang,x+nx,-1,h+ny,inset);
            VillageBake_EmitQuad((Texture2D){0},false,a,uv,col,b,uv,col,c,uv,col,d,uv,col);
        }
    }
}

static void DrawHangMatRongVault(void)
{
    MapKarst_Draw(&kLongQuang,s_lighting.current.propTint,false);
    // Interlock ledges with the two cliff faces. The innermost blocks
    // stop short of the passage, leaving the sightline through both eyes.
    for (int i=0; i<28; ++i) {
        const float along=(i&1 ? 1 : -1)*(15+1.3f*NmrHash(i+182u));
        const float across=(i&2 ? 1 : -1)*(5.3f+1.38f*(i/4));
        Vector3 base=MapKarst_Point(&kLongQuang,along,across,0);
        base.y=NmrHeight(base.x,base.z)-2.6f;
        const float h=3.8f+4.7f*NmrHash(i+462u);
        const float w=2.3f+1.5f*NmrHash(i+585u);
        const Color stone=ColorLerp((Color){186,184,171,255},(Color){124,143,95,255},NmrHash(381u+i));
        MapKarst_Outcrop(base,(Vector3){w,h,w*0.92f},i*7.1f,ColorTint(stone,s_lighting.current.propTint));
    }
    if (!VillageBake_IsShadow()) NmrByline(s_lighting.current.propTint);
}

static void DrawHangMatRongStairs(void)
{
    const Texture2D tex = VillageBake_IsShadow() ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_KARST);
    const Color tint = s_lighting.current.propTint;
    const Color side = ColorTint((Color){118,123,110,255},tint);
    for (int i=0; i<NMR_STEPS; ++i) {
        const float a = -68.0f+44.0f*i/NMR_STEPS, b = -68.0f+44.0f*(i+1)/NMR_STEPS;
        const float y = NmrStairHeight(b)+0.035f-HMR_CAVE_FLOOR;
        const float y0 = NmrStairHeight(a)+0.035f-HMR_CAVE_FLOOR;
        const float w = 1.48f+0.10f*NmrHash(510u+i);
        const float v = i*0.19f;
        const Color top = ColorTint(ColorLerp((Color){157,154,139,255},(Color){202,193,166,255},NmrHash(412u+i)),tint);
        const Vector3 l=MapKarst_Point(&kLongQuang,a,NmrTrail(a)-w,y);
        const Vector3 r=MapKarst_Point(&kLongQuang,a,NmrTrail(a)+w,y);
        const Vector3 p=MapKarst_Point(&kLongQuang,b,NmrTrail(b)-w,y);
        const Vector3 q=MapKarst_Point(&kLongQuang,b,NmrTrail(b)+w,y);
        const Vector3 lowL={l.x,y0+HMR_CAVE_FLOOR,l.z}, lowR={r.x,y0+HMR_CAVE_FLOOR,r.z};
        VillageBake_EmitQuad(tex,false,l,(Vector2){0,v},top,r,(Vector2){1,v},top,
                             q,(Vector2){1,v+0.19f},top,p,(Vector2){0,v+0.19f},top);
        VillageBake_EmitQuad(tex,false,lowL,(Vector2){0,v},side,lowR,(Vector2){1,v},side,
                             r,(Vector2){1,v+0.1f},side,l,(Vector2){0,v+0.1f},side);
        for (int edge=0; edge<2; ++edge) {
            Vector3 u=edge?r:p, t=edge?q:l;
            Vector3 footU={u.x,u.y-0.69f,u.z}, footT={t.x,t.y-0.69f,t.z};
            VillageBake_EmitQuad(tex,false,u,(Vector2){0,v},side,footU,(Vector2){0,v+0.3f},side,
                                 footT,(Vector2){0.3f,v+0.3f},side,t,(Vector2){0.3f,v},side);
        }
    }
}

static void NmrCreateRocks(void)
{
    s_rocks = MapProp_CreateRockSystem("assets/textures/rock_diffuse.png",
                                       "assets/textures/rock_normal.png",
                                       "assets/textures/rock_roughness.png", 300);
    // Broad natural limestone karst boulders clothing the Hàm Rồng headland & river cliff
    for (int i = 0; i < 110; ++i) {
        const uint32_t s = 5100u + (uint32_t)i * 41u;
        const float x = Lerp(-115.0f, 95.0f, NmrHash(s));
        const float z = Lerp(-95.0f, 115.0f, NmrHash(s + 11u));
        float along, perp;
        HmrCaveCoords(x, z, &along, &perp);
        // Keep the cave interior, both mouths, and SW staircase completely clear
        if (along > -68.0f && along < 28.0f && fabsf(perp) < 8.5f) continue;
        if (along > 52.0f) continue;
        Vector3 p = NmrGrounded(x, z);
        const float r = 1.6f + 3.4f * NmrHash(s + 23u);
        const float h = r * (0.55f + 0.35f * NmrHash(s + 31u));
        MapProp_AddGroundedRock(&s_rocks, p, r, h, 360.0f * NmrHash(s + 41u),
                            i%3 ? MAP_ROCK_BOULDER : MAP_ROCK_SLATE, NmrHeightCb, NULL);
    }
    for (int i=0; i<26; ++i) {
        Vector3 p=MapKarst_Point(&kLongQuang,172+32*NmrHash(831u+i),-54+70*NmrHash(451u+i),0);
        p=NmrGrounded(p.x,p.z);
        const float r=3+4*NmrHash(i+13u), h=4+5*NmrHash(i+39u);
        MapProp_AddGroundedRock(&s_rocks,p,r,h,360*NmrHash(i+370u),
                            i%3 ? MAP_ROCK_SLATE : MAP_ROCK_BOULDER, NmrHeightCb, NULL);
    }
    for (int i=0; i<164; ++i) {
        const int side = (i&1) ? 1 : -1;
        const float t=NmrHash(443u+i);
        const float a=Lerp(-68,28,t);
        const bool portal = fabsf(a)<19;
        const float radius = (portal ? 1.1f : 0.16f)+NmrHash(i+243u)*(portal ? 2.1f : 0.66f);
        const float b=NmrTrail(a)+side*((portal ? 3.6f : 1.82f)+radius*1.4f+NmrHash(906u+i)*(portal ? 7 : 4));
        const Vector3 point=MapKarst_Point(&kLongQuang,a,b,0);
        Vector3 p=NmrGrounded(point.x,point.z);
        const float h=radius*(0.54f+0.56f*NmrHash(i+837u));
        MapProp_AddGroundedRock(&s_rocks,p,radius,h,360*NmrHash(i),
                            i%3 ? MAP_ROCK_BOULDER : MAP_ROCK_SLATE, NmrHeightCb, NULL);
    }
}

static void NmrCreateForest(void)
{
    enum { LOCAL = 260, BANK = 280, TRAIL = 70 };
    MapTreePlacement *trees = MemAlloc((LOCAL+BANK+TRAIL) * sizeof(MapTreePlacement));
    if (!trees) return;
    int count = 0;
    for (int i = 0; i < 760 && count < LOCAL; ++i) {
        const uint32_t s = 7701u + (uint32_t)i * 53u;
        const float x = Lerp(-140.0f, 110.0f, NmrHash(s));
        const float z = Lerp(-110.0f, 140.0f, NmrHash(s + 7u));
        float along, perp;
        HmrCaveCoords(x, z, &along, &perp);
        if (along > -70.0f && along < 30.0f && fabsf(perp) < 12.5f) continue;
        if (along > 40.0f) continue;
        Vector3 pos, norm;
        SampleGroundSurfaceNuiMatRongMap(x, z, &pos, &norm);
        if (norm.y < 0.70f || pos.y < HMR_RIVER_Y + 1.0f) continue;
        const float scale = 0.88f + 0.55f * NmrHash(s + 19u);
        trees[count++] = (MapTreePlacement){
            .position = pos, .scaleXZ = scale, .scaleY = scale * (0.92f + 0.22f * NmrHash(s + 23u)),
            .rotationDeg = 360.0f * NmrHash(s + 29u), .phase = NmrHash(s + 37u),
            .canopyTint = ColorLerp((Color){196, 214, 186, 255}, (Color){236, 240, 214, 255}, NmrHash(s + 43u)),
            .archetype = (s % 5u == 0) ? MAP_TREE_BAMBOO : ((s % 2u == 0) ? MAP_TREE_VALLEY_BROADLEAF : MAP_TREE_MEADOW_OAK),
        };
    }
    for (int i=0; i<BANK+TRAIL; ++i) {
        const float a=i<BANK ? Lerp(151,230,NmrHash(170u+i)) : Lerp(-67,-22,NmrHash(378u+i));
        const float b=i<BANK ? Lerp(-116,116,NmrHash(477u+i)) :
                        NmrTrail(a)+((i&1)?1:-1)*(4.2f+6*NmrHash(420u+i));
        Vector3 p=MapKarst_Point(&kLongQuang,a,b,0);
        p=NmrGrounded(p.x,p.z);
        if (p.y < HMR_RIVER_Y+0.7f) continue;
        p.y -= 0.20f;
        const float scale=(i<BANK ? 0.9f : 0.59f)+NmrHash(146u+i)*0.64f;
        trees[count++]=(MapTreePlacement){.position=p,.scaleXZ=scale,.scaleY=scale,
            .rotationDeg=360*NmrHash(i),.phase=NmrHash(26u+i),
            .canopyTint={183,204,145,255},.archetype=i%4 ? MAP_TREE_VALLEY_BROADLEAF : MAP_TREE_BAMBOO};
    }
    s_forest = MapProp_CreateTreeSystem(trees, count, NULL, (Vector3){0}, 280.0f);
    MemFree(trees);

    // Low clusters on the approach, around both lips and on the exposed bank.
    enum { BRUSH_COUNT = 340 };
    MapShrubPlacement *brush=MemAlloc(BRUSH_COUNT*sizeof(*brush));
    if (!brush) return;
    int n=0;
    for (int i=0; i<BRUSH_COUNT; ++i) {
        const int clump=i/4;
        const float a=(i>=238 ? ((clump&2) ? 18.6f : -18.6f) :
                       i<148 ? Lerp(-67,-18,NmrHash(clump+990u)) :
                               Lerp(16,34,NmrHash(clump+310u)))+2*sinf(2.31f*i);
        if (fabsf(a)<16) continue;
        const float b=NmrTrail(a)+(clump%2 ? 1 : -1)*
                      (2.6f+NmrHash(clump+545u)*(i>=238 ? 15 : 7.2f)+NmrHash(i+330u)*1.9f);
        Vector3 p=MapKarst_Point(&kLongQuang,a,b,0);
        p.y=NmrHeight(p.x,p.z)-0.12f;
        const float scale=0.52f+NmrHash(i+341u)*1.2f;
        brush[n++]=(MapShrubPlacement){.position=p,.scaleXZ=scale,.scaleY=scale*0.79f,
            .rotationDeg=360*NmrHash(i+32u),.phase=NmrHash(i+654u),.archetype=MAP_SHRUB_LUSH_AZALEA,
            .foliageTint={158,191,124,255},.accentTint={163,156,105,255}};
    }
    s_brush=MapProp_CreateShrubSystem(brush,n,NULL,(Vector3){0},120);
    MemFree(brush);
}

static void DrawNmrGroupCb(void *idxPtr);

static const VillageSceneGroup kNmrGroups[] = {
    {{{-36, 18, -36}, {36, 44, 36}}, DrawNmrGroupCb, NULL, (void *)(intptr_t)0, {0.0f, 23.8f, 0.0f, 0.0f}},
    {{{-60, 2, -32},  {34, 30, 60}}, DrawNmrGroupCb, NULL, (void *)(intptr_t)1, {16.0f, 23.2f, -16.0f, -16.0f}},
};

enum { NMR_GROUP_COUNT = (int)(sizeof(kNmrGroups) / sizeof(kNmrGroups[0])) };

static void DrawNmrGroupCb(void *idxPtr)
{
    static void (*const kFns[NMR_GROUP_COUNT])(void) = {
        DrawHangMatRongVault, DrawHangMatRongStairs,
    };
    const int idx = (int)(intptr_t)idxPtr;
    if (idx >= 0 && idx < NMR_GROUP_COUNT && kFns[idx]) kFns[idx]();
}

static void NmrSyncVillageContext(bool shadowPass)
{
    const VillageKitContext ctx = {
        .propTint = s_lighting.current.propTint,
        .nightFactor = s_lighting.current.night,
        .timeSec = s_time,
        .shadowPass = shadowPass,
        .sunDirection = s_lighting.current.sunDirection,
        .directLight = s_lighting.current.direct,
    };
    VillageKit_SetContext(&ctx);
}

static void NmrBeforeBakeCb(bool shadowPass, void *ctx)
{
    (void)ctx;
    NmrSyncVillageContext(shadowPass);
}

static void NmrDrawCasters(Shader depth, bool staticPass)
{
    if (!s_ready || depth.id == 0) return;
    NmrSyncVillageContext(true);
    const Matrix lightVP = EnvShadow_GetActiveLightVP();
    VillageScene_DrawShadowCasters(&s_scene, depth, staticPass, lightVP, s_staticShader.shader.id != 0);
    for (int i = 0; i < 2; ++i) {
        if (MapProp_IsBoxInLight(s_landmarks[i].bounds, lightVP))
            MapProp_DrawLandmarkTree(&s_landmarks[i], WHITE, (Shader){0}, depth, staticPass);
    }
    MapProp_DrawRockSystemShadowCasters(&s_rocks, depth);
    if (!staticPass && s_brush.ready)
        MapProp_DrawShrubShadowCasters(&s_brush,(Vector3){0},s_time,(Vector2){0.72f,0.45f},0.16f);
    if (s_forest.ready) MapProp_DrawTreeSystemShadowCasters(&s_forest, depth, s_time, (Vector2){0.72f, 0.45f}, 0.24f);
}

static void NmrShadowCasterCb(Shader depth, void *user)
{
    (void)user;
    NmrDrawCasters(depth, false);
}

void NuiMatRong_PrepareFrame(Camera3D camera)
{
    s_camera = camera;
    s_cameraValid = true;
    for (int i = 0; i < 2; ++i) MapProp_PrepareLandmarkTree(&s_landmarks[i], camera);
    EnvShadow_SetFocus(camera.target, 34.0f);
    VillageScene_Sync(&s_scene, &s_lighting, NULL, NULL, NmrBeforeBakeCb, NULL);
    if (s_ready && EnvShadow_NeedsStaticCapture()) {
        EnvShadow_BeginStaticCapture((Vector3){0.0f, 24.0f, 0.0f}, 110.0f);
        if (EnvShadow_IsCapturing()) {
            NmrDrawCasters(EnvShadow_GetDepthShader(), true);
            EnvShadow_EndStaticCapture();
        }
    }
    if (s_brush.ready) MapProp_PrepareShrubSystem(&s_brush,(Vector3){0});
    if (s_forest.ready) MapProp_PrepareTreeSystem(&s_forest, camera);
}

void InitNuiMatRongMap(void)
{
    UnloadNuiMatRongMap();
    VillageKit_Init();
    VillageScene_Init(&s_scene, kNmrGroups, NMR_GROUP_COUNT);
    s_terrainShader = MapSurface_LoadShader("#define MAP_SURFACE_TERRAIN 1\n", false);
    s_staticShader  = MapSurface_LoadShader("#define MAP_SURFACE_VILLAGE 1\n", false);
    s_batchShader   = MapSurface_LoadShader("#define MAP_SURFACE_BATCH 1\n", true);
    s_treeShader    = MapSurface_LoadShader("#define MAP_SURFACE_TREE 1\n", false);

    s_terrain = NmrCreateTerrain();
    s_ready = s_terrain.meshCount > 0;
    s_time = 0.0f;

    // Spawn at foot of the SW carved staircase looking up at the Southwest Dragon Eye mouth!
    s_focus = NmrGrounded(-49.0f,49.0f);
    s_cameraValid = false;

    if (s_ready) {
        s_terrainGrain = MapProp_BakeTerrainMaskTexture(&(MapTerrainMaskBakeConfig){
            .width = 1024, .height = 1024,
            .minX = NMR_GRID_MIN, .maxX = NMR_GRID_MAX, .minZ = NMR_GRID_MIN, .maxZ = NMR_GRID_MAX,
            .grainImagePath = "assets/textures/grass_ground_diffuse.png",
        });
        if (s_terrainGrain.id && s_terrain.materialCount > 0)
            SetMaterialTexture(&s_terrain.materials[0], MATERIAL_MAP_DIFFUSE, s_terrainGrain);

        NmrCreateRocks();
        NmrCreateForest();
        // Ancient banyans framing the SW staircase base & NE cliffside terrace
        s_landmarks[0] = MapProp_BakeLandmarkTreeLods(NmrGrounded(-52.0f, 36.0f), (MapLandmarkTreeConfig){
            .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.05f, .seed = 3109u,
            .barkStyle = MAP_BARK_MOSSY, .sampleGroundY = NmrHeightCb,
        });
        s_landmarks[1] = MapProp_BakeLandmarkTreeLods(NmrGrounded(8.0f, -26.0f), (MapLandmarkTreeConfig){
            .style = MAP_LANDMARK_TREE_BANYAN, .scale = 0.95f, .seed = 6217u,
            .barkStyle = MAP_BARK_FURROWED, .sampleGroundY = NmrHeightCb,
        });
        // Broad Sông Mã river flowing past the Northeast cliff base of Hàm Rồng
        const Color riverShallow = {42, 92, 86, 255};
        const Color riverDeep = {10, 36, 44, 255};
        const Vector2 riverFlow = {0.42f, 0.42f};
        Model songMaMesh = MapProp_CreateDepthWaterGrid(
            -330.0f, 330.0f, -330.0f, 330.0f,
            6.0f, HMR_RIVER_Y, 1.2f,
            riverShallow, riverDeep, 4.0f, riverFlow, NmrHeightCb, NULL);
        MapWaterConfig river = MapProp_DefaultRiverWaterConfig(riverShallow, riverDeep, 4.0f, riverFlow, 8911u);
        river.waveHeight = 0.032f;
        river.opacityScale = 0.56f;
        s_songMa = MapProp_WrapDepthWaterModel(songMaMesh, river);
        s_sky = MapProp_CreateSkyDome();
        MapMist_Init(&s_mist);
        MapMist_AddVolume(&s_mist, (MapMistVolumeDesc){
            .position = {58.0f, 3.6f, -58.0f}, .extents = {72.0f, 3.0f, 72.0f},
            .color = {232, 238, 240, 255}, .density = 0.016f, .edgeSoftness = 0.72f,
            .advectSpeed = 0.14f, .advectNoiseScale = 0.20f, .advectStrength = 0.48f,
        });
    }

    MapManager_SetActiveMetadata(&(MapSpatialMetadata){
        .spawnPoint = s_focus,
        .arenaCenter = {0.0f, 0.0f, 0.0f},
        .arenaRadius = 155.0f,
        .hasPlayableRect = true,
        .minX = -150, .maxX = 150,
        .minZ = -150, .maxZ = 150,
    });
    MapManager_RegisterCollisionHooks("NUI_MAT_RONG", NuiMatRong_ResolveCollision);
    Environment_SetTimeOfDaySpeed(0.0f);
    MapLighting_Init(&s_lighting, kNmrLighting, 1);
    MapLighting_SetPhase(&s_lighting, 0, false, &s_sky);
    MapLighting_Apply(&s_lighting, &s_sky);
    VillageScene_Sync(&s_scene, &s_lighting, NULL, NULL, NmrBeforeBakeCb, NULL);
    EnvShadow_SetFocus(s_focus, 34.0f);
    if (s_ready) EnvShadow_SetMapCasterCallback(NmrShadowCasterCb, NULL);
}

void UpdateNuiMatRongMap(float dt)
{
    if (!s_ready || !isfinite(dt) || dt < 0.0f) return;
    s_time += dt;
    MapLighting_Update(&s_lighting, dt, &s_sky);
    if (s_songMa.ready) {
        MapProp_UpdateWaterSurface(&s_songMa, dt);
        MapProp_PrepareWaterSurface(&s_songMa);
    }
}

void DrawNuiMatRongMap(void)
{
    if (!s_ready) return;
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    const Color tint = s_lighting.current.propTint;
    const MapSurfaceLightingState surfaceState = MapLighting_GetSurfaceState(&s_lighting);
    const bool useBaked = (s_staticShader.shader.id != 0);

    VillageScene_DrawOpaque(&s_scene, eye, s_staticShader, &surfaceState, 0, useBaked);

    MapSurface_Begin(s_treeShader, &surfaceState, 0, false);
    for (int i = 0; i < 2; ++i) {
        if (MapProp_IsBoxVisible(s_landmarks[i].bounds))
            MapProp_DrawLandmarkTree(&s_landmarks[i], tint, s_treeShader.shader, (Shader){0}, false);
    }
    if (s_treeShader.shader.id) EndShaderMode();

    MapProp_DrawRockSystem(&s_rocks, false);

    MapSurface_Begin(s_terrainShader, &surfaceState, 0, false);
    const MapSurfaceTerrainParams tp = {
        .minX = NMR_GRID_MIN, .maxX = NMR_GRID_MAX, .minZ = NMR_GRID_MIN, .maxZ = NMR_GRID_MAX,
    };
    MapSurface_SetTerrainParams(s_terrainShader, &tp);
    if (s_terrain.materialCount > 0) s_terrain.materials[0].shader = s_terrainShader.shader;
    DrawModel(s_terrain, (Vector3){0}, 1.0f, tint);
    if (s_terrainShader.shader.id) EndShaderMode();

    NmrSyncVillageContext(false);
    VillageScene_DrawOverlayAndDynamic(&s_scene, s_staticShader, s_batchShader, &surfaceState, 0, useBaked);

    if (s_brush.ready) MapProp_DrawShrubSystem(&s_brush,(Vector3){0},s_time,(Vector2){0.72f,0.45f},0.16f);
    if (s_forest.ready) MapProp_DrawTreeSystem(&s_forest, s_time, (Vector2){0.72f, 0.45f}, 0.24f);
    MapProp_DrawSkyDome(&s_sky);
}

void DrawTransparentNuiMatRongMap(void)
{
    if (!s_ready) return;
    if (s_songMa.ready) MapProp_DrawWaterOverlay(&s_songMa, s_time);
}

void UnloadNuiMatRongMap(void)
{
    if (s_ready) {
        EnvShadow_SetMapCasterCallback(NULL, NULL);
        MapLighting_RestoreDefaults();
        MapMist_Unload(&s_mist);
        UnloadModel(s_terrain);
    }
    VillageScene_Unload(&s_scene);
    MapProp_UnloadSkyDome(&s_sky);
    for (int i = 0; i < 2; ++i) MapProp_UnloadLandmarkTree(&s_landmarks[i]);
    if (s_terrainGrain.id != 0) UnloadTexture(s_terrainGrain);
    s_terrainGrain = (Texture2D){0};
    MapProp_UnloadRockSystem(&s_rocks);
    MapProp_UnloadShrubSystem(&s_brush);
    s_brush=(MapShrubSystem){0};
    MapProp_UnloadTreeSystem(&s_forest);
    s_forest = (MapTreeSystem){0};
    MapProp_UnloadWaterSurface(&s_songMa);
    s_terrain = (Model){0};
    s_ready = false;
    s_heightsReady = false;

    s_cameraValid = false;
}
