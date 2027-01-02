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
#include "maps/toolkit/map_bridge.h"
#include "raylib.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    VK_TEX_WALL = 0,
    VK_TEX_THATCH,
    VK_TEX_TILE,
    VK_TEX_PLANK,
    VK_TEX_MAT,
    VK_TEX_EARTH,
    VK_TEX_STONE,
    VK_TEX_BAMBOO,
    VK_TEX_FIRED_SQUARE,
    VK_TEX_BRICK_BOND,
    VK_TEX_TILE_NOSE,
    VK_TEX_LACQUER,
    VK_TEX_KARST,
    VK_TEX_RAMMED_EARTH,
    VK_TEX_BRONZE_PATINA,
    VK_TEX_CHAMPA_BRICK,
    VK_TEX_CHAMPA_SANDSTONE,
    VK_TEX_LATERITE,
    VK_TEX_COUNT
} VillageKitTexId;

typedef enum {
    VK_ROOF_THATCH = 0,     // Layered rural palm/straw thatch
    VK_ROOF_CLAY_TILE,      // Traditional curved clay tiles (ngói âm dương)
    VK_ROOF_DINH_CURVED,    // Sweeping upturned communal-hall / gate eaves
    VK_ROOF_INDIGO_TILE     // Slate-indigo weathered ward tiles (mái ngói màu chàm)
} VillageKitRoofStyle;

typedef enum {
    VK_WALL_WATTLE = 0,     // Mud-and-wattle rural wall (vách đất)
    VK_WALL_TIMBER          // Dark plank timber wall (vách gỗ)
} VillageKitWallStyle;

typedef enum {
    VK_PAVING_DINH_FLAGSTONE = 0, // Large ancient mossy Thanh Hóa limestone slabs (đá tảng cổ)
    VK_PAVING_COURTYARD_BRICK,    // Aged terracotta-slate courtyard paving (gạch bát tràng cổ)
    VK_PAVING_FIRED_SQUARE,       // Tight square courses on a level pad
    VK_PAVING_FIRED_DIAGONAL
} VillagePavingStyle;

// Built-stone material profile. Each profile reuses the SAME diffuse/normal/
// roughness texture set as the matching MapRockArchetype in the rock system
// (map_props_rocks.inl), so dressed stone (courtyard paving, plinths, stone
// lanterns, wells, stepping stones) and natural boulders/crags are one stone
// family: same grain, same repeat (2.63 m), and the same world-space
// RockSampleWeather field in map_surface.fs / prop_lit.fs. Tints compensate
// each rock diffuse's mean so profiles share one appearance target.
typedef enum {
    VK_STONE_LIMESTONE = 0, // Thanh Hóa blue-grey dressed limestone (default)
    VK_STONE_GRANITE,
    VK_STONE_SLATE,
    VK_STONE_SANDSTONE,
    VK_STONE_RIVER,
    VK_STONE_COUNT
} VillageStoneProfile;

typedef struct {
    VillageStoneProfile  profile;
    MapRockArchetype     archetype;      // matching natural-rock archetype
    const char          *diffusePath;    // identical paths to the rock system tables
    const char          *normalPath;
    const char          *roughnessPath;
    Color                baseTint;       // fresh dressed stone multiplier
    Color                darkTint;       // damp/shadowed dressed stone
    Color                mossTint;       // moss-stained stone
    Color                bleachedTint;   // sun-bleached slab
    float                texMeters;     // diffuse repeat in metres (matches prop_lit uvScale)
} VillageStoneMaterial;

// Set before VillageKit_Init/baking when possible. After init, reloads the
// VK_TEX_STONE texture; VillageScene rebakes because the profile is part of
// the bake key. Immediate draws pick the new texture up at once.
void VillageKit_SetStoneProfile(VillageStoneProfile profile);
VillageStoneProfile VillageKit_GetStoneProfile(void);
VillageStoneMaterial VillageKit_GetStoneMaterial(void);
// Enables per-primitive stone weathering for immediate (non-baked) draws made
// under a caller-owned MapSurface_Begin scope; pass NULL to clear. VillageScene
// sets this itself around its dynamic/fallback draws. Baked buckets carry
// their weathering strength from bake time and need no hook.
void VillageKit_SetStoneWeatherShader(const MapSurfaceShader *surface);

