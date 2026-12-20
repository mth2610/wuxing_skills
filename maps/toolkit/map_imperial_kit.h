// maps/toolkit/map_imperial_kit.h
// Reusable, Map-Agnostic Vietnamese Imperial Architecture Toolkit (Hậu Lê / Lam Kinh style).
// Built on top of VillageKit / VillageBake so every structure supports static GPU baking,
// directional face shading, lighting phases, night lantern accents, and shadow casters.
#ifndef MAP_IMPERIAL_KIT_H
#define MAP_IMPERIAL_KIT_H

#include "maps/toolkit/map_village_kit.h"
#include "raylib.h"
#include <stdbool.h>

typedef enum {
    IMP_STATUE_NGHE = 0,     // Seated mythical guardian lion (Nghê đá)
    IMP_STATUE_MANDARIN,     // Standing court mandarin (Quan hầu đá)
    IMP_STATUE_HORSE,        // Saddled imperial horse (Ngựa đá)
    IMP_STATUE_ELEPHANT,     // Imperial elephant (Voi đá)
    IMP_STATUE_TIGER         // Guardian tiger/rhino (Hổ đá)
} ImperialStatueKind;

typedef enum {
    IMP_STYLE_HAU_LE = 0,     // Vermilion lacquer, gilded finials, Thanh Hóa limestone (default)
    IMP_STYLE_BRONZE_AGE,     // Dark weathered ironwood, charcoal-slate tile, aged bronze fittings
} ImperialStyle;

typedef float (*ImperialGroundHeightFn)(float x, float z, void *ctx);

// Sync lighting/shadow context (call alongside VillageKit_SetContext).
void ImperialKit_SetContext(const VillageKitContext *ctx);
// Select architectural era/element palette (default: IMP_STYLE_HAU_LE).
void ImperialKit_SetStyle(ImperialStyle style);
ImperialStyle ImperialKit_GetStyle(void);

// Widths are successive column spacings. The outer rows span depth.
// Origin is the center at floor level. Front faces local +Z.
typedef struct {
    const float *widths;
    int bays, rows;
    float depth, height, radius;
    bool doors, openCenter, backWall;
} ImperialFrameSpec;

void ImperialKit_DrawTimberFrame(Vector3 origin, float yawDeg, const ImperialFrameSpec *spec);

// --- Low-Level Imperial Architectural Elements ---
void ImperialKit_DrawLotusColumn(Vector3 basePos, float height, float radius, bool vermilion);
void ImperialKit_DrawLatticeDoorBay(Vector3 center, float yawDeg, float width, float height, bool openLeaves);
void ImperialKit_DrawImperialRoof(Vector3 center, float yawDeg, float width, float depth,
                                  float rise, bool doubleTier, bool goldRidge);
void ImperialKit_DrawDragonStairs(Vector3 bottomCenter, float yawDeg, float width,
                                  float rise, float run, int steps);
void ImperialKit_DrawStoneGuardian(Vector3 origin, float yawDeg, ImperialStatueKind kind);
void ImperialKit_DrawStoneEmbankment(Vector3 a, Vector3 b, float topY, float bottomY);
void ImperialKit_DrawBronzeTripod(Vector3 origin);
void ImperialKit_DrawSpiritPillar(Vector3 origin, float height);
void ImperialKit_DrawSacredTree(Vector3 origin, float scale, unsigned int seed);

// --- Complete Historical / Archaeological Lam Kinh Structures ---
void ImperialKit_DrawCitadelWall(Vector3 a, Vector3 b, float baseY, float height, bool withBastions);
void ImperialKit_DrawCitadelWallGrounded(Vector3 a, Vector3 b, float height, bool withBastions,
                                         ImperialGroundHeightFn groundFn, void *groundCtx);
void ImperialKit_DrawArchedBridge(Vector3 center, float yawDeg, float length, float width,
                                  float archHeight, float waterY);
void ImperialKit_DrawNgoMonGate(Vector3 origin, float yawDeg);
void ImperialKit_DrawCorridorHall(Vector3 origin, float yawDeg, float length, float depth);
void ImperialKit_DrawChinhDienLamKinh(Vector3 origin, float yawDeg, bool withRepairScaffolding);
void ImperialKit_DrawThaiMieuHall(Vector3 origin, float yawDeg);
void ImperialKit_DrawVinhLang(Vector3 origin, float yawDeg);
void ImperialKit_DrawAncientWell(Vector3 origin, float yawDeg);

// --- Urban Craft-Ward & Trade-Dock Architecture ---
// Timber/stone craft-ward archway (cổng phường thợ) with upturned indigo-slate
// eaves, hanging lacquer plaque, stone column bases, and paired lanterns.
void ImperialKit_DrawWardArchway(Vector3 origin, float yawDeg, float clearWidth);
// City cargo warehouse / dock shed (kho bến hàng): raised bluestone loading
// plinth, open timber bays with wooden shutters, slate-indigo tiled roof, sign.
void ImperialKit_DrawCargoHall(Vector3 origin, float yawDeg, float width, float depth);

#endif // MAP_IMPERIAL_KIT_H
