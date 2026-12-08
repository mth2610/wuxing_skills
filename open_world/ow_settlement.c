// open_world/ow_settlement.c
// Grounded Wuxia Village & Regional Outpost Architecture using cached PropLit models.
#include "open_world/ow_settlement.h"
#include "maps/map_manager.h"
#include "maps/toolkit/prop_lit.h"
#include "raymath.h"
#include <math.h>
#include <string.h>

#define MAX_SETTLEMENT_PROPS 64

typedef enum {
    SPROP_COTTAGE = 0,       // Rustic timber-and-thatch wuxia village house
    SPROP_VILLAGE_GATE,      // Wooden village archway (Cổng Làng)
    SPROP_PAVILION,          // Open-air tea/sword pavilion (Đình 4 cột)
    SPROP_STONE_LANTERN,     // Warm stone lantern post (Đèn Lồng Đá)
    SPROP_LINH_MACH_DAIS,    // Carved circular meditation stone dais
    SPROP_MARTIAL_STELE,     // Ancient carved stone stele (Cổ Bi Võ Học)
    SPROP_DICH_TRAM_POST,    // Wooden Waystone signpost with lantern
    SPROP_CARAVAN_TENT       // Desert canopy tent (Ốc Đảo)
} SettlementPropKind;

typedef struct {
    SettlementPropKind kind;
    Vector3            pos;
    float              yawDeg;
    float              scale;
    Color              accent;
} SettlementProp;

static SettlementProp s_props[MAX_SETTLEMENT_PROPS];
static int            s_propCount = 0;

// Shared cached lit unit meshes (loaded once, reused across all realms)
static bool  s_meshesReady = false;
static Model s_unitBox = { 0 };
static Model s_unitCyl = { 0 };
static Model s_unitCone = { 0 };
static Texture2D s_whiteTex = { 0 };
static Texture2D s_flatNormalTex = { 0 };
static Texture2D s_roughTex = { 0 };

static void EnsureSharedMeshes(void) {
    if (s_meshesReady) return;

    Image wImg = GenImageColor(4, 4, WHITE);
    s_whiteTex = LoadTextureFromImage(wImg);
    UnloadImage(wImg);

    Image nImg = GenImageColor(4, 4, (Color){ 128, 128, 255, 255 });
    s_flatNormalTex = LoadTextureFromImage(nImg);
    UnloadImage(nImg);

    Image rImg = GenImageColor(4, 4, (Color){ 210, 210, 210, 255 });
    s_roughTex = LoadTextureFromImage(rImg);
    UnloadImage(rImg);

    Material litMat = PropLit_MakeMaterial(s_whiteTex, s_flatNormalTex, s_roughTex);

    Mesh mBox = GenMeshCube(1.0f, 1.0f, 1.0f);
    GenMeshTangents(&mBox);
    s_unitBox = LoadModelFromMesh(mBox);
    s_unitBox.materials[0] = litMat;

    Mesh mCyl = GenMeshCylinder(0.5f, 1.0f, 12);
    GenMeshTangents(&mCyl);
    s_unitCyl = LoadModelFromMesh(mCyl);
    s_unitCyl.materials[0] = litMat;

    Mesh mCone = GenMeshCone(0.65f, 1.0f, 8);
    GenMeshTangents(&mCone);
    s_unitCone = LoadModelFromMesh(mCone);
    s_unitCone.materials[0] = litMat;

    s_meshesReady = true;
}

static void DrawPartBox(Vector3 origin, float yawRad, Vector3 localPos, Vector3 size, Color col) {
    float c = cosf(yawRad), sn = sinf(yawRad);
    Vector3 wp = {
        origin.x + localPos.x * c + localPos.z * sn,
        origin.y + localPos.y,
        origin.z - localPos.x * sn + localPos.z * c
    };
    DrawModelEx(s_unitBox, wp, (Vector3){ 0, 1, 0 }, yawRad * RAD2DEG, size, col);
}

static void DrawPartCyl(Vector3 origin, float yawRad, Vector3 localPos, float radXZ, float height, Color col) {
    float c = cosf(yawRad), sn = sinf(yawRad);
    Vector3 wp = {
        origin.x + localPos.x * c + localPos.z * sn,
        origin.y + localPos.y,
        origin.z - localPos.x * sn + localPos.z * c
    };
    DrawModelEx(s_unitCyl, wp, (Vector3){ 0, 1, 0 }, yawRad * RAD2DEG,
                (Vector3){ radXZ * 2.0f, height, radXZ * 2.0f }, col);
}

