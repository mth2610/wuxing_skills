#include "game/tests/bai_dau_walkthrough.h"

#include "game/bai_dau_episode.h"
#include "maps/map_manager.h"
#include "maps/worlds/bai_dau/bai_dau.h"
#include "story/story_novel.h"

#include <math.h>
#include <stdint.h>
#include "raymath.h"

// Reuse one local half-metre grid at each objective, including the distant
// citadel. The longest leg runs from the Mắt Rồng hollows back to the đình.
enum { COLS = 512, ROWS = 480, CELL_COUNT = COLS * ROWS, CHAPTER_BEATS = 40 };
static float s_minX, s_minZ;
static int s_cols, s_rows;
static const float kStep = 0.5f;
static const float kTick = 1.0f / 60.0f;
static int s_parent[CELL_COUNT];
static int s_queue[CELL_COUNT];
static int s_path[CELL_COUNT];
static int s_pathLeft;
static int s_lastObjective = -1;
static Vector3 s_lastGoal;
static float s_sceneElapsed;
static bool s_sceneActive;
static int s_reloadedAt;
static unsigned s_captured;
static const char *s_capture;
static int s_ticks;
static Camera3D s_gameCamera;
static uint64_t s_beats;

static float Distance(Vector3 a, Vector3 b)
{
    return hypotf(a.x - b.x, a.z - b.z);
}

static Vector3 GroundPoint(float x, float z)
{
    return (Vector3){x, MapManager_GetGroundHeightAt(x, z), z};
}

static Vector3 CellPoint(int cell)
{
    return GroundPoint(s_minX + (cell % COLS) * kStep, s_minZ + (cell / COLS) * kStep);
}

static int PointCell(Vector3 point)
{
    int x = (int)lroundf((point.x - s_minX) / kStep);
    int z = (int)lroundf((point.z - s_minZ) / kStep);
    if (x < 0 || x >= s_cols || z < 0 || z >= s_rows) return -1;
    return z * COLS + x;
}

static bool Walkable(Vector3 p)
{
    // Cross Sông Ngọc on the deck. The walkable bridge reports no water.
    if (p.x > 2760.0f && GetWaterInfoLamKinhMap(p.x, p.z, NULL, NULL)) return false;
    Vector3 resolved = p;
    float ground = p.y;
    BaiDau_ClampPlayer(&resolved);
    MapManager_ResolveCollision(&resolved, 0.28f, 0.18f, &ground);
    return Distance(p, resolved) < 0.035f;
}

static bool FindRoute(Vector3 player, Vector3 goal)
{
    s_pathLeft = 0;
    const float margin = 18.0f;
    float west = fminf(player.x, goal.x), east = fmaxf(player.x, goal.x);
    // The timber yard and well are both east of the crossing.
    if (west > 2760.0f) {
        const Vector3 crossing = BaiDau_GetAnchor(LAM_KINH_WHITE_BRIDGE);
        if ((player.z - crossing.z) * (goal.z - crossing.z) < 0.0f) {
            west = fminf(west, crossing.x);
            east = fmaxf(east, crossing.x);
        }
    }
    s_minX = floorf(west - margin);
    s_minZ = floorf(fminf(player.z, goal.z) - margin);
    s_cols = (int)ceilf((east + margin - s_minX) / kStep) + 1;
    s_rows = (int)ceilf((fmaxf(player.z, goal.z) + margin - s_minZ) / kStep) + 1;
    if (s_cols > COLS || s_rows > ROWS) return false;
    int start = PointCell(player);
    if (start < 0) return false;
    for (int i = 0; i < CELL_COUNT; ++i) s_parent[i] = -1;
    s_parent[start] = start;
    int read = 0, write = 1;
    s_queue[0] = start;
    while (read < write) {
        int here = s_queue[read++];
        Vector3 p = CellPoint(here);
        if (Distance(p, goal) < 1.70f) {
            for (int at = here; at != start; at = s_parent[at])
                s_path[s_pathLeft++] = at;
            return true;
        }
        int x = here % COLS;
        int z = here / COLS;
        const int offsets[][2] = {{1,0}, {-1,0}, {0,1}, {0,-1}};
        for (int i = 0; i < 4; ++i) {
            int nx = x + offsets[i][0], nz = z + offsets[i][1];
            if (nx < 0 || nx >= s_cols || nz < 0 || nz >= s_rows) continue;
            int next = nz * COLS + nx;
            if (s_parent[next] >= 0) continue;
            Vector3 destination = CellPoint(next);
            Vector3 middle = GroundPoint((p.x + destination.x) * 0.5f, (p.z + destination.z) * 0.5f);
            if (!Walkable(destination) || !Walkable(middle)) continue;
            s_parent[next] = here;
            s_queue[write++] = next;
        }
    }
    return false;
}

