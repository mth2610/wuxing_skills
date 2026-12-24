// maps/toolkit/map_port_kit.h
// Reusable, Map-Agnostic Southern River-Port, Vauban Citadel & Cultural Craft Toolkit.
// Built on VillageBake_* so all gatehouses, junks, slipways, shophouses, hát bội stages,
// water-palm clumps, and river shrines support static GPU baking, directional shading,
// lighting phases, and shadow-caster passes.
// Conventions: origin is floor/waterline center; local +Z faces forward / riverfront.
#ifndef MAP_PORT_KIT_H
#define MAP_PORT_KIT_H

#include "maps/toolkit/map_village_kit.h"
#include "raylib.h"
#include <stdbool.h>
#include <stdint.h>

// Sync lighting/shadow context (call alongside VillageKit_SetContext).
void PortKit_SetContext(const VillageKitContext *ctx);

// Vauban gatehouse with a granite arch, crenellated parapet and watch pavilion.
// Passage width is max(clearWidth, 4.4 m). The vault springs at max(height,
// 4.8 m) - 2.12 m. Allow 3.2 m each side for the piers, 7.4 m deep.
void PortKit_DrawVaubanGate(Vector3 origin, float yawDeg, float clearWidth,
                            float height, unsigned int seed);

// Southern river/ocean trading junk (ghe bầu / thuyền buôn): upturned painted prow,
// planked hull, arched cabin, masts, optional hoisted bamboo-battened sails, mooring pole.
void PortKit_DrawRiverJunk(Vector3 origin, float yawDeg, float length, float width,
                           float waterY, bool hasSail, unsigned int seed);

// Timber boatbuilding slipway (xưởng đóng thuyền / Thủy Xưởng) running down into water
// with keel blocks, half-built ribbed wooden hull, plank stacks, and sawyer trestle.
void PortKit_DrawShipyardSlipway(Vector3 origin, float yawDeg, float waterY, unsigned int seed);

// Sino-Viet covered-arcade shophouses (2..5 bays, each 4.2 m wide) with
// shuttered galleries, trade signboards, stepped party walls and lanterns.
void PortKit_DrawShophouseRow(Vector3 origin, float yawDeg, int bays, unsigned int seed);

// Southern communal-hall / hát bội stage pavilion with raised timber deck, backdrop
// screen, wing drapes, lacquered posts, dark-tile roof, and hanging lanterns.
void PortKit_DrawHatBoiStage(Vector3 origin, float yawDeg, float width, float depth,
                             unsigned int seed);

// Tropical riverside water-coconut (dừa nước) frond clump grounded at bank waterline.
void PortKit_DrawNipaPalmClump(Vector3 origin, float yawDeg, float scale, unsigned int seed);

// Respectful Southern river/coastal guardian shrine (miếu bến sông / miếu Nghinh Ông motif).
void PortKit_DrawWaterShrine(Vector3 origin, float yawDeg, unsigned int seed);

#endif // MAP_PORT_KIT_H