static void DrawPartCone(Vector3 origin, float yawRad, Vector3 localPos, float radXZ, float height, Color col) {
    float c = cosf(yawRad), sn = sinf(yawRad);
    Vector3 wp = {
        origin.x + localPos.x * c + localPos.z * sn,
        origin.y + localPos.y,
        origin.z - localPos.x * sn + localPos.z * c
    };
    DrawModelEx(s_unitCone, wp, (Vector3){ 0, 1, 0 }, yawRad * RAD2DEG,
                (Vector3){ radXZ * 1.54f, height, radXZ * 1.54f }, col);
}

static void AddProp(SettlementPropKind kind, Vector3 pos, float yawDeg, float scale, Color accent) {
    if (s_propCount >= MAX_SETTLEMENT_PROPS) return;
    pos.y = MapManager_GetGroundHeightAt(pos.x, pos.z);
    s_props[s_propCount++] = (SettlementProp){
        .kind = kind, .pos = pos, .yawDeg = yawDeg, .scale = scale, .accent = accent
    };
}

static void DrawCottage(const SettlementProp *p) {
    float y = p->yawDeg * DEG2RAD;
    float sc = p->scale;
    Color stone = { 128, 122, 112, 255 };
    Color plaster = { 216, 206, 186, 255 };
    Color timber = { 96, 62, 38, 255 };
    Color thatch = p->accent;

    // Stone foundation plinth (sunk slightly for uneven DEM terrain)
    DrawPartBox(p->pos, y, (Vector3){ 0, 0.15f * sc, 0 }, (Vector3){ 5.6f * sc, 0.9f * sc, 4.4f * sc }, stone);
    // Main mud-plaster walls
    DrawPartBox(p->pos, y, (Vector3){ 0, 1.85f * sc, 0 }, (Vector3){ 5.0f * sc, 2.5f * sc, 3.8f * sc }, plaster);
    // Corner timber columns & porch posts
    const float cx[4] = { -2.45f, 2.45f, -2.45f, 2.45f };
    const float cz[4] = { -1.85f, -1.85f, 1.85f, 1.85f };
    for (int i = 0; i < 4; i++) {
        DrawPartBox(p->pos, y, (Vector3){ cx[i] * sc, 1.85f * sc, cz[i] * sc },
                    (Vector3){ 0.24f * sc, 2.65f * sc, 0.24f * sc }, timber);
    }
    // Front wooden doorway + warm lantern window glow
    DrawPartBox(p->pos, y, (Vector3){ 0, 1.35f * sc, 1.92f * sc },
                (Vector3){ 1.15f * sc, 1.9f * sc, 0.14f * sc }, (Color){ 72, 46, 28, 255 });
    DrawPartBox(p->pos, y, (Vector3){ -1.45f * sc, 1.85f * sc, 1.92f * sc },
                (Vector3){ 0.72f * sc, 0.65f * sc, 0.10f * sc }, (Color){ 245, 205, 130, 255 });
    DrawPartBox(p->pos, y, (Vector3){ 1.45f * sc, 1.85f * sc, 1.92f * sc },
                (Vector3){ 0.72f * sc, 0.65f * sc, 0.10f * sc }, (Color){ 245, 205, 130, 255 });
    // Layered pitched roof eaves (Vietnamese/Wuxia tiered gable feel)
    DrawPartBox(p->pos, y, (Vector3){ 0, 3.25f * sc, 0 }, (Vector3){ 6.2f * sc, 0.35f * sc, 4.9f * sc }, thatch);
    DrawPartBox(p->pos, y, (Vector3){ 0, 3.65f * sc, 0 }, (Vector3){ 5.2f * sc, 0.48f * sc, 3.6f * sc }, thatch);
    DrawPartBox(p->pos, y, (Vector3){ 0, 4.10f * sc, 0 }, (Vector3){ 4.2f * sc, 0.46f * sc, 2.1f * sc }, thatch);
    DrawPartBox(p->pos, y, (Vector3){ 0, 4.46f * sc, 0 }, (Vector3){ 4.4f * sc, 0.22f * sc, 0.45f * sc }, timber);
}

