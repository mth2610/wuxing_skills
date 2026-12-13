// maps/toolkit/map_village_kit.h
// Reusable, Map-Agnostic Vietnamese / Wuxia Rural Village Architecture & Prop Toolkit.
// 100% code-generated textured geometry (wall_wattle, roof_thatch, roof_tile, wood_plank,
// yard_earth, woven_mat, foundation_stone, split_bamboo) with directional face shading,
// rotation support (yawDeg), night window/lamp glow, and shadow-caster pass compatibility.
//
// Any map (bai_dau, song_quao, future Book II/III villages & towns) can include this header
// and place complete buildings, pavilions, gates, stalls, bridges, piers, and village props
// without duplicating geometry code.
#ifndef MAP_VILLAGE_KIT_H
#define MAP_VILLAGE_KIT_H

#include "maps/toolkit/map_props.h"
#include "raylib.h"
#include <stdbool.h>

typedef enum {
    VK_ROOF_THATCH = 0,     // Layered rural palm/straw thatch
    VK_ROOF_CLAY_TILE,      // Traditional curved clay tiles (ngói âm dương)
    VK_ROOF_DINH_CURVED     // Sweeping upturned communal-hall / gate eaves
} VillageKitRoofStyle;

typedef enum {
    VK_WALL_WATTLE = 0,     // Mud-and-wattle rural wall (vách đất)
    VK_WALL_TIMBER          // Dark plank timber wall (vách gỗ)
} VillageKitWallStyle;

typedef enum {
    VK_PAVING_DINH_FLAGSTONE = 0, // Large ancient mossy Thanh Hóa limestone slabs (đá tảng cổ)
    VK_PAVING_COURTYARD_BRICK     // Aged terracotta-slate courtyard paving (gạch bát tràng cổ)
} VillagePavingStyle;

typedef struct {
    Color propTint;         // Current lighting phase tint (e.g. s_lighting.current.propTint)
    float nightFactor;      // 0.0 (day) .. 1.0 (night) — drives warm window & lamp glow
    float timeSec;          // Elapsed map time — drives banner sway, skiff bobbing, lotus drift
    bool  shadowPass;       // True during depth-only shadow caster pass (skips flat ground decals)
} VillageKitContext;

typedef struct {
    Vector3             origin;         // World-space center at ground level (Y = ground height)
    float               yawDeg;         // Rotation around +Y (0 = front faces +Z)
    float               width;          // X span in meters (e.g. 7.0..10.5)
    float               depth;          // Z span in meters (e.g. 4.8..6.2)
    float               wallHeight;     // Wall height in meters (e.g. 2.15..2.65)
    VillageKitRoofStyle roofStyle;
    VillageKitWallStyle wallStyle;
    bool                hasVeranda;     // Front porch columns + eaves + stone pads
    bool                hasKitchenAnnex;// Side thatched lean-to kitchen on +X
    bool                hasYardApron;   // Swept earth courtyard pad in front (+Z)
    bool                hasStonePaving; // Ancient moss-grouted stone courtyard in front (+Z)
    bool                hasWaterJar;    // Veranda clay water jar (chum nước)
    bool                hasLamp;        // Warm night oil lamp on veranda
    bool                hasBackFence;   // Split-bamboo garden fence along rear & sides
    int                 bays;           // 1 = single cottage, 3 = traditional nhà ba gian
} VillageHouseSpec;

// --- Lifecycle & Frame State ---
// Safe to call repeatedly; loads shared textures via ResourceManager_LoadTexture once.
void VillageKit_Init(void);
void VillageKit_SetContext(const VillageKitContext *ctx);

// --- Reusable Architecture ---
void VillageKit_DrawHouse(const VillageHouseSpec *spec);
void VillageKit_AddHouseSolids(MapSolidColliderSet *solids, const VillageHouseSpec *spec);

