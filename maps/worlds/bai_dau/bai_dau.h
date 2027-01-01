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
    BAI_DAU_OLD_FERRY,
    BAI_DAU_FESTIVAL_STAGE,
    BAI_DAU_DRAGON_EYE_STREAM,
    BAI_DAU_DRAGON_EYE_HOLLOWS,
    BAI_DAU_DRAGON_EYE_SHRINE,
    BAI_DAU_DRAGON_EYE_CAVERN,
    LAM_KINH_WOOD_BRIDGE,
    LAM_KINH_OUTER_MARKET,
    LAM_KINH_WHITE_BRIDGE,
    LAM_KINH_ANCIENT_WELL,
    LAM_KINH_NGO_MON,
    LAM_KINH_PALACE,
    LAM_KINH_OLD_GARDEN,
    LAM_KINH_TIMBER_YARD,
    LAM_KINH_THAI_MIEU,
    LAM_KINH_VINH_LANG,
    LAM_KINH_INN,
    LAM_KINH_ANTIQUE_SHOP,
    LAM_KINH_MUSIC_SHOP,
    LAM_KINH_SMITHY,
    LAM_KINH_FESTIVAL_YARD,
    LAM_KINH_INDIGO_LANE,
    LAM_KINH_HOE_HOUSE,
    LAM_KINH_KAPOK_FERRY,
    LAM_KINH_HEN_HOUSE,
    LAM_KINH_CARGO_WHARF,
    LAM_KINH_SOUTH_GATE,
    LAM_KINH_WEST_GATE,
    LAM_KINH_EAST_BRIDGE,
    LAM_KINH_PAGODA_SE,
    LAM_KINH_PAGODA_NW,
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
bool LamKinh_FindAnchorById(const char *anchorId, Vector3 *outPos);
void BaiDau_SetStoryLighting(int phase);
Color BaiDau_GetSkyColor(void);
void BaiDau_SetInteriorFocus(Vector3 playerPosition);
void BaiDau_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY);
void BaiDau_ClampPlayer(Vector3 *position);

#endif
