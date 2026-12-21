#include "maps/toolkit/map_zone_data.h"

#include "maps/toolkit/map_champa_kit.h"
#include "maps/toolkit/map_imperial_kit.h"
#include "maps/toolkit/map_megalith_kit.h"
#include "maps/toolkit/map_port_kit.h"
#include "raymath.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ============================================================================
// Minimal Zero-Dependency C99 JSON Reader
// ============================================================================

typedef struct {
    const char *p;
} JsonCursor;

static void JsonSkipWs(JsonCursor *c)
{
    while (*c->p) {
        if (*c->p == ' ' || *c->p == '\t' || *c->p == '\r' || *c->p == '\n') {
            c->p++;
        } else if (c->p[0] == '/' && c->p[1] == '/') {
            c->p += 2;
            while (*c->p && *c->p != '\n') c->p++;
        } else {
            break;
        }
    }
}

static bool JsonMatchChar(JsonCursor *c, char ch)
{
    JsonSkipWs(c);
    if (*c->p == ch) {
        c->p++;
        return true;
    }
    return false;
}

static bool JsonParseString(JsonCursor *c, char *out, size_t cap)
{
    JsonSkipWs(c);
    if (*c->p != '"') return false;
    c->p++;
    size_t len = 0;
    while (*c->p && *c->p != '"') {
        char ch = *c->p++;
        if (ch == '\\' && *c->p) {
            char esc = *c->p++;
            switch (esc) {
                case 'n': ch = '\n'; break;
                case 'r': ch = '\r'; break;
                case 't': ch = '\t'; break;
                case '"': ch = '"'; break;
                case '\\': ch = '\\'; break;
                case '/': ch = '/'; break;
                default: ch = esc; break;
            }
        }
        if (out && cap > 0 && len + 1 < cap) out[len++] = ch;
    }
    if (*c->p != '"') return false;
    c->p++;
    if (out && cap > 0) out[len] = '\0';
    return true;
}

static bool JsonParseNumber(JsonCursor *c, double *out)
{
    JsonSkipWs(c);
    char *end = NULL;
    double v = strtod(c->p, &end);
    if (end == c->p) return false;
    c->p = end;
    if (out) *out = v;
    return true;
}

static bool JsonParseBool(JsonCursor *c, bool *out)
{
    JsonSkipWs(c);
    if (strncmp(c->p, "true", 4) == 0) {
        c->p += 4;
        if (out) *out = true;
        return true;
    }
    if (strncmp(c->p, "false", 5) == 0) {
        c->p += 5;
        if (out) *out = false;
        return true;
    }
    return false;
}

static bool JsonSkipValue(JsonCursor *c);

static bool JsonSkipArray(JsonCursor *c)
{
    if (!JsonMatchChar(c, '[')) return false;
    if (JsonMatchChar(c, ']')) return true;
    for (;;) {
        if (!JsonSkipValue(c)) return false;
        if (JsonMatchChar(c, ']')) return true;
        if (!JsonMatchChar(c, ',')) return false;
    }
}

static bool JsonSkipObject(JsonCursor *c)
{
    if (!JsonMatchChar(c, '{')) return false;
    if (JsonMatchChar(c, '}')) return true;
    for (;;) {
        if (!JsonParseString(c, NULL, 0)) return false;
        if (!JsonMatchChar(c, ':')) return false;
        if (!JsonSkipValue(c)) return false;
        if (JsonMatchChar(c, '}')) return true;
        if (!JsonMatchChar(c, ',')) return false;
    }
}

static bool JsonSkipValue(JsonCursor *c)
{
    JsonSkipWs(c);
    if (*c->p == '"') return JsonParseString(c, NULL, 0);
    if (*c->p == '{') return JsonSkipObject(c);
    if (*c->p == '[') return JsonSkipArray(c);
    if (strncmp(c->p, "true", 4) == 0) { c->p += 4; return true; }
    if (strncmp(c->p, "false", 5) == 0) { c->p += 5; return true; }
    if (strncmp(c->p, "null", 4) == 0) { c->p += 4; return true; }
    return JsonParseNumber(c, NULL);
}

// ============================================================================
// Dynamic Array Helpers + ID Upsert / Remove
// ============================================================================

static bool EnsureCap(void **arr, int *cap, int needed, size_t elemSize)
{
    if (needed <= *cap) return true;
    int nextCap = (*cap > 0) ? (*cap * 2) : 16;
    while (nextCap < needed) nextCap *= 2;
    void *grown = realloc(*arr, (size_t)nextCap * elemSize);
    if (!grown) return false;
    *arr = grown;
    *cap = nextCap;
    return true;
}

static void UpsertAnchor(MapZoneData *d, const MapZoneAnchorData *item)
{
    if (!item->id[0]) return;
    for (int i = 0; i < d->anchorCount; ++i) {
        if (strcmp(d->anchors[i].id, item->id) == 0) {
            d->anchors[i] = *item;
            return;
        }
    }
    if (EnsureCap((void **)&d->anchors, &d->anchorCap, d->anchorCount + 1, sizeof(*d->anchors))) {
        d->anchors[d->anchorCount++] = *item;
    }
}

static void UpsertStamp(MapZoneData *d, const MapZoneHeightStamp *item)
{
    if (!item->id[0]) return;
    for (int i = 0; i < d->stampCount; ++i) {
        if (strcmp(d->stamps[i].id, item->id) == 0) {
            d->stamps[i] = *item;
            return;
        }
    }
    if (EnsureCap((void **)&d->stamps, &d->stampCap, d->stampCount + 1, sizeof(*d->stamps))) {
        d->stamps[d->stampCount++] = *item;
    }
}

static void UpsertProp(MapZoneData *d, const MapZonePropData *item)
{
    if (!item->id[0]) return;
    for (int i = 0; i < d->propCount; ++i) {
        if (strcmp(d->props[i].id, item->id) == 0) {
            d->props[i] = *item;
            return;
        }
    }
    if (EnsureCap((void **)&d->props, &d->propCap, d->propCount + 1, sizeof(*d->props))) {
        d->props[d->propCount++] = *item;
    }
}

static void UpsertCollider(MapZoneData *d, const MapZoneColliderData *item)
{
    if (!item->id[0]) return;
    for (int i = 0; i < d->colliderCount; ++i) {
        if (strcmp(d->colliders[i].id, item->id) == 0) {
            d->colliders[i] = *item;
            return;
        }
    }
    if (EnsureCap((void **)&d->colliders, &d->colliderCap, d->colliderCount + 1, sizeof(*d->colliders))) {
        d->colliders[d->colliderCount++] = *item;
    }
}

static void UpsertWater(MapZoneData *d, const MapZoneWaterData *item)
{
    if (!item->id[0]) return;
    for (int i = 0; i < d->waterCount; ++i) {
        if (strcmp(d->waters[i].id, item->id) == 0) {
            d->waters[i] = *item;
            return;
        }
    }
    if (EnsureCap((void **)&d->waters, &d->waterCap, d->waterCount + 1, sizeof(*d->waters))) {
        d->waters[d->waterCount++] = *item;
    }
}

static void RemoveById(MapZoneData *d, const char *id)
{
    if (!id || !id[0]) return;
    for (int i = 0; i < d->anchorCount; ++i) {
        if (strcmp(d->anchors[i].id, id) == 0) {
            memmove(&d->anchors[i], &d->anchors[i + 1], (size_t)(d->anchorCount - i - 1) * sizeof(*d->anchors));
            d->anchorCount--;
            break;
        }
    }
    for (int i = 0; i < d->stampCount; ++i) {
        if (strcmp(d->stamps[i].id, id) == 0) {
            memmove(&d->stamps[i], &d->stamps[i + 1], (size_t)(d->stampCount - i - 1) * sizeof(*d->stamps));
            d->stampCount--;
            break;
        }
    }
    for (int i = 0; i < d->propCount; ++i) {
        if (strcmp(d->props[i].id, id) == 0) {
            memmove(&d->props[i], &d->props[i + 1], (size_t)(d->propCount - i - 1) * sizeof(*d->props));
            d->propCount--;
            break;
        }
    }
    for (int i = 0; i < d->colliderCount; ++i) {
        if (strcmp(d->colliders[i].id, id) == 0) {
            memmove(&d->colliders[i], &d->colliders[i + 1], (size_t)(d->colliderCount - i - 1) * sizeof(*d->colliders));
            d->colliderCount--;
            break;
        }
    }
    for (int i = 0; i < d->waterCount; ++i) {
        if (strcmp(d->waters[i].id, id) == 0) {
            memmove(&d->waters[i], &d->waters[i + 1], (size_t)(d->waterCount - i - 1) * sizeof(*d->waters));
            d->waterCount--;
            break;
        }
    }
}

// ============================================================================
// World Manifest Parsing
// ============================================================================

void MapWorldManifest_Init(MapWorldManifest *manifest)
{
    if (!manifest) return;
    memset(manifest, 0, sizeof(*manifest));
    manifest->schemaVersion = 1;
}

static void UpsertManifestZone(MapWorldManifest *m, const MapManifestZoneEntry *e)
{
    if (!e->id[0]) return;
    for (int i = 0; i < m->zoneCount; ++i) {
        if (strcmp(m->zones[i].id, e->id) == 0) {
            m->zones[i] = *e;
            return;
        }
    }
    if (m->zoneCount < MAP_ZONE_MAX_MANIFEST_ZONES) {
        m->zones[m->zoneCount++] = *e;
    }
}

