// maps/worlds/ho_citadel/ho_citadel.h
// Thành nhà Hồ (Tây Đô / An Tôn, Vĩnh Lộc, Thanh Hóa) — Earth-element (Hệ Thổ)
// UNESCO heritage citadel backed by real Copernicus GLO-30 DEM (N20 E105, UTM 48N),
// built on reusable maps/toolkit/ primitives (map_megalith_kit, map_village_kit,
// map_zone_data, map_foliage_grid, map_props_region).
#ifndef HO_CITADEL_MAP_H
#define HO_CITADEL_MAP_H

#include "maps/map_manager.h"
#include "raylib.h"
#include <stdbool.h>

// @map_id HO_CITADEL
void  InitHoCitadelMap(void);
void  UpdateHoCitadelMap(float dt);
void  DrawHoCitadelMap(void);
void  DrawTransparentHoCitadelMap(void);
void  UnloadHoCitadelMap(void);
float GetGroundHeightHoCitadelMap(float x, float z);
bool  SampleGroundSurfaceHoCitadelMap(float x, float z, Vector3 *outPos, Vector3 *outNormal);
bool  GetWaterInfoHoCitadelMap(float x, float z, float *outSurfaceY, float *outDepth);
void  SetWaterInteractorHoCitadelMap(Vector3 pos, Vector3 vel, float radius);
void  AddWaterRippleHoCitadelMap(Vector3 pos, float radius, float strength);
bool  HoCitadel_FindAnchorById(const char *anchorId, Vector3 *outPos);
void  HoCitadel_PrepareFrame(Camera3D camera);
void  HoCitadel_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY);

#endif // HO_CITADEL_MAP_H
