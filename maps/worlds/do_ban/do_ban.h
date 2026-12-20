// maps/worlds/do_ban/do_ban.h
// Thành Đồ Bàn (Vijaya / Thành Hoàng Đế, Bình Định) — Fire-element (Hệ Hỏa) map
// backed by real Copernicus GLO-30 DEM (tile N13 E109, UTM 49N), built on reusable
// maps/toolkit/ primitives (map_champa_kit, map_earthwork, map_village_kit, map_zone_data).
#ifndef DO_BAN_MAP_H
#define DO_BAN_MAP_H

#include "maps/map_manager.h"
#include "raylib.h"
#include <stdbool.h>

// @map_id DO_BAN
void InitDoBanMap(void);
void UpdateDoBanMap(float dt);
void DrawDoBanMap(void);
void DrawTransparentDoBanMap(void);
void UnloadDoBanMap(void);
float GetGroundHeightDoBanMap(float x, float z);
bool  SampleGroundSurfaceDoBanMap(float x, float z, Vector3 *outPos, Vector3 *outNormal);
bool  GetWaterInfoDoBanMap(float x, float z, float *outSurfaceY, float *outDepth);
void  SetWaterInteractorDoBanMap(Vector3 pos, Vector3 vel, float radius);
void  AddWaterRippleDoBanMap(Vector3 pos, float radius, float strength);
bool  DoBan_FindAnchorById(const char *anchorId, Vector3 *outPos);
void DoBan_PrepareFrame(Camera3D camera);
void DoBan_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY);

#endif // DO_BAN_MAP_H