typedef struct {
    Color   propTint;       // Current lighting phase tint (e.g. s_lighting.current.propTint)
    float   nightFactor;    // 0.0 (day) .. 1.0 (night) — drives warm window & lamp glow
    float   timeSec;        // Elapsed map time — drives banner sway, skiff bobbing, lotus drift
    bool    shadowPass;     // True during depth-only shadow caster pass (skips flat ground decals)
    Vector3 sunDirection;   // Legacy light direction, preserved for callers
    float   directLight;    // Legacy direct strength, preserved for callers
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
void      VillageKit_Init(void);
void      VillageKit_SetContext(const VillageKitContext *ctx);
Texture2D VillageKit_GetTexture(VillageKitTexId id);
float     VillageKit_GetArchTexMeters(VillageKitTexId id);
Color     VillageKit_FaceTint(Color tint, Vector3 normal);

// --- Reusable Low-Level Architectural Primitives & Walkable Cutaway Halls ---
typedef enum {
    VK_HIP_ROOF_THATCH = 0,
    VK_HIP_ROOF_HOME,
    VK_HIP_ROOF_CLAY,
    VK_HIP_ROOF_DINH
} VillageHipRoofStyle;

typedef struct {
    float x, z;
    float width, depth, wallHeight;
    float doorX, doorWidth;
    float windowX, windowWidth;
    float groundY;
    bool  tiled;
} VillageHallSpec;

typedef bool (*VillageHallOpeningFn)(bool isShutter, Vector3 pos, float heading, Vector3 scale, void *ctx);

void VillageKit_DrawTexBox(VillageKitTexId tex, float x, float y, float z, float w, float h, float d, Color tint);
void VillageKit_DrawFinishBox(VillageKitTexId tex, float x, float y, float z, float w, float h, float d,
                              Color tint, Color fallback);
void VillageKit_DrawStoneRun(float x0, float z0, float x1, float z1, float groundY);
void VillageKit_DrawPlinthRing(float x, float z, float w, float d, float groundY, float doorLeft, float doorRight);
void VillageKit_DrawCornerPosts(float x, float z, float w, float d, float h, float groundY);
void VillageKit_DrawWattleWall(float x, float z, float w, float d, float h, float groundY, MapSolidColliderSet *solids);
void VillageKit_DrawUtilityWalls(float x, float z, float w, float d, float h, float groundY);
void VillageKit_DrawLacquerPost(Vector3 base, float height, float radius, Color finish);
void VillageKit_DrawTimberColumn(float x, float base, float z, float top, float radius);
void VillageKit_DrawHippedRoof(float x, float y, float z, float w, float d, float rise,
                               VillageHipRoofStyle style, Vector3 eye);
// Corners ordered around the eaves, then the corresponding two ridge points.
// Coincident ridge points form a triangular hip. Colors are untinted albedos.
void VillageKit_DrawTileSlope(Vector3 a, Vector3 b, Vector3 topA, Vector3 topB,
                              float lift, float curvature, float thickness, Color clay, Color fascia);
void VillageKit_DrawRoofAwning(Vector3 eaveLeft, Vector3 eaveRight, Vector3 ridgeLeft, Vector3 ridgeRight,
                               float cornerLift, float pitchCurve, float courseDepth, int rows,
                               VillageKitTexId tex, float thickness, Color surfaceTint, Color fallbackColor,
                               Vector3 eye);
bool VillageKit_PointInsideHall(const VillageHallSpec *hall, Vector3 pos);
void VillageKit_AddWalkableHallSolids(MapSolidColliderSet *solids, const VillageHallSpec *hall);
void VillageKit_DrawWalkableHall(const VillageHallSpec *hall, bool cutaway, Vector3 eye,
                                 VillageHallOpeningFn openingOverride, void *openingCtx);

// --- Reusable Architecture ---
void VillageKit_DrawHouse(const VillageHouseSpec *spec);
void VillageKit_AddHouseSolids(MapSolidColliderSet *solids, const VillageHouseSpec *spec);

void VillageKit_DrawPavilion(Vector3 origin, float yawDeg, float radius, float height, bool tiledRoof);
void VillageKit_DrawVillageGate(Vector3 origin, float yawDeg, float clearWidth, bool withFences);
// Light rural bamboo gate (cổng tre): bundled node-ringed culm posts on stone
// footings, lashed crossbeams, thatch eyebrow roof, hanging sign, and short
// bamboo fence wings. Pair it with VillageKit_DrawVillageGate for settlements.
void VillageKit_DrawBambooGate(Vector3 origin, float yawDeg, float clearWidth);
void VillageKit_DrawMarketStall(Vector3 origin, float yawDeg, int variant);
void VillageKit_DrawTimberDeck(const MapBridge *bridge, bool rails, bool piles, float bedY);
void VillageKit_DrawBridgeDeck(const MapBridge *bridge, Color tint);
void VillageKit_DrawFootbridge(Vector3 start, Vector3 end, float width, float archHeight);
void VillageKit_DrawRiverPier(Vector3 bankOrigin, float yawDeg, float length, float waterY, bool drawMooredSkiff);
void VillageKit_DrawRiverPierSkiff(Vector3 bankOrigin, float yawDeg, float length, float waterY);

// --- Reusable Code-Generated Village Props & Items ---
// Split-bamboo picket fence: dense jittered pickets in VK_TEX_BAMBOO over two
// lashed rear rails, with node-ringed culm posts. Deterministic per seed.
typedef struct {
    float             height;     // picket height in metres (<=0.2 falls back to 1.1)
    unsigned int      seed;       // jitter/tint variation; 0 derives from the endpoints
    float             gapStart;   // metres along a->b where an opening begins (ignored if gapLength <= 0)
    float             gapLength;  // opening length in metres (e.g. a wicket gap flanked by culm posts)
} VillageBambooFenceSpec;
void VillageKit_DrawBambooFenceEx(Vector3 a, Vector3 b, const VillageBambooFenceSpec *spec);
void VillageKit_DrawBambooFence(Vector3 a, Vector3 b, float height);
void VillageKit_DrawGourdTrellis(Vector3 center, float yawDeg, float width, float depth, float height, unsigned int seed);
void VillageKit_DrawGourdTrellisDynamic(Vector3 center, float yawDeg, float width, float depth, float height, unsigned int seed);
void VillageKit_DrawHaystack(Vector3 origin, float radius, float height);
// Seeded variant: lathed thatch-textured stack (same VK_TEX_THATCH as roofs)
// with rope bands, straw fringe and scattered straw. Yaw only phases the scatter.
void VillageKit_DrawHaystackEx(Vector3 origin, float yawDeg, float radius, float height, unsigned int seed);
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
// Stone lanterns along a path/road edge: count lanterns from a to b (t=0..1),
// pushed sideOffset metres to the perpendicular side with +/-6 cm jitter.
void VillageKit_DrawStoneLanternRow(Vector3 a, Vector3 b, int count, float sideOffset, unsigned int seed);
// One-call settlement wellhead: paved court + stone well at its centre + a
// lantern pair flanking the +Z (entry) edge. Sizes clamp to a 3.4 m minimum.
void VillageKit_DrawWellCourt(Vector3 origin, float yawDeg, float courtWidth, float courtDepth,
                              VillagePavingStyle style, unsigned int seed);

// --- Reusable Craft Ward, Artisan & Riverfront Props ---
// Indigo cloth drying rack (sào phơi vải chàm): lashed bamboo culm frame with
// draped indigo cloth bolts in layered slate-indigo shades.
void VillageKit_DrawIndigoDyeRack(Vector3 origin, float yawDeg, unsigned int seed);
// Cluster of three glazed indigo dye vats (chum nhuộm chàm) with deep indigo
// liquid discs, wooden stirring paddle, and woven cloth basket.
void VillageKit_DrawDyeVatCluster(Vector3 origin, float yawDeg, unsigned int seed);
// Artisan smithy forge (lò rèn phường thợ): dressed-stone hearth with warm
// ember bed, wooden bellows box, iron anvil on log stump, quench water trough,
// iron-bar rack, and optional open lean-to tiled shelter.
void VillageKit_DrawSmithyForge(Vector3 origin, float yawDeg, bool withRoof);
// Musical instrument workshop rack (giá nhạc cụ): hanging bronze gong (chiêng),
// wooden slit drum (mõ gỗ), standing frame drum (trống), and wooden lutes.
void VillageKit_DrawInstrumentRack(Vector3 origin, float yawDeg);
// Stacked timber logs & sawn planks resting on stone/wood sleepers (bãi gỗ kê đòn).
void VillageKit_DrawTimberStack(Vector3 origin, float yawDeg, int layers, unsigned int seed);
// Riverfront fishing net drying rack (sào phơi lưới): bamboo A-frame with draped
// weathered net bands, signature red wooden float (phao đỏ), fish basket, and oar.
void VillageKit_DrawFishingNetRack(Vector3 origin, float yawDeg, unsigned int seed);
// Martial training rack (bệ tập võ): twin hanging sandbags (low/high), three
// low target screens (tấm phên), and stone/brick strike plinth with heat pad.
void VillageKit_DrawTrainingRack(Vector3 origin, float yawDeg);

// --- Reusable Heritage Pond, Bronze Craft, Culinary, Defense & Mechanism Props ---
// Semi-circular pond & central circular stepped stone well (ao bán nguyệt + giếng tròn).
// Local +Z faces the straight entry quay; the curved rim wraps behind/around -Z.
void VillageKit_DrawSemiCircularWellCourt(Vector3 origin, float yawDeg, float pondRadius,
                                          float wellRadius, VillagePavingStyle style, unsigned int seed);
// Ancient bronze-casting foundry (lò đúc đồng): rammed-earth hearth with ember bed,
// bellows, stone 3-piece molds, crucibles, quench trough, hanging bronze tone-test
// chime plates, and optional open tiled shelter.
void VillageKit_DrawBronzeFoundry(Vector3 origin, float yawDeg, bool withRoof, unsigned int seed);
// Traditional rural vermicelli / noodle stall (quán bún): lean-to tiled shelter,
// earthen stove & terracotta broth pot, bamboo baskets, serving counter, low benches,
// woven drying trays, and hanging oil lamp.
void VillageKit_DrawNoodleStall(Vector3 origin, float yawDeg, unsigned int seed);
// Fictional ancient timber-and-bronze mechanism rig (bệ cơ quan chốt và bánh xoay).
// Pair DrawMechanismRig (static bake) with DrawMechanismRigDynamic (rotating wheel & pawl).
void VillageKit_DrawMechanismRig(Vector3 origin, float yawDeg, unsigned int seed);
void VillageKit_DrawMechanismRigDynamic(Vector3 origin, float yawDeg, float timeSec, unsigned int seed);
// Defensive split-log timber palisade (hàng rào cọc gỗ phòng thủ) with double rear
// bracing rails and lashed struts. Distinct from light rural bamboo picket fences.
void VillageKit_DrawTimberPalisade(Vector3 a, Vector3 b, float height, unsigned int seed);
// Đông Sơn props. House width/depth measure the raised deck. Local +Z faces forward.
void VillageKit_DrawDongSonCanopy(Vector3 deck, float yawDeg, float width);
void VillageKit_DrawDongSonPloughshares(Vector3 origin, float yawDeg);
void VillageKit_DrawDongSonDrum(Vector3 origin, float yawDeg);
void VillageKit_DrawDongSonHouse(Vector3 origin, float yawDeg, float width, float depth);

// Workshop/display bench with 3-piece stone casting molds, cast tri-lobed bronze
// arrowheads, bronze ingots, and coiled cord.
void VillageKit_DrawBronzeArtifactTable(Vector3 origin, float yawDeg, unsigned int seed);
// Larger planked river cargo barge (thuyền hàng gỗ) with curved woven-bamboo canopy,
// upturned bow/stern, optional cargo sacks/jars, and mooring pole.
void VillageKit_DrawWoodenBarge(Vector3 origin, float yawDeg, float length, float width,
                                float waterY, bool loaded, unsigned int seed);
// Three-legged cast-bronze ceremonial brazier / beacon cauldron (lư/đỉnh than đồng)
// on a stepped stone dais with aged verdigris patina & glowing charcoal bed.
void VillageKit_DrawBronzeBrazier(Vector3 origin, float yawDeg, float scale, bool lit, unsigned int seed);
// Foundry yard pile of cracked stone bivalve molds, dark slag heap, stacked cast-bronze
// ingots, and charcoal basket.
void VillageKit_DrawSlagAndMoldHeap(Vector3 origin, float yawDeg, unsigned int seed);
// Two-wheeled heavy timber foundry handcart hauling dark ore chunks and bronze ingots.
void VillageKit_DrawOreCart(Vector3 origin, float yawDeg, bool loaded, unsigned int seed);
// Timber A-frame dockside derrick hoist with cast-bronze pulley wheel, rope line,
// and suspended cargo/bronze-ingot crate (optional overhang direction +Z).
void VillageKit_DrawHarborHoist(Vector3 origin, float yawDeg, float height, unsigned int seed);

// --- Static Architecture Mesh Baker (backend-agnostic GPU VBO cache) ---
typedef struct {
    Mesh      mesh;
    Texture2D texture;      // id == 0 uses default white texture
    bool      alphaBlended; // true for soft-edge ground aprons (sorted first)
    float     stoneWeather; // 0 off, <1 fired brick, 1 dressed stone; captured at bake time
    BoundingBox bounds;     // world-space extent of this material only
} VillageBakedBucket;

typedef struct {
    VillageBakedBucket *buckets;
    int                 bucketCount;
    Mesh                shadowMesh;
    bool                opaqueReady;
    bool                shadowReady;
    uint64_t            shadowVariantTag; // geometry variant of cached caster
    BoundingBox         shadowBounds;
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

// --- Baked Village Scene Manager (budgeted lighting rebake, front-to-back opaque, split alpha/dynamic + shadows) ---
typedef struct {
    BoundingBox bounds;
    void      (*drawStatic)(void *user);
    void      (*drawDynamic)(void *user);
    void       *user;
    Vector4     lamp; // (x, y, z, x2) night lantern hint for map_surface.fs
} VillageSceneGroup;

typedef struct {
    int      phase;
    Color    propTint;
    int      sunX, sunY, sunZ;
    int      directQ;
    int      nightQ;
    uint64_t variantTag;
    int      stoneProfile; // VillageStoneProfile; changing it forces a rebake
} VillageSceneBakeKey;

typedef struct {
    const VillageSceneGroup *groups;
    int                      groupCount;
    VillageBakedGroup       *baked;
    VillageSceneBakeKey     *keys;
    int                     *visOrder;
    float                   *visDist;
    int                      visCount;
    bool                     anyAlphaApron;
    bool                     anyDynamic;
    int                      rebakeCursor;
    int                      lightingRebakeBudget; // default 2 per Sync; <=0 unlimited
    int                      coldBakeBudget;       // default 0 (unlimited); >0 time-slices initial streamed zone bakes
} VillageScene;

// scene must be zero-initialized before first Init; callbacks run on render thread.
bool VillageScene_Init(VillageScene *scene, const VillageSceneGroup *groups, int groupCount);
// Call after the complete opaque bake. Rebuild after static geometry changes.
bool VillageScene_BakeWaterReflections(const VillageScene *scene, MapWaterSurface *water,
                                        Rectangle boundsXZ, float waterY, int resolution);
void VillageScene_Unload(VillageScene *scene);
void VillageScene_Sync(VillageScene *scene, const MapLightingController *lighting,
                       uint64_t (*variantFn)(int groupIndex, void *ctx), void *variantCtx,
                       void (*beforeGroupBake)(bool shadowPass, void *ctx), void *bakeCtx);
void VillageScene_DrawOpaque(VillageScene *scene, Vector3 eye, MapSurfaceShader staticShader,
                             const MapSurfaceLightingState *surfaceState, int debugView, bool useBaked);
void VillageScene_DrawOpaqueEx(VillageScene *scene, Vector3 eye, MapSurfaceShader staticShader,
                               MapSurfaceShader noStoneShader, Texture2D surfaceGrain,
                               const MapSurfaceLightingState *surfaceState, int debugView, bool useBaked);
void VillageScene_DrawOverlayAndDynamic(VillageScene *scene, MapSurfaceShader staticShader,
                                        MapSurfaceShader batchShader,
                                        const MapSurfaceLightingState *surfaceState,
                                        int debugView, bool useBaked);
void VillageScene_DrawOverlayAndDynamicEx(VillageScene *scene, MapSurfaceShader staticShader,
                                          MapSurfaceShader batchShader, Texture2D surfaceGrain,
                                          const MapSurfaceLightingState *surfaceState,
                                          int debugView, bool useBaked);
void VillageScene_DrawShadowCasters(VillageScene *scene, Shader depthShader,
                                    bool staticPass, Matrix lightVP, bool useBaked);

#endif // MAP_VILLAGE_KIT_H
