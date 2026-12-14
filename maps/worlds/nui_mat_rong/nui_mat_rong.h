#ifndef NUI_MAT_RONG_MAP_H
#define NUI_MAT_RONG_MAP_H

#include "raylib.h"
#include <stdbool.h>

void InitNuiMatRongMap(void);
void UpdateNuiMatRongMap(float dt);
void DrawNuiMatRongMap(void);
void DrawTransparentNuiMatRongMap(void);
void UnloadNuiMatRongMap(void);
void NuiMatRong_PrepareFrame(Camera3D camera);
float GetGroundHeightNuiMatRongMap(float x, float z);
bool SampleGroundSurfaceNuiMatRongMap(float x, float z, Vector3 *outPosition, Vector3 *outNormal);
bool GetWaterInfoNuiMatRongMap(float x, float z, float *outSurfaceY, float *outWaterDepth);
void SetWaterInteractorNuiMatRongMap(Vector3 position, Vector3 velocity, float radius);
void AddWaterRippleNuiMatRongMap(Vector3 position, float radius, float intensity);
void NuiMatRong_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY);

#endif // NUI_MAT_RONG_MAP_H