static void RemoveManifestZone(MapWorldManifest *m, const char *id)
{
    for (int i = 0; i < m->zoneCount; ++i) {
        if (strcmp(m->zones[i].id, id) == 0) {
            memmove(&m->zones[i], &m->zones[i + 1], (size_t)(m->zoneCount - i - 1) * sizeof(*m->zones));
            m->zoneCount--;
            return;
        }
    }
}

static bool ParseManifestZoneObj(JsonCursor *c, MapManifestZoneEntry *out)
{
    memset(out, 0, sizeof(*out));
    if (!JsonMatchChar(c, '{')) return false;
    if (JsonMatchChar(c, '}')) return true;
    for (;;) {
        char key[64];
        if (!JsonParseString(c, key, sizeof(key)) || !JsonMatchChar(c, ':')) return false;
        if (strcmp(key, "id") == 0) {
            if (!JsonParseString(c, out->id, sizeof(out->id))) return false;
        } else if (strcmp(key, "file") == 0) {
            if (!JsonParseString(c, out->file, sizeof(out->file))) return false;
        } else if (strcmp(key, "builder") == 0) {
            if (!JsonParseString(c, out->builder, sizeof(out->builder))) return false;
        } else {
            if (!JsonSkipValue(c)) return false;
        }
        if (JsonMatchChar(c, '}')) return true;
        if (!JsonMatchChar(c, ',')) return false;
    }
}

bool MapWorldManifest_ApplyJson(MapWorldManifest *manifest, const char *jsonText)
{
    if (!manifest || !jsonText) return false;
    JsonCursor c = {jsonText};
    if (!JsonMatchChar(&c, '{')) return false;
    if (JsonMatchChar(&c, '}')) return true;
    for (;;) {
        char key[64];
        if (!JsonParseString(&c, key, sizeof(key)) || !JsonMatchChar(&c, ':')) return false;
        if (strcmp(key, "schema_version") == 0) {
            double v = 1.0;
            if (!JsonParseNumber(&c, &v)) return false;
            manifest->schemaVersion = (int)v;
        } else if (strcmp(key, "elevation") == 0) {
            if (!JsonParseString(&c, manifest->elevationAsset, sizeof(manifest->elevationAsset))) return false;
        } else if (strcmp(key, "zones") == 0) {
            if (!JsonMatchChar(&c, '[')) return false;
            if (!JsonMatchChar(&c, ']')) {
                for (;;) {
                    MapManifestZoneEntry entry;
                    if (!ParseManifestZoneObj(&c, &entry)) return false;
                    UpsertManifestZone(manifest, &entry);
                    if (JsonMatchChar(&c, ']')) break;
                    if (!JsonMatchChar(&c, ',')) return false;
                }
            }
        } else if (strcmp(key, "remove_zones") == 0) {
            if (!JsonMatchChar(&c, '[')) return false;
            if (!JsonMatchChar(&c, ']')) {
                for (;;) {
                    char id[MAP_ZONE_ID_CAP];
                    if (!JsonParseString(&c, id, sizeof(id))) return false;
                    RemoveManifestZone(manifest, id);
                    if (JsonMatchChar(&c, ']')) break;
                    if (!JsonMatchChar(&c, ',')) return false;
                }
            }
        } else {
            if (!JsonSkipValue(&c)) return false;
        }
        if (JsonMatchChar(&c, '}')) return true;
        if (!JsonMatchChar(&c, ',')) return false;
    }
}

bool MapWorldManifest_LoadFromVFS(MapWorldManifest *manifest, const MapPatchVFS *vfs)
{
    if (!manifest || !vfs) return false;
    MapWorldManifest_Init(manifest);

    char basePath[MAP_PATCH_VFS_PATH_CAP];
    bool loadedAny = false;
    if (MapPatchVFS_ResolveFile(vfs, "world_manifest.json", basePath, sizeof(basePath))) {
        char *txt = MapPatchVFS_ReadTextFile(basePath, NULL);
        if (txt) {
            loadedAny = MapWorldManifest_ApplyJson(manifest, txt);
            free(txt);
        }
    }

    char addPaths[MAP_PATCH_VFS_MAX_LAYERS][MAP_PATCH_VFS_PATH_CAP];
    const int addCount = MapPatchVFS_CollectLayerFiles(vfs, "world_manifest.add.json",
                                                       addPaths, MAP_PATCH_VFS_MAX_LAYERS);
    for (int i = 0; i < addCount; ++i) {
        char *txt = MapPatchVFS_ReadTextFile(addPaths[i], NULL);
        if (txt) {
            if (MapWorldManifest_ApplyJson(manifest, txt)) loadedAny = true;
            free(txt);
        }
    }
    return loadedAny;
}

// ============================================================================
// Zone JSON Parsing & Delta Patching
// ============================================================================

void MapZoneData_Init(MapZoneData *data)
{
    if (!data) return;
    memset(data, 0, sizeof(*data));
    data->loadRadius = 380.0f;
    data->unloadRadius = 480.0f;
    data->proxyRadius = 4000.0f;
    data->patchStep = 2.5f;
}

void MapZoneData_Free(MapZoneData *data)
{
    if (!data) return;
    free(data->anchors);
    free(data->stamps);
    free(data->props);
    free(data->colliders);
    free(data->waters);
    memset(data, 0, sizeof(*data));
}

static MapZonePropKind ParsePropKindStr(const char *s)
{
    if (strcmp(s, "house") == 0) return MAP_PROP_HOUSE;
    if (strcmp(s, "pavilion") == 0) return MAP_PROP_PAVILION;
    if (strcmp(s, "market_stall") == 0) return MAP_PROP_MARKET_STALL;
    if (strcmp(s, "stone_well") == 0) return MAP_PROP_STONE_WELL;
    if (strcmp(s, "water_jar") == 0) return MAP_PROP_WATER_JAR;
    if (strcmp(s, "paving") == 0) return MAP_PROP_PAVING;
    if (strcmp(s, "footbridge") == 0) return MAP_PROP_FOOTBRIDGE;
    if (strcmp(s, "village_gate") == 0) return MAP_PROP_VILLAGE_GATE;
    if (strcmp(s, "haystack") == 0) return MAP_PROP_HAYSTACK;
    if (strcmp(s, "bamboo_fence") == 0) return MAP_PROP_BAMBOO_FENCE;
    if (strcmp(s, "ngo_mon") == 0) return MAP_PROP_NGO_MON;
    if (strcmp(s, "chinh_dien") == 0) return MAP_PROP_CHINH_DIEN;
    if (strcmp(s, "thai_mieu") == 0) return MAP_PROP_THAI_MIEU;
    if (strcmp(s, "vinh_lang") == 0) return MAP_PROP_VINH_LANG;
    if (strcmp(s, "citadel_wall") == 0) return MAP_PROP_CITADEL_WALL;
    if (strcmp(s, "arched_bridge") == 0) return MAP_PROP_ARCHED_BRIDGE;
    if (strcmp(s, "corridor_hall") == 0) return MAP_PROP_CORRIDOR_HALL;
    if (strcmp(s, "ancient_well") == 0) return MAP_PROP_ANCIENT_WELL;
    if (strcmp(s, "well_court") == 0) return MAP_PROP_WELL_COURT;
    if (strcmp(s, "lantern_row") == 0) return MAP_PROP_LANTERN_ROW;
    if (strcmp(s, "bamboo_gate") == 0) return MAP_PROP_BAMBOO_GATE;
    if (strcmp(s, "indigo_dye_rack") == 0) return MAP_PROP_INDIGO_DYE_RACK;
    if (strcmp(s, "dye_vat_cluster") == 0) return MAP_PROP_DYE_VAT_CLUSTER;
    if (strcmp(s, "smithy_forge") == 0) return MAP_PROP_SMITHY_FORGE;
    if (strcmp(s, "instrument_rack") == 0) return MAP_PROP_INSTRUMENT_RACK;
    if (strcmp(s, "timber_stack") == 0) return MAP_PROP_TIMBER_STACK;
    if (strcmp(s, "fishing_net_rack") == 0) return MAP_PROP_FISHING_NET_RACK;
    if (strcmp(s, "training_rack") == 0) return MAP_PROP_TRAINING_RACK;
    if (strcmp(s, "ward_archway") == 0) return MAP_PROP_WARD_ARCHWAY;
    if (strcmp(s, "cargo_hall") == 0) return MAP_PROP_CARGO_HALL;
    if (strcmp(s, "semicircular_well_court") == 0) return MAP_PROP_SEMICIRCULAR_WELL_COURT;
    if (strcmp(s, "bronze_foundry") == 0) return MAP_PROP_BRONZE_FOUNDRY;
    if (strcmp(s, "noodle_stall") == 0) return MAP_PROP_NOODLE_STALL;
    if (strcmp(s, "mechanism_rig") == 0) return MAP_PROP_MECHANISM_RIG;
    if (strcmp(s, "timber_palisade") == 0) return MAP_PROP_TIMBER_PALISADE;
    if (strcmp(s, "bronze_artifact_table") == 0) return MAP_PROP_BRONZE_ARTIFACT_TABLE;
    if (strcmp(s, "wooden_barge") == 0) return MAP_PROP_WOODEN_BARGE;
    if (strcmp(s, "bronze_brazier") == 0) return MAP_PROP_BRONZE_BRAZIER;
    if (strcmp(s, "slag_mold_heap") == 0) return MAP_PROP_SLAG_MOLD_HEAP;
    if (strcmp(s, "ore_cart") == 0) return MAP_PROP_ORE_CART;
    if (strcmp(s, "harbor_hoist") == 0) return MAP_PROP_HARBOR_HOIST;
    if (strcmp(s, "champa_kalan") == 0) return MAP_PROP_CHAMPA_KALAN;
    if (strcmp(s, "champa_kosa_grha") == 0) return MAP_PROP_CHAMPA_KOSA_GRHA;
    if (strcmp(s, "champa_gopura") == 0) return MAP_PROP_CHAMPA_GOPURA;
    if (strcmp(s, "champa_elephant") == 0) return MAP_PROP_CHAMPA_ELEPHANT;
    if (strcmp(s, "go_sanh_wares") == 0) return MAP_PROP_GO_SANH_WARES;
    if (strcmp(s, "go_sanh_kiln") == 0) return MAP_PROP_GO_SANH_KILN;
    if (strcmp(s, "champa_brazier") == 0) return MAP_PROP_CHAMPA_BRAZIER;
    if (strcmp(s, "weaving_loom") == 0) return MAP_PROP_WEAVING_LOOM;
    if (strcmp(s, "vauban_gate") == 0) return MAP_PROP_VAUBAN_GATE;
    if (strcmp(s, "river_junk") == 0) return MAP_PROP_RIVER_JUNK;
    if (strcmp(s, "shipyard_slipway") == 0) return MAP_PROP_SHIPYARD_SLIPWAY;
    if (strcmp(s, "shophouse_row") == 0) return MAP_PROP_SHOPHOUSE_ROW;
    if (strcmp(s, "hat_boi_stage") == 0) return MAP_PROP_HAT_BOI_STAGE;
    if (strcmp(s, "nipa_palm") == 0) return MAP_PROP_NIPA_PALM;
    if (strcmp(s, "water_shrine") == 0) return MAP_PROP_WATER_SHRINE;
    if (strcmp(s, "megalith_gate") == 0) return MAP_PROP_MEGALITH_GATE;
    if (strcmp(s, "dragon_stair") == 0) return MAP_PROP_DRAGON_STAIR;
    if (strcmp(s, "quarry_block") == 0) return MAP_PROP_QUARRY_BLOCK;
    if (strcmp(s, "stone_gantry") == 0) return MAP_PROP_STONE_GANTRY;
    if (strcmp(s, "tiered_altar") == 0) return MAP_PROP_TIERED_ALTAR;
    if (strcmp(s, "memorial_shrine") == 0) return MAP_PROP_MEMORIAL_SHRINE;
    if (strcmp(s, "dong_son_drum") == 0) return MAP_PROP_DONG_SON_DRUM;
    if (strcmp(s, "dong_son_ploughshares") == 0) return MAP_PROP_DONG_SON_PLOUGHSHARES;
    if (strcmp(s, "dong_son_house") == 0) return MAP_PROP_DONG_SON_HOUSE;
    if (strcmp(s, "stepped_well") == 0) return MAP_PROP_STEPPED_WELL;
    return MAP_PROP_STONE_LANTERN;
}