static void DrawVillageGate(const SettlementProp *p) {
    float y = p->yawDeg * DEG2RAD;
    float sc = p->scale;
    Color timber = { 104, 66, 38, 255 };
    Color roof = p->accent;
    Color stone = { 132, 128, 120, 255 };

    // Twin stone plinths + tall timber pillars
    DrawPartBox(p->pos, y, (Vector3){ -2.5f * sc, 0.35f * sc, 0 }, (Vector3){ 0.85f * sc, 1.0f * sc, 0.85f * sc }, stone);
    DrawPartBox(p->pos, y, (Vector3){  2.5f * sc, 0.35f * sc, 0 }, (Vector3){ 0.85f * sc, 1.0f * sc, 0.85f * sc }, stone);
    DrawPartCyl(p->pos, y, (Vector3){ -2.5f * sc, 0.5f * sc, 0 }, 0.24f * sc, 4.6f * sc, timber);
    DrawPartCyl(p->pos, y, (Vector3){  2.5f * sc, 0.5f * sc, 0 }, 0.24f * sc, 4.6f * sc, timber);
    // Horizontal crossbeams + inscribed wooden plaque
    DrawPartBox(p->pos, y, (Vector3){ 0, 3.8f * sc, 0 }, (Vector3){ 6.4f * sc, 0.32f * sc, 0.36f * sc }, timber);
    DrawPartBox(p->pos, y, (Vector3){ 0, 4.45f * sc, 0 }, (Vector3){ 5.8f * sc, 0.28f * sc, 0.32f * sc }, timber);
    DrawPartBox(p->pos, y, (Vector3){ 0, 4.15f * sc, 0.16f * sc }, (Vector3){ 2.1f * sc, 0.58f * sc, 0.12f * sc },
                (Color){ 46, 30, 22, 255 });
    // Curved tile roof canopy
    DrawPartBox(p->pos, y, (Vector3){ 0, 4.90f * sc, 0 }, (Vector3){ 7.2f * sc, 0.36f * sc, 1.65f * sc }, roof);
    DrawPartBox(p->pos, y, (Vector3){ 0, 5.26f * sc, 0 }, (Vector3){ 6.2f * sc, 0.34f * sc, 0.95f * sc }, roof);
}

static void DrawPavilion(const SettlementProp *p) {
    float y = p->yawDeg * DEG2RAD;
    float sc = p->scale;
    Color stone = { 138, 136, 130, 255 };
    Color timber = { 112, 62, 42, 255 };

    DrawPartCyl(p->pos, y, (Vector3){ 0, -0.15f * sc, 0 }, 2.9f * sc, 0.55f * sc, stone);
    const float px[4] = { -1.8f, 1.8f, -1.8f, 1.8f };
    const float pz[4] = { -1.8f, -1.8f, 1.8f, 1.8f };
    for (int i = 0; i < 4; i++) {
        DrawPartCyl(p->pos, y, (Vector3){ px[i] * sc, 0.35f * sc, pz[i] * sc }, 0.16f * sc, 3.1f * sc, timber);
    }
    DrawPartCone(p->pos, y, (Vector3){ 0, 3.40f * sc, 0 }, 3.4f * sc, 1.75f * sc, p->accent);
}

static void DrawStoneLantern(const SettlementProp *p) {
    float y = p->yawDeg * DEG2RAD;
    float sc = p->scale;
    Color stone = { 135, 132, 124, 255 };
    DrawPartBox(p->pos, y, (Vector3){ 0, 0.12f * sc, 0 }, (Vector3){ 0.72f * sc, 0.45f * sc, 0.72f * sc }, stone);
    DrawPartCyl(p->pos, y, (Vector3){ 0, 0.32f * sc, 0 }, 0.16f * sc, 1.55f * sc, stone);
    DrawPartBox(p->pos, y, (Vector3){ 0, 2.05f * sc, 0 }, (Vector3){ 0.44f * sc, 0.42f * sc, 0.44f * sc }, p->accent);
    DrawPartCone(p->pos, y, (Vector3){ 0, 2.26f * sc, 0 }, 0.52f * sc, 0.35f * sc, stone);
}

