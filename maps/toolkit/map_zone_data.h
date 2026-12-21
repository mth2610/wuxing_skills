#ifndef MAP_ZONE_DATA_H
#define MAP_ZONE_DATA_H

#include "maps/toolkit/map_patch_vfs.h"
#include "maps/toolkit/map_props.h"
#include "maps/toolkit/map_village_kit.h"
#include "maps/toolkit/map_world_stream.h"
#include "raylib.h"

#include <stdbool.h>
#include <stdint.h>

#define MAP_ZONE_ID_CAP 48
#define MAP_ZONE_MAX_MANIFEST_ZONES 32
#define MAP_DATA_ZONE_MAX_WATERS 8

typedef struct {
    char  id[MAP_ZONE_ID_CAP];
    float x, z;
} MapZoneAnchorData;

typedef enum {
    MAP_STAMP_RECT = 0,
    MAP_STAMP_CIRCLE = 1,
} MapZoneStampKind;

typedef struct {
    char             id[MAP_ZONE_ID_CAP];
    MapZoneStampKind kind;
    float            x0, x1, z0, z1;
    float            cx, cz, radius;
    float            feather;
    float            targetY;
} MapZoneHeightStamp;

typedef enum {
    MAP_PROP_STONE_LANTERN = 0,
    MAP_PROP_HOUSE,
    MAP_PROP_PAVILION,
    MAP_PROP_MARKET_STALL,
    MAP_PROP_STONE_WELL,
    MAP_PROP_WATER_JAR,
    MAP_PROP_PAVING,
    MAP_PROP_FOOTBRIDGE,
    MAP_PROP_VILLAGE_GATE,
    MAP_PROP_HAYSTACK,
    MAP_PROP_BAMBOO_FENCE,
    MAP_PROP_NGO_MON,
    MAP_PROP_CHINH_DIEN,
    MAP_PROP_THAI_MIEU,
    MAP_PROP_VINH_LANG,
    MAP_PROP_CITADEL_WALL,
    MAP_PROP_ARCHED_BRIDGE,
    MAP_PROP_CORRIDOR_HALL,
    MAP_PROP_ANCIENT_WELL,
    MAP_PROP_WELL_COURT,    // "well_court": paving + stone well + entry lantern pair (w/d court, pavingStyle)
    MAP_PROP_LANTERN_ROW,   // "lantern_row": (x,z)->(x2,z2), bays = count, w = side offset metres
    MAP_PROP_BAMBOO_GATE,   // "bamboo_gate": light culm gate with fence wings (w = clear width)
    MAP_PROP_INDIGO_DYE_RACK, // "indigo_dye_rack": sào phơi vải chàm
    MAP_PROP_DYE_VAT_CLUSTER, // "dye_vat_cluster": cụm chum nhuộm chàm
    MAP_PROP_SMITHY_FORGE,    // "smithy_forge": lò rèn nhỏ (flag = withRoof)
    MAP_PROP_INSTRUMENT_RACK, // "instrument_rack": giá chiêng, mõ, trống
    MAP_PROP_TIMBER_STACK,    // "timber_stack": bãi gỗ kê đòn (bays = layers)
    MAP_PROP_FISHING_NET_RACK,// "fishing_net_rack": sào phơi lưới & phao đỏ
    MAP_PROP_TRAINING_RACK,   // "training_rack": giá bao cát, phên & bệ tập
    MAP_PROP_WARD_ARCHWAY,    // "ward_archway": cổng phường thợ (w = clear width)
    MAP_PROP_CARGO_HALL,      // "cargo_hall": kho bến hàng (w/d width, depth)
    MAP_PROP_SEMICIRCULAR_WELL_COURT, // "semicircular_well_court": w=pondR, d=wellR, pavingStyle
    MAP_PROP_BRONZE_FOUNDRY,  // "bronze_foundry": lò đúc đồng (flag = withRoof)
    MAP_PROP_NOODLE_STALL,    // "noodle_stall": quán bún truyền thống
    MAP_PROP_MECHANISM_RIG,   // "mechanism_rig": bệ cơ quan chốt & bánh xoay (static base)
    MAP_PROP_TIMBER_PALISADE, // "timber_palisade": (x,z)->(x2,z2), h=height
    MAP_PROP_BRONZE_ARTIFACT_TABLE, // "bronze_artifact_table": bàn khuôn đá & mũi tên đồng
    MAP_PROP_WOODEN_BARGE,    // "wooden_barge": w=length, d=width, y=waterY, flag=loaded
    MAP_PROP_BRONZE_BRAZIER,  // "bronze_brazier": w=scale, flag=lit
    MAP_PROP_SLAG_MOLD_HEAP,  // "slag_mold_heap": đống xỉ đúc, khuôn đá & thỏi đồng
    MAP_PROP_ORE_CART,        // "ore_cart": xe gỗ chở quặng & thỏi đồng (flag=loaded)
    MAP_PROP_HARBOR_HOIST,    // "harbor_hoist": cần cẩu trục gỗ-đồng bến hàng (h=height)
    MAP_PROP_CHAMPA_KALAN,    // "champa_kalan": w=baseWidth, h=totalHeight, bays=tiers, flag=glowCore, hasLamp=litBraziers, hasVeranda=sandstoneCorners
    MAP_PROP_CHAMPA_KOSA_GRHA,// "champa_kosa_grha": w=length, d=width, h=height
    MAP_PROP_CHAMPA_GOPURA,   // "champa_gopura": w=clearWidth, h=height
    MAP_PROP_CHAMPA_ELEPHANT, // "champa_elephant": w=scale, flag=tusked
    MAP_PROP_GO_SANH_KILN,    // "go_sanh_kiln": flag=active
    MAP_PROP_CHAMPA_BRAZIER,  // "champa_brazier": w=scale, flag=lit
    MAP_PROP_WEAVING_LOOM,    // "weaving_loom": khung dệt thổ cẩm Champa
    MAP_PROP_VAUBAN_GATE,     // "vauban_gate": w=clearWidth, h=height
    MAP_PROP_RIVER_JUNK,      // "river_junk": w=length, d=width, y=waterY, flag=hasSail
    MAP_PROP_SHIPYARD_SLIPWAY,// "shipyard_slipway": y=waterY
    MAP_PROP_SHOPHOUSE_ROW,   // "shophouse_row": bays=2..5
    MAP_PROP_HAT_BOI_STAGE,   // "hat_boi_stage": w=width, d=depth
    MAP_PROP_NIPA_PALM,       // "nipa_palm": w=scale
    MAP_PROP_WATER_SHRINE,    // "water_shrine": miếu bến sông / miếu Nghinh Ông motif
    MAP_PROP_MEGALITH_GATE,   // "megalith_gate": bays=arches(1|3), w=totalWidth, h=wallHeight
    MAP_PROP_DRAGON_STAIR,    // "dragon_stair": w=width, h=rise, d=run (headless dragon balustrade)
    MAP_PROP_QUARRY_BLOCK,    // "quarry_block": w=length, d=width, h=height, flag=onRollers
    MAP_PROP_STONE_GANTRY,    // "stone_gantry": h=height (timber A-frame stone derrick)
    MAP_PROP_TIERED_ALTAR,    // "tiered_altar": w=baseSize, bays=tiers (Nam Giao motif)
    MAP_PROP_MEMORIAL_SHRINE, // "memorial_shrine": quiet stone-slab memorial shrine
    MAP_PROP_STEPPED_WELL,    // "stepped_well": w=size (deep square stepped purification well)
    MAP_PROP_DONG_SON_DRUM,  // "dong_son_drum": Cổ Loa I on an inclined cradle
    MAP_PROP_DONG_SON_HOUSE, // "dong_son_house": w=deck width, d=deck depth
    MAP_PROP_DONG_SON_PLOUGHSHARES, // "dong_son_ploughshares": Mả Tre farm tools
    MAP_PROP_GO_SANH_WARES,  // "go_sanh_wares": rack of glazed jars and bowls
} MapZonePropKind;

