#ifndef BAI_DAU_EPISODE_H
#define BAI_DAU_EPISODE_H

#include "raylib.h"

typedef struct {
    Vector2 move;
    bool sprint;
    bool interact;
    bool skip;
    bool guard;
    bool punch;
    bool palm;
    bool kick;
} BaiDauEpisodeInput;

typedef enum {
    BAI_DAU_ROOT_APPROACH, BAI_DAU_ROOT_WINDUP, BAI_DAU_ROOT_OPEN
} BaiDauRootPhase;

typedef struct {
    Vector3 player;
    Vector3 goal;
    int beatNumber;
    int step;
    int health;
    int pay;
    int rootHits;
    unsigned harvestMask;
    BaiDauRootPhase rootPhase;
    float stepClock;
    bool hasTechnique;
    bool hasCompanion;
    bool inScene;
    bool complete;
} BaiDauEpisodeView;

// Requires the Lam Kinh map with Bãi Dâu active. A null save path starts an unsaved playthrough.
bool BaiDauEpisode_Init(const char *savePath);
void BaiDauEpisode_Update(Camera3D *camera, float dt);
void BaiDauEpisode_Advance(Camera3D *camera, float dt, BaiDauEpisodeInput input);
BaiDauEpisodeView BaiDauEpisode_GetView(void);
void BaiDauEpisode_Draw3D(void);
void BaiDauEpisode_DrawHUD(void);
void BaiDauEpisode_Unload(void);

#endif