static void DrawLinhMachDais(const SettlementProp *p) {
    float y = p->yawDeg * DEG2RAD;
    float sc = p->scale;
    Color stoneDark = { 102, 108, 112, 255 };
    Color stoneLight = { 155, 162, 160, 255 };
    DrawPartCyl(p->pos, y, (Vector3){ 0, -0.10f * sc, 0 }, 2.35f * sc, 0.36f * sc, stoneDark);
    DrawPartCyl(p->pos, y, (Vector3){ 0, 0.22f * sc, 0 }, 1.65f * sc, 0.22f * sc, stoneLight);
    DrawPartCyl(p->pos, y, (Vector3){ 0, 0.42f * sc, 0 }, 0.62f * sc, 0.08f * sc, p->accent);
}

static void DrawMartialStele(const SettlementProp *p) {
    float y = p->yawDeg * DEG2RAD;
    float sc = p->scale;
    Color base = { 98, 94, 88, 255 };
    Color slab = { 132, 128, 120, 255 };
    DrawPartBox(p->pos, y, (Vector3){ 0, 0.18f * sc, 0 }, (Vector3){ 1.45f * sc, 0.55f * sc, 0.92f * sc }, base);
    DrawPartBox(p->pos, y, (Vector3){ 0, 1.45f * sc, 0 }, (Vector3){ 1.05f * sc, 2.15f * sc, 0.42f * sc }, slab);
    DrawPartBox(p->pos, y, (Vector3){ 0, 2.62f * sc, 0 }, (Vector3){ 1.25f * sc, 0.26f * sc, 0.60f * sc }, base);
    // Inscribed glowing element glyph band
    DrawPartBox(p->pos, y, (Vector3){ 0, 1.55f * sc, 0.22f * sc }, (Vector3){ 0.52f * sc, 0.95f * sc, 0.04f * sc }, p->accent);
}

static void DrawDichTramPost(const SettlementProp *p) {
    float y = p->yawDeg * DEG2RAD;
    float sc = p->scale;
    Color wood = { 102, 68, 40, 255 };
    Color board = { 166, 134, 86, 255 };
    DrawPartCyl(p->pos, y, (Vector3){ 0, -0.05f * sc, 0 }, 0.14f * sc, 3.1f * sc, wood);
    DrawPartBox(p->pos, y, (Vector3){ 0.55f * sc, 2.45f * sc, 0 }, (Vector3){ 1.25f * sc, 0.30f * sc, 0.10f * sc }, board);
    DrawPartBox(p->pos, y, (Vector3){ -0.45f * sc, 1.98f * sc, 0 }, (Vector3){ 1.05f * sc, 0.28f * sc, 0.10f * sc }, board);
    DrawPartBox(p->pos, y, (Vector3){ 0.95f * sc, 2.18f * sc, 0 }, (Vector3){ 0.30f * sc, 0.36f * sc, 0.30f * sc }, p->accent);
}

static void DrawCaravanTent(const SettlementProp *p) {
    float y = p->yawDeg * DEG2RAD;
    float sc = p->scale;
    Color pole = { 112, 74, 42, 255 };
    const float px[4] = { -2.1f, 2.1f, -2.1f, 2.1f };
    const float pz[4] = { -1.6f, -1.6f, 1.6f, 1.6f };
    for (int i = 0; i < 4; i++) {
        DrawPartCyl(p->pos, y, (Vector3){ px[i] * sc, 0.0f, pz[i] * sc }, 0.10f * sc, 2.7f * sc, pole);
    }
    DrawPartBox(p->pos, y, (Vector3){ 0, 2.75f * sc, 0 }, (Vector3){ 4.8f * sc, 0.20f * sc, 3.8f * sc }, p->accent);
    DrawPartBox(p->pos, y, (Vector3){ 0, 3.02f * sc, 0 }, (Vector3){ 3.0f * sc, 0.25f * sc, 2.2f * sc }, p->accent);
}

static Color ElemColor(int elem) {
    switch (elem) {
        case 0: return (Color){ 105, 205, 245, 255 };
        case 1: return (Color){ 115, 228, 145, 255 };
        case 2: return (Color){ 245, 130, 75, 255 };
        case 3: return (Color){ 235, 190, 105, 255 };
        case 4: return (Color){ 220, 232, 248, 255 };
        default: return (Color){ 245, 220, 135, 255 };
    }
}

