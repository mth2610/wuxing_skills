// open_world/ow_autonav.c
// Auto-Navigate v2: 128x128 Weighted Global A* + Cost-Aware LOS Smoothing + Pure-Pursuit
#include "open_world/ow_autonav.h"
#include "open_world/ow_cultivation.h"
#include "open_world/ow_loot.h"
#include "open_world/ow_npc.h"
#include "open_world/ow_quest_npc.h"
#include "open_world/ow_story.h"
#include "open_world/ow_story_ui.h"
#include "open_world/ow_world.h"
#include "boss/boss_system.h"
#include "entities/entities.h"
#include "game/bai_dau_episode.h"
#include "game/quest_datau.h"
#include "maps/map_manager.h"
#include "ui/ui.h"
#include "ui/ui_hub.h"
#include "ui/ui_theme.h"
#include "raymath.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

// =============================================================================
// 1. Static 128x128 Navigation Grid & Binary-Heap A* Storage (Zero malloc)
// =============================================================================

#define NAV_GRID_W       128
#define NAV_GRID_H       128
#define NAV_GRID_CELLS   (NAV_GRID_W * NAV_GRID_H)
#define NAV_MAX_RAW_PATH 512
#define NAV_MAX_WAYPTS   96

static bool     s_gridReady = false;
static float    s_gridMinX = -200.0f;
static float    s_gridMinZ = -200.0f;
static float    s_gridCellW = 4.0f;
static float    s_gridCellH = 4.0f;
static uint8_t  s_baseCost[NAV_GRID_CELLS];    // 0 = blocked, 1..254 = traversal cost
static uint8_t  s_tempPenalty[NAV_GRID_CELLS]; // dynamic stuck avoidance penalty

// A* working buffers (timestamped to avoid 16K memset per search)
static uint32_t s_gScore[NAV_GRID_CELLS];
static uint32_t s_fScore[NAV_GRID_CELLS];
static uint16_t s_parent[NAV_GRID_CELLS];
static uint16_t s_visitStamp[NAV_GRID_CELLS];
static uint16_t s_closedStamp[NAV_GRID_CELLS];
static uint16_t s_heap[NAV_GRID_CELLS + 1];
static uint16_t s_heapPos[NAV_GRID_CELLS];
static uint16_t s_curStamp = 0;

// Smoothed waypoint polyline
static Vector3  s_waypoints[NAV_MAX_WAYPTS];
static int      s_wpCount = 0;
static int      s_wpIndex = 0;
static Vector3  s_plannedGoalPos = { 0 };
static float    s_replanCooldown = 0.0f;

// Active Auto-Nav session state
typedef struct {
    bool                   valid;
    Vector3                pos;
    float                  arriveRadius;
    OWAutoNavArrivalAction action;
    int                    targetNpcId;
    char                   label[96];
} AutoNavTarget;

static bool            s_active = false;
static OWAutoNavSource s_source = AUTONAV_SOURCE_NONE;
static OWAutoNavSource s_pendingReq = AUTONAV_SOURCE_NONE;
static AutoNavTarget   s_directTarget = { 0 };
static AutoNavTarget   s_lastTarget = { 0 };
static Vector2         s_smoothDir = { 0.0f, 0.0f };
static float           s_clock = 0.0f;
static float           s_windRefreshTimer = 0.0f;
static float           s_dashCooldown = 0.0f;
static float           s_manualCamPause = 0.0f;

// Stuck tracking (triggers A* replan with temp cell penalty — never oscillates!)
static Vector3         s_progressAnchor = { 0 };
static float           s_progressTimer = 0.0f;
static float           s_totalStuckSec = 0.0f;

static float DistXZ(Vector3 a, Vector3 b) {
    float dx = a.x - b.x;
    float dz = a.z - b.z;
    return sqrtf(dx * dx + dz * dz);
}

static float WrapAngleRad(float a) {
    while (a > PI) a -= 2.0f * PI;
    while (a < -PI) a += 2.0f * PI;
    return a;
}

static inline int CellIdx(int gx, int gz) {
    return gz * NAV_GRID_W + gx;
}

static void WorldToGrid(float wx, float wz, int *outGx, int *outGz) {
    int gx = (int)floorf((wx - s_gridMinX) / s_gridCellW);
    int gz = (int)floorf((wz - s_gridMinZ) / s_gridCellH);
    if (gx < 0) gx = 0;
    if (gx >= NAV_GRID_W) gx = NAV_GRID_W - 1;
    if (gz < 0) gz = 0;
    if (gz >= NAV_GRID_H) gz = NAV_GRID_H - 1;
    *outGx = gx;
    *outGz = gz;
}

static Vector3 GridToWorld(int gx, int gz) {
    float wx = s_gridMinX + ((float)gx + 0.5f) * s_gridCellW;
    float wz = s_gridMinZ + ((float)gz + 0.5f) * s_gridCellH;
    return (Vector3){ wx, MapManager_GetGroundHeightAt(wx, wz), wz };
}

static uint32_t EffectiveCellCost(int idx) {
    uint8_t base = s_baseCost[idx];
    if (base == 0u) return 0u;
    uint32_t c = (uint32_t)base + (uint32_t)s_tempPenalty[idx];
    return (c > 250u) ? 250u : c;
}

