// game/game_screen.h
// The real (production-bound) gameplay screen — as opposed to sandbox/,
// which stays the dev/test harness (debug panels, tuning sliders, autotest)
// and is never touched by this module. This IS MODULES_ROADMAP.md Module 7
// (Game Mode, see GAME_API.md): the Phase 0 match loop vs Boss Hắc Diện Tôn
// Giả on DEFAULT_ARENA — intro title card, FIGHTING with control/-driven
// movement/casting and the game_rules.h zone modifier table applied to the
// player, VICTORY/DEFEAT overlays. Basic attack (đấm/đá/chưởng, auto-target,
// wall synergy) deliberately stays here rather than control/ — it couples to
// character animation and VFX, which pure logic modules must not touch.
//
// Reuses sandbox_core.h's PlayerEntity (position + Entity agentId) — main.c's
// global `player`, spawned once via InitSandbox at startup. The match reset
// respawns its pool agent when a previous match killed it.
#ifndef GAME_SCREEN_H
#define GAME_SCREEN_H

#include "raylib.h"
#include "sandbox/sandbox_core.h"
#include "character/modular_character.h"
#include <stdbool.h>

// Module 7 (Game Mode) state machine — the Phase 0 match loop against Boss
// Hắc Diện Tôn Giả on DEFAULT_ARENA. GAME_MENU is represented by main.c's
// SCREEN_MAIN_MENU (this screen is only updated while active); the states
// below are the in-match flow.
typedef enum {
    GAME_MENU = 0,       // owned by main.c's screen switcher
    GAME_ARENA_INTRO,    // boss title card; boss spawns at the end
    GAME_FIGHTING,       // control + combat + boss AI + zone rules live
    GAME_VICTORY,        // boss died — ENTER returns to menu
    GAME_DEFEAT          // player died (HP or ring-out) — ENTER returns to menu
} GameState;

GameState GameScreen_GetState(void);

// Match mode (Đợt A3). BOSS = the offline Hắc Diện match (default, also the
// net invasion dev path via WUXING_NET_BOSS=1). TEAM_BATTLE = PvP
// elimination, 1v1 → 4v4: two spawn clusters, no boss/minions, the side
// with no living heroes loses, ENTER (host) rematches the whole room.
// Set BEFORE GameScreen_Init — main.c picks per entry point (menu → BOSS,
// lobby start → TEAM_BATTLE).
typedef enum {
    GAME_MODE_BOSS = 0,
    GAME_MODE_TEAM_BATTLE,
    GAME_MODE_EXPLORE,         // Mode 1: Khám Phá Thế Giới (5 Map Ngũ Hành, Quái, Dã Tẩu)
    GAME_MODE_PVP_ESCORT_1V1,  // Mode 2A: Đấu Trường Song Linh Hộ Pháp 1vs1
    GAME_MODE_PVP_ESCORT_2V2   // Mode 2B: Đấu Trường Song Linh Hộ Pháp 2vs2
} GameMode;
void GameScreen_SetMode(GameMode mode);
GameMode GameScreen_GetMode(void);

// Explore realm selector (0=Thủy, 1=Mộc, 2=Hỏa, 3=Thổ, 4=Kim)
void GameScreen_SetExploreRealm(int realmId);
int  GameScreen_GetExploreRealm(void);
// Select the offline Lam Kinh story area without changing the five realm IDs.
// Set this before GameScreen_Init. A null path starts an unsaved chapter.
void GameScreen_SetExploreLamKinh(bool enabled, const char *savePath);
void GameScreen_SetExploreLamKinhCitadel(bool enabled);
void GameScreen_SetExploreNuiMatRong(bool enabled);
void GameScreen_SetExploreCoLoa(bool enabled);
void GameScreen_SetExploreDoBan(bool enabled);
void GameScreen_SetExploreGiaDinh(bool enabled);
void GameScreen_SetExploreHoCitadel(bool enabled);
bool GameScreen_IsExploreLamKinh(void);

// Drive the normal input path with a repeatable route during offline Explore.
void GameScreen_SetBenchmarkReplay(bool enabled);

// Called once at startup (alongside InitSandbox) — does not re-run per
// screen-switch, matching how InitSandbox itself is only called once.
// Resets the match (state → GAME_ARENA_INTRO, player at the arena spawn).
void GameScreen_Init(PlayerEntity *player);
void GameScreen_Shutdown(void);

// Match state machine tick + control intents + camera (wheel/Q/E orbit).
// Call only while this screen is active.
void GameScreen_Update(PlayerEntity *player, Camera3D *camera, float dt);

// Resolve remote poses and prepare newly equipped assets before shadow and color draws.
void GameScreen_PrepareRender(const PlayerEntity *player, float frameDt,
                              uint64_t wardrobeEpoch, ModularPreparedMeshFn visit, void *userData);

// User-selected software frame cap, with zero indicating uncapped.
int  GameScreen_GetTargetFPS(void);
void GameScreen_SetTargetFPS(int fps);
void GameScreen_CycleTargetFPS(void);

// Draws the player's own character mesh + fake shadow. Call inside the
// existing MyBeginMode3D/MyEndMode3D block, alongside where
// MapManager_DrawActive() already runs unconditionally every frame.
void GameScreen_Draw3D(const PlayerEntity *player);

// Real HUD — HP + mana bars (reads real Entity health/mana, no placeholder
// data — Agent.mana landed this pass, see entities/entities.h). Call after
// EndMode3D, in the 2D overlay pass.
void GameScreen_DrawHUD(const PlayerEntity *player);

// True exactly once the frame ESC is pressed while this screen is active;
// clears itself after being read. main.c should switch back to
// SCREEN_MAIN_MENU when this returns true.
bool GameScreen_RequestedBackToMenu(void);

// Online match: the EOS join code to show in the HUD while the host waits
// for an opponent ("MA PHONG: XXXXX"). NULL/empty clears it (main.c sets it
// after Net_StartHostOnline succeeds and clears it on back-to-menu).
void GameScreen_SetOnlineCode(const char *code);

// Triggered by main.c when a host-driven Hero Bot casts a skill or melee swing.
void GameScreen_OnBotCast(int agentId, int skillIndex, Vector3 aim);

#endif // GAME_SCREEN_H