void OWSettlement_Init(const OWRealmDef *realm) {
    s_propCount = 0;
    if (!realm) return;
    EnsureSharedMeshes();

    Vector3 sc = realm->safeCenter;
    float mapScale = realm->scaleWithMap ? MapManager_GetWorldScaleXZ() : 1.0f;
    // Note: realm coords in OW_Init were already scaled by ScaleRealmXZ; use offset deltas scaled cleanly
    float d = fmaxf(0.85f, fminf(1.35f, mapScale * 0.55f + 0.45f));

    if (realm->settlementKind == OW_SETTLEMENT_BACH_KHE_VILLAGE) {
        // Bạch Khê Thôn: authentic small riverside/meadow hamlet
        Color thatchWarm = { 168, 136, 84, 255 };
        Color tileDark   = { 86, 76, 72, 255 };
        Color lanternGlow = { 255, 208, 118, 255 };

        // 3 Cottages framing the village courtyard around Trần Mộc Bá & A Thanh
        AddProp(SPROP_COTTAGE, (Vector3){ sc.x - 10.5f * d, 0, sc.z - 6.5f * d }, 28.0f, 1.05f, thatchWarm);
        AddProp(SPROP_COTTAGE, (Vector3){ sc.x + 11.0f * d, 0, sc.z - 5.5f * d }, -32.0f, 0.96f, thatchWarm);
        AddProp(SPROP_COTTAGE, (Vector3){ sc.x - 9.5f * d,  0, sc.z + 9.5f * d }, 135.0f, 0.92f, tileDark);

        // Village Tea Pavilion (where Dã Tẩu stops)
        AddProp(SPROP_PAVILION, (Vector3){ sc.x + 1.0f * d, 0, sc.z - 10.5f * d }, 15.0f, 0.95f, tileDark);

        // Wooden Village Archway (Cổng Làng Bạch Khê) facing the south-east road into the wilds
        AddProp(SPROP_VILLAGE_GATE, (Vector3){ sc.x + 9.8f * d, 0, sc.z + 11.2f * d }, -42.0f, 1.0f, tileDark);

        // Warm stone lanterns lighting the village paths at dusk/night
        AddProp(SPROP_STONE_LANTERN, (Vector3){ sc.x - 3.8f * d, 0, sc.z - 2.2f * d }, 0.0f, 1.0f, lanternGlow);
        AddProp(SPROP_STONE_LANTERN, (Vector3){ sc.x + 5.2f * d, 0, sc.z + 2.4f * d }, 0.0f, 1.0f, lanternGlow);
        AddProp(SPROP_STONE_LANTERN, (Vector3){ sc.x + 7.2f * d, 0, sc.z + 13.0f * d }, 0.0f, 1.0f, lanternGlow);
        AddProp(SPROP_STONE_LANTERN, (Vector3){ sc.x + 12.2f * d, 0, sc.z + 8.6f * d }, 0.0f, 1.0f, lanternGlow);
    } else if (realm->settlementKind == OW_SETTLEMENT_OASIS_CARAVAN) {
        Color silkSand = { 196, 148, 86, 255 };
        Color silkRed  = { 165, 76, 58, 255 };
        AddProp(SPROP_CARAVAN_TENT, (Vector3){ sc.x - 8.5f * d, 0, sc.z - 4.5f * d }, 25.0f, 1.05f, silkSand);
        AddProp(SPROP_CARAVAN_TENT, (Vector3){ sc.x + 8.2f * d, 0, sc.z - 5.0f * d }, -20.0f, 0.95f, silkRed);
        AddProp(SPROP_STONE_LANTERN, (Vector3){ sc.x - 3.0f * d, 0, sc.z + 3.5f * d }, 0.0f, 1.0f, (Color){ 255, 195, 110, 255 });
        AddProp(SPROP_STONE_LANTERN, (Vector3){ sc.x + 4.5f * d, 0, sc.z + 4.0f * d }, 0.0f, 1.0f, (Color){ 255, 195, 110, 255 });
    } else if (realm->settlementKind == OW_SETTLEMENT_MOUNTAIN_PAVILION) {
        Color frostRoof = { 92, 118, 138, 255 };
        AddProp(SPROP_PAVILION, (Vector3){ sc.x - 6.5f * d, 0, sc.z - 5.5f * d }, 20.0f, 1.15f, frostRoof);
        AddProp(SPROP_COTTAGE,  (Vector3){ sc.x + 8.0f * d, 0, sc.z - 4.0f * d }, -30.0f, 0.92f, frostRoof);
        AddProp(SPROP_STONE_LANTERN, (Vector3){ sc.x, 0, sc.z + 5.0f * d }, 0.0f, 1.0f, (Color){ 165, 232, 255, 255 });
    } else if (realm->settlementKind == OW_SETTLEMENT_VOLCANIC_SHRINE) {
        Color crimsonRoof = { 132, 58, 46, 255 };
        AddProp(SPROP_VILLAGE_GATE, (Vector3){ sc.x + 8.5f * d, 0, sc.z + 7.5f * d }, -35.0f, 0.95f, crimsonRoof);
        AddProp(SPROP_PAVILION,     (Vector3){ sc.x - 7.0f * d, 0, sc.z - 5.0f * d }, 15.0f, 1.05f, crimsonRoof);
        AddProp(SPROP_STONE_LANTERN, (Vector3){ sc.x + 4.0f * d, 0, sc.z + 2.5f * d }, 0.0f, 1.0f, (Color){ 255, 138, 65, 255 });
    } else if (realm->settlementKind == OW_SETTLEMENT_SWORD_PAVILION) {
        Color slateRoof = { 108, 116, 128, 255 };
        AddProp(SPROP_PAVILION, (Vector3){ sc.x - 6.5f * d, 0, sc.z - 6.0f * d }, 10.0f, 1.2f, slateRoof);
        AddProp(SPROP_VILLAGE_GATE, (Vector3){ sc.x + 8.0f * d, 0, sc.z + 8.0f * d }, -45.0f, 1.0f, slateRoof);
        AddProp(SPROP_STONE_LANTERN, (Vector3){ sc.x + 3.5f * d, 0, sc.z + 3.5f * d }, 0.0f, 1.0f, (Color){ 235, 240, 255, 255 });
    }

    // Add Linh Mạch Stone Dais props
    for (int i = 0; i < realm->linhMachCount && i < OW_MAX_LINH_MACHS; i++) {
        AddProp(SPROP_LINH_MACH_DAIS, realm->linhMachs[i].pos, (float)i * 37.0f, 1.0f,
                ElemColor(realm->linhMachs[i].element));
    }

    // Add Ancient Martial Stele props
    for (int i = 0; i < realm->steleCount && i < OW_MAX_STELES; i++) {
        AddProp(SPROP_MARTIAL_STELE, realm->martialSteles[i].pos, (float)i * 55.0f, 1.0f,
                ElemColor(realm->martialSteles[i].element));
    }

    // Add Dịch Trạm Waystone signpost
    if (realm->waystonePos.x != 0.0f || realm->waystonePos.z != 0.0f) {
        AddProp(SPROP_DICH_TRAM_POST, realm->waystonePos, -25.0f, 1.0f, (Color){ 115, 215, 255, 255 });
    }
}