void OWAutoNav_RebuildNavGrid(void) {
    float minX = 0.0f, maxX = 0.0f, minZ = 0.0f, maxZ = 0.0f;
    if (!MapManager_GetActivePlayableRect(&minX, &maxX, &minZ, &maxZ) ||
        (maxX - minX) < 20.0f || (maxZ - minZ) < 20.0f) {
        // Safe fallback bounding box for maps without explicit playable rect
        Vector3 sp = MapManager_GetActiveSpawnPoint();
        minX = sp.x - 240.0f; maxX = sp.x + 240.0f;
        minZ = sp.z - 240.0f; maxZ = sp.z + 240.0f;
    }

    s_gridMinX = minX;
    s_gridMinZ = minZ;
    s_gridCellW = (maxX - minX) / (float)NAV_GRID_W;
    s_gridCellH = (maxZ - minZ) / (float)NAV_GRID_H;
    if (s_gridCellW < 0.5f) s_gridCellW = 0.5f;
    if (s_gridCellH < 0.5f) s_gridCellH = 0.5f;

    float sampleStep = fmaxf(s_gridCellW, s_gridCellH);
    memset(s_tempPenalty, 0, sizeof(s_tempPenalty));

    // Sample heights first for accurate slope checks
    static float s_cellY[NAV_GRID_CELLS];
    for (int gz = 0; gz < NAV_GRID_H; gz++) {
        float wz = s_gridMinZ + ((float)gz + 0.5f) * s_gridCellH;
        for (int gx = 0; gx < NAV_GRID_W; gx++) {
            float wx = s_gridMinX + ((float)gx + 0.5f) * s_gridCellW;
            s_cellY[CellIdx(gx, gz)] = MapManager_GetGroundHeightAt(wx, wz);
        }
    }

    for (int gz = 0; gz < NAV_GRID_H; gz++) {
        float wz = s_gridMinZ + ((float)gz + 0.5f) * s_gridCellH;
        for (int gx = 0; gx < NAV_GRID_W; gx++) {
            int idx = CellIdx(gx, gz);
            float wx = s_gridMinX + ((float)gx + 0.5f) * s_gridCellW;
            float gy = s_cellY[idx];

            // Compute max 4-neighbor slope
            float maxSlope = 0.0f;
            if (gx > 0) {
                float sl = fabsf(gy - s_cellY[CellIdx(gx - 1, gz)]) / s_gridCellW;
                if (sl > maxSlope) maxSlope = sl;
            }
            if (gx + 1 < NAV_GRID_W) {
                float sl = fabsf(gy - s_cellY[CellIdx(gx + 1, gz)]) / s_gridCellW;
                if (sl > maxSlope) maxSlope = sl;
            }
            if (gz > 0) {
                float sl = fabsf(gy - s_cellY[CellIdx(gx, gz - 1)]) / s_gridCellH;
                if (sl > maxSlope) maxSlope = sl;
            }
            if (gz + 1 < NAV_GRID_H) {
                float sl = fabsf(gy - s_cellY[CellIdx(gx, gz + 1)]) / s_gridCellH;
                if (sl > maxSlope) maxSlope = sl;
            }

            float surfY = 0.0f, waterDepth = 0.0f;
            bool hasWater = false;
            // 5-point footprint (center + 4 half-cell corners) keeps a clean dry shoreline margin
            const float ox[5] = { 0.0f, -0.35f * s_gridCellW, 0.35f * s_gridCellW, -0.35f * s_gridCellW, 0.35f * s_gridCellW };
            const float oz[5] = { 0.0f, -0.35f * s_gridCellH, -0.35f * s_gridCellH, 0.35f * s_gridCellH, 0.35f * s_gridCellH };
            for (int k = 0; k < 5; k++) {
                float sy = 0.0f, wd = 0.0f;
                if (MapManager_GetWaterInfoAt(wx + ox[k], wz + oz[k], &sy, &wd) && wd > waterDepth) {
                    waterDepth = wd;
                    surfY = sy;
                }
            }
            (void)surfY;
            hasWater = (waterDepth > 0.03f);

            // Check solid prop / rock collision at cell center
            Vector3 probe = { wx, gy, wz };
            float resolvedY = gy;
            MapManager_ResolveCollision(&probe, 0.55f, 0.65f, &resolvedY);
            float push = hypotf(probe.x - wx, probe.z - wz);

            // Cost assignment:
            //   0 = hard-blocked (cliff abyss, sheer cliff, solid rock core)
            //   1 = flat dry land
            //   4..14 = hills / steep slopes / rock edge
            //   14 = shallow water (strongly prefers dry bank)
            //   48 = deep water (always routes around lakes on dry land; only crosses
            //        edge-to-edge rivers at the narrowest shallowest ford)
            if ((!hasWater && gy < -4.5f) || maxSlope > 1.25f || push > 0.42f) {
                s_baseCost[idx] = 0u;
            } else {
                uint32_t cost = 1u;
                if (hasWater) {
                    if (waterDepth > 0.55f) {
                        uint32_t depthExtra = (uint32_t)(waterDepth * 14.0f);
                        cost = 48u + depthExtra;
                    } else {
                        cost = 14u + (uint32_t)(waterDepth * 20.0f);
                    }
                } else {
                    if (maxSlope > 0.60f) cost += 16u;
                    else if (maxSlope > 0.32f) cost += 4u;
                }
                if (push > 0.08f) cost += 12u;
                if (sampleStep > 10.0f && hasWater) cost += 6u;
                if (cost > 220u) cost = 220u;
                s_baseCost[idx] = (uint8_t)cost;
            }
        }
    }

    s_gridReady = true;
}

// =============================================================================
// 2. Binary-Heap A* Search & Cost-Aware Line-of-Sight Smoothing
// =============================================================================

static int s_heapSize = 0;

static void HeapSwap(int a, int b) {
    uint16_t ca = s_heap[a];
    uint16_t cb = s_heap[b];
    s_heap[a] = cb;
    s_heap[b] = ca;
    s_heapPos[cb] = (uint16_t)a;
    s_heapPos[ca] = (uint16_t)b;
}

static void HeapSiftUp(int pos) {
    while (pos > 1) {
        int parent = pos >> 1;
        if (s_fScore[s_heap[pos]] < s_fScore[s_heap[parent]]) {
            HeapSwap(pos, parent);
            pos = parent;
        } else break;
    }
}

static void HeapSiftDown(int pos) {
    for (;;) {
        int left = pos << 1;
        int right = left + 1;
        int smallest = pos;
        if (left <= s_heapSize && s_fScore[s_heap[left]] < s_fScore[s_heap[smallest]]) smallest = left;
        if (right <= s_heapSize && s_fScore[s_heap[right]] < s_fScore[s_heap[smallest]]) smallest = right;
        if (smallest != pos) {
            HeapSwap(pos, smallest);
            pos = smallest;
        } else break;
    }
}

static void HeapPushOrUpdate(uint16_t cell) {
    uint16_t p = s_heapPos[cell];
    if (p == 0u) {
        s_heapSize++;
        s_heap[s_heapSize] = cell;
        s_heapPos[cell] = (uint16_t)s_heapSize;
        HeapSiftUp(s_heapSize);
    } else {
        HeapSiftUp((int)p);
    }
}

static uint16_t HeapPop(void) {
    uint16_t top = s_heap[1];
    s_heapPos[top] = 0u;
    if (s_heapSize > 1) {
        uint16_t last = s_heap[s_heapSize];
        s_heap[1] = last;
        s_heapPos[last] = 1u;
        s_heapSize--;
        HeapSiftDown(1);
    } else {
        s_heapSize = 0;
    }
    return top;
}

