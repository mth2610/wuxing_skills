// open_world/ow_autonav.h
// Auto-Navigate v2 (Tự Động Tìm Đường Làm Nhiệm Vụ) for Open World Explore:
//   - 128x128 weighted global A* navigation grid built once per realm (zero malloc)
//   - Water-smart routing: detours around lakes on dry land, crosses edge-to-edge
//     rivers cleanly at the narrowest shallowest ford (zero shoreline spinning)
//   - Cost-aware Line-of-Sight path smoothing + Pure-Pursuit continuous following
//   - Collision-tangent micro-sliding & dynamic A* replanning on obstruction
//   - Calm camera alignment (15 deg deadzone, paused on manual Q/E) & safe Khinh Công
//   - Instant manual override on any WASD / joystick / combat / meditate input
#ifndef OW_AUTONAV_H
#define OW_AUTONAV_H

#include "control/control.h"
#include "sandbox/sandbox_core.h"
#include "raylib.h"
#include <stdbool.h>

typedef enum {
    AUTONAV_SOURCE_NONE = 0,
    AUTONAV_SOURCE_STORY,     // Active Chính Truyện quest
    AUTONAV_SOURCE_DATAU,     // Active Dã Tẩu commission
    AUTONAV_SOURCE_POINT      // Direct world coordinate (tests / waypoints)
} OWAutoNavSource;

typedef enum {
    AUTONAV_ARRIVE_STOP_ONLY = 0,      // Combat / Boss / Dummy — stop at safe range
    AUTONAV_ARRIVE_INTERACT_NPC,       // Story NPC or Dã Tẩu NPC
    AUTONAV_ARRIVE_INTERACT_LINH_MACH, // Meditate or trigger Breakthrough Trial
    AUTONAV_ARRIVE_INTERACT_STELE,     // Inspect Cổ Bi Võ Học / Dịch Trạm
    AUTONAV_ARRIVE_HARVEST_NODE,       // Harvest nearest Herb / Ore / Chest
    AUTONAV_ARRIVE_INTERACT_DATAU_OBJ  // Ancient Seal / Purify Totems
} OWAutoNavArrivalAction;

void OWAutoNav_Init(void);
void OWAutoNav_RebuildNavGrid(void);
bool OWAutoNav_Start(OWAutoNavSource source, Vector3 playerPos);
bool OWAutoNav_StartToPoint(Vector3 targetPos, const char *label, float arriveRadius, Vector3 playerPos);
bool OWAutoNav_StartAutoPriority(Vector3 playerPos);
void OWAutoNav_RequestStart(OWAutoNavSource source); // Safe from UI modals (consumed in OW_Update)
void OWAutoNav_ConsumePendingRequest(Vector3 playerPos);
void OWAutoNav_Cancel(const char *optionalBanner);
bool OWAutoNav_IsActive(void);
OWAutoNavSource OWAutoNav_GetSource(void);

// Waypoint queries (used by Guiding Wind & autotests)
int  OWAutoNav_GetWaypointCount(void);
bool OWAutoNav_GetCurrentWaypoint(Vector3 *outPos);

// Called in game_screen.c after Control_ReadIntent + touch joystick poll, BEFORE Control_Apply.
void OWAutoNav_DriveIntent(PlayerEntity *player, PlayerIntent *inOutIntent,
                           float *inOutCamAngle, bool manualCamInput, float dt);

void OWAutoNav_Draw3D(const PlayerEntity *player, Camera3D cam);
void OWAutoNav_DrawHUD(const PlayerEntity *player);

#endif // OW_AUTONAV_H