static bool ParseAnchorObj(JsonCursor *c, MapZoneAnchorData *out)
{
    memset(out, 0, sizeof(*out));
    if (!JsonMatchChar(c, '{')) return false;
    if (JsonMatchChar(c, '}')) return true;
    for (;;) {
        char k[64];
        if (!JsonParseString(c, k, sizeof(k)) || !JsonMatchChar(c, ':')) return false;
        double num = 0.0;
        if (strcmp(k, "id") == 0) { if (!JsonParseString(c, out->id, sizeof(out->id))) return false; }
        else if (strcmp(k, "x") == 0) { if (!JsonParseNumber(c, &num)) return false; out->x = (float)num; }
        else if (strcmp(k, "z") == 0) { if (!JsonParseNumber(c, &num)) return false; out->z = (float)num; }
        else { if (!JsonSkipValue(c)) return false; }
        if (JsonMatchChar(c, '}')) return true;
        if (!JsonMatchChar(c, ',')) return false;
    }
}

static bool ParseStampObj(JsonCursor *c, MapZoneHeightStamp *out)
{
    memset(out, 0, sizeof(*out));
    out->feather = 8.0f;
    if (!JsonMatchChar(c, '{')) return false;
    if (JsonMatchChar(c, '}')) return true;
    for (;;) {
        char k[64], s[64];
        double num = 0.0;
        if (!JsonParseString(c, k, sizeof(k)) || !JsonMatchChar(c, ':')) return false;
        if (strcmp(k, "id") == 0) { if (!JsonParseString(c, out->id, sizeof(out->id))) return false; }
        else if (strcmp(k, "kind") == 0) {
            if (!JsonParseString(c, s, sizeof(s))) return false;
            out->kind = (strcmp(s, "circle") == 0) ? MAP_STAMP_CIRCLE : MAP_STAMP_RECT;
        }
        else if (strcmp(k, "x0") == 0) { if (!JsonParseNumber(c, &num)) return false; out->x0 = (float)num; }
        else if (strcmp(k, "x1") == 0) { if (!JsonParseNumber(c, &num)) return false; out->x1 = (float)num; }
        else if (strcmp(k, "z0") == 0) { if (!JsonParseNumber(c, &num)) return false; out->z0 = (float)num; }
        else if (strcmp(k, "z1") == 0) { if (!JsonParseNumber(c, &num)) return false; out->z1 = (float)num; }
        else if (strcmp(k, "cx") == 0) { if (!JsonParseNumber(c, &num)) return false; out->cx = (float)num; }
        else if (strcmp(k, "cz") == 0) { if (!JsonParseNumber(c, &num)) return false; out->cz = (float)num; }
        else if (strcmp(k, "radius") == 0) { if (!JsonParseNumber(c, &num)) return false; out->radius = (float)num; }
        else if (strcmp(k, "feather") == 0) { if (!JsonParseNumber(c, &num)) return false; out->feather = (float)num; }
        else if (strcmp(k, "targetY") == 0) { if (!JsonParseNumber(c, &num)) return false; out->targetY = (float)num; }
        else { if (!JsonSkipValue(c)) return false; }
        if (JsonMatchChar(c, '}')) return true;
        if (!JsonMatchChar(c, ',')) return false;
    }
}

static bool ParsePropObj(JsonCursor *c, MapZonePropData *out)
{
    memset(out, 0, sizeof(*out));
    out->grounded = true;
    out->w = 8.0f;
    out->d = 5.0f;
    out->h = 2.5f;
    out->bays = 3;
    out->seed = 101u;
    if (!JsonMatchChar(c, '{')) return false;
    if (JsonMatchChar(c, '}')) return true;
    for (;;) {
        char k[64], s[64];
        double num = 0.0;
        bool b = false;
        if (!JsonParseString(c, k, sizeof(k)) || !JsonMatchChar(c, ':')) return false;
        if (strcmp(k, "id") == 0) { if (!JsonParseString(c, out->id, sizeof(out->id))) return false; }
        else if (strcmp(k, "kind") == 0) { if (!JsonParseString(c, s, sizeof(s))) return false; out->kind = ParsePropKindStr(s); }
        else if (strcmp(k, "x") == 0) { if (!JsonParseNumber(c, &num)) return false; out->x = (float)num; }
        else if (strcmp(k, "y") == 0) { if (!JsonParseNumber(c, &num)) return false; out->y = (float)num; out->grounded = false; }
        else if (strcmp(k, "z") == 0) { if (!JsonParseNumber(c, &num)) return false; out->z = (float)num; }
        else if (strcmp(k, "x2") == 0) { if (!JsonParseNumber(c, &num)) return false; out->x2 = (float)num; }
        else if (strcmp(k, "z2") == 0) { if (!JsonParseNumber(c, &num)) return false; out->z2 = (float)num; }
        else if (strcmp(k, "yaw") == 0) { if (!JsonParseNumber(c, &num)) return false; out->yaw = (float)num; }
        else if (strcmp(k, "w") == 0) { if (!JsonParseNumber(c, &num)) return false; out->w = (float)num; }
        else if (strcmp(k, "d") == 0) { if (!JsonParseNumber(c, &num)) return false; out->d = (float)num; }
        else if (strcmp(k, "h") == 0) { if (!JsonParseNumber(c, &num)) return false; out->h = (float)num; }
        else if (strcmp(k, "grounded") == 0) { if (!JsonParseBool(c, &b)) return false; out->grounded = b; }
        else if (strcmp(k, "roofStyle") == 0) { if (!JsonParseNumber(c, &num)) return false; out->roofStyle = (int)num; }
        else if (strcmp(k, "wallStyle") == 0) { if (!JsonParseNumber(c, &num)) return false; out->wallStyle = (int)num; }
        else if (strcmp(k, "pavingStyle") == 0) { if (!JsonParseNumber(c, &num)) return false; out->pavingStyle = (int)num; }
        else if (strcmp(k, "bays") == 0) { if (!JsonParseNumber(c, &num)) return false; out->bays = (int)num; }
        else if (strcmp(k, "hasVeranda") == 0) { if (!JsonParseBool(c, &b)) return false; out->hasVeranda = b; }
        else if (strcmp(k, "hasLamp") == 0) { if (!JsonParseBool(c, &b)) return false; out->hasLamp = b; }
        else if (strcmp(k, "flag") == 0) { if (!JsonParseBool(c, &b)) return false; out->flag = b; }
        else if (strcmp(k, "seed") == 0) { if (!JsonParseNumber(c, &num)) return false; out->seed = (uint32_t)num; }
        else { if (!JsonSkipValue(c)) return false; }
        if (JsonMatchChar(c, '}')) return true;
        if (!JsonMatchChar(c, ',')) return false;
    }
}