static bool FindNearestWalkableCell(int gx, int gz, int *outGx, int *outGz) {
    if (EffectiveCellCost(CellIdx(gx, gz)) > 0u) {
        *outGx = gx; *outGz = gz;
        return true;
    }
    for (int r = 1; r <= 6; r++) {
        int bestX = -1, bestZ = -1;
        uint32_t bestCost = UINT32_MAX;
        for (int dz = -r; dz <= r; dz++) {
            for (int dx = -r; dx <= r; dx++) {
                if (abs(dx) != r && abs(dz) != r) continue;
                int nx = gx + dx, nz = gz + dz;
                if (nx < 0 || nx >= NAV_GRID_W || nz < 0 || nz >= NAV_GRID_H) continue;
                uint32_t c = EffectiveCellCost(CellIdx(nx, nz));
                if (c > 0u && c < bestCost) {
                    bestCost = c; bestX = nx; bestZ = nz;
                }
            }
        }
        if (bestX >= 0) {
            *outGx = bestX; *outGz = bestZ;
            return true;
        }
    }
    return false;
}

// Checks whether a straight segment a->b is walkable and no costlier than maxAllowedCost,
// AND returns its integrated traversal cost (scaled x10 per grid-cell length) for cost-aware smoothing.
static bool IsSegmentSafe(Vector3 a, Vector3 b, uint32_t maxAllowedCost, uint32_t *outChordCost) {
    float dist = DistXZ(a, b);
    if (dist < 0.5f) {
        if (outChordCost) *outChordCost = 0u;
        return true;
    }
    float avgCell = 0.5f * (s_gridCellW + s_gridCellH);
    float step = fmaxf(1.2f, fminf(s_gridCellW, s_gridCellH) * 0.40f);
    int steps = (int)ceilf(dist / step);
    if (steps < 2) steps = 2;
    if (steps > 128) steps = 128;

    float accumCost = 0.0f;
    float stepInCells = (dist / (float)steps) / fmaxf(0.5f, avgCell);
    for (int i = 1; i < steps; i++) {
        float t = (float)i / (float)steps;
        float wx = a.x + (b.x - a.x) * t;
        float wz = a.z + (b.z - a.z) * t;
        int gx, gz;
        WorldToGrid(wx, wz, &gx, &gz);
        uint32_t c = EffectiveCellCost(CellIdx(gx, gz));
        if (c == 0u || c > maxAllowedCost) return false;

        // Live water check prevents cutting corners across curved lake shorelines
        float sy = 0.0f, wd = 0.0f;
        if (MapManager_GetWaterInfoAt(wx, wz, &sy, &wd) && wd > 0.25f) {
            if (maxAllowedCost < 14u) return false;
            uint32_t wc = (wd > 0.55f) ? (48u + (uint32_t)(wd * 14.0f)) : (14u + (uint32_t)(wd * 20.0f));
            if (wc > c) c = wc;
        }
        accumCost += (float)c * stepInCells * 10.0f;
    }
    if (outChordCost) *outChordCost = (uint32_t)accumCost;
    return true;
}