typedef struct {
    char            id[MAP_ZONE_ID_CAP];
    MapZonePropKind kind;
    float           x, y, z;
    float           x2, z2;
    float           yaw;
    float           w, d, h;
    bool            grounded;
    int             roofStyle;
    int             wallStyle;
    int             pavingStyle;
    int             bays;
    bool            hasVeranda;
    bool            hasLamp;
    bool            flag;
    uint32_t        seed;
} MapZonePropData;

typedef struct {
    char  id[MAP_ZONE_ID_CAP];
    float x, z, rx, rz, top;
    bool  round;
} MapZoneColliderData;

typedef enum {
    MAP_WATER_DATA_POND = 0,
    MAP_WATER_DATA_PATCH = 1,
} MapZoneWaterKind;

typedef struct {
    char             id[MAP_ZONE_ID_CAP];
    MapZoneWaterKind kind;
    float            x, y, z;
    float            w, d;
    float            bedY;
    uint32_t         seed;
} MapZoneWaterData;

typedef struct {
    char  id[MAP_ZONE_ID_CAP];
    char  builder[MAP_ZONE_ID_CAP];
    float minX, minZ, maxX, maxZ;
    float loadRadius;
    float unloadRadius;
    float proxyRadius;
    float patchStep;
    bool  hasPatch;

    MapZoneAnchorData   *anchors;
    int                  anchorCount;
    int                  anchorCap;

    MapZoneHeightStamp  *stamps;
    int                  stampCount;
    int                  stampCap;

    MapZonePropData     *props;
    int                  propCount;
    int                  propCap;

    MapZoneColliderData *colliders;
    int                  colliderCount;
    int                  colliderCap;

    MapZoneWaterData    *waters;
    int                  waterCount;
    int                  waterCap;
} MapZoneData;