static bool Capture(unsigned bit, const char *file)
{
    if (s_captured & (1u << bit)) return false;
    s_captured |= 1u << bit;
    s_capture = file;
    return true;
}

static bool SceneCapture(BaiDauEpisodeView view)
{
    if (view.beatNumber == 6 && view.step == 1 && s_sceneElapsed >= 5.1f)
        return Capture(1, "02-guava.png");
    if (view.beatNumber == 8 && s_sceneElapsed >= 4.0f)
        return Capture(2, "03-sprout.png");
    if (view.beatNumber == 9 && view.step == 1 && s_sceneElapsed >= 8.2f)
        return Capture(3, "04-river-memory.png");
    if (view.beatNumber == 10 && view.step == 2 && s_sceneElapsed >= 7.4f)
        return Capture(4, "05-sixth-mask.png");
    if (view.beatNumber == 11 && view.step == 1) {
        if (s_sceneElapsed >= 21.0f) return Capture(7, "08-incense.png");
        if (s_sceneElapsed >= 12.8f) return Capture(6, "07-river-procession.png");
        if (s_sceneElapsed >= 3.9f) return Capture(5, "06-window.png");
    }
    return false;
}

static BaiDauVerifyResult Fail(BaiDauEpisodeView view, const char *reason)
{
    TraceLog(LOG_ERROR, "BAI_DAU_VERIFY: %s at Q%02d step %d (%.2f, %.2f) -> (%.2f, %.2f)",
             reason, view.beatNumber, view.step, view.player.x, view.player.z, view.goal.x, view.goal.z);
    return BAI_DAU_VERIFY_FAILED;
}

// Match the episode's fixed movement step while keeping simulation outside
// the chapter. Normal controller input is exercised by the separate replay.
static bool AdvanceTick(Camera3D *camera, Vector3 *player, BaiDauEpisodeInput input)
{
    if (!player) {
        BaiDauEpisode_Advance(camera, kTick, input);
        return true;
    }
    BaiDauEpisodeView before = BaiDauEpisode_GetView();
    *player = before.player;
    if (!before.inScene) {
        player->x += input.move.x * 4.6f * kTick;
        player->z += input.move.y * 4.6f * kTick;
        BaiDau_ClampPlayer(player);
        float ground = MapManager_GetGroundHeightAt(player->x, player->z);
        MapManager_ResolveCollision(player, 0.22f, 0.18f, &ground);
        player->y = ground;
        Vector3 offset = Vector3Subtract(*player, before.player);
        s_gameCamera.position = Vector3Add(s_gameCamera.position, offset);
        s_gameCamera.target = Vector3Add(s_gameCamera.target, offset);
        *camera = s_gameCamera;
    }
    if (input.interact) {
        if (!BaiDauEpisode_RequestOpenWorldInteract(*player)) return false;
        input.interact = false;
    }
    if (input.skip) {
        BaiDauEpisode_SkipScene();
        input.skip = false;
    }
    const Vector3 original = *player;
    BaiDauEpisode_AdvanceOpenWorld(camera, player, input, kTick);
    if (BaiDauEpisode_IsSceneActive()) {
        float distance = Vector3Distance(camera->target, camera->position);
        return isfinite(distance) && distance > 0.1f && camera->fovy > 0.0f && camera->fovy < 180.0f;
    }
    // Mirror the game screen's position correction after an episode moves
    // the player (the letter of introduction takes the party to Cầu Gỗ).
    Vector3 correction = Vector3Subtract(*player, original);
    if (Vector3LengthSqr(correction) > 1e-6f) {
        camera->position = Vector3Add(camera->position, correction);
        camera->target = Vector3Add(camera->target, correction);
        s_gameCamera.position = Vector3Add(s_gameCamera.position, correction);
        s_gameCamera.target = Vector3Add(s_gameCamera.target, correction);
    }
    return Vector3Distance(camera->position, s_gameCamera.position) < 0.001f &&
           Vector3Distance(camera->target, s_gameCamera.target) < 0.001f &&
           camera->fovy == s_gameCamera.fovy && camera->projection == s_gameCamera.projection;
}

