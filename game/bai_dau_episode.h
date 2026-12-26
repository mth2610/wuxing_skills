#ifndef BAI_DAU_EPISODE_H
#define BAI_DAU_EPISODE_H

#include "open_world/ow_story.h"
#include "character/modular_character.h"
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
    bool finisher;
    bool jump;
    bool airJump;
    bool dash;
    bool glide;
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

// On the render thread before the chapter intro. Call Unload even if cancelled.
void BaiDauEpisode_PrewarmAssets(void);
// Visit the opening cast once per render-target epoch after mesh preparation.
void BaiDauEpisode_PrewarmPipelines(uint64_t epoch, ModularPreparedMeshFn visit, void *userData);
// Requires the Lam Kinh map with Bãi Dâu active. A null save path starts an unsaved playthrough.
bool BaiDauEpisode_Init(const char *savePath);
void BaiDauEpisode_Advance(Camera3D *camera, float dt, BaiDauEpisodeInput input);
BaiDauEpisodeView BaiDauEpisode_GetView(void);
void BaiDauEpisode_DrawOpenWorld3D(void);
// Uses the Open World player's controller position and camera. Only a scene
// or a retry can override these inputs.
void BaiDauEpisode_AdvanceOpenWorld(Camera3D *camera, Vector3 *playerPosition,
                                    BaiDauEpisodeInput actions, float dt);
bool BaiDauEpisode_IsActive(void);
bool BaiDauEpisode_IsSceneActive(void);
bool BaiDauEpisode_GetOpenWorldQuest(StoryQuestDef *out);
bool BaiDauEpisode_GetOpenWorldDialogue(StoryDialogueView *out);
bool BaiDauEpisode_GetOpenWorldGuide(Vector3 *out);
const char *BaiDauEpisode_GetOpenWorldPrompt(Vector3 playerPosition);
bool BaiDauEpisode_RequestOpenWorldInteract(Vector3 playerPosition);
void BaiDauEpisode_SkipScene(void);
// Fast quest-testing & dev-jump helpers (teleport, skip beat, jump to episode 1..6)
void BaiDauEpisode_DevJumpToBeat(int beat1Based);
void BaiDauEpisode_DevJumpToEpisode(int ep1Based);
void BaiDauEpisode_DevSkipCurrentBeat(void);
void BaiDauEpisode_DevTeleportToGoal(void);
int  BaiDauEpisode_GetCurrentEpisode(void);
int  BaiDauEpisode_GetTotalBeats(void);
// Edge-triggered once when BEAT_H14_CO_LOA_LEAD finishes (unlocks MOBA + epilogue).
bool BaiDauEpisode_ConsumeChapter1JustCompleted(void);
void BaiDauEpisode_GetChapterProgress(int *outCompletedBeats, int *outTotalBeats,
                                      int *outCurrentEpisode, int *outTotalEpisodes);
// Deletes the story save file and resets StoryNovel progress so Ep.1 starts fresh.
void BaiDauEpisode_ResetSaveFile(const char *savePath);
void BaiDauEpisode_Unload(void);

#endif