static bool ParseColliderObj(JsonCursor *c, MapZoneColliderData *out)
{
    memset(out, 0, sizeof(*out));
    if (!JsonMatchChar(c, '{')) return false;
    if (JsonMatchChar(c, '}')) return true;
    for (;;) {
        char k[64];
        double num = 0.0;
        bool b = false;
        if (!JsonParseString(c, k, sizeof(k)) || !JsonMatchChar(c, ':')) return false;
        if (strcmp(k, "id") == 0) { if (!JsonParseString(c, out->id, sizeof(out->id))) return false; }
        else if (strcmp(k, "x") == 0) { if (!JsonParseNumber(c, &num)) return false; out->x = (float)num; }
        else if (strcmp(k, "z") == 0) { if (!JsonParseNumber(c, &num)) return false; out->z = (float)num; }
        else if (strcmp(k, "rx") == 0) { if (!JsonParseNumber(c, &num)) return false; out->rx = (float)num; }
        else if (strcmp(k, "rz") == 0) { if (!JsonParseNumber(c, &num)) return false; out->rz = (float)num; }
        else if (strcmp(k, "top") == 0) { if (!JsonParseNumber(c, &num)) return false; out->top = (float)num; }
        else if (strcmp(k, "round") == 0) { if (!JsonParseBool(c, &b)) return false; out->round = b; }
        else { if (!JsonSkipValue(c)) return false; }
        if (JsonMatchChar(c, '}')) return true;
        if (!JsonMatchChar(c, ',')) return false;
    }
}

static bool ParseWaterObj(JsonCursor *c, MapZoneWaterData *out)
{
    memset(out, 0, sizeof(*out));
    out->seed = 8001u;
    if (!JsonMatchChar(c, '{')) return false;
    if (JsonMatchChar(c, '}')) return true;
    for (;;) {
        char k[64], s[64];
        double num = 0.0;
        if (!JsonParseString(c, k, sizeof(k)) || !JsonMatchChar(c, ':')) return false;
        if (strcmp(k, "id") == 0) { if (!JsonParseString(c, out->id, sizeof(out->id))) return false; }
        else if (strcmp(k, "kind") == 0) {
            if (!JsonParseString(c, s, sizeof(s))) return false;
            out->kind = (strcmp(s, "patch") == 0) ? MAP_WATER_DATA_PATCH : MAP_WATER_DATA_POND;
        }
        else if (strcmp(k, "x") == 0) { if (!JsonParseNumber(c, &num)) return false; out->x = (float)num; }
        else if (strcmp(k, "y") == 0) { if (!JsonParseNumber(c, &num)) return false; out->y = (float)num; }
        else if (strcmp(k, "z") == 0) { if (!JsonParseNumber(c, &num)) return false; out->z = (float)num; }
        else if (strcmp(k, "w") == 0) { if (!JsonParseNumber(c, &num)) return false; out->w = (float)num; }
        else if (strcmp(k, "d") == 0) { if (!JsonParseNumber(c, &num)) return false; out->d = (float)num; }
        else if (strcmp(k, "bedY") == 0) { if (!JsonParseNumber(c, &num)) return false; out->bedY = (float)num; }
        else if (strcmp(k, "seed") == 0) { if (!JsonParseNumber(c, &num)) return false; out->seed = (uint32_t)num; }
        else { if (!JsonSkipValue(c)) return false; }
        if (JsonMatchChar(c, '}')) return true;
        if (!JsonMatchChar(c, ',')) return false;
    }
}

bool MapZoneData_ApplyJson(MapZoneData *data, const char *jsonText)
{
    if (!data || !jsonText) return false;
    JsonCursor c = {jsonText};
    if (!JsonMatchChar(&c, '{')) return false;
    if (JsonMatchChar(&c, '}')) return true;
    for (;;) {
        char key[64];
        double num = 0.0;
        bool b = false;
        if (!JsonParseString(&c, key, sizeof(key)) || !JsonMatchChar(&c, ':')) return false;

        if (strcmp(key, "id") == 0) { if (!JsonParseString(&c, data->id, sizeof(data->id))) return false; }
        else if (strcmp(key, "builder") == 0) { if (!JsonParseString(&c, data->builder, sizeof(data->builder))) return false; }
        else if (strcmp(key, "minX") == 0) { if (!JsonParseNumber(&c, &num)) return false; data->minX = (float)num; }
        else if (strcmp(key, "minZ") == 0) { if (!JsonParseNumber(&c, &num)) return false; data->minZ = (float)num; }
        else if (strcmp(key, "maxX") == 0) { if (!JsonParseNumber(&c, &num)) return false; data->maxX = (float)num; }
        else if (strcmp(key, "maxZ") == 0) { if (!JsonParseNumber(&c, &num)) return false; data->maxZ = (float)num; }
        else if (strcmp(key, "loadRadius") == 0) { if (!JsonParseNumber(&c, &num)) return false; data->loadRadius = (float)num; }
        else if (strcmp(key, "unloadRadius") == 0) { if (!JsonParseNumber(&c, &num)) return false; data->unloadRadius = (float)num; }
        else if (strcmp(key, "proxyRadius") == 0) { if (!JsonParseNumber(&c, &num)) return false; data->proxyRadius = (float)num; }
        else if (strcmp(key, "patchStep") == 0) { if (!JsonParseNumber(&c, &num)) return false; data->patchStep = (float)num; }
        else if (strcmp(key, "hasPatch") == 0) { if (!JsonParseBool(&c, &b)) return false; data->hasPatch = b; }
        else if (strcmp(key, "remove") == 0) {
            if (!JsonMatchChar(&c, '[')) return false;
            if (!JsonMatchChar(&c, ']')) {
                for (;;) {
                    char id[MAP_ZONE_ID_CAP];
                    if (!JsonParseString(&c, id, sizeof(id))) return false;
                    RemoveById(data, id);
                    if (JsonMatchChar(&c, ']')) break;
                    if (!JsonMatchChar(&c, ',')) return false;
                }
            }
        } else if (strcmp(key, "anchors") == 0) {
            if (!JsonMatchChar(&c, '[')) return false;
            if (!JsonMatchChar(&c, ']')) {
                for (;;) {
                    MapZoneAnchorData item;
                    if (!ParseAnchorObj(&c, &item)) return false;
                    UpsertAnchor(data, &item);
                    if (JsonMatchChar(&c, ']')) break;
                    if (!JsonMatchChar(&c, ',')) return false;
                }
            }
        } else if (strcmp(key, "height_stamps") == 0) {
            if (!JsonMatchChar(&c, '[')) return false;
            if (!JsonMatchChar(&c, ']')) {
                for (;;) {
                    MapZoneHeightStamp item;
                    if (!ParseStampObj(&c, &item)) return false;
                    UpsertStamp(data, &item);
                    if (JsonMatchChar(&c, ']')) break;
                    if (!JsonMatchChar(&c, ',')) return false;
                }
            }
        } else if (strcmp(key, "props") == 0) {
            if (!JsonMatchChar(&c, '[')) return false;
            if (!JsonMatchChar(&c, ']')) {
                for (;;) {
                    MapZonePropData item;
                    if (!ParsePropObj(&c, &item)) return false;
                    UpsertProp(data, &item);
                    if (JsonMatchChar(&c, ']')) break;
                    if (!JsonMatchChar(&c, ',')) return false;
                }
            }
        } else if (strcmp(key, "colliders") == 0) {
            if (!JsonMatchChar(&c, '[')) return false;
            if (!JsonMatchChar(&c, ']')) {
                for (;;) {
                    MapZoneColliderData item;
                    if (!ParseColliderObj(&c, &item)) return false;
                    UpsertCollider(data, &item);
                    if (JsonMatchChar(&c, ']')) break;
                    if (!JsonMatchChar(&c, ',')) return false;
                }
            }
        } else if (strcmp(key, "water") == 0) {
            if (!JsonMatchChar(&c, '[')) return false;
            if (!JsonMatchChar(&c, ']')) {
                for (;;) {
                    MapZoneWaterData item;
                    if (!ParseWaterObj(&c, &item)) return false;
                    UpsertWater(data, &item);
                    if (JsonMatchChar(&c, ']')) break;
                    if (!JsonMatchChar(&c, ',')) return false;
                }
            }
        } else {
            if (!JsonSkipValue(&c)) return false;
        }

        if (JsonMatchChar(&c, '}')) return true;
        if (!JsonMatchChar(&c, ',')) return false;
    }
}

bool MapZoneData_LoadFromVFS(MapZoneData *data, const MapPatchVFS *vfs,
                             const char *zoneId, const char *zoneRelPath)
{
    if (!data || !vfs || !zoneId || !zoneId[0]) return false;
    MapZoneData_Init(data);
    snprintf(data->id, sizeof(data->id), "%s", zoneId);

    char relBase[192];
    if (zoneRelPath && zoneRelPath[0]) {
        snprintf(relBase, sizeof(relBase), "%s", zoneRelPath);
    } else {
        snprintf(relBase, sizeof(relBase), "zones/%s.zone.json", zoneId);
    }

    char resolved[MAP_PATCH_VFS_PATH_CAP];
    bool loadedAny = false;
    if (MapPatchVFS_ResolveFile(vfs, relBase, resolved, sizeof(resolved))) {
        char *txt = MapPatchVFS_ReadTextFile(resolved, NULL);
        if (txt) {
            loadedAny = MapZoneData_ApplyJson(data, txt);
            free(txt);
        }
    }

    // Apply all delta patch files in ascending version order (patch_001 -> patch_002 -> ...)
    char relPatch[192];
    snprintf(relPatch, sizeof(relPatch), "zones/%s.patch.json", zoneId);
    char patchPaths[MAP_PATCH_VFS_MAX_LAYERS][MAP_PATCH_VFS_PATH_CAP];
    const int patchCount = MapPatchVFS_CollectLayerFiles(vfs, relPatch, patchPaths, MAP_PATCH_VFS_MAX_LAYERS);
    for (int i = 0; i < patchCount; ++i) {
        char *txt = MapPatchVFS_ReadTextFile(patchPaths[i], NULL);
        if (txt) {
            if (MapZoneData_ApplyJson(data, txt)) loadedAny = true;
            free(txt);
        }
    }
    return loadedAny;
}