static bool PlanPathAStar(Vector3 startPos, Vector3 goalPos) {
    if (!s_gridReady) OWAutoNav_RebuildNavGrid();

    int sx, sz, tx, tz;
    WorldToGrid(startPos.x, startPos.z, &sx, &sz);
    WorldToGrid(goalPos.x, goalPos.z, &tx, &tz);

    if (!FindNearestWalkableCell(sx, sz, &sx, &sz) ||
        !FindNearestWalkableCell(tx, tz, &tx, &tz)) {
        // Fallback single direct waypoint
        s_waypoints[0] = goalPos;
        s_wpCount = 1;
        s_wpIndex = 0;
        s_plannedGoalPos = goalPos;
        return false;
    }

    // Fast path: if direct segment is completely dry & clean, skip full grid search!
    if (DistXZ(startPos, goalPos) <= 120.0f && IsSegmentSafe(startPos, goalPos, 6u, NULL)) {
        s_waypoints[0] = goalPos;
        s_wpCount = 1;
        s_wpIndex = 0;
        s_plannedGoalPos = goalPos;
        return true;
    }

    s_curStamp++;
    if (s_curStamp == 0u) {
        memset(s_visitStamp, 0, sizeof(s_visitStamp));
        memset(s_closedStamp, 0, sizeof(s_closedStamp));
        s_curStamp = 1u;
    }
    s_heapSize = 0;

    uint16_t startCell = (uint16_t)CellIdx(sx, sz);
    uint16_t goalCell  = (uint16_t)CellIdx(tx, tz);

    s_visitStamp[startCell] = s_curStamp;
    s_gScore[startCell] = 0u;
    int hdx = abs(tx - sx), hdz = abs(tz - sz);
    int hMin = (hdx < hdz) ? hdx : hdz;
    int hMax = (hdx > hdz) ? hdx : hdz;
    s_fScore[startCell] = (uint32_t)(10 * hMax + 4 * hMin);
    s_parent[startCell] = startCell;
    s_heapPos[startCell] = 0u;
    HeapPushOrUpdate(startCell);

    static const int kDx[8] = { 1, -1, 0, 0,  1,  1, -1, -1 };
    static const int kDz[8] = { 0,  0, 1, -1, 1, -1,  1, -1 };
    static const uint32_t kStep[8] = { 10u, 10u, 10u, 10u, 14u, 14u, 14u, 14u };

    bool found = false;
    uint16_t bestFallback = startCell;
    uint32_t bestFallbackH = s_fScore[startCell];

    while (s_heapSize > 0) {
        uint16_t cur = HeapPop();
        if (cur == goalCell) {
            found = true;
            break;
        }
        s_closedStamp[cur] = s_curStamp;
        int cx = (int)(cur % NAV_GRID_W);
        int cz = (int)(cur / NAV_GRID_W);

        for (int dir = 0; dir < 8; dir++) {
            int nx = cx + kDx[dir];
            int nz = cz + kDz[dir];
            if (nx < 0 || nx >= NAV_GRID_W || nz < 0 || nz >= NAV_GRID_H) continue;
            uint16_t nCell = (uint16_t)CellIdx(nx, nz);
            if (s_closedStamp[nCell] == s_curStamp) continue;

            uint32_t cellCost = EffectiveCellCost(nCell);
            if (cellCost == 0u) continue;

            // Corner-cutting guard on diagonals
            if (dir >= 4) {
                if (EffectiveCellCost(CellIdx(cx + kDx[dir], cz)) == 0u ||
                    EffectiveCellCost(CellIdx(cx, cz + kDz[dir])) == 0u) {
                    continue;
                }
            }

            uint32_t tentativeG = s_gScore[cur] + kStep[dir] * cellCost;
            if (s_visitStamp[nCell] != s_curStamp || tentativeG < s_gScore[nCell]) {
                if (s_visitStamp[nCell] != s_curStamp) {
                    s_visitStamp[nCell] = s_curStamp;
                    s_heapPos[nCell] = 0u;
                }
                s_parent[nCell] = cur;
                s_gScore[nCell] = tentativeG;
                int dx = abs(tx - nx), dz = abs(tz - nz);
                int mn = (dx < dz) ? dx : dz;
                int mx = (dx > dz) ? dx : dz;
                uint32_t h = (uint32_t)(10 * mx + 4 * mn);
                s_fScore[nCell] = tentativeG + h;
                if (h < bestFallbackH) {
                    bestFallbackH = h;
                    bestFallback = nCell;
                }
                HeapPushOrUpdate(nCell);
            }
        }
    }

    uint16_t endCell = found ? goalCell : bestFallback;

    // Reconstruct raw grid cells + cumulative A* g-cost (reversed)
    static Vector3  s_rawPts[NAV_MAX_RAW_PATH];
    static uint32_t s_rawCost[NAV_MAX_RAW_PATH];
    static uint32_t s_rawG[NAV_MAX_RAW_PATH];
    int rawLen = 0;
    uint16_t walk = endCell;
    while (rawLen < NAV_MAX_RAW_PATH) {
        int wx = (int)(walk % NAV_GRID_W);
        int wz = (int)(walk / NAV_GRID_W);
        s_rawPts[rawLen] = GridToWorld(wx, wz);
        s_rawCost[rawLen] = EffectiveCellCost(walk);
        s_rawG[rawLen] = s_gScore[walk];
        rawLen++;
        if (walk == startCell || s_parent[walk] == walk) break;
        walk = s_parent[walk];
    }

    // Reverse into forward order: start -> goal
    for (int i = 0; i < rawLen / 2; i++) {
        Vector3 tp = s_rawPts[i];
        s_rawPts[i] = s_rawPts[rawLen - 1 - i];
        s_rawPts[rawLen - 1 - i] = tp;
        uint32_t tc = s_rawCost[i];
        s_rawCost[i] = s_rawCost[rawLen - 1 - i];
        s_rawCost[rawLen - 1 - i] = tc;
        uint32_t tg = s_rawG[i];
        s_rawG[i] = s_rawG[rawLen - 1 - i];
        s_rawG[rawLen - 1 - i] = tg;
    }

    if (rawLen > 0) {
        s_rawPts[0] = startPos;
        if (found) s_rawPts[rawLen - 1] = goalPos;
    }

    // Cost-aware Line-of-Sight string-pulling smoother:
    // Only accepts a straight shortcut if its integrated cost <= A* sub-path cost (never cuts through lakes!)
    s_wpCount = 0;
    if (rawLen <= 1) {
        s_waypoints[0] = goalPos;
        s_wpCount = 1;
    } else {
        int anchor = 0;
        while (anchor < rawLen - 1 && s_wpCount < NAV_MAX_WAYPTS - 1) {
            int furthest = anchor + 1;
            uint32_t segMaxCost = s_rawCost[anchor + 1];
            for (int probe = anchor + 2; probe < rawLen; probe++) {
                if (s_rawCost[probe] > segMaxCost) segMaxCost = s_rawCost[probe];
                uint32_t allow = (segMaxCost < 6u) ? 6u : segMaxCost;
                uint32_t subPathG = (s_rawG[probe] >= s_rawG[anchor]) ? (s_rawG[probe] - s_rawG[anchor]) : UINT32_MAX;
                uint32_t chordCost = 0u;
                if (IsSegmentSafe(s_rawPts[anchor], s_rawPts[probe], allow, &chordCost) &&
                    chordCost <= subPathG + 12u) {
                    furthest = probe;
                }
            }
            s_waypoints[s_wpCount++] = s_rawPts[furthest];
            anchor = furthest;
        }
        if (s_wpCount == 0) {
            s_waypoints[0] = goalPos;
            s_wpCount = 1;
        }
    }

    s_wpIndex = 0;
    s_plannedGoalPos = goalPos;
    s_replanCooldown = 0.85f;
    return found;
}

// =============================================================================
// 3. Live Quest Target Resolver & Arrival Actions
// =============================================================================

