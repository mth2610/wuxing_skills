// maps/toolkit/map_megalith_kit.h
// Reusable, Map-Agnostic Dry-Stone Megalithic Citadel, Pomelo-Arch Gate,
// Quarry Workshop, Carved Stone Stair & Open-Air Altar Toolkit.
// Built on VillageBake_* so all ashlar walls, triple/single pomelo-segment
// (múi bưởi) stone gates, headless dragon stairs, quarry blocks, timber A-frame
// gantries, tiered Nam Giao altars, memorial shrines, and stepped wells support
// static GPU baking, directional shading, lighting phases, and shadow passes.
// Conventions: origin is floor/ground center; local +Z faces outward/forward.
#ifndef MAP_MEGALITH_KIT_H
#define MAP_MEGALITH_KIT_H

#include "maps/toolkit/map_village_kit.h"
#include "raylib.h"
#include <stdbool.h>
#include <stdint.h>

// Sync lighting/shadow context (call alongside VillageKit_SetContext).
void MegalithKit_SetContext(const VillageKitContext *ctx);

// Unbonded dry-stone ashlar curtain wall running from a to b with oversized lower
// courses, tapering upper blocks, weathered stone parapet, and earthen inner ramp.
// Leave an opening [gapStart .. gapStart + gapWidth] measured from a along (b - a).
void MegalithKit_DrawStoneWallSpan(Vector3 a, Vector3 b, float height, float thickness,
                                   float gapStart, float gapWidth, unsigned int seed);

// Monumental stone citadel gate with interlocking wedge-shaped pomelo-segment
// (múi bưởi) voussoir arch(es): arches=3 for grand triple-arch South Gate, arches=1
// for cardinal single-arch gates. Deep barrel vault(s), battered stone cheeks,
// stepped upper terrace, and crenellated stone parapet.
void MegalithKit_DrawPomeloArchGate(Vector3 origin, float yawDeg, int arches,
                                    float totalWidth, float wallHeight, unsigned int seed);

// Ceremonial limestone staircase flanked by paired sinuous 7-curve headless stone
// dragon balustrades (respecting surviving Trần–Hồ archaeological form).
void MegalithKit_DrawHeadlessDragonStair(Vector3 origin, float yawDeg, float width,
                                         float rise, float run, unsigned int seed);

// Split green-limestone megalith quarry block with chisel wedge grooves, optionally
// resting on cylindrical wooden log rollers (con lăn gỗ) for transport.
void MegalithKit_DrawQuarryBlock(Vector3 origin, float yawDeg, float length,
                                 float width, float height, bool onRollers, unsigned int seed);

// Heavy timber A-frame / tripod megalith-lifting gantry derrick with crossbeam,
// rope tackle, counterweight capstan, and suspended stone sling.
void MegalithKit_DrawStoneGantry(Vector3 origin, float yawDeg, float height, unsigned int seed);

// Multi-tiered open-air ceremonial altar (Nam Giao motif): concentric square stone
// terraces, cardinal stepped ramps, central earthen-stone circular summit platform.
void MegalithKit_DrawTieredAltar(Vector3 origin, float yawDeg, float baseSize,
                                 int tiers, unsigned int seed);

// Quiet modest memorial sanctuary housing a carved sacred stone slab/stele and
// bronze/stone incense censer (e.g., đền thờ nàng Bình Khương motif).
void MegalithKit_DrawMemorialSlabShrine(Vector3 origin, float yawDeg, unsigned int seed);

// Deep square tiered stone-stepped royal purification well (Giếng Vua motif).
void MegalithKit_DrawSteppedWell(Vector3 origin, float yawDeg, float size, unsigned int seed);

#endif // MAP_MEGALITH_KIT_H