// ============================================================================
// Runtime Helpers (Anchors, Height Stamps, Props, Colliders)
// ============================================================================

static float ZoneSmooth(float e0, float e1, float v)
{
    if (fabsf(e1 - e0) < 1e-6f) return v >= e1 ? 1.0f : 0.0f;
    const float t = Clamp((v - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

bool MapZoneData_FindAnchor(const MapZoneData *data, const char *anchorId, Vector2 *outXZ)
{
    if (!data || !anchorId || !anchorId[0]) return false;
    for (int i = 0; i < data->anchorCount; ++i) {
        if (strcmp(data->anchors[i].id, anchorId) == 0) {
            if (outXZ) *outXZ = (Vector2){data->anchors[i].x, data->anchors[i].z};
            return true;
        }
    }
    return false;
}

float MapZoneData_ApplyHeightStamps(const MapZoneData *data, float x, float z, float baseY)
{
    if (!data || data->stampCount <= 0) return baseY;
    float y = baseY;
    for (int i = 0; i < data->stampCount; ++i) {
        const MapZoneHeightStamp *s = &data->stamps[i];
        const float f = fmaxf(s->feather, 0.5f);
        float mask = 0.0f;
        if (s->kind == MAP_STAMP_CIRCLE) {
            const float dist = hypotf(x - s->cx, z - s->cz);
            mask = 1.0f - ZoneSmooth(fmaxf(0.0f, s->radius - f), s->radius + f, dist);
        } else {
            mask = ZoneSmooth(s->x0 - f, s->x0 + f, x) * (1.0f - ZoneSmooth(s->x1 - f, s->x1 + f, x)) *
                   ZoneSmooth(s->z0 - f, s->z0 + f, z) * (1.0f - ZoneSmooth(s->z1 - f, s->z1 + f, z));
        }
        if (mask > 0.0f) y = Lerp(y, s->targetY, mask);
    }
    return y;
}

bool MapZoneData_IsFoliageExcluded(const MapZoneData *data, float x, float z)
{
    if (!data) return false;
    for (int i = 0; i < data->colliderCount; ++i) {
        const MapZoneColliderData *c = &data->colliders[i];
        const float rx = c->rx + 1.0f;
        const float rz = c->rz + 1.0f;
        if (c->round) {
            const float dx = (x - c->x) / fmaxf(rx, 0.25f);
            const float dz = (z - c->z) / fmaxf(rz, 0.25f);
            if (dx * dx + dz * dz <= 1.0f) return true;
        } else if (fabsf(x - c->x) <= rx && fabsf(z - c->z) <= rz) {
            return true;
        }
    }
    for (int i = 0; i < data->propCount; ++i) {
        const MapZonePropData *p = &data->props[i];
        float hw = p->w*0.5f, hd = p->d*0.5f, front = 0;
        switch (p->kind) {
            case MAP_PROP_PAVING: break;
            case MAP_PROP_WELL_COURT:
                if (p->w <= 1) hw = 2.6f;
                if (p->d <= 1) hd = 2.6f;
                break;
            case MAP_PROP_HOUSE:
                if (p->w <= 1) hw = 3.6f;
                if (p->d <= 1) hd = 2.5f;
                hw += 0.9f;
                front = 4.25f;
                break;
            case MAP_PROP_PAVILION: hw = hd = p->w; break;
            case MAP_PROP_CORRIDOR_HALL: break;
            case MAP_PROP_MARKET_STALL: hw = 1.93f; hd = 1.43f; break;
            case MAP_PROP_NGO_MON: hw = 7.4f; hd = 5.5f; front = 2.6f; break;
            case MAP_PROP_CHINH_DIEN: hw = 19; hd = 23; front = 5; break;
            case MAP_PROP_THAI_MIEU: hw = 6.86f; hd = 5.36f; front = 5.58f; break;
            case MAP_PROP_INDIGO_DYE_RACK: hw = 1.9f; hd = 0.7f; break;
            case MAP_PROP_DYE_VAT_CLUSTER: hw = 1.4f; hd = 1.2f; break;
            case MAP_PROP_SMITHY_FORGE: hw = 2.6f; hd = 1.9f; break;
            case MAP_PROP_INSTRUMENT_RACK: hw = 1.8f; hd = 0.8f; break;
            case MAP_PROP_TIMBER_STACK: hw = 2.4f; hd = 1.3f; break;
            case MAP_PROP_FISHING_NET_RACK: hw = 1.7f; hd = 0.9f; break;
            case MAP_PROP_TRAINING_RACK: hw = 2.9f; hd = 2.2f; break;
            case MAP_PROP_WARD_ARCHWAY: hw = fmaxf(p->w * 0.5f, 2.4f) + 1.0f; hd = 1.2f; break;
            case MAP_PROP_CARGO_HALL:
                hw = (p->w > 4.0f ? p->w : 11.4f) * 0.5f + 0.8f;
                hd = (p->d > 3.5f ? p->d : 6.6f) * 0.5f + 0.9f;
                front = 2.0f;
                break;
            case MAP_PROP_SEMICIRCULAR_WELL_COURT: {
                const float pr = p->w > 4.5f ? p->w : 10.5f;
                hw = pr + 1.4f;
                hd = pr + 1.4f;
                front = 2.4f;
                break;
            }
            case MAP_PROP_BRONZE_FOUNDRY: hw = 3.2f; hd = 2.6f; front = 1.4f; break;
            case MAP_PROP_NOODLE_STALL: hw = 2.6f; hd = 2.0f; front = 1.2f; break;
            case MAP_PROP_MECHANISM_RIG: hw = 2.0f; hd = 1.5f; break;
            case MAP_PROP_BRONZE_ARTIFACT_TABLE: hw = 1.6f; hd = 0.8f; break;
            case MAP_PROP_BRONZE_BRAZIER: hw = 1.1f; hd = 1.1f; break;
            case MAP_PROP_SLAG_MOLD_HEAP: hw = 1.6f; hd = 1.2f; break;
            case MAP_PROP_ORE_CART: hw = 1.2f; hd = 1.9f; break;
            case MAP_PROP_HARBOR_HOIST: hw = 2.0f; hd = 2.4f; break;
            case MAP_PROP_CHAMPA_KALAN: hw = p->w * 0.65f + 1.5f; hd = p->w * 0.65f + 1.5f; front = p->w * 0.48f; break;
            case MAP_PROP_CHAMPA_KOSA_GRHA: hw = p->w * 0.55f + 0.8f; hd = p->d * 0.55f + 0.8f; front = 1.6f; break;
            case MAP_PROP_CHAMPA_GOPURA: hw = p->w * 0.5f + 3.2f; hd = 3.2f; break;
            case MAP_PROP_CHAMPA_ELEPHANT: hw = 1.6f; hd = 2.2f; break;
            case MAP_PROP_GO_SANH_WARES: hw = 1.82f; hd = .49f; break;
            case MAP_PROP_GO_SANH_KILN: hw = 5.0f; hd = 7.15f; break;
            case MAP_PROP_CHAMPA_BRAZIER: hw = 1.2f; hd = 1.2f; break;
            case MAP_PROP_WEAVING_LOOM: hw = 1.3f; hd = 1.6f; break;
            case MAP_PROP_VAUBAN_GATE: hw = p->w * 0.5f + 3.6f; hd = 4.0f; break;
            case MAP_PROP_SHIPYARD_SLIPWAY: hw = 4.2f; hd = 6.0f; break;
            case MAP_PROP_SHOPHOUSE_ROW: hw = (p->bays > 1 ? p->bays : 3) * 2.1f + 0.8f; hd = 4.2f; front = 1.5f; break;
            case MAP_PROP_HAT_BOI_STAGE: hw = p->w * 0.5f + 1.2f; hd = p->d * 0.5f + 1.2f; front = 1.6f; break;
            case MAP_PROP_WATER_SHRINE: hw = 4.8f; hd = 5.0f; front = 1.6f; break;
            case MAP_PROP_MEGALITH_GATE: hw = p->w * 0.5f + 1.4f; hd = 6.2f; break;
            case MAP_PROP_DRAGON_STAIR: hw = p->w * 0.5f + 1.4f; hd = p->d * 0.5f + 1.0f; front = 1.4f; break;
            case MAP_PROP_QUARRY_BLOCK: hw = p->d * 0.6f + 0.8f; hd = p->w * 0.6f + 0.8f; break;
            case MAP_PROP_STONE_GANTRY: hw = 3.6f; hd = 2.8f; break;
            case MAP_PROP_TIERED_ALTAR: hw = p->w * 0.5f + 2.4f; hd = p->w * 0.5f + 2.4f; break;
            case MAP_PROP_MEMORIAL_SHRINE: hw = 4.8f; hd = 5.0f; front = 1.6f; break;
            case MAP_PROP_DONG_SON_PLOUGHSHARES: hw = .9f; hd = .44f; break;
            case MAP_PROP_DONG_SON_DRUM: hw = hd = .55f; break;
            case MAP_PROP_DONG_SON_HOUSE:
                hw = fminf(16, fmaxf(5,p->w))*.5f+.32f;
                hd = fminf(8, fmaxf(3.6f,p->d))*.5f;
                front = 1.55f;
                break;
            case MAP_PROP_STEPPED_WELL: hw = p->w * 0.5f + 1.2f; hd = p->w * 0.5f + 1.2f; break;
            default: continue;
        }
        hw = fmaxf(hw,1.5f)+0.8f;
        hd = fmaxf(hd,1.5f)+0.8f;
        const float dx = x-p->x, dz = z-p->z;
        if (fabsf(dx) > hw+hd+front || fabsf(dz) > hw+hd+front) continue;
        const float c = cosf(p->yaw*DEG2RAD), sn = sinf(p->yaw*DEG2RAD);
        const float localZ = dx*sn+dz*c;
        if (fabsf(dx*c-dz*sn) <= hw && localZ >= -hd && localZ <= hd+front) return true;
    }
    return false;
}

void MapZoneData_DrawProps(const MapZoneData *data,
                           float (*sampleGroundY)(float x, float z, void *ctx), void *ctx)
{
    if (!data || data->propCount <= 0) return;
    for (int i = 0; i < data->propCount; ++i) {
        const MapZonePropData *p = &data->props[i];
        const float y = (p->grounded && sampleGroundY) ? sampleGroundY(p->x, p->z, ctx) : p->y;
        const Vector3 origin = {p->x, y, p->z};
        switch (p->kind) {
            case MAP_PROP_STONE_LANTERN:
                VillageKit_DrawStoneLantern(origin);
                break;
            case MAP_PROP_HOUSE: {
                const VillageHouseSpec spec = {
                    .origin = origin, .yawDeg = p->yaw,
                    .width = p->w, .depth = p->d, .wallHeight = p->h,
                    .roofStyle = (VillageKitRoofStyle)p->roofStyle,
                    .wallStyle = (VillageKitWallStyle)p->wallStyle,
                    .hasVeranda = p->hasVeranda, .hasStonePaving = true,
                    .hasLamp = p->hasLamp, .bays = p->bays > 0 ? p->bays : 3,
                };
                VillageKit_DrawHouse(&spec);
                break;
            }
            case MAP_PROP_PAVILION:
                VillageKit_DrawPavilion(origin, p->yaw, p->w, p->d, p->flag);
                break;
            case MAP_PROP_MARKET_STALL:
                VillageKit_DrawMarketStall(origin, p->yaw, p->seed);
                break;
            case MAP_PROP_STONE_WELL:
                VillageKit_DrawStoneWell(origin, p->yaw);
                break;
            case MAP_PROP_WELL_COURT:
                VillageKit_DrawWellCourt(origin, p->yaw,
                                          p->w > 0.05f ? p->w : 5.2f, p->d > 0.05f ? p->d : 5.2f,
                                          (VillagePavingStyle)p->pavingStyle, p->seed);
                break;
            case MAP_PROP_LANTERN_ROW: {
                const float y2 = (p->grounded && sampleGroundY) ? sampleGroundY(p->x2, p->z2, ctx) : y;
                VillageKit_DrawStoneLanternRow(origin, (Vector3){p->x2, y2, p->z2},
                                                p->bays > 0 ? p->bays : 4,
                                                p->w > 0.05f ? p->w : 1.2f, p->seed);
                break;
            }
            case MAP_PROP_WATER_JAR:
                VillageKit_DrawWaterJar(origin, p->w > 0.05f ? p->w : 0.34f);
                break;
            case MAP_PROP_PAVING:
                VillageKit_DrawAncientPaving(origin, p->yaw, p->w, p->d,
                                             (VillagePavingStyle)p->pavingStyle, p->seed);
                break;
            case MAP_PROP_FOOTBRIDGE: {
                const float y2 = (p->grounded && sampleGroundY) ? sampleGroundY(p->x2, p->z2, ctx) : y;
                VillageKit_DrawFootbridge(origin, (Vector3){p->x2, y2, p->z2}, p->w, p->h);
                break;
            }
            case MAP_PROP_VILLAGE_GATE:
                VillageKit_DrawVillageGate(origin, p->yaw, p->w > 1.0f ? p->w : 6.0f, p->flag);
                break;
            case MAP_PROP_BAMBOO_GATE:
                VillageKit_DrawBambooGate(origin, p->yaw, p->w > 1.0f ? p->w : 3.6f);
                break;
            case MAP_PROP_HAYSTACK:
                VillageKit_DrawHaystack(origin, p->w > 0.2f ? p->w : 1.4f, p->h > 0.2f ? p->h : 2.6f);
                break;
            case MAP_PROP_BAMBOO_FENCE: {
                const float y2 = (p->grounded && sampleGroundY) ? sampleGroundY(p->x2, p->z2, ctx) : y;
                VillageKit_DrawBambooFence(origin, (Vector3){p->x2, y2, p->z2}, p->h > 0.2f ? p->h : 1.2f);
                break;
            }
            case MAP_PROP_NGO_MON:
                ImperialKit_DrawNgoMonGate(origin, p->yaw);
                break;
            case MAP_PROP_CHINH_DIEN:
                ImperialKit_DrawChinhDienLamKinh(origin, p->yaw, p->flag);
                break;
            case MAP_PROP_THAI_MIEU:
                ImperialKit_DrawThaiMieuHall(origin, p->yaw);
                break;
            case MAP_PROP_VINH_LANG:
                ImperialKit_DrawVinhLang(origin, p->yaw);
                break;
            case MAP_PROP_CITADEL_WALL: {
                const float y2 = (p->grounded && sampleGroundY) ? sampleGroundY(p->x2, p->z2, ctx) : y;
                ImperialKit_DrawCitadelWall(origin, (Vector3){p->x2, y2, p->z2}, y, p->h > 0.5f ? p->h : 3.2f, p->flag);
                break;
            }
            case MAP_PROP_ARCHED_BRIDGE:
                ImperialKit_DrawArchedBridge(origin, p->yaw, p->w, p->d, p->h, y - 1.2f);
                break;
            case MAP_PROP_CORRIDOR_HALL:
                ImperialKit_DrawCorridorHall(origin, p->yaw, p->w, p->d);
                break;
            case MAP_PROP_ANCIENT_WELL:
                ImperialKit_DrawAncientWell(origin, p->yaw);
                break;
            case MAP_PROP_INDIGO_DYE_RACK:
                VillageKit_DrawIndigoDyeRack(origin, p->yaw, p->seed);
                break;
            case MAP_PROP_DYE_VAT_CLUSTER:
                VillageKit_DrawDyeVatCluster(origin, p->yaw, p->seed);
                break;
            case MAP_PROP_SMITHY_FORGE:
                VillageKit_DrawSmithyForge(origin, p->yaw, p->flag);
                break;
            case MAP_PROP_INSTRUMENT_RACK:
                VillageKit_DrawInstrumentRack(origin, p->yaw);
                break;
            case MAP_PROP_TIMBER_STACK:
                VillageKit_DrawTimberStack(origin, p->yaw, p->bays > 0 ? p->bays : 3, p->seed);
                break;
            case MAP_PROP_FISHING_NET_RACK:
                VillageKit_DrawFishingNetRack(origin, p->yaw, p->seed);
                break;
            case MAP_PROP_TRAINING_RACK:
                VillageKit_DrawTrainingRack(origin, p->yaw);
                break;
            case MAP_PROP_WARD_ARCHWAY:
                ImperialKit_DrawWardArchway(origin, p->yaw, p->w > 2.4f ? p->w : 4.8f);
                break;
            case MAP_PROP_CARGO_HALL:
                ImperialKit_DrawCargoHall(origin, p->yaw, p->w, p->d);
                break;
            case MAP_PROP_SEMICIRCULAR_WELL_COURT:
                VillageKit_DrawSemiCircularWellCourt(origin, p->yaw,
                    p->w > 4.5f ? p->w : 10.5f,
                    p->d > 1.3f ? p->d : 2.3f,
                    (VillagePavingStyle)p->pavingStyle, p->seed);
                break;
            case MAP_PROP_BRONZE_FOUNDRY:
                VillageKit_DrawBronzeFoundry(origin, p->yaw, p->flag, p->seed);
                break;
            case MAP_PROP_NOODLE_STALL:
                VillageKit_DrawNoodleStall(origin, p->yaw, p->seed);
                break;
            case MAP_PROP_MECHANISM_RIG:
                VillageKit_DrawMechanismRig(origin, p->yaw, p->seed);
                break;
            case MAP_PROP_TIMBER_PALISADE: {
                const float y2 = (p->grounded && sampleGroundY) ? sampleGroundY(p->x2, p->z2, ctx) : y;
                VillageKit_DrawTimberPalisade(origin, (Vector3){p->x2, y2, p->z2},
                    p->h > 0.5f ? p->h : 1.85f, p->seed);
                break;
            }
            case MAP_PROP_BRONZE_ARTIFACT_TABLE:
                VillageKit_DrawBronzeArtifactTable(origin, p->yaw, p->seed);
                break;
            case MAP_PROP_WOODEN_BARGE:
                VillageKit_DrawWoodenBarge(origin, p->yaw,
                    p->w > 5.0f ? p->w : 8.4f,
                    p->d > 1.6f ? p->d : 2.6f,
                    p->y, p->flag, p->seed);
                break;
            case MAP_PROP_BRONZE_BRAZIER:
                VillageKit_DrawBronzeBrazier(origin, p->yaw,
                    p->w > 0.4f && p->w < 4.0f ? p->w : 1.0f,
                    p->flag, p->seed);
                break;
            case MAP_PROP_SLAG_MOLD_HEAP:
                VillageKit_DrawSlagAndMoldHeap(origin, p->yaw, p->seed);
                break;
            case MAP_PROP_ORE_CART:
                VillageKit_DrawOreCart(origin, p->yaw, p->flag, p->seed);
                break;
            case MAP_PROP_HARBOR_HOIST:
                VillageKit_DrawHarborHoist(origin, p->yaw,
                    p->h > 3.5f ? p->h : 5.4f, p->seed);
                break;
            case MAP_PROP_CHAMPA_KALAN: {
                const ChampaKalanSpec spec = {
                    .baseWidth = p->w > 4.0f ? p->w : 9.6f,
                    .totalHeight = p->h > 8.0f ? p->h : 20.0f,
                    .tiers = (p->bays >= 2 && p->bays <= 5) ? p->bays : 4,
                    .sandstoneCorners = p->hasVeranda,
                    .hasVestibule = (p->roofStyle != 1),
                    .litBraziers = p->hasLamp,
                    .glowCore = p->flag,
                    .seed = p->seed,
                };
                ChampaKit_DrawKalan(origin, p->yaw, &spec);
                break;
            }
            case MAP_PROP_CHAMPA_KOSA_GRHA:
                ChampaKit_DrawKosaGrha(origin, p->yaw,
                    p->w > 4.5f ? p->w : 9.2f,
                    p->d > 3.0f ? p->d : 5.2f,
                    p->h > 3.0f ? p->h : 4.2f, p->seed);
                break;
            case MAP_PROP_CHAMPA_GOPURA:
                ChampaKit_DrawGopura(origin, p->yaw,
                    p->w > 3.0f ? p->w : 4.8f,
                    p->h > 3.8f ? p->h : 6.2f, p->seed);
                break;
            case MAP_PROP_CHAMPA_ELEPHANT:
                ChampaKit_DrawElephantGuardian(origin, p->yaw,
                    p->w > 0.4f && p->w < 3.5f ? p->w : 1.15f, p->flag);
                break;
            case MAP_PROP_GO_SANH_WARES:
                ChampaKit_DrawGoSanhWares(origin, p->yaw, p->seed);
                break;
            case MAP_PROP_GO_SANH_KILN:
                ChampaKit_DrawGoSanhKiln(origin, p->yaw, p->flag, p->seed);
                break;
            case MAP_PROP_CHAMPA_BRAZIER:
                ChampaKit_DrawBrazierAltar(origin, p->yaw,
                    p->w > 0.4f && p->w < 3.5f ? p->w : 1.0f, p->flag);
                break;
            case MAP_PROP_WEAVING_LOOM:
                ChampaKit_DrawWeavingLoom(origin, p->yaw, p->seed);
                break;
            case MAP_PROP_VAUBAN_GATE:
                PortKit_DrawVaubanGate(origin, p->yaw,
                    p->w > 3.5f ? p->w : 6.0f, p->h > 4.0f ? p->h : 5.4f, p->seed);
                break;
            case MAP_PROP_RIVER_JUNK:
                PortKit_DrawRiverJunk(origin, p->yaw,
                    p->w > 6.0f ? p->w : 12.5f, p->d > 2.0f ? p->d : 3.4f,
                    p->y, p->flag, p->seed);
                break;
            case MAP_PROP_SHIPYARD_SLIPWAY:
                PortKit_DrawShipyardSlipway(origin, p->yaw, p->y, p->seed);
                break;
            case MAP_PROP_SHOPHOUSE_ROW:
                PortKit_DrawShophouseRow(origin, p->yaw, p->bays, p->seed);
                break;
            case MAP_PROP_HAT_BOI_STAGE:
                PortKit_DrawHatBoiStage(origin, p->yaw,
                    p->w > 6.0f ? p->w : 10.5f, p->d > 4.5f ? p->d : 7.0f, p->seed);
                break;
            case MAP_PROP_NIPA_PALM:
                PortKit_DrawNipaPalmClump(origin, p->yaw,
                    p->w > 0.4f && p->w < 3.0f ? p->w : 1.0f, p->seed);
                break;
            case MAP_PROP_WATER_SHRINE:
                PortKit_DrawWaterShrine(origin, p->yaw, p->seed);
                break;
            case MAP_PROP_MEGALITH_GATE:
                MegalithKit_DrawPomeloArchGate(origin, p->yaw, p->bays > 0 ? p->bays : 1,
                    p->w > 8.0f ? p->w : 13.4f, p->h > 5.0f ? p->h : 7.8f, p->seed);
                break;
            case MAP_PROP_DRAGON_STAIR:
                MegalithKit_DrawHeadlessDragonStair(origin, p->yaw,
                    p->w > 3.0f ? p->w : 6.0f, p->h > 0.8f ? p->h : 1.8f,
                    p->d > 3.0f ? p->d : 6.2f, p->seed);
                break;
            case MAP_PROP_QUARRY_BLOCK:
                MegalithKit_DrawQuarryBlock(origin, p->yaw,
                    p->w > 1.0f ? p->w : 3.4f, p->d > 0.6f ? p->d : 1.5f,
                    p->h > 0.5f ? p->h : 1.1f, p->flag, p->seed);
                break;
            case MAP_PROP_STONE_GANTRY:
                MegalithKit_DrawStoneGantry(origin, p->yaw,
                    p->h > 4.0f ? p->h : 6.4f, p->seed);
                break;
            case MAP_PROP_TIERED_ALTAR:
                MegalithKit_DrawTieredAltar(origin, p->yaw,
                    p->w > 8.0f ? p->w : 22.0f, p->bays > 1 ? p->bays : 4, p->seed);
                break;
            case MAP_PROP_MEMORIAL_SHRINE:
                MegalithKit_DrawMemorialSlabShrine(origin, p->yaw, p->seed);
                break;
            case MAP_PROP_DONG_SON_PLOUGHSHARES:
                VillageKit_DrawDongSonPloughshares(origin, p->yaw);
                break;
            case MAP_PROP_DONG_SON_DRUM:
                VillageKit_DrawDongSonDrum(origin, p->yaw);
                break;
            case MAP_PROP_DONG_SON_HOUSE:
                VillageKit_DrawDongSonHouse(origin, p->yaw, p->w, p->d);
                break;
            case MAP_PROP_STEPPED_WELL:
                MegalithKit_DrawSteppedWell(origin, p->yaw,
                    p->w > 4.0f ? p->w : 8.0f, p->seed);
                break;
        }
    }
}

bool MapZoneData_SampleBridge(const MapZoneData *data, float x, float z,
                              float (*sampleTerrainY)(float, float, void *), void *ctx,
                              Vector3 *position, Vector3 *normal)
{
    if (!data || x < data->minX || x > data->maxX || z < data->minZ || z > data->maxZ)
        return false;
    for (int i = 0; i < data->propCount; ++i) {
        const MapZonePropData *p = &data->props[i];
        if (p->kind != MAP_PROP_FOOTBRIDGE && p->kind != MAP_PROP_ARCHED_BRIDGE) continue;
        const bool grounded = p->grounded && sampleTerrainY;
        const float y = grounded ? sampleTerrainY(p->x, p->z, ctx) : p->y;
        const Vector3 origin = {p->x, y, p->z};
        MapBridge deck;
        if (p->kind == MAP_PROP_FOOTBRIDGE) {
            const float y2 = grounded ? sampleTerrainY(p->x2, p->z2, ctx) : y;
            deck = MapBridge_Foot(origin, (Vector3){p->x2, y2, p->z2}, p->w, p->h);
        } else {
            deck = MapBridge_Arched(origin, p->yaw, p->w, p->d, p->h, y - 1.2f);
        }
        if (MapBridge_Sample(&deck, x, z, position, normal)) return true;
    }
    return false;
}

void MapZoneData_AddColliders(const MapZoneData *data, MapSolidColliderSet *solids)
{
    if (!data || !solids) return;
    for (int i = 0; i < data->colliderCount; ++i) {
        const MapZoneColliderData *c = &data->colliders[i];
        MapProp_AddSolidCollider(solids, c->x, c->z, c->rx, c->rz, c->top, c->round);
    }
}

// ============================================================================
// Generic Pure Data-Driven Zone Runtime (Zero-Recompile Expansion Zones)
// ============================================================================

static void DataZone_DrawGroupCb(void *user)
{
    MapDataZoneRuntime *rt = (MapDataZoneRuntime *)user;
    if (!rt) return;
    MapZoneData_DrawProps(&rt->data, rt->host.sampleGroundY, rt->host.groundCtx);
}

static float DataZone_ShapeHeight(float x, float z, float demY, void *user)
{
    const MapDataZoneRuntime *rt = (const MapDataZoneRuntime *)user;
    if (!rt || rt->data.stampCount <= 0) return demY;
    const float edge =
        ZoneSmooth(rt->data.minX, rt->data.minX + 20.0f, x) *
        (1.0f - ZoneSmooth(rt->data.maxX - 20.0f, rt->data.maxX, x)) *
        ZoneSmooth(rt->data.minZ, rt->data.minZ + 20.0f, z) *
        (1.0f - ZoneSmooth(rt->data.maxZ - 20.0f, rt->data.maxZ, z));
    if (edge <= 0.0f) return demY;
    return Lerp(demY, MapZoneData_ApplyHeightStamps(&rt->data, x, z, demY), edge);
}

static bool DataZone_GetWaterInfo(float x, float z, float *outSurfaceY, float *outWaterDepth, void *user)
{
    const MapDataZoneRuntime *rt = (const MapDataZoneRuntime *)user;
    if (!rt) return false;
    for (int i = 0; i < rt->data.waterCount; ++i) {
        const MapZoneWaterData *w = &rt->data.waters[i];
        const float hw = fmaxf(w->w * 0.5f, 0.5f);
        const float hd = fmaxf(w->d * 0.5f, 0.5f);
        const bool inside = (w->kind == MAP_WATER_DATA_PATCH)
            ? (fabsf(x - w->x) <= hw && fabsf(z - w->z) <= hd)
            : (((x - w->x) / hw) * ((x - w->x) / hw) + ((z - w->z) / hd) * ((z - w->z) / hd) <= 1.0f);
        if (inside) {
            if (outSurfaceY) *outSurfaceY = w->y;
            const float gy = rt->host.sampleGroundY ? rt->host.sampleGroundY(x, z, rt->host.groundCtx) : w->bedY;
            if (outWaterDepth) *outWaterDepth = fmaxf(0.15f, w->y - gy);
            return true;
        }
    }
    return false;
}

static bool DataZone_IsFoliageExcluded(float x, float z, void *user)
{
    const MapDataZoneRuntime *rt = (const MapDataZoneRuntime *)user;
    if (!rt) return false;
    if (DataZone_GetWaterInfo(x, z, NULL, NULL, user)) return true;
    return MapZoneData_IsFoliageExcluded(&rt->data, x, z);
}

static bool DataZone_Load(void *user)
{
    MapDataZoneRuntime *rt = (MapDataZoneRuntime *)user;
    if (!rt || rt->loaded) return true;

    rt->group = (VillageSceneGroup){
        .bounds = {
            .min = {rt->data.minX, -32.0f, rt->data.minZ},
            .max = {rt->data.maxX, 128.0f, rt->data.maxZ},
        },
        .drawStatic = DataZone_DrawGroupCb,
        .drawDynamic = NULL,
        .user = rt,
        .lamp = {0},
    };
    VillageScene_Init(&rt->scene, &rt->group, 1);

    if (rt->data.hasPatch && rt->host.region && rt->host.region->heights && rt->host.buildPatchMesh) {
        MapProp_BuildRegionPatchMesh(&rt->patch, false, 30.0f, rt->host.buildPatchMesh, &rt->patch);
    }

    rt->waterCount = 0;
    for (int i = 0; i < rt->data.waterCount && rt->waterCount < MAP_DATA_ZONE_MAX_WATERS; ++i) {
        const MapZoneWaterData *w = &rt->data.waters[i];
        const MapWaterConfig cfg = MapProp_DefaultPondWaterConfig(
            (Vector3){w->x, w->y, w->z}, w->w * 0.5f, w->d * 0.5f, w->bedY, w->seed);
        rt->waters[rt->waterCount++] = (w->kind == MAP_WATER_DATA_PATCH)
            ? MapProp_CreateWaterPatch((Vector3){w->x, w->y, w->z}, w->w, w->d, cfg)
            : MapProp_CreateWaterSurface(cfg);
    }

    if (rt->data.colliderCount > 0) {
        free(rt->solidStorage);
        rt->solidStorage = (MapSolidCollider *)calloc((size_t)rt->data.colliderCount, sizeof(MapSolidCollider));
        rt->solids = (MapSolidColliderSet){rt->solidStorage, 0, rt->solidStorage ? rt->data.colliderCount : 0};
        MapZoneData_AddColliders(&rt->data, &rt->solids);
    }

    rt->loaded = true;
    return true;
}

static void DataZone_Unload(void *user)
{
    MapDataZoneRuntime *rt = (MapDataZoneRuntime *)user;
    if (!rt) return;
    VillageScene_Unload(&rt->scene);
    for (int i = 0; i < rt->waterCount; ++i) MapProp_UnloadWaterSurface(&rt->waters[i]);
    rt->waterCount = 0;
    free(rt->solidStorage);
    rt->solidStorage = NULL;
    rt->solids = (MapSolidColliderSet){0};
    rt->loaded = false;
}

static void DataZone_Update(float dt, Vector3 focus, void *user)
{
    (void)focus;
    MapDataZoneRuntime *rt = (MapDataZoneRuntime *)user;
    if (!rt) return;
    for (int i = 0; i < rt->waterCount; ++i) {
        if (!rt->waters[i].ready) continue;
        MapProp_UpdateWaterSurface(&rt->waters[i], dt);
        MapProp_PrepareWaterSurface(&rt->waters[i]);
    }
}

static void DataZone_Prepare(Camera3D camera, const MapLightingController *lighting, void *user)
{
    (void)camera;
    MapDataZoneRuntime *rt = (MapDataZoneRuntime *)user;
    if (!rt || !rt->host.staticShader || rt->host.staticShader->shader.id == 0) return;
    VillageScene_Sync(&rt->scene, lighting, rt->host.variantFn, rt->host.variantCtx,
                      rt->host.beforeBakeFn, rt->host.beforeBakeCtx);
}

static void DataZone_DrawOpaque(Vector3 eye, const MapSurfaceLightingState *surfaceState, void *user)
{
    MapDataZoneRuntime *rt = (MapDataZoneRuntime *)user;
    if (!rt || !rt->host.staticShader || !rt->host.batchShader) return;
    const int dbg = rt->host.debugView ? *rt->host.debugView : 0;
    const bool useBaked = (rt->host.staticShader->shader.id != 0);
    VillageScene_DrawOpaque(&rt->scene, eye, *rt->host.staticShader, surfaceState, dbg, useBaked);
    const float t = rt->host.timeSec ? *rt->host.timeSec : 0.0f;
    for (int i = 0; i < rt->waterCount; ++i) {
        if (rt->waters[i].ready) MapProp_DrawWaterBed(&rt->waters[i], t);
    }
    if (rt->host.syncKitContext) rt->host.syncKitContext(false, rt->host.syncKitCtx);
    VillageScene_DrawOverlayAndDynamic(&rt->scene, *rt->host.staticShader, *rt->host.batchShader,
                                       surfaceState, dbg, useBaked);
}

static void DataZone_DrawTransparent(Vector3 eye, void *user)
{
    (void)eye;
    MapDataZoneRuntime *rt = (MapDataZoneRuntime *)user;
    if (!rt) return;
    const float t = rt->host.timeSec ? *rt->host.timeSec : 0.0f;
    for (int i = 0; i < rt->waterCount; ++i) {
        if (rt->waters[i].ready) MapProp_DrawWaterOverlay(&rt->waters[i], t);
    }
}

static void DataZone_DrawCasters(Shader depth, bool staticPass, Matrix lightVP, void *user)
{
    MapDataZoneRuntime *rt = (MapDataZoneRuntime *)user;
    if (!rt || !rt->host.staticShader) return;
    const bool useBaked = (rt->host.staticShader->shader.id != 0);
    VillageScene_DrawShadowCasters(&rt->scene, depth, staticPass, lightVP, useBaked);
}

static void DataZone_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight,
                                      float *inOutGroundY, void *user)
{
    MapDataZoneRuntime *rt = (MapDataZoneRuntime *)user;
    if (!rt || rt->solids.count <= 0) return;
    MapProp_ResolveSolidCollisions(&rt->solids, pos, agentRadius, stepHeight, inOutGroundY,
                                   rt->host.sampleGroundY, rt->host.groundCtx);
}

bool MapDataZone_Register(MapDataZoneRuntime *rt, MapWorldStream *stream,
                          const MapDataZoneHost *host)
{
    if (!rt || !stream || !host || !rt->data.id[0] ||
        rt->data.waterCount > MAP_DATA_ZONE_MAX_WATERS) return false;
    rt->host = *host;
    MapRegionPatch *patchPtr = NULL;
    if (rt->data.hasPatch) {
        if (!MapProp_InitRegionPatch(&rt->patch, rt->data.minX, rt->data.minZ,
                                rt->data.maxX, rt->data.maxZ,
                                rt->data.patchStep > 0.5f ? rt->data.patchStep : 2.5f)) return false;
        patchPtr = &rt->patch;
    }

    return MapWorldStream_RegisterZone(stream, &(MapWorldZoneDesc){
        .id = rt->data.id,
        .minX = rt->data.minX, .minZ = rt->data.minZ,
        .maxX = rt->data.maxX, .maxZ = rt->data.maxZ,
        .loadRadius = rt->data.loadRadius,
        .unloadRadius = rt->data.unloadRadius,
        .proxyRadius = rt->data.proxyRadius,
        .alwaysResident = false,
        .terrainPatch = patchPtr,
        .vtable = {
            .shapeHeight = DataZone_ShapeHeight,
            .getWaterInfo = DataZone_GetWaterInfo,
            .isFoliageExcluded = DataZone_IsFoliageExcluded,
            .load = DataZone_Load,
            .unload = DataZone_Unload,
            .update = DataZone_Update,
            .prepareFrame = DataZone_Prepare,
            .drawOpaque = DataZone_DrawOpaque,
            .drawTransparent = DataZone_DrawTransparent,
            .drawCasters = DataZone_DrawCasters,
            .resolveCollision = DataZone_ResolveCollision,
        },
        .user = rt,
    }) >= 0;
}

void MapDataZone_Destroy(MapDataZoneRuntime *rt)
{
    if (!rt) return;
    DataZone_Unload(rt);
    MapProp_UnloadRegionPatch(&rt->patch);
    MapZoneData_Free(&rt->data);
}
