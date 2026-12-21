// maps/toolkit/map_champa_kit.h
// Reusable, Map-Agnostic Champa Architecture & Craft Toolkit (Bình Định / Vijaya style).
// Built on VillageBake_* so all temples, gatehouses, walls, sculptures, and kilns support
// static GPU baking, directional shading, lighting phases, and shadow-caster passes.
// Conventions: origin is floor center at ground level; local +Z faces the main portal
// (yawDeg = 90 faces +X / East, matching traditional east-facing Champa kalans).
#ifndef MAP_CHAMPA_KIT_H
#define MAP_CHAMPA_KIT_H

#include "maps/toolkit/map_village_kit.h"
#include "raylib.h"
#include <stdbool.h>
#include <stdint.h>

typedef float (*ChampaGroundHeightFn)(float x, float z, void *ctx);

typedef struct {
    float        baseWidth;        // footprint width in metres (e.g. ~9.6 for Tháp Cánh Tiên)
    float        totalHeight;      // apex height in metres (e.g. ~20.0 for Tháp Cánh Tiên)
    int          tiers;            // diminishing upper roof stories (3..4)
    bool         sandstoneCorners; // true = purple-grey sandstone corner pilasters & winged finials
    bool         hasVestibule;     // true = projecting vaulted entrance hall (+Z)
    bool         litBraziers;      // true = flanking sandstone fire braziers outside portal
    bool         glowCore;         // true = warm sanctuary glow (fictional story towers ONLY)
    unsigned int seed;
} ChampaKalanSpec;

// Hoàng Đế bath. Straight bank centred at grade, basin towards -Z.
// Uses metre dimensions (radius >= 5 m). Sampled steps share the drawn profile.
typedef struct {
    Vector3 bank;
    float radius, depth;
} ChampaBath;
float ChampaKit_BathHeight(const ChampaBath *pool, float x, float z);
void ChampaKit_DrawHalfMoonBath(const ChampaBath *pool);

// Sync lighting/shadow context (call alongside VillageKit_SetContext).
void ChampaKit_SetContext(const VillageKitContext *ctx);

// Iconic Bình Định style Champa Kalan sanctuary tower (Tháp Chăm / Tháp Cánh Tiên archetype):
// stepped sandstone/brick plinth, tight-jointed red-brick body with bold corner pilasters,
// east-facing vaulted entry vestibule + 3 blind false-doors with soaring spearhead Kala-Makara
// leaf-arches, diminishing winged roof stories, and pointed sandstone lotus crown finial.
void ChampaKit_DrawKalan(Vector3 origin, float yawDeg, const ChampaKalanSpec *spec);

// Champa Kosa Grha ("Nhà Hỏa" / sacred repository hall) modeled on Tháp Bánh Ít:
// rectangular brick hall with sweeping curved boat/saddle roof and stepped gable horns.
void ChampaKit_DrawKosaGrha(Vector3 origin, float yawDeg, float length, float width,
                            float height, unsigned int seed);

// Champa Gopura (brick & sandstone enclosure gatehouse) with open central passage.
void ChampaKit_DrawGopura(Vector3 origin, float yawDeg, float clearWidth,
                          float height, unsigned int seed);

// Grounded porous laterite & terracotta-brick citadel/temple enclosure wall.
void ChampaKit_DrawEnclosureWall(Vector3 a, Vector3 b, float height,
                                 ChampaGroundHeightFn groundFn, void *ctx);

// Laterite court masonry. Local X follows the wall, foundation below grade.
void ChampaKit_DrawLateriteWall(Vector3 origin, float yawDeg, float length, float height);

// Monumental carved sandstone elephant guardian (Đôi voi đá Champa style).
void ChampaKit_DrawElephantGuardian(Vector3 origin, float yawDeg, float scale, bool tusked);

// Cây Quảng kiln reconstruction, firebox at -Z and six rear vents at +Z.
void ChampaKit_DrawGoSanhKiln(Vector3 origin, float yawDeg, bool active, unsigned int seed);

// Separate rack of celadon bowls and brown jars.
void ChampaKit_DrawGoSanhWares(Vector3 origin, float yawDeg, unsigned int seed);

// Carved sandstone & terracotta sacred fire brazier altar (đài lửa).
void ChampaKit_DrawBrazierAltar(Vector3 origin, float yawDeg, float scale, bool lit);

// Traditional brocade weaving loom frame with red-gold-ochre Champa textile panel.
void ChampaKit_DrawWeavingLoom(Vector3 origin, float yawDeg, unsigned int seed);

#endif // MAP_CHAMPA_KIT_H