static AutoNavTarget ResolveTarget(OWAutoNavSource source, Vector3 playerPos) {
    AutoNavTarget t;
    memset(&t, 0, sizeof(t));

    if (source == AUTONAV_SOURCE_POINT) {
        return s_directTarget;
    }

    if (source == AUTONAV_SOURCE_STORY) {
        const StoryQuestDef *q = OWStory_GetActiveQuest();
        if (BaiDauEpisode_IsActive()) {
            t.valid = OWStory_GetGuideTarget(playerPos, &t.pos);
            t.arriveRadius = 2.0f;
            t.action = t.valid && BaiDauEpisode_GetOpenWorldPrompt(t.pos) ?
                       AUTONAV_ARRIVE_INTERACT_STELE : AUTONAV_ARRIVE_STOP_ONLY;
            snprintf(t.label, sizeof(t.label), "%s", q ? q->titleVN : "Lối vào Lam Kinh");
            return t;
        }
        if (!q) return t;
        int curRealm = OWStory_GetCurrentRealmId();

        if (q->realmId != curRealm || q->objType == STORY_OBJ_TRAVEL_REALM) {
            Vector3 wp = { 0 };
            if (OWStory_GetWaystonePos(&wp)) {
                t.valid = true;
                t.pos = wp;
                t.arriveRadius = 2.4f;
                t.action = AUTONAV_ARRIVE_INTERACT_STELE;
                snprintf(t.label, sizeof(t.label), "Dịch Trạm Ngũ Hành");
                return t;
            }
            return t;
        }

        if (q->objType == STORY_OBJ_TALK_NPC) {
            Vector3 np = { 0 };
            if (OWNpc_GetNpcPosition(q->targetNpcId, &np)) {
                t.valid = true;
                t.pos = np;
                t.arriveRadius = 2.3f;
                t.action = AUTONAV_ARRIVE_INTERACT_NPC;
                t.targetNpcId = q->targetNpcId;
                snprintf(t.label, sizeof(t.label), "%s", q->titleVN ? q->titleVN : "Đối thoại Chính Truyện");
                return t;
            }
        } else if (q->objType == STORY_OBJ_HIT_DUMMY) {
            t.valid = true;
            t.pos = OWQuestNpc_GetStelePos();
            t.arriveRadius = 2.5f;
            t.action = AUTONAV_ARRIVE_STOP_ONLY;
            snprintf(t.label, sizeof(t.label), "Bia Luyện Công");
            return t;
        } else if (q->objType == STORY_OBJ_COLLECT_NODE) {
            Vector3 np = { 0 };
            if (OWLoot_GetNearestAvailableNodePos(playerPos, &np)) {
                t.valid = true;
                t.pos = np;
                t.arriveRadius = 2.3f;
                t.action = AUTONAV_ARRIVE_HARVEST_NODE;
                snprintf(t.label, sizeof(t.label), "Thu Thập Linh Thảo / Khoáng");
                return t;
            }
        } else if (q->objType == STORY_OBJ_MEDITATE_QI || q->objType == STORY_OBJ_BREAKTHROUGH) {
            Vector3 lm = { 0 };
            const char *lmName = NULL;
            if (OWCultivation_GetNearestLinhMachPos(playerPos, &lm, &lmName)) {
                t.valid = true;
                t.pos = lm;
                t.arriveRadius = 2.6f;
                t.action = AUTONAV_ARRIVE_INTERACT_LINH_MACH;
                snprintf(t.label, sizeof(t.label), "%s", lmName ? lmName : "Linh Mạch");
                return t;
            }
        } else if (q->objType == STORY_OBJ_INSPECT_STELE) {
            Vector3 sp = { 0 };
            if (OWStory_GetStelePosByPoi(q->targetPoiBit, &sp)) {
                t.valid = true;
                t.pos = sp;
                t.arriveRadius = 2.4f;
                t.action = AUTONAV_ARRIVE_INTERACT_STELE;
                snprintf(t.label, sizeof(t.label), "%s", q->titleVN ? q->titleVN : "Cổ Bi Võ Học");
                return t;
            }
        } else if (q->objType == STORY_OBJ_DEFEAT_BOSS && Boss_IsSlotAlive(0)) {
            const Agent *ba = Entity_GetAgent(Boss_GetSlotAgentId(0));
            if (ba) {
                t.valid = true;
                t.pos = ba->position;
                t.arriveRadius = 6.0f;
                t.action = AUTONAV_ARRIVE_STOP_ONLY;
                snprintf(t.label, sizeof(t.label), "%s", q->titleVN ? q->titleVN : "Đại Địch");
                return t;
            }
        }

        Vector3 gp = { 0 };
        if (OWStory_GetGuideTarget(playerPos, &gp)) {
            t.valid = true;
            t.pos = gp;
            bool isCombat = (q->objType == STORY_OBJ_DEFEAT_ENCOUNTER || q->objType == STORY_OBJ_DEFEAT_BOSS);
            t.arriveRadius = isCombat ? 5.5f : 2.5f;
            t.action = AUTONAV_ARRIVE_STOP_ONLY;
            snprintf(t.label, sizeof(t.label), "%s", q->titleVN ? q->titleVN : "Mục Tiêu Chính Truyện");
            return t;
        }
        return t;
    }

    if (source == AUTONAV_SOURCE_DATAU) {
        const DaTauQuest *dq = DaTau_GetCurrent();
        if (!dq || !dq->active) return t;

        if (dq->phase == DATAU_PHASE_WAIT_ACCEPT || dq->phase == DATAU_PHASE_READY_RETURN) {
            t.valid = true;
            t.pos = OW_GetDaTauNpcPos();
            t.arriveRadius = 2.4f;
            t.action = AUTONAV_ARRIVE_INTERACT_NPC;
            snprintf(t.label, sizeof(t.label),
                     dq->phase == DATAU_PHASE_READY_RETURN ? "Trả NV Dã Tẩu" : "Nhận NV Dã Tẩu");
            return t;
        }

        if (dq->type == DATAU_FORAGE_COLLECT) {
            Vector3 np = { 0 };
            if (OWLoot_GetNearestAvailableNodePos(playerPos, &np)) {
                t.valid = true;
                t.pos = np;
                t.arriveRadius = 2.3f;
                t.action = AUTONAV_ARRIVE_HARVEST_NODE;
                snprintf(t.label, sizeof(t.label), "Linh Thảo / Khoáng (Dã Tẩu)");
                return t;
            }
        }

        Vector3 encPos = { 0 };
        if (OWQuestNpc_GetEncounterGuideTarget(playerPos, &encPos)) {
            t.valid = true;
            t.pos = encPos;
            bool isInteractObj = (dq->type == DATAU_ANCIENT_SEAL || dq->type == DATAU_PURIFY_TOTEMS);
            t.arriveRadius = isInteractObj ? 2.5f : 5.5f;
            t.action = isInteractObj ? AUTONAV_ARRIVE_INTERACT_DATAU_OBJ : AUTONAV_ARRIVE_STOP_ONLY;
            snprintf(t.label, sizeof(t.label), "%s", dq->title);
            return t;
        }

        t.valid = true;
        t.pos = OW_GetGuideTarget(playerPos);
        t.arriveRadius = 5.5f;
        t.action = AUTONAV_ARRIVE_STOP_ONLY;
        snprintf(t.label, sizeof(t.label), "%s", dq->title);
        return t;
    }

    return t;
}

static void ExecuteArrivalAction(PlayerEntity *player, const Agent *pa, const AutoNavTarget *t,
                                 OWAutoNavSource doneSrc) {
    if (!player || !pa || !t) return;
    Control_FaceTowards(t->pos);

    switch (t->action) {
        case AUTONAV_ARRIVE_INTERACT_NPC:
            if (doneSrc == AUTONAV_SOURCE_DATAU) {
                if (!OWQuestNpc_TryInteract(pa->position)) {
                    OWNpc_TryInteract(player);
                }
            } else {
                if (!(t->targetNpcId > 0 && OWStory_TryInteractNpc(t->targetNpcId, NULL, player))) {
                    OWNpc_TryInteract(player);
                }
            }
            break;
        case AUTONAV_ARRIVE_INTERACT_LINH_MACH:
            OWCultivation_TryInteract(player);
            break;
        case AUTONAV_ARRIVE_INTERACT_STELE:
            OWStory_TryInteractStele(player);
            break;
        case AUTONAV_ARRIVE_HARVEST_NODE:
            OWLoot_TryHarvestNearest(pa->position);
            break;
        case AUTONAV_ARRIVE_INTERACT_DATAU_OBJ:
            OWQuestNpc_TryInteract(pa->position);
            break;
        case AUTONAV_ARRIVE_STOP_ONLY:
        default:
            OW_SetBanner(TextFormat("Đã tới %s — sẵn sàng hành động!", t->label), 2.8f);
            break;
    }
}

