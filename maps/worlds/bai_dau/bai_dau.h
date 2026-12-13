#ifndef BAI_DAU_MAP_H
#define BAI_DAU_MAP_H

#include "raylib.h"

typedef enum {
    BAI_DAU_CAKE,
    BAI_DAU_DINH,
    BAI_DAU_TRAINING,
    BAI_DAU_WORKSHOP_PORCH,
    BAI_DAU_WORKSHOP_MIRROR,
    BAI_DAU_WORKSHOP_MASK,
    BAI_DAU_STREAM,
    BAI_DAU_GUAVA,
    BAI_DAU_FLUTE,
    BAI_DAU_GAI_1,
    BAI_DAU_GAI_2,
    BAI_DAU_GAI_3,
    BAI_DAU_ENCOUNTER,
    BAI_DAU_RIVER,
    BAI_DAU_OFFERING_STONE,
    BAI_DAU_HOME_YARD,
    BAI_DAU_HOME_DOOR,
    BAI_DAU_HOME_WINDOW,
    BAI_DAU_PROCESSION,
    BAI_DAU_INCENSE,
    BAI_DAU_ANCHOR_COUNT
} BaiDauAnchor;

void InitLamKinhMap(void);
void DrawLamKinhMap(void);
void DrawTransparentLamKinhMap(void);
void UpdateLamKinhMap(float dt);
void UnloadLamKinhMap(void);
void LamKinh_PrepareFrame(Camera3D camera);
bool LamKinh_HasElevation(void);
Vector3 BaiDau_GetLamKinhEntrance(void);
float GetGroundHeightLamKinhMap(float x, float z);
bool SampleGroundSurfaceLamKinhMap(float x, float z, Vector3 *outPosition, Vector3 *outNormal);
bool GetWaterInfoLamKinhMap(float x, float z, float *outSurfaceY, float *outWaterDepth);
void SetWaterInteractorLamKinhMap(Vector3 position, Vector3 velocity, float radius);
void AddWaterRippleLamKinhMap(Vector3 position, float radius, float intensity);

Vector3 BaiDau_GetAnchor(BaiDauAnchor anchor);
void BaiDau_SetStoryLighting(int phase);
Color BaiDau_GetSkyColor(void);
void BaiDau_SetInteriorFocus(Vector3 playerPosition);
void BaiDau_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY);
void BaiDau_ClampPlayer(Vector3 *position);

#endif