void VillageKit_DrawPavilion(Vector3 origin, float yawDeg, float radius, float height, bool tiledRoof);
void VillageKit_DrawVillageGate(Vector3 origin, float yawDeg, float clearWidth, bool withFences);
void VillageKit_DrawMarketStall(Vector3 origin, float yawDeg, int variant);
void VillageKit_DrawFootbridge(Vector3 start, Vector3 end, float width, float archHeight);
void VillageKit_DrawRiverPier(Vector3 bankOrigin, float yawDeg, float length, float waterY, bool drawMooredSkiff);
void VillageKit_DrawRiverPierSkiff(Vector3 bankOrigin, float yawDeg, float length, float waterY);

// --- Reusable Code-Generated Village Props & Items ---
void VillageKit_DrawBambooFence(Vector3 a, Vector3 b, float height);
void VillageKit_DrawGourdTrellis(Vector3 center, float yawDeg, float width, float depth, float height, unsigned int seed);
void VillageKit_DrawGourdTrellisDynamic(Vector3 center, float yawDeg, float width, float depth, float height, unsigned int seed);
void VillageKit_DrawHaystack(Vector3 origin, float radius, float height);
void VillageKit_DrawOxCart(Vector3 origin, float yawDeg, bool loadedSacks);
void VillageKit_DrawStoneWell(Vector3 origin, float yawDeg);
void VillageKit_DrawWaterJar(Vector3 origin, float scale);
void VillageKit_DrawFestivalFlag(Vector3 origin, float height, Color bannerColor, float phase);
void VillageKit_DrawFirewoodStack(Vector3 origin, float yawDeg);
void VillageKit_DrawDryingRack(Vector3 origin, float yawDeg);
void VillageKit_DrawStoneLantern(Vector3 origin);
void VillageKit_DrawOilLamp(Vector3 origin);
void VillageKit_DrawBasketsCluster(Vector3 origin, unsigned int seed);
void VillageKit_DrawLotusCluster(Vector3 waterCenter, float radius, int count, unsigned int seed);
void VillageKit_DrawAncientPaving(Vector3 center, float yawDeg, float width, float depth,
                                  VillagePavingStyle style, unsigned int seed);
void VillageKit_DrawSteppingStones(Vector3 start, Vector3 end, int count, unsigned int seed);

// --- Static Architecture Mesh Baker (backend-agnostic GPU VBO cache) ---
typedef struct {
    Mesh      mesh;
    Texture2D texture;      // id == 0 uses default white texture
    bool      alphaBlended; // true for soft-edge ground aprons (sorted first)
} VillageBakedBucket;

typedef struct {
    VillageBakedBucket *buckets;
    int                 bucketCount;
    Mesh                shadowMesh;
    bool                opaqueReady;
    bool                shadowReady;
} VillageBakedGroup;

void VillageBake_Begin(bool shadowOnly);
void VillageBake_End(VillageBakedGroup *outGroup);
void VillageBake_Unload(VillageBakedGroup *group);
bool VillageBake_IsActive(void);
bool VillageBake_IsShadow(void);
void VillageBake_SetTransform(Matrix m);
void VillageBake_ClearTransform(void);

// Geometry emitters: capture into active bake buffer when baking, or fall back to immediate mode.
void VillageBake_EmitTri(Texture2D tex, bool alphaBlended,
                         Vector3 a, Vector2 uva, Color ca,
                         Vector3 b, Vector2 uvb, Color cb,
                         Vector3 c, Vector2 uvc, Color cc);
void VillageBake_EmitQuad(Texture2D tex, bool alphaBlended,
                          Vector3 a, Vector2 uva, Color ca,
                          Vector3 b, Vector2 uvb, Color cb,
                          Vector3 c, Vector2 uvc, Color cc,
                          Vector3 d, Vector2 uvd, Color cd);
void VillageBake_EmitCube(Vector3 center, float w, float h, float d, Color color);
void VillageBake_EmitCylinder(Vector3 pos, float rTop, float rBot, float height, int slices, Color color);
void VillageBake_EmitCylinderEx(Vector3 start, Vector3 end, float startR, float endR, int sides, Color color);
void VillageBake_EmitSphereEx(Vector3 center, float radius, int rings, int slices, Color color);

#endif // MAP_VILLAGE_KIT_H