// =============================================================================
// 4. Public Lifecycle, Pure-Pursuit Follower & Visuals
// =============================================================================

void OWAutoNav_Init(void) {
    s_active = false;
    s_source = AUTONAV_SOURCE_NONE;
    s_pendingReq = AUTONAV_SOURCE_NONE;
    memset(&s_directTarget, 0, sizeof(s_directTarget));
    memset(&s_lastTarget, 0, sizeof(s_lastTarget));
    s_wpCount = 0;
    s_wpIndex = 0;
    s_smoothDir = (Vector2){ 0.0f, 0.0f };
    s_clock = 0.0f;
    s_windRefreshTimer = 0.0f;
    s_dashCooldown = 0.0f;
    s_manualCamPause = 0.0f;
    s_replanCooldown = 0.0f;
    s_progressTimer = 0.0f;
    s_totalStuckSec = 0.0f;
    s_gridReady = false;
}

void OWAutoNav_Cancel(const char *optionalBanner) {
    s_active = false;
    s_source = AUTONAV_SOURCE_NONE;
    s_wpCount = 0;
    s_wpIndex = 0;
    s_smoothDir = (Vector2){ 0.0f, 0.0f };
    s_totalStuckSec = 0.0f;
    if (optionalBanner && optionalBanner[0]) {
        OW_SetBanner(optionalBanner, 2.6f);
    }
}

static bool BeginAutoNavSession(OWAutoNavSource source, const AutoNavTarget *t, Vector3 playerPos) {
    if (!t || !t->valid) {
        OW_SetBanner("Không tìm thấy mục tiêu nhiệm vụ phù hợp!", 2.4f);
        return false;
    }
    memset(s_tempPenalty, 0, sizeof(s_tempPenalty));
    PlanPathAStar(playerPos, t->pos);

    s_active = true;
    s_source = source;
    s_lastTarget = *t;
    s_smoothDir = (Vector2){ 0.0f, 0.0f };
    s_progressAnchor = playerPos;
    s_progressTimer = 0.0f;
    s_totalStuckSec = 0.0f;
    s_windRefreshTimer = 0.0f;
    s_dashCooldown = 1.0f;

    float d = DistXZ(playerPos, t->pos);
    OW_TriggerGuidingWind();
    OW_SetBanner(TextFormat("TỰ ĐỘNG TÌM ĐƯỜNG > %s (%.0fm)", t->label, d), 2.8f);
    return true;
}

bool OWAutoNav_Start(OWAutoNavSource source, Vector3 playerPos) {
    if (source == AUTONAV_SOURCE_NONE) {
        OWAutoNav_Cancel(NULL);
        return false;
    }
    AutoNavTarget t = ResolveTarget(source, playerPos);
    return BeginAutoNavSession(source, &t, playerPos);
}

bool OWAutoNav_StartToPoint(Vector3 targetPos, const char *label, float arriveRadius, Vector3 playerPos) {
    memset(&s_directTarget, 0, sizeof(s_directTarget));
    s_directTarget.valid = true;
    s_directTarget.pos = targetPos;
    s_directTarget.pos.y = MapManager_GetGroundHeightAt(targetPos.x, targetPos.z);
    s_directTarget.arriveRadius = (arriveRadius > 0.5f) ? arriveRadius : 2.5f;
    s_directTarget.action = AUTONAV_ARRIVE_STOP_ONLY;
    snprintf(s_directTarget.label, sizeof(s_directTarget.label), "%s", label ? label : "Điểm Đích");
    return BeginAutoNavSession(AUTONAV_SOURCE_POINT, &s_directTarget, playerPos);
}

bool OWAutoNav_StartAutoPriority(Vector3 playerPos) {
    if (BaiDauEpisode_IsActive()) return OWAutoNav_Start(AUTONAV_SOURCE_STORY, playerPos);
    const DaTauQuest *dq = DaTau_GetCurrent();
    bool daTauBusy = (dq && dq->active &&
                      (dq->phase == DATAU_PHASE_IN_PROGRESS || dq->phase == DATAU_PHASE_READY_RETURN));
    if (daTauBusy) {
        return OWAutoNav_Start(AUTONAV_SOURCE_DATAU, playerPos);
    }
    if (OWStory_GetActiveQuest() != NULL) {
        return OWAutoNav_Start(AUTONAV_SOURCE_STORY, playerPos);
    }
    return OWAutoNav_Start(AUTONAV_SOURCE_DATAU, playerPos);
}

bool OWAutoNav_IsActive(void) { return s_active; }
OWAutoNavSource OWAutoNav_GetSource(void) { return s_source; }

void OWAutoNav_RequestStart(OWAutoNavSource source) { s_pendingReq = source; }

void OWAutoNav_ConsumePendingRequest(Vector3 playerPos) {
    if (s_pendingReq == AUTONAV_SOURCE_NONE) return;
    OWAutoNavSource req = s_pendingReq;
    s_pendingReq = AUTONAV_SOURCE_NONE;
    OWAutoNav_Start(req, playerPos);
}

int OWAutoNav_GetWaypointCount(void) {
    return s_active ? s_wpCount : 0;
}

bool OWAutoNav_GetCurrentWaypoint(Vector3 *outPos) {
    if (!s_active || s_wpCount <= 0 || s_wpIndex >= s_wpCount) return false;
    if (outPos) *outPos = s_waypoints[s_wpIndex];
    return true;
}

