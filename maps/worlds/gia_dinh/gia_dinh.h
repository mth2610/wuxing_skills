// maps/worlds/gia_dinh/gia_dinh.h
// Thành Gia Định (Thành Bát Quái 1790 / Bến Nghé / Ba Son, TP.HCM) — Water-element (Hệ Thủy)
// map backed by real Copernicus GLO-30 DEM (tile N10 E106, UTM 48N), built on reusable
// maps/toolkit/ primitives (map_port_kit, map_earthwork, map_village_kit, map_zone_data).
#ifndef GIA_DINH_MAP_H
#define GIA_DINH_MAP_H

#include "maps/map_manager.h"
#include "raylib.h"
#include <stdbool.h>

// @map_id GIA_DINH
void  InitGiaDinhMap(void);
void  UpdateGiaDinhMap(float dt);
void  DrawGiaDinhMap(void);
void  DrawTransparentGiaDinhMap(void);
void  UnloadGiaDinhMap(void);
float GetGroundHeightGiaDinhMap(float x, float z);
bool  SampleGroundSurfaceGiaDinhMap(float x, float z, Vector3 *outPos, Vector3 *outNormal);
bool  GetWaterInfoGiaDinhMap(float x, float z, float *outSurfaceY, float *outDepth);
void  SetWaterInteractorGiaDinhMap(Vector3 pos, Vector3 vel, float radius);
void  AddWaterRippleGiaDinhMap(Vector3 pos, float radius, float strength);
bool  GiaDinh_FindAnchorById(const char *anchorId, Vector3 *outPos);
void  GiaDinh_PrepareFrame(Camera3D camera);
void  GiaDinh_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY);

#endif // GIA_DINH_MAP_H