void OWSettlement_Draw3D(Camera3D cam) {
    if (!s_meshesReady || s_propCount <= 0) return;
    PropLit_UpdateLighting();

    for (int i = 0; i < s_propCount; i++) {
        const SettlementProp *p = &s_props[i];
        float dx = p->pos.x - cam.position.x;
        float dz = p->pos.z - cam.position.z;
        if (dx * dx + dz * dz > 175.0f * 175.0f) continue;

        switch (p->kind) {
            case SPROP_COTTAGE:        DrawCottage(p); break;
            case SPROP_VILLAGE_GATE:   DrawVillageGate(p); break;
            case SPROP_PAVILION:       DrawPavilion(p); break;
            case SPROP_STONE_LANTERN:  DrawStoneLantern(p); break;
            case SPROP_LINH_MACH_DAIS: DrawLinhMachDais(p); break;
            case SPROP_MARTIAL_STELE:  DrawMartialStele(p); break;
            case SPROP_DICH_TRAM_POST: DrawDichTramPost(p); break;
            case SPROP_CARAVAN_TENT:   DrawCaravanTent(p); break;
        }
    }
}

void OWSettlement_Unload(void) {
    s_propCount = 0;
    if (!s_meshesReady) return;
    // Reset material shader/textures before UnloadModel so shared PropLit shader is never freed
    Material blank = LoadMaterialDefault();
    s_unitBox.materials[0] = blank;
    s_unitCyl.materials[0] = blank;
    s_unitCone.materials[0] = blank;
    UnloadModel(s_unitBox);
    UnloadModel(s_unitCyl);
    UnloadModel(s_unitCone);
    UnloadTexture(s_whiteTex);
    UnloadTexture(s_flatNormalTex);
    UnloadTexture(s_roughTex);
    s_meshesReady = false;
}