// Compute Pure-Pursuit lookahead point along smoothed polyline
static Vector3 ComputePursuitPoint(Vector3 pos) {
    if (s_wpCount <= 0) return s_lastTarget.pos;
    // Advance waypoint index if close or passed
    while (s_wpIndex < s_wpCount - 1) {
        float dCur = DistXZ(pos, s_waypoints[s_wpIndex]);
        if (dCur <= 3.0f) {
            s_wpIndex++;
            continue;
        }
        // Check if player already passed projection onto segment [wpIndex -> wpIndex+1]
        Vector3 a = s_waypoints[s_wpIndex];
        Vector3 b = s_waypoints[s_wpIndex + 1];
        float abx = b.x - a.x, abz = b.z - a.z;
        float apx = pos.x - a.x, apz = pos.z - a.z;
        float ab2 = abx * abx + abz * abz;
        if (ab2 > 0.25f) {
            float proj = (apx * abx + apz * abz) / ab2;
            if (proj > 0.0f && dCur <= 6.5f) {
                s_wpIndex++;
                continue;
            }
        }
        break;
    }

    const float lookahead = 4.2f;
    Vector3 cur = s_waypoints[s_wpIndex];
    float dToCur = DistXZ(pos, cur);
    if (dToCur >= lookahead || s_wpIndex >= s_wpCount - 1) {
        return cur;
    }

    // Interpolate remaining lookahead into next segment for silky cornering
    float rem = lookahead - dToCur;
    Vector3 nxt = s_waypoints[s_wpIndex + 1];
    float segLen = DistXZ(cur, nxt);
    if (segLen < 0.01f) return nxt;
    float t = fminf(1.0f, rem / segLen);
    return (Vector3){
        cur.x + (nxt.x - cur.x) * t,
        cur.y + (nxt.y - cur.y) * t,
        cur.z + (nxt.z - cur.z) * t
    };
}

void OWAutoNav_DriveIntent(PlayerEntity *player, PlayerIntent *inOutIntent,
                           float *inOutCamAngle, bool manualCamInput, float dt) {
    s_clock += dt;
    if (manualCamInput) s_manualCamPause = 1.8f;
    else if (s_manualCamPause > 0.0f) s_manualCamPause = fmaxf(0.0f, s_manualCamPause - dt);
    if (s_replanCooldown > 0.0f) s_replanCooldown = fmaxf(0.0f, s_replanCooldown - dt);

    if (!s_active || !player || !inOutIntent) return;

    if (OWStoryUI_IsBlockingInput() || UI_Hub_IsModalOpen()) {
        OWAutoNav_Cancel(NULL);
        return;
    }

    const Agent *pa = Entity_GetAgent(player->agentId);
    if (!pa || pa->health <= 0.0f) {
        OWAutoNav_Cancel(NULL);
        return;
    }

    // Instant manual override on any player movement or combat input
    bool manualOverride =
        (fabsf(inOutIntent->moveDir.x) > 0.05f || fabsf(inOutIntent->moveDir.y) > 0.05f) ||
        inOutIntent->jump || inOutIntent->dash || inOutIntent->meditate ||
        inOutIntent->parry || inOutIntent->basicAttack > 0 || inOutIntent->castSkillSlot >= 0;
    if (manualOverride) {
        OWAutoNav_Cancel(NULL);
        return;
    }

    // Re-resolve live target every frame
    AutoNavTarget t = ResolveTarget(s_source, pa->position);
    if (!t.valid) {
        OWAutoNav_Cancel(NULL);
        return;
    }
    s_lastTarget = t;

    float distToGoal = DistXZ(pa->position, t.pos);
    if (distToGoal <= t.arriveRadius) {
        OWAutoNavSource doneSrc = s_source;
        AutoNavTarget arrived = t;
        OWAutoNav_Cancel(NULL);
        ExecuteArrivalAction(player, pa, &arrived, doneSrc);
        return;
    }

    // Replan A* if moving target shifted significantly
    if (s_replanCooldown <= 0.0f && DistXZ(t.pos, s_plannedGoalPos) > 6.0f) {
        PlanPathAStar(pa->position, t.pos);
    }

    // Refresh Guiding Wind periodically along curved A* path
    s_windRefreshTimer += dt;
    if (s_windRefreshTimer >= 5.5f) {
        s_windRefreshTimer = 0.0f;
        OW_TriggerGuidingWind();
    }

    // Compute continuous Pure-Pursuit heading
    Vector3 aimPt = ComputePursuitPoint(pa->position);
    float dx = aimPt.x - pa->position.x;
    float dz = aimPt.z - pa->position.z;
    float dl = sqrtf(dx * dx + dz * dz);
    if (dl < 0.001f) return;
    Vector2 desired = { dx / dl, dz / dl };

    // Gentle single-side collision-tangent micro-slide for small props between grid cells
    float probeX = pa->position.x + desired.x * 1.6f;
    float probeZ = pa->position.z + desired.y * 1.6f;
    float probeY = MapManager_GetGroundHeightAt(probeX, probeZ);
    Vector3 probePos = { probeX, probeY, probeZ };
    float resolvedY = probeY;
    MapManager_ResolveCollision(&probePos, 0.50f, 0.65f, &resolvedY);
    float pushX = probePos.x - probeX;
    float pushZ = probePos.z - probeZ;
    float pushLen = hypotf(pushX, pushZ);
    if (pushLen > 0.06f) {
        // Compute collision normal and pick the tangent aligned with desired heading
        float nx = pushX / pushLen, nz = pushZ / pushLen;
        Vector2 t1 = { -nz, nx };
        Vector2 t2 = {  nz, -nx };
        float dot1 = t1.x * desired.x + t1.y * desired.y;
        float dot2 = t2.x * desired.x + t2.y * desired.y;
        Vector2 slide = (dot1 >= dot2) ? t1 : t2;
        desired.x = desired.x * 0.35f + slide.x * 0.75f + nx * 0.25f;
        desired.y = desired.y * 0.35f + slide.y * 0.75f + nz * 0.25f;
        float norm = hypotf(desired.x, desired.y);
        if (norm > 0.001f) { desired.x /= norm; desired.y /= norm; }
    }

    // Dynamic A* Replan if genuinely stuck (> 1.2s without progress)
    s_progressTimer += dt;
    if (s_progressTimer >= 1.2f) {
        float moved = DistXZ(pa->position, s_progressAnchor);
        if (moved < 0.55f && pa->vState == AGENT_GROUNDED && !Entity_IsCrowdControlled(player->agentId)) {
            s_totalStuckSec += s_progressTimer;
            if (s_totalStuckSec >= 4.5f) {
                OWAutoNav_Cancel("Đường phía trước bị cản — hãy tự điều khiển vượt qua!");
                return;
            }
            // Temporarily penalize the blocked cell ahead and replan cleanly around it!
            int bgx, bgz;
            WorldToGrid(pa->position.x + desired.x * 2.5f, pa->position.z + desired.y * 2.5f, &bgx, &bgz);
            int bIdx = CellIdx(bgx, bgz);
            if (s_tempPenalty[bIdx] < 180u) s_tempPenalty[bIdx] += 60u;
            PlanPathAStar(pa->position, t.pos);
            inOutIntent->jump = true;
        } else {
            s_totalStuckSec = 0.0f;
        }
        s_progressAnchor = pa->position;
        s_progressTimer = 0.0f;
    }

    // Smooth low-pass heading (zero discrete angle snapping!)
    if (s_smoothDir.x == 0.0f && s_smoothDir.y == 0.0f) {
        s_smoothDir = desired;
    } else {
        float k = fminf(1.0f, dt * 6.5f);
        s_smoothDir.x += (desired.x - s_smoothDir.x) * k;
        s_smoothDir.y += (desired.y - s_smoothDir.y) * k;
        float sl = hypotf(s_smoothDir.x, s_smoothDir.y);
        if (sl > 0.001f) { s_smoothDir.x /= sl; s_smoothDir.y /= sl; }
    }

    inOutIntent->moveDir = s_smoothDir;

    // Safe Khinh Công dash ONLY on long, dry, unobstructed straight segments
    if (s_dashCooldown > 0.0f) s_dashCooldown -= dt;
    if (distToGoal > 28.0f && s_dashCooldown <= 0.0f && pa->dashCooldown <= 0.0f &&
        pa->vState == AGENT_GROUNDED && pushLen <= 0.05f &&
        pa->maxStamina > 0.0f && (pa->stamina / pa->maxStamina) > 0.50f) {
        Vector3 curWp = (s_wpIndex < s_wpCount) ? s_waypoints[s_wpIndex] : t.pos;
        if (DistXZ(pa->position, curWp) > 14.0f) {
            Vector3 dashEnd = {
                pa->position.x + s_smoothDir.x * 10.0f,
                pa->position.y,
                pa->position.z + s_smoothDir.y * 10.0f
            };
            if (IsSegmentSafe(pa->position, dashEnd, 5u, NULL)) {
                inOutIntent->dash = true;
                s_dashCooldown = 4.0f;
            }
        }
    }

    // Calm cinematic camera follow with 15° deadzone (never wobbles!)
    if (inOutCamAngle && s_manualCamPause <= 0.0f &&
        (fabsf(s_smoothDir.x) > 0.01f || fabsf(s_smoothDir.y) > 0.01f)) {
        float targetCam = atan2f(-s_smoothDir.x, -s_smoothDir.y);
        float diff = WrapAngleRad(targetCam - *inOutCamAngle);
        const float deadzone = 15.0f * DEG2RAD;
        if (fabsf(diff) > deadzone) {
            float effDiff = (diff > 0.0f) ? (diff - deadzone) : (diff + deadzone);
            float maxStep = 1.35f * dt;
            if (effDiff > maxStep) effDiff = maxStep;
            if (effDiff < -maxStep) effDiff = -maxStep;
            *inOutCamAngle = WrapAngleRad(*inOutCamAngle + effDiff);
        }
    }
}