static BaiDauVerifyResult AdvanceWalkthrough(Camera3D *camera, Vector3 *player, const char *savePath)
{
    for (int i = 0; i < 32; ++i) {
        BaiDauEpisodeView view = BaiDauEpisode_GetView();
        if (view.beatNumber >= 1 && view.beatNumber <= CHAPTER_BEATS)
            s_beats |= UINT64_C(1) << (view.beatNumber - 1);
        if (++s_ticks > 60 * 1800) return Fail(view, "walkthrough timed out");
        if (!(s_captured & (1u << 8))) {
            if (!savePath || !savePath[0] || view.beatNumber != 1)
                return Fail(view, "walkthrough requires a fresh scratch save");
            s_gameCamera = *camera;
            Vector3 approach = BaiDau_GetLamKinhEntrance();
            float ridge = MapManager_GetGroundHeightAt(-1800.0f, -690.0f);
            if (!LamKinh_HasElevation() || approach.x < 2500.0f || approach.x > 3500.0f ||
                fabsf(ridge - 205.2f) > 1.0f) {
                return Fail(view, "regional Lam Kinh terrain or approach missing");
            }
            *camera = (Camera3D){
                .position = {3500, 3650, 3900},
                .target = {100, 60, -250},
                .up = {0, 1, 0},
                .fovy = 56.0f,
                .projection = CAMERA_PERSPECTIVE
            };
            Capture(8, "00-lam-kinh-overview.png");
            return BAI_DAU_VERIFY_RUNNING;
        }
        if (view.complete) {
            BaiDauEpisode_Unload();
            if (!BaiDauEpisode_Init(savePath)) return Fail(view, "final checkpoint could not reload");
            view = BaiDauEpisode_GetView();
            if (!view.complete || !view.hasTechnique || !view.hasCompanion || view.pay != 20 ||
                StoryNovel_GetMemoryState("mem_chong_ba_luu") != STORY_MEM_INTACT ||
                StoryNovel_GetMemoryState("mem_ong_phac") != STORY_MEM_INTACT ||
                BaiDauEpisode_GetTotalBeats() != CHAPTER_BEATS ||
                s_captured != 511u || s_beats != ((UINT64_C(1) << CHAPTER_BEATS) - UINT64_C(1))) {
                return Fail(view, "wrong final checkpoint, memory or capture state");
            }
            if (!AdvanceTick(camera, player, (BaiDauEpisodeInput){.move = {1, 0}}))
                return Fail(view, "invalid final exploration camera");
            if (Distance(view.player, BaiDauEpisode_GetView().player) < 0.02f)
                return Fail(view, "free exploration unavailable after finale");
            TraceLog(LOG_INFO, "BAI_DAU_VERIFY: 40 beats (Hoi 1-14), reloads, 20 dong, both memories restored, free exploration and 9 captures passed");
            return BAI_DAU_VERIFY_PASSED;
        }
        if (view.beatNumber == 13 &&
            (StoryNovel_GetMemoryState("mem_chong_ba_luu") != STORY_MEM_ERASED ||
             StoryNovel_GetMemoryState("mem_ong_phac") != STORY_MEM_ERASED))
            return Fail(view, "wrong memory state after dawn");
        if (view.beatNumber == 1 && !(s_captured & 1u)) {
            if (!AdvanceTick(camera, player, (BaiDauEpisodeInput){0}))
                return Fail(view, "initial camera changed");
            Capture(0, "01-cake-yard.png");
            return BAI_DAU_VERIFY_RUNNING;
        }
        if (view.step == 0 && view.beatNumber > s_reloadedAt &&
            (view.beatNumber == 5 || view.beatNumber == 8 || view.beatNumber == 11)) {
            s_reloadedAt = view.beatNumber;
            BaiDauEpisode_Unload();
            if (!BaiDauEpisode_Init(savePath)) return Fail(view, "checkpoint could not reload");
            BaiDauEpisodeView resumed = BaiDauEpisode_GetView();
            if (resumed.beatNumber != view.beatNumber || !resumed.hasTechnique ||
                resumed.hasCompanion != (resumed.beatNumber >= 8) ||
                resumed.pay != (resumed.beatNumber >= 11 ? 20 : 0)) {
                return Fail(resumed, "wrong resumed beat or rewards");
            }
            if (player) {
                Vector3 offset = Vector3Subtract(resumed.player, *player);
                s_gameCamera.position = Vector3Add(s_gameCamera.position, offset);
                s_gameCamera.target = Vector3Add(s_gameCamera.target, offset);
                *player = resumed.player;
            }
            s_lastObjective = -1;
            continue;
        }

        BaiDauEpisodeInput input = {0};
        const bool fighting = view.beatNumber == 8 && view.step == 2;
        if (view.inScene) {
            if (!s_sceneActive) s_sceneElapsed = 0.0f;
            s_sceneActive = true;
            s_sceneElapsed += kTick;
            if (SceneCapture(view)) return BAI_DAU_VERIFY_RUNNING;
            bool watch = (view.beatNumber == 6 && view.step == 1) || view.beatNumber == 8 ||
                         (view.beatNumber == 9 && view.step == 1) ||
                         (view.beatNumber == 10 && view.step == 2) ||
                         (view.beatNumber == 11 && view.step == 1);
            input.skip = !watch;
        } else if (fighting) {
            s_sceneActive = false;
            input.guard = view.rootPhase == BAI_DAU_ROOT_WINDUP;
            input.palm = view.rootPhase == BAI_DAU_ROOT_OPEN;
        } else if (Distance(view.player, view.goal) > 1.84f) {
            s_sceneActive = false;
            int objective = 10 * view.beatNumber + view.step;
            if (s_lastObjective != objective || s_pathLeft == 0 || Distance(s_lastGoal, view.goal) > 0.1f) {
                if (!FindRoute(view.player, view.goal)) return Fail(view, "no traversable route to objective");
                s_lastObjective = objective;
                s_lastGoal = view.goal;
            }
            while (s_pathLeft > 0 && Distance(view.player, CellPoint(s_path[s_pathLeft - 1])) < 0.17f)
                --s_pathLeft;
            Vector3 next = s_pathLeft ? CellPoint(s_path[s_pathLeft - 1]) : view.goal;
            float distance = Distance(view.player, next);
            if (distance > 0.02f)
                input.move = (Vector2){(next.x - view.player.x) / distance, (next.z - view.player.z) / distance};
        } else {
            s_sceneActive = false;
            if (view.beatNumber == 4) {
                input.guard = view.step == 0 || (view.step == 1 && view.stepClock >= 0.68f);
                input.palm = view.step == 2;
                input.kick = view.step == 2;
            } else if (view.beatNumber == 14 && view.step == 0) {
                input.jump = (s_ticks & 1) == 0;
                input.dash = !input.jump;
            } else if (view.beatNumber == 16 && view.step == 0) {
                input.palm = true;
            } else if (view.beatNumber == 20 && view.step == 0) {
                input.punch = true;
            } else if (view.beatNumber == 21 && view.step == 0) {
                input.airJump = true;
            } else if (view.beatNumber == 26 && view.step < 2) {
                input.finisher = view.step == 0;
                input.guard = view.step == 1;
            } else if (view.beatNumber == 29 && view.step == 0) {
                input.palm = true;
            } else if (view.beatNumber == 30 && view.step == 0) {
                input.punch = true;
            } else if ((view.beatNumber == 31 || view.beatNumber == 39) && view.step == 0) {
                input.kick = true;
            } else if (view.beatNumber == 33 && view.step == 0) {
                input.finisher = true;
            } else if (view.beatNumber == 36 && view.step == 0) {
                input.guard = true;
            } else if ((view.beatNumber == 3 && view.step == 1) ||
                       (view.beatNumber == 11 && view.step == 0)) {
                input.punch = true;
            } else {
                input.interact = true;
            }
        }
        if (!AdvanceTick(camera, player, input))
            return Fail(view, "open-world prompt or camera handoff failed");
        if (view.inScene && view.beatNumber == 23 && !BaiDauEpisode_IsSceneActive()) {
            if (Distance(BaiDauEpisode_GetView().player, BaiDau_GetAnchor(LAM_KINH_WOOD_BRIDGE)) > 0.5f)
                return Fail(view, "wrong arrival at Lam Kinh");
            // Let the next prepare pass activate the citadel's collision set.
            return BAI_DAU_VERIFY_RUNNING;
        }
    }
    return BAI_DAU_VERIFY_RUNNING;
}

BaiDauVerifyResult BaiDauVerify_Advance(Camera3D *camera, const char *savePath)
{
    return AdvanceWalkthrough(camera, NULL, savePath);
}

BaiDauVerifyResult BaiDauVerify_AdvanceOpenWorld(Camera3D *camera, Vector3 *player, const char *savePath)
{
    if (!camera || !player) return BAI_DAU_VERIFY_FAILED;
    return AdvanceWalkthrough(camera, player, savePath);
}

const char *BaiDauVerify_TakeCapture(void)
{
    const char *capture = s_capture;
    s_capture = NULL;
    return capture;
}
