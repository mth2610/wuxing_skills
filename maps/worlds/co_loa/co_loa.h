#ifndef CO_LOA_MAP_H
#define CO_LOA_MAP_H

#include "raylib.h"
#include <stdbool.h>

void InitCoLoaMap(void);
void UpdateCoLoaMap(float dt);
void DrawCoLoaMap(void);
void DrawTransparentCoLoaMap(void);
void UnloadCoLoaMap(void);

float GetGroundHeightCoLoaMap(float x, float z);
bool  SampleGroundSurfaceCoLoaMap(float x, float z, Vector3 *outPosition, Vector3 *outNormal);
bool  GetWaterInfoCoLoaMap(float x, float z, float *outSurfaceY, float *outWaterDepth);
void  SetWaterInteractorCoLoaMap(Vector3 position, Vector3 velocity, float radius);
void  AddWaterRippleCoLoaMap(Vector3 position, float radius, float intensity);

bool  CoLoa_FindAnchorById(const char *anchorId, Vector3 *outPos);
void  CoLoa_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY);
void  CoLoa_PrepareFrame(Camera3D camera);

#endif // CO_LOA_MAP_H