void OWAutoNav_Draw3D(const PlayerEntity *player, Camera3D cam) {
    (void)player;
    if (!s_active || !s_lastTarget.valid) return;

    Color accent = (s_source == AUTONAV_SOURCE_STORY) ? WUXIA_GOLD_BRIGHT : WUXIA_JADE;
    float pulse = 0.5f + 0.5f * sinf(s_clock * 3.6f);

    // Subtle stepping rings & path ribbon along upcoming A* curve (up to 45m ahead)
    Vector3 prev = player ? player->position : cam.target;
    prev.y = MapManager_GetGroundHeightAt(prev.x, prev.z) + 0.18f;
    float drawnDist = 0.0f;
    for (int i = s_wpIndex; i < s_wpCount && drawnDist < 48.0f; i++) {
        Vector3 wp = s_waypoints[i];
        wp.y = MapManager_GetGroundHeightAt(wp.x, wp.z) + 0.18f;
        float segLen = DistXZ(prev, wp);
        DrawLine3D(prev, wp, ColorAlpha(accent, 0.42f));
        if (i < s_wpCount - 1) {
            DrawCircle3D(wp, 0.45f, (Vector3){ 1, 0, 0 }, 90.0f, ColorAlpha(accent, 0.52f));
        }
        drawnDist += segLen;
        prev = wp;
    }

    // Destination beacon
    Vector3 tp = s_lastTarget.pos;
    tp.y = MapManager_GetGroundHeightAt(tp.x, tp.z);
    float dx = tp.x - cam.position.x;
    float dz = tp.z - cam.position.z;
    if (dx * dx + dz * dz > 180.0f * 180.0f) return;

    DrawCircle3D((Vector3){ tp.x, tp.y + 0.16f, tp.z }, 1.15f + 0.30f * pulse,
                 (Vector3){ 1, 0, 0 }, 90.0f, ColorAlpha(accent, 0.85f));
    DrawCircle3D((Vector3){ tp.x, tp.y + 0.55f + 0.40f * pulse, tp.z }, 0.65f,
                 (Vector3){ 1, 0, 0 }, 90.0f, ColorAlpha(accent, 0.55f));
    DrawLine3D((Vector3){ tp.x, tp.y + 0.2f, tp.z },
               (Vector3){ tp.x, tp.y + 4.8f + 0.5f * pulse, tp.z },
               ColorAlpha(accent, 0.60f));
}

void OWAutoNav_DrawHUD(const PlayerEntity *player) {
    if (!s_active || !s_lastTarget.valid || !player) return;
    if (UI_IsHudHidden() || OWStoryUI_IsBlockingInput()) return;

    const Agent *pa = Entity_GetAgent(player->agentId);
    if (!pa) return;

    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float s = ctx->scale;
    float dist = DistXZ(pa->position, s_lastTarget.pos);
    Color accent = (s_source == AUTONAV_SOURCE_STORY) ? WUXIA_GOLD : WUXIA_JADE;

    const char *txt = TextFormat("Đang Tự Đi > %s (%.0fm)  ·  [WASD / X / Nhấp Dừng]",
                                 s_lastTarget.label, dist);
    float fs = 12.5f * s;
    float tw = WuxiaUI_MeasureText(txt, fs);
    float bw = fmaxf(320.0f * s, tw + 36.0f * s);
    float bh = 30.0f * s;
    Rectangle pill = { ctx->screenW * 0.5f - bw * 0.5f, ctx->screenH - 158.0f * s, bw, bh };

    WuxiaUI_DrawRibbon(pill, accent);
    WuxiaUI_DrawTextCentered(txt, pill, fs, WUXIA_GOLD_BRIGHT);

    if (CheckCollisionPointRec(ctx->pointerPos, pill) && ctx->pointerReleased) {
        OWAutoNav_Cancel("Đã dừng Tự Động Tìm Đường.");
    }
}