typedef struct {
    char id[MAP_ZONE_ID_CAP];
    char file[160];
    char builder[MAP_ZONE_ID_CAP];
} MapManifestZoneEntry;

typedef struct {
    int                  schemaVersion;
    char                 elevationAsset[160];
    MapManifestZoneEntry zones[MAP_ZONE_MAX_MANIFEST_ZONES];
    int                  zoneCount;
} MapWorldManifest;

// --- Manifest & Zone JSON Loading + Layered Patching ---

void MapWorldManifest_Init(MapWorldManifest *manifest);
bool MapWorldManifest_ApplyJson(MapWorldManifest *manifest, const char *jsonText);
bool MapWorldManifest_LoadFromVFS(MapWorldManifest *manifest, const MapPatchVFS *vfs);

void MapZoneData_Init(MapZoneData *data);
void MapZoneData_Free(MapZoneData *data);
bool MapZoneData_ApplyJson(MapZoneData *data, const char *jsonText);
bool MapZoneData_LoadFromVFS(MapZoneData *data, const MapPatchVFS *vfs,
                             const char *zoneId, const char *zoneRelPath);

// --- Runtime Helpers (usable by both hybrid C zones and pure data zones) ---

bool  MapZoneData_FindAnchor(const MapZoneData *data, const char *anchorId, Vector2 *outXZ);
float MapZoneData_ApplyHeightStamps(const MapZoneData *data, float x, float z, float baseY);
bool  MapZoneData_IsFoliageExcluded(const MapZoneData *data, float x, float z);
// sampleTerrainY must return the bare terrain (no bridge overrides).
bool  MapZoneData_SampleBridge(const MapZoneData *data, float x, float z,
                               float (*sampleTerrainY)(float, float, void *), void *ctx,
                               Vector3 *position, Vector3 *normal);
void  MapZoneData_DrawProps(const MapZoneData *data,
                            float (*sampleGroundY)(float x, float z, void *ctx), void *ctx);
void  MapZoneData_AddColliders(const MapZoneData *data, MapSolidColliderSet *solids);

// --- Generic Pure Data-Driven Zone Runner (Zero-Recompile Expansions) ---

typedef struct {
    const MapRegionTerrain *region;
    MapRegionMeshBuilderFn  buildPatchMesh;
    float (*sampleGroundY)(float x, float z, void *ctx);
    void *groundCtx;
    const MapSurfaceShader *staticShader;
    const MapSurfaceShader *batchShader;
    const int              *debugView;
    const float            *timeSec;
    uint64_t (*variantFn)(int groupIndex, void *ctx);
    void      *variantCtx;
    void     (*beforeBakeFn)(bool shadowPass, void *ctx);
    void      *beforeBakeCtx;
    void (*syncKitContext)(bool shadowPass, void *ctx);
    void *syncKitCtx;
} MapDataZoneHost;

typedef struct {
    MapZoneData         data;
    MapDataZoneHost     host;
    VillageScene        scene;
    VillageSceneGroup   group;
    MapRegionPatch      patch;
    MapSolidCollider   *solidStorage;
    MapSolidColliderSet solids;
    MapWaterSurface     waters[MAP_DATA_ZONE_MAX_WATERS];
    int                 waterCount;
    bool                loaded;
} MapDataZoneRuntime;

bool MapDataZone_Register(MapDataZoneRuntime *rt, MapWorldStream *stream,
                          const MapDataZoneHost *host);
void MapDataZone_Destroy(MapDataZoneRuntime *rt);

#endif // MAP_ZONE_DATA_H
