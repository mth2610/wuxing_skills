// ui/ui.c — Module 9: Unified PC & Mobile HUD + Auto-Targeting ("Where Winds Meet" Style).
#include "ui/ui.h"
#include "ui/ui_theme.h"
#include "net/net_transport.h"
#include "entities/entities.h"
#include "combat/combat.h"
#include "boss/boss_system.h"
#include "skills/skill_manager.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "rlgl.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

static const float AIM_PROJECTILE_RANGE = 12.0f;
static const float AIM_BOSS_RANGE       = 30.0f;

static const Camera3D *s_camera = NULL;
static bool    s_hasTarget = false;
static Vector3 s_aimPoint = { 0 };
static int     s_aimAgentId = -1;
static int     s_manualTargetId = -1;

// Loadout panel state
static bool s_loadoutOpen = false;
static int  s_selSlot = 0;

// Smooth damage trail for bottom-center HP bar
static float s_hpTrailRatio = 1.0f;
static bool  s_hudHidden    = false;

void UI_SetHudHidden(bool hidden) { s_hudHidden = hidden; }
bool UI_IsHudHidden(void) { return s_hudHidden; }

void UI_Init(void) {
    WuxiaUI_Init();
    s_camera = NULL;
    s_hasTarget = false;
    s_aimAgentId = -1;
    s_manualTargetId = -1;
    s_loadoutOpen = false;
    s_selSlot = 0;
    s_hpTrailRatio = 1.0f;
}

void UI_SetManualTarget(int agentId) {
    s_manualTargetId = agentId;
}

int UI_GetManualTarget(void) {
    return s_manualTargetId;
}

static Color ElemColor(int elem) {
    switch (elem) {
        case 0:  return ELEMENT_COLOR_WATER;
        case 1:  return ELEMENT_COLOR_WOOD;
        case 2:  return ELEMENT_COLOR_FIRE;
        case 3:  return ELEMENT_COLOR_EARTH;
        case 4:  return ELEMENT_COLOR_METAL;
        default: return ELEMENT_COLOR_TAIJI;
    }
}

static int SkillElement(int skillIdx) {
    Color c = GetRegisteredSkillColor(skillIdx);
    for (int e = 0; e <= 4; e++) {
        Color ec = ElemColor(e);
        if (c.r == ec.r && c.g == ec.g && c.b == ec.b) return e;
    }
    const char *n = GetRegisteredSkillName(skillIdx);
    if (strcmp(n, "INFERNO_SURGE") == 0 || strcmp(n, "FIRE") == 0) return 2;
    if (strcmp(n, "TIDAL_STREAM") == 0 || strcmp(n, "TUBE") == 0 || strcmp(n, "WATER") == 0 ||
        strcmp(n, "SHIELD") == 0) return 0;
    if (strcmp(n, "WOOD") == 0) return 1;
    if (strcmp(n, "METAL") == 0) return 4;
    return -1;
}

static bool SkillEquippable(int skillIdx) {
    const char *n = GetRegisteredSkillName(skillIdx);
    if (strncmp(n, "TAIJI_", 6) == 0) return false;
    if (strcmp(n, "CORE_TEST") == 0) return false;
    return SkillElement(skillIdx) >= 0;
}

static const char *SkillDisplayNameVN(int skillIdx) {
    if (skillIdx < 0) return "-";
    const char *raw = GetRegisteredSkillName(skillIdx);
    const VoHocSkillDef *def = VoHoc_FindByName(raw);
    if (def && def->displayName && def->displayName[0]) return def->displayName;
    return raw;
}

void UI_ToggleLoadout(void) {
    s_loadoutOpen = !s_loadoutOpen;
}

bool UI_IsLoadoutOpen(void) {
    return s_loadoutOpen;
}

void UI_SetCamera(const Camera3D *camera) {
    s_camera = camera;
}

Vector3 UI_GetAutoAimPoint(int agentId, bool *hasTarget) {
    if (hasTarget) *hasTarget = false;
    const Agent *self = Entity_GetAgent(agentId);
    if (self == NULL) return (Vector3){ 0 };

    // Priority 0: Manual tap-locked target
    if (s_manualTargetId >= 0 && s_manualTargetId != agentId) {
        const Agent *mt = Entity_GetAgent(s_manualTargetId);
        if (mt && Entity_CanDamageTarget(agentId, s_manualTargetId)) {
            float dx = mt->position.x - self->position.x;
            float dz = mt->position.z - self->position.z;
            if (dx * dx + dz * dz <= 32.0f * 32.0f) {
                if (hasTarget) *hasTarget = true;
                return mt->position;
            }
        } else {
            s_manualTargetId = -1;
        }
    }

    // Priority 1: Nearest enemy projectile in flight (đối-đòn)
    CombatProjectileInfo projs[MAX_COMBAT_PROJECTILES];
    int n = Combat_QueryProjectiles(projs, MAX_COMBAT_PROJECTILES);
    int bestProj = -1;
    float bestSq = AIM_PROJECTILE_RANGE * AIM_PROJECTILE_RANGE;
    for (int i = 0; i < n; i++) {
        if (!Entity_CanDamageTarget(agentId, projs[i].ownerAgentId)) continue;
        float dx = projs[i].pos.x - self->position.x;
        float dz = projs[i].pos.z - self->position.z;
        float dSq = dx * dx + dz * dz;
        if (dSq < bestSq) { bestSq = dSq; bestProj = i; }
    }
    if (bestProj >= 0) {
        if (hasTarget) *hasTarget = true;
        return projs[bestProj].pos;
    }

    // Priority 2: Opposing boss
    if (Boss_IsAlive()) {
        const Agent *boss = Entity_GetAgent(Boss_GetAgentId());
        if (boss && boss->team != self->team) {
            float dx = boss->position.x - self->position.x;
            float dz = boss->position.z - self->position.z;
            if (dx * dx + dz * dz <= AIM_BOSS_RANGE * AIM_BOSS_RANGE) {
                if (hasTarget) *hasTarget = true;
                return boss->position;
            }
        }
    }

    // Priority 3: Nearest hostile enemy within 24m
    int bestHostile = -1;
    float bestHostileSq = 24.0f * 24.0f;
    for (int i = 0; i < MAX_AGENTS; i++) {
        if (i == agentId) continue;
        const Agent *cand = Entity_GetAgent(i);
        bool isPvpHero = (cand && cand->archetype == ARCH_HERO) &&
                         (self->pkMode != PK_MODE_PEACE || cand->pkMode != PK_MODE_PEACE);
        if (!cand || (cand->archetype != ARCH_MINION && cand->archetype != ARCH_BOSS && !isPvpHero)) continue;
        if (!Entity_CanDamageTarget(agentId, i)) continue;
        float dx = cand->position.x - self->position.x;
        float dz = cand->position.z - self->position.z;
        float dSq = dx * dx + dz * dz;
        if (dSq < bestHostileSq) {
            bestHostileSq = dSq;
            bestHostile = i;
        }
    }
    if (bestHostile >= 0) {
        if (hasTarget) *hasTarget = true;
        return Entity_GetAgent(bestHostile)->position;
    }

    return (Vector3){ 0 };
}

// --- Loadout panel layout ---
static Rectangle LoadoutPanel(void) {
    float sw = (float)GetScreenWidth();
    float sh = (float)GetScreenHeight();
    float w = fminf(700.0f, sw - 40.0f);
    float h = fminf(540.0f, sh - 60.0f);
    return (Rectangle){ sw * 0.5f - w * 0.5f, sh * 0.5f - h * 0.5f, w, h };
}
static Rectangle LoadoutSlotRect(Rectangle p, int slot) {
    return (Rectangle){ p.x + 18, p.y + 68 + slot * 64, 240, 56 };
}
static Rectangle LoadoutSkillRect(Rectangle p, int visIdx) {
    int col = visIdx % 2, row = visIdx / 2;
    return (Rectangle){ p.x + 276 + col * 204, p.y + 68 + row * 54, 194, 46 };
}
static Rectangle LoadoutCloseRect(Rectangle p) {
    return (Rectangle){ p.x + p.width - 96, p.y + 14, 82, 32 };
}

void UI_Update(float dt) {
    s_hasTarget = false;
    if (s_aimAgentId >= 0) {
        s_aimPoint = UI_GetAutoAimPoint(s_aimAgentId, &s_hasTarget);
        const Agent *self = Entity_GetAgent(s_aimAgentId);
        if (self && self->maxHealth > 0.0f) {
            float r = self->health / self->maxHealth;
            if (r < 0.0f) r = 0.0f;
            if (r > 1.0f) r = 1.0f;
            if (s_hpTrailRatio > r) {
                s_hpTrailRatio -= dt * 0.32f;
                if (s_hpTrailRatio < r) s_hpTrailRatio = r;
            } else {
                s_hpTrailRatio = r;
            }
        }
    }

    if (s_loadoutOpen && s_aimAgentId >= 0 && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        Vector2 m = GetMousePosition();
        Rectangle p = LoadoutPanel();
        if (CheckCollisionPointRec(m, LoadoutCloseRect(p))) {
            s_loadoutOpen = false;
            return;
        }
        for (int slot = 0; slot < AGENT_SKILL_SLOTS; slot++) {
            if (CheckCollisionPointRec(m, LoadoutSlotRect(p, slot))) {
                s_selSlot = slot;
                return;
            }
        }
        int vis = 0;
        for (int i = 0; i < GetRegisteredSkillCount(); i++) {
            if (!SkillEquippable(i)) continue;
            if (CheckCollisionPointRec(m, LoadoutSkillRect(p, vis))) {
                Entity_SetEquippedSkill(s_aimAgentId, s_selSlot, i, SkillElement(i));
                Net_ClientSendLoadout(s_selSlot, i, SkillElement(i));
                return;
            }
            vis++;
        }
    }
}

void UI_DrawCompassMinimap(Vector3 playerPos, float camYaw,
                           Vector3 questTarget, bool hasQuestTarget, bool inSafeZone) {
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float s = ctx->scale;
    float r = 42.0f * s;
    Vector2 c = { ctx->safeRect.x + r + 6.0f, ctx->safeRect.y + r + 4.0f };

    // Warm translucent sumi-ink radar disc + subtle paper texture feel
    DrawCircleV(c, r + 3.0f, ColorAlpha(WUXIA_INK_VOID, 0.50f));
    DrawCircleGradient(c, r * 0.96f, (Color){ 28, 25, 20, 185 }, (Color){ 12, 11, 9, 204 });
    // Engraved Feng-Shui luopan compass bezel from atlas
    WuxiaUI_DrawCompassBezel(c, r, inSafeZone ? ColorAlpha(WUXIA_JADE, 0.88f) : ColorAlpha(WUXIA_GOLD, 0.86f));

    // Subtle North / South / East / West cardinal markers rotated by camera yaw
    float nAng = -camYaw - PI * 0.5f;
    static const char *kDirs[4] = { "B", "Đ", "N", "T" };
    for (int d = 0; d < 4; d++) {
        float ang = nAng + (float)d * (PI * 0.5f);
        float distR = (d == 0) ? (r - 10.5f * s) : (r - 11.0f * s);
        Vector2 pt = { c.x + cosf(ang) * distR, c.y + sinf(ang) * distR };
        Color dc = (d == 0) ? WUXIA_GOLD_BRIGHT : ColorAlpha(WUXIA_PARCHMENT, 0.52f);
        float fs = (d == 0) ? (10.0f * s) : (8.2f * s);
        float tw = WuxiaUI_MeasureText(kDirs[d], fs);
        WuxiaUI_DrawTextMedium(kDirs[d], pt.x - tw * 0.5f, pt.y - fs * 0.52f, fs, dc);
    }

    // Quest / Objective directional diamond pip
    if (hasQuestTarget) {
        float dx = questTarget.x - playerPos.x;
        float dz = questTarget.z - playerPos.z;
        float dist = sqrtf(dx * dx + dz * dz);
        float worldAng = atan2f(dx, dz) - camYaw;
        float normDist = fminf(1.0f, dist / 60.0f) * (r - 12.0f * s);
        Vector2 qPt = { c.x + sinf(worldAng) * normDist, c.y - cosf(worldAng) * normDist };
        WuxiaUI_DrawDiamond(qPt, 4.5f * s, WUXIA_GOLD_BRIGHT, WUXIA_CRIMSON);
    }

    // Center player diamond + subtle safe-zone rim clasp
    WuxiaUI_DrawDiamond(c, 3.8f * s, inSafeZone ? WUXIA_JADE : WUXIA_TEXT_PRIMARY, WUXIA_GOLD_BRIGHT);
    Vector2 rimPip = { c.x + cosf(PI * 0.25f) * (r - 1.0f), c.y + sinf(PI * 0.25f) * (r - 1.0f) };
    WuxiaUI_DrawDiamond(rimPip, 3.8f * s, inSafeZone ? WUXIA_JADE : WUXIA_GOLD_DIM, WUXIA_INK_VOID);
}

void UI_DrawPlayerVitals(int agentId, int healPotions, int manaPotions,
                         bool *outUseHeal, bool *outUseMana) {
    if (outUseHeal) *outUseHeal = false;
    if (outUseMana) *outUseMana = false;
    const Agent *agent = Entity_GetAgent(agentId);
    if (!agent) return;

    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float s = ctx->scale;
    float sw = ctx->screenW;
    float sh = ctx->screenH;

    float hp = agent->health, maxHp = (agent->maxHealth > 0.0f) ? agent->maxHealth : 1.0f;
    float mana = agent->mana, maxMana = (agent->maxMana > 0.0f) ? agent->maxMana : 1.0f;
    float stam = agent->stamina, maxStam = (agent->maxStamina > 0.0f) ? agent->maxStamina : 1.0f;

    float hpRatio   = fmaxf(0.0f, fminf(1.0f, hp / maxHp));
    float manaRatio = fmaxf(0.0f, fminf(1.0f, mana / maxMana));
    float stamRatio = fmaxf(0.0f, fminf(1.0f, stam / maxStam));

    // Bottom-center low-profile Where Winds Meet vitals bar
    float barW = ctx->isTouchMode ? (250.0f * s) : (310.0f * s);
    float totalH = 38.0f * s;
    float startX = sw * 0.5f - barW * 0.5f;
    float startY = sh - totalH - 16.0f * s;

    // Soft warm ink halo behind vitals for crisp legibility over sunlit grass/snow
    WuxiaUI_DrawRadialSpotlight((Vector2){ startX + barW * 0.48f, startY + 6.0f * s },
                                barW * 0.72f, 44.0f * s, ColorAlpha(WUXIA_INK_VOID, 0.62f));

    // Main HP bar first so its atlas bar-ink halo merges with the spotlight draw call,
    // followed by all untextured RL_QUADS (MP/Stam bars + 3 element diamonds) in 1 batch.
    Rectangle hpRec = { startX, startY, barW, 9.5f * s };
    WuxiaUI_DrawSleekBar(hpRec, hpRatio, s_hpTrailRatio,
                         (Color){ 148, 38, 32, 255 }, (Color){ 208, 84, 62, 255 }, true);

    // Sub-bar: Chân Khí (mineral azurite / gold when Taiji)
    Rectangle mpRec = { startX, startY + 12.5f * s, barW * 0.86f, 4.8f * s };
    Color mpA = agent->taijiActive ? WUXIA_GOLD : (Color){ 68, 116, 146, 255 };
    Color mpB = agent->taijiActive ? WUXIA_GOLD_BRIGHT : (Color){ 126, 174, 204, 255 };
    WuxiaUI_DrawSleekBar(mpRec, manaRatio, manaRatio, mpA, mpB, true);

    // Sub-bar: Thể Lực (celadon jade)
    Rectangle stRec = { startX, startY + 20.0f * s, barW * 0.72f, 3.8f * s };
    Color stA = agent->staminaExhausted ? (Color){ 160, 82, 46, 255 } : (Color){ 72, 134, 112, 255 };
    Color stB = agent->staminaExhausted ? (Color){ 204, 118, 68, 255 } : (Color){ 122, 182, 156, 255 };
    WuxiaUI_DrawSleekBar(stRec, stamRatio, stamRatio, stA, stB, true);

    // Element Crest on left of the bars (layered antique-bronze diamond seal)
    Color elemCol = ElemColor(agent->currentElement);
    Vector2 crestC = { startX - 24.0f * s, startY + 11.0f * s };
    WuxiaUI_DrawDiamond(crestC, 14.5f * s, (Color){ 16, 14, 11, 224 },
                        agent->taijiActive ? WUXIA_GOLD_BRIGHT : ColorAlpha(elemCol, 0.90f));
    WuxiaUI_DrawDiamond(crestC, 9.8f * s, ColorAlpha(elemCol, 0.30f), elemCol);
    WuxiaUI_DrawDiamond(crestC, 5.2f * s, elemCol, WUXIA_TEXT_PRIMARY);

    // Numeric HP & Taiji tag above the bar (single font batch)
    WuxiaUI_DrawTextMedium(TextFormat("Sinh Lực  %d / %d", (int)hp, (int)maxHp),
                           startX, startY - 16.0f * s, 11.0f * s, WUXIA_PARCHMENT);
    if (agent->taijiActive) {
        WuxiaUI_DrawTextRight("THÁI CỰC", startX + barW, startY - 16.0f * s, 10.8f * s, WUXIA_GOLD_BRIGHT);
    }

    // Quick Potion slots right of the vitals bar (if any)
    if (healPotions >= 0 && manaPotions >= 0) {
        float px = startX + barW + 14.0f * s;
        float py = startY + 10.0f * s;
        float pr = 15.0f * s;
        char healBuf[16], manaBuf[16];
        snprintf(healBuf, sizeof(healBuf), "%d", healPotions);
        snprintf(manaBuf, sizeof(manaBuf), "%d", manaPotions);
        WuxiaSkillNodeSpec pots[2] = {
            { .center = { px + pr, py }, .radius = pr, .icon = WUXIA_ICON_POTION,
              .shortLabel = healBuf, .hotkey = "R", .elemColor = WUXIA_CRIMSON,
              .ready = healPotions > 0 },
            { .center = { px + pr * 3.3f, py }, .radius = pr, .icon = WUXIA_ICON_POTION,
              .shortLabel = manaBuf, .hotkey = "F1", .elemColor = WUXIA_AZURE,
              .ready = manaPotions > 0 },
        };
        int potClicked = WuxiaUI_DrawSkillNodeBatch(pots, 2);
        if (potClicked == 0 && outUseHeal) *outUseHeal = true;
        if (potClicked == 1 && outUseMana) *outUseMana = true;
    }
}

// --- Unified Bottom-Right Skill Cluster Layout (shared PC & Mobile) ---
typedef struct {
    float   scale;
    Vector2 joyCenter;
    float   joyBaseR;
    float   joyKnobR;
    Vector2 attackCenter;
    float   attackR;
    Vector2 khinhCenter;
    float   khinhR;
    Vector2 dodgeCenter;
    float   dodgeR;
    Vector2 meditateCenter;
    float   meditateR;
    Vector2 skillCenter[7];
    float   skillR;
    float   buffR;
} TouchCombatLayout;

static TouchCombatLayout ComputeCombatClusterLayout(bool touchMode) {
    TouchCombatLayout L;
    float sw = (float)GetScreenWidth();
    float sh = (float)GetScreenHeight();
    float s = sh / 720.0f;
    if (s < 0.78f) s = 0.78f;
    if (s > 1.45f) s = 1.45f;
    if (!touchMode) s *= 0.84f; // compact on PC, spacious on touch
    L.scale = s;

    L.joyCenter = (Vector2){ 126.0f * s, sh - 126.0f * s };
    L.joyBaseR  = 60.0f * s;
    L.joyKnobR  = 25.0f * s;

    L.attackCenter = (Vector2){ sw - 96.0f * s, sh - 92.0f * s };
    L.attackR      = 42.0f * s;

    L.khinhCenter  = (Vector2){ sw - 204.0f * s, sh - 46.0f * s };
    L.khinhR       = 25.0f * s;

    L.dodgeCenter  = (Vector2){ sw - 274.0f * s, sh - 56.0f * s };
    L.dodgeR       = 25.0f * s;

    L.meditateCenter = touchMode
        ? (Vector2){ 62.0f * s, sh - 228.0f * s }
        : (Vector2){ sw - 342.0f * s, sh - 64.0f * s };
    L.meditateR      = 23.0f * s;

    // 5 Strike skills [0..4] on clean arc around Basic Attack
    float arcR = 144.0f * s;
    L.skillR   = 28.0f * s;
    for (int k = 0; k < 5; k++) {
        float angleRad = (175.0f - (float)k * 24.5f) * (PI / 180.0f);
        L.skillCenter[k].x = L.attackCenter.x + cosf(angleRad) * arcR;
        L.skillCenter[k].y = L.attackCenter.y - sinf(angleRad) * arcR;
    }

    // 2 Buff/Support slots [5..6] in dedicated upper-right vertical column
    L.buffR = 24.5f * s;
    L.skillCenter[5] = (Vector2){ sw - 46.0f * s, sh - 306.0f * s };
    L.skillCenter[6] = (Vector2){ sw - 46.0f * s, sh - 372.0f * s };
    return L;
}

static void BuildSlotsFromAgent(int agentId, UITouchSkillSlot outSlots[7]) {
    const Agent *self = Entity_GetAgent(agentId);
    for (int k = 0; k < 7; k++) {
        outSlots[k].skillIndex = -1;
        outSlots[k].shortLabel[0] = '\0';
        outSlots[k].color = (Color){ 120, 180, 230, 255 };
        outSlots[k].ready = false;
        outSlots[k].cooldownRemain = 0.0f;
        outSlots[k].cooldownTotal = 0.0f;
        if (self && k < AGENT_SKILL_SLOTS) {
            int idx = self->equippedSkills[k];
            if (idx >= 0) {
                outSlots[k].skillIndex = idx;
                UI_FormatShortSkillName(SkillDisplayNameVN(idx), outSlots[k].shortLabel, sizeof(outSlots[k].shortLabel));
                outSlots[k].color = GetRegisteredSkillColor(idx);
                outSlots[k].ready = SkillManager_CanCast(idx, agentId);
                outSlots[k].cooldownRemain = SkillManager_GetCooldownRemaining(idx, agentId);
                outSlots[k].cooldownTotal  = Skill_GetCooldown(idx);
            }
        }
    }
}

void UI_DrawOverlay(int agentId) {
    s_aimAgentId = agentId;
    const Agent *self = Entity_GetAgent(agentId);
    int sw = GetScreenWidth();
    int sh = GetScreenHeight();

    // --- PC Bottom-Right Martial Skill Cluster (batched across all 11 non-overlapping nodes) ---
    if (self != NULL && !UI_IsTouchControlsEnabled()) {
        UITouchSkillSlot slots[7];
        BuildSlotsFromAgent(agentId, slots);
        TouchCombatLayout L = ComputeCombatClusterLayout(false);

        WuxiaSkillNodeSpec nodes[11] = {0};
        nodes[0] = (WuxiaSkillNodeSpec){
            .center = L.attackCenter, .radius = L.attackR, .icon = WUXIA_ICON_SWORD,
            .shortLabel = "Đánh", .hotkey = "RMB", .elemColor = WUXIA_GOLD,
            .ready = true, .active = IsMouseButtonDown(MOUSE_BUTTON_RIGHT),
        };
        nodes[1] = (WuxiaSkillNodeSpec){
            .center = L.khinhCenter, .radius = L.khinhR, .icon = WUXIA_ICON_WIND_BOOT,
            .shortLabel = "Nhảy", .hotkey = "Space", .elemColor = WUXIA_JADE,
            .ready = true, .active = IsKeyDown(KEY_SPACE),
        };
        nodes[2] = (WuxiaSkillNodeSpec){
            .center = L.dodgeCenter, .radius = L.dodgeR, .icon = WUXIA_ICON_WIND_BOOT,
            .shortLabel = "Né", .hotkey = "Shift", .elemColor = WUXIA_GOLD,
            .ready = true, .active = IsKeyDown(KEY_LEFT_SHIFT),
        };
        nodes[3] = (WuxiaSkillNodeSpec){
            .center = L.meditateCenter, .radius = L.meditateR, .icon = WUXIA_ICON_LOTUS,
            .shortLabel = "Thiền", .hotkey = "G", .elemColor = WUXIA_AZURE,
            .ready = true, .active = self->isMeditating,
        };

        static const char *kHotkeys[7] = { "1", "2", "3", "4", "5", "6", "7" };
        for (int k = 0; k < 7; k++) {
            bool isBuff = (k >= 5);
            float r = isBuff ? L.buffR : L.skillR;
            bool hasSkill = (slots[k].skillIndex >= 0);
            Color col = isBuff ? WUXIA_JADE : (hasSkill ? slots[k].color : WUXIA_TEXT_MUTED);
            nodes[4 + k] = (WuxiaSkillNodeSpec){
                .center = L.skillCenter[k], .radius = r, .icon = WUXIA_ICON_NONE,
                .shortLabel = hasSkill ? slots[k].shortLabel : "-", .hotkey = kHotkeys[k],
                .elemColor = col, .ready = hasSkill && slots[k].ready,
                .active = IsKeyDown(KEY_ONE + k),
                .cooldownRemain = slots[k].cooldownRemain, .cooldownTotal = slots[k].cooldownTotal,
                .isDiamond = !isBuff,
                .drawBuffHalo = isBuff && hasSkill,
                .buffHaloAlpha = slots[k].ready ? 0.45f : 0.14f,
            };
        }
        (void)WuxiaUI_DrawSkillNodeBatch(nodes, 11);
    }

    // --- Loadout panel (TAB in PvP) ---
    if (s_loadoutOpen && self != NULL) {
        DrawRectangle(0, 0, sw, sh, ColorAlpha(WUXIA_INK_VOID, 0.74f));
        Rectangle p = LoadoutPanel();
        WuxiaUI_DrawPanelAlpha(p, WUXIA_GOLD, true, 0.94f);
        WuxiaUI_DrawInkSeal((Vector2){ p.x + 28.0f, p.y + 28.0f }, 12.0f, "VÕ", WUXIA_CRIMSON);
        WuxiaUI_DrawTextTitle("TRANG BỊ VÕ HỌC", p.x + 48.0f, p.y + 13.0f, 23.0f, WUXIA_GOLD_BRIGHT);

        static const char *elemNames[5] = { "THỦY", "MỘC", "HỎA", "THỔ", "KIM" };
        int ce = self->currentElement;
        if (ce >= 0 && ce <= 4) {
            WuxiaUI_DrawTextRight(TextFormat("HỆ HIỆN TẠI · %s", elemNames[ce]),
                                  p.x + p.width - 112.0f, p.y + 20.0f, 13.0f, ElemColor(ce));
        }
        Rectangle closeRec = LoadoutCloseRect(p);
        if (WuxiaUI_DrawButton(closeRec, "ĐÓNG", WUXIA_CRIMSON, false, 12.5f)) {
            s_loadoutOpen = false;
            return;
        }
        WuxiaUI_DrawSpecularRule(p.x + 18.0f, p.y + 54.0f, p.width - 36.0f, WUXIA_GOLD, true);

        const WuxiaUIContext *ctx = WuxiaUI_GetContext();
        Vector2 m = ctx->pointerPos;

        for (int slot = 0; slot < AGENT_SKILL_SLOTS; slot++) {
            Rectangle r = LoadoutSlotRect(p, slot);
            bool sel = (slot == s_selSlot);
            bool hov = CheckCollisionPointRec(m, r);
            bool isBuff = (slot >= AGENT_STRIKE_SLOTS);
            WuxiaUI_DrawListRowBg(r, isBuff ? WUXIA_JADE : WUXIA_GOLD, sel, hov, (slot & 1) == 0);

            WuxiaUI_DrawTextMedium(isBuff ? TextFormat("Ô TRỢ [%d]", slot + 1) : TextFormat("Ô ĐẢ [%d]", slot + 1),
                                   r.x + 12.0f, r.y + 7.0f, 10.5f, isBuff ? WUXIA_JADE : WUXIA_TEXT_MUTED);
            int idx = self->equippedSkills[slot];
            if (idx >= 0) {
                int e = self->equippedElements[slot];
                WuxiaUI_DrawDiamond((Vector2){ r.x + r.width - 14.0f, r.y + r.height * 0.5f }, 4.0f, ElemColor(e), WUXIA_GOLD_BRIGHT);
                WuxiaUI_DrawText(SkillDisplayNameVN(idx), r.x + 12.0f, r.y + 25.0f, 14.0f,
                                 GetRegisteredSkillColor(idx));
            } else {
                WuxiaUI_DrawText("— Trống", r.x + 12.0f, r.y + 25.0f, 12.5f, ColorAlpha(WUXIA_TEXT_MUTED, 0.65f));
            }
        }

        int vis = 0;
        for (int i = 0; i < GetRegisteredSkillCount(); i++) {
            if (!SkillEquippable(i)) continue;
            Rectangle r = LoadoutSkillRect(p, vis);
            if (r.y + r.height > p.y + p.height - 14.0f) break;
            bool hov = CheckCollisionPointRec(m, r);
            Color ec = ElemColor(SkillElement(i));
            WuxiaUI_DrawListRowBg(r, ec, false, hov, ((vis / 2) & 1) == 0);
            WuxiaUI_DrawDiamond((Vector2){ r.x + 12.0f, r.y + r.height * 0.5f }, 3.2f, ec, WUXIA_GOLD_BRIGHT);
            WuxiaUI_DrawText(SkillDisplayNameVN(i), r.x + 22.0f, r.y + 14.0f, 13.0f,
                             GetRegisteredSkillColor(i));
            vis++;
        }
    }

    // --- Auto-aim reticle (refined antique-gold twin diamond crosshair) ---
    if (s_hasTarget && s_camera != NULL) {
        Vector2 p = GetWorldToScreen((Vector3){ s_aimPoint.x, s_aimPoint.y + 0.4f, s_aimPoint.z }, *s_camera);
        if (p.x > -50 && p.x < sw + 50 && p.y > -50 && p.y < sh + 50) {
            float pulse = 1.0f + 0.16f * sinf((float)GetTime() * 6.5f);
            Color c = WUXIA_GOLD_BRIGHT;
            for (int layer = 0; layer < 2; layer++) {
                float r = (layer == 0 ? 13.5f : 7.5f) * pulse;
                WuxiaUI_DrawLineQuad((Vector2){ p.x, p.y - r }, (Vector2){ p.x + r, p.y }, layer == 0 ? 1.2f : 1.0f, ColorAlpha(c, layer == 0 ? 0.85f : 0.65f));
                WuxiaUI_DrawLineQuad((Vector2){ p.x + r, p.y }, (Vector2){ p.x, p.y + r }, layer == 0 ? 1.2f : 1.0f, ColorAlpha(c, layer == 0 ? 0.85f : 0.65f));
                WuxiaUI_DrawLineQuad((Vector2){ p.x, p.y + r }, (Vector2){ p.x - r, p.y }, layer == 0 ? 1.2f : 1.0f, ColorAlpha(c, layer == 0 ? 0.85f : 0.65f));
                WuxiaUI_DrawLineQuad((Vector2){ p.x - r, p.y }, (Vector2){ p.x, p.y - r }, layer == 0 ? 1.2f : 1.0f, ColorAlpha(c, layer == 0 ? 0.85f : 0.65f));
            }
            WuxiaUI_DrawLineQuad((Vector2){ p.x - 19.0f, p.y }, (Vector2){ p.x - 15.0f, p.y }, 1.2f, c);
            WuxiaUI_DrawLineQuad((Vector2){ p.x + 15.0f, p.y }, (Vector2){ p.x + 19.0f, p.y }, 1.2f, c);
            DrawCircleV(p, 2.0f, c);
        }
    }
}

// --- Shared Mobile Touch Combat Controls ---
#if defined(PLATFORM_ANDROID) || defined(__ANDROID__)
static bool s_touchControlsEnabled = true;
#else
static bool s_touchControlsEnabled = false;
#endif

static int     s_touchJoyPointerId = -1;
static Vector2 s_touchJoyKnob      = { 0, 0 };
static bool    s_prevTouchAttack   = false;
static bool    s_prevTouchKhinh    = false;
static bool    s_prevTouchDodge    = false;
static bool    s_prevTouchSkill[7] = { false, false, false, false, false, false, false };

void UI_SetTouchControlsEnabled(bool enabled) {
    s_touchControlsEnabled = enabled;
    if (!enabled) {
        s_touchJoyPointerId = -1;
        s_touchJoyKnob = (Vector2){ 0, 0 };
    }
}

bool UI_IsTouchControlsEnabled(void) {
    return s_touchControlsEnabled;
}

// Preserves UTF-8 multi-byte Vietnamese characters cleanly when abbreviating to 2 words / <= 14 bytes
void UI_FormatShortSkillName(const char *fullName, char *outBuf, int bufSize) {
    if (!outBuf || bufSize <= 0) return;
    outBuf[0] = '\0';
    if (!fullName || !fullName[0]) {
        snprintf(outBuf, (size_t)bufSize, "-");
        return;
    }

    const VoHocSkillDef *def = VoHoc_FindByName(fullName);
    const char *src = (def && def->displayName && def->displayName[0]) ? def->displayName : fullName;

    // Take up to first 2 words (or 1st segment if underscore-delimited)
    int words = 0;
    int outLen = 0;
    int i = 0;
    while (src[i] != '\0' && outLen < bufSize - 1) {
        unsigned char c = (unsigned char)src[i];
        int charBytes = 1;
        if ((c & 0xE0) == 0xC0) charBytes = 2;
        else if ((c & 0xF0) == 0xE0) charBytes = 3;
        else if ((c & 0xF8) == 0xF0) charBytes = 4;

        if (c == ' ' || c == '_') {
            words++;
            if (words >= 2 || (c == '_' && outLen >= 3)) break;
            if (outLen + 1 >= bufSize - 1) break;
            outBuf[outLen++] = ' ';
            i++;
            continue;
        }
        if (outLen + charBytes >= bufSize) break;
        for (int b = 0; b < charBytes && src[i] != '\0'; b++) {
            outBuf[outLen++] = src[i++];
        }
    }
    outBuf[outLen] = '\0';
}

static float Dist2D(Vector2 a, Vector2 b) {
    float dx = a.x - b.x, dy = a.y - b.y;
    return sqrtf(dx * dx + dy * dy);
}

void UI_PollTouchCombat(const UITouchSkillSlot slots[7], UITouchCombatInput *outInput) {
    if (!outInput) return;
    memset(outInput, 0, sizeof(*outInput));
    if (!s_touchControlsEnabled) {
        s_prevTouchAttack = false;
        s_prevTouchKhinh  = false;
        s_prevTouchDodge  = false;
        for (int k = 0; k < 7; k++) s_prevTouchSkill[k] = false;
        return;
    }

    TouchCombatLayout L = ComputeCombatClusterLayout(true);
    Vector2 pts[10];
    int     ids[10];
    int count = GetTouchPointCount();
    if (count > 10) count = 10;
    for (int i = 0; i < count; i++) {
        pts[i] = GetTouchPosition(i);
        ids[i] = GetTouchPointId(i);
    }
    if (count == 0 && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        pts[0] = GetMousePosition();
        ids[0] = -2;
        count = 1;
    }

    int joyIdx = -1;
    if (s_touchJoyPointerId != -1) {
        for (int i = 0; i < count; i++) {
            if (ids[i] == s_touchJoyPointerId) { joyIdx = i; break; }
        }
        if (joyIdx < 0) s_touchJoyPointerId = -1;
    }
    if (s_touchJoyPointerId == -1) {
        for (int i = 0; i < count; i++) {
            if (Dist2D(pts[i], L.joyCenter) <= L.joyBaseR * 1.95f) {
                s_touchJoyPointerId = ids[i];
                joyIdx = i;
                break;
            }
        }
    }

    s_touchJoyKnob = (Vector2){ 0, 0 };
    if (joyIdx >= 0) {
        Vector2 dv = { pts[joyIdx].x - L.joyCenter.x, pts[joyIdx].y - L.joyCenter.y };
        float len = sqrtf(dv.x * dv.x + dv.y * dv.y);
        if (len > L.joyBaseR) {
            dv.x = (dv.x / len) * L.joyBaseR;
            dv.y = (dv.y / len) * L.joyBaseR;
        }
        s_touchJoyKnob = dv;
        outInput->joyX = dv.x / L.joyBaseR;
        outInput->joyZ = dv.y / L.joyBaseR;
        outInput->joyActive = true;
        outInput->pointerOverUI = true;
    }

    bool attackNow   = false;
    bool khinhNow    = false;
    bool dodgeNow    = false;
    bool meditateNow = false;
    bool skillNow[7] = { false, false, false, false, false, false, false };

    static int     s_touchCamPointerId = -1;
    static Vector2 s_prevTouchCamPos   = { 0, 0 };
    static float   s_prevPinchDist     = 0.0f;

    Vector2 freePts[4];
    int     freeIds[4];
    int     freeCount = 0;

    for (int i = 0; i < count; i++) {
        if (i == joyIdx) continue;
        Vector2 pt = pts[i];
        if (Dist2D(pt, L.attackCenter) <= L.attackR * 1.25f) {
            attackNow = true;
            outInput->pointerOverUI = true;
            continue;
        }
        if (Dist2D(pt, L.khinhCenter) <= L.khinhR * 1.35f) {
            khinhNow = true;
            outInput->pointerOverUI = true;
            continue;
        }
        if (Dist2D(pt, L.dodgeCenter) <= L.dodgeR * 1.35f) {
            dodgeNow = true;
            outInput->pointerOverUI = true;
            continue;
        }
        if (Dist2D(pt, L.meditateCenter) <= L.meditateR * 1.35f) {
            meditateNow = true;
            outInput->pointerOverUI = true;
            continue;
        }
        bool hitSkill = false;
        for (int k = 0; k < 7; k++) {
            bool hasSkill = (slots == NULL) || (slots[k].skillIndex >= 0);
            float btnR = (k < 5) ? L.skillR : L.buffR;
            if (hasSkill && Dist2D(pt, L.skillCenter[k]) <= btnR * 1.35f) {
                skillNow[k] = true;
                outInput->pointerOverUI = true;
                hitSkill = true;
                break;
            }
        }
        if (!hitSkill && freeCount < 4) {
            freePts[freeCount] = pt;
            freeIds[freeCount] = ids[i];
            freeCount++;
        }
    }

    // Mobile/Touch camera gestures on free screen area:
    // - 2 free fingers: pinch-to-zoom
    // - 1 free finger: 360° orbit + pitch drag
    if (freeCount >= 2) {
        float dist = Dist2D(freePts[0], freePts[1]);
        if (s_prevPinchDist > 1.0f) {
            outInput->camPinchDelta = dist - s_prevPinchDist;
        }
        s_prevPinchDist = dist;
        s_touchCamPointerId = -1;
    } else {
        s_prevPinchDist = 0.0f;
        if (freeCount == 1) {
            if (s_touchCamPointerId == freeIds[0]) {
                outInput->camDragDelta.x = freePts[0].x - s_prevTouchCamPos.x;
                outInput->camDragDelta.y = freePts[0].y - s_prevTouchCamPos.y;
            }
            s_touchCamPointerId = freeIds[0];
            s_prevTouchCamPos = freePts[0];
        } else {
            s_touchCamPointerId = -1;
        }
    }

    outInput->attackHeld       = attackNow;
    outInput->attackPressed    = attackNow && !s_prevTouchAttack;
    s_prevTouchAttack          = attackNow;

    outInput->khinhCongHeld    = khinhNow;
    outInput->khinhCongPressed = khinhNow && !s_prevTouchKhinh;
    s_prevTouchKhinh           = khinhNow;

    outInput->dodgeHeld        = dodgeNow;
    outInput->dodgePressed     = dodgeNow && !s_prevTouchDodge;
    s_prevTouchDodge           = dodgeNow;

    outInput->meditateHeld     = meditateNow;

    for (int k = 0; k < 7; k++) {
        outInput->skillHeld[k]    = skillNow[k];
        outInput->skillPressed[k] = skillNow[k] && !s_prevTouchSkill[k];
        s_prevTouchSkill[k]       = skillNow[k];
    }
}

void UI_DrawTouchCombat(const UITouchSkillSlot slots[7], const UITouchCombatInput *input) {
    if (!s_touchControlsEnabled) return;

    rlDrawRenderBatchActive();
    EndShaderMode();
    BeginBlendMode(BLEND_ALPHA);

    Camera2D cam2d = { 0 };
    cam2d.zoom = 1.0f;
    BeginMode2D(cam2d);
    rlSetTexture(0);

    TouchCombatLayout L = ComputeCombatClusterLayout(true);
    float s = L.scale;

    // 1. Left Movement Joystick (warm sumi-ink + engraved compass bezel)
    bool joyActive = input ? input->joyActive : (s_touchJoyPointerId != -1);
    DrawCircleGradient(L.joyCenter, L.joyBaseR, (Color){ 26, 22, 18, 128 }, (Color){ 10, 9, 8, 165 });
    WuxiaUI_DrawCompassBezel(L.joyCenter, L.joyBaseR,
                             joyActive ? WUXIA_JADE : ColorAlpha(WUXIA_GOLD, 0.62f));
    Vector2 knobPos = { L.joyCenter.x + s_touchJoyKnob.x, L.joyCenter.y + s_touchJoyKnob.y };
    DrawCircleGradient(knobPos, L.joyKnobR, joyActive ? ColorAlpha(WUXIA_JADE, 0.85f) : (Color){ 186, 174, 152, 175 },
                       (Color){ 90, 82, 70, 185 });
    DrawRing(knobPos, L.joyKnobR - 1.8f * s, L.joyKnobR, 0.0f, 360.0f, 24, WUXIA_GOLD_BRIGHT);

    // 2. Basic Attack
    bool atkActive = input ? input->attackHeld : s_prevTouchAttack;
    WuxiaUI_DrawSkillNode(L.attackCenter, L.attackR, WUXIA_ICON_SWORD, "Đánh", NULL,
                          WUXIA_GOLD, true, atkActive, 0.0f, 0.0f, false);

    // 3. Khinh Công, Né, Thiền
    bool khinhActive = input ? input->khinhCongHeld : s_prevTouchKhinh;
    WuxiaUI_DrawSkillNode(L.khinhCenter, L.khinhR, WUXIA_ICON_WIND_BOOT, "Khinh", NULL,
                          WUXIA_JADE, true, khinhActive, 0.0f, 0.0f, false);

    bool dodgeActive = input ? input->dodgeHeld : s_prevTouchDodge;
    WuxiaUI_DrawSkillNode(L.dodgeCenter, L.dodgeR, WUXIA_ICON_WIND_BOOT, "Né", NULL,
                          WUXIA_GOLD, true, dodgeActive, 0.0f, 0.0f, false);

    bool medActive = input ? input->meditateHeld : false;
    WuxiaUI_DrawSkillNode(L.meditateCenter, L.meditateR, WUXIA_ICON_LOTUS, "Thiền", NULL,
                          WUXIA_AZURE, true, medActive, 0.0f, 0.0f, false);

    // 4. 5 Strike Buttons [0..4] + 2 Buff Buttons [5..6]
    for (int k = 0; k < 7; k++) {
        if (slots && slots[k].skillIndex < 0) continue;
        bool isBuff = (k >= 5);
        bool held = input ? input->skillHeld[k] : s_prevTouchSkill[k];
        bool ready = slots ? slots[k].ready : true;
        float cd = slots ? slots[k].cooldownRemain : 0.0f;
        float cdTot = slots ? slots[k].cooldownTotal : 0.0f;
        Color col = isBuff ? WUXIA_JADE : (slots ? slots[k].color : WUXIA_AZURE);
        const char *lbl = (slots && slots[k].shortLabel[0])
            ? slots[k].shortLabel
            : (isBuff ? TextFormat("Trợ %d", k - 4) : TextFormat("Chiêu %d", k + 1));
        float btnR = isBuff ? L.buffR : L.skillR;
        if (isBuff) {
            DrawRing(L.skillCenter[k], btnR + 1.5f * s, btnR + 3.2f * s, 0.0f, 360.0f, 32,
                     ColorAlpha(WUXIA_JADE, ready ? 0.55f : 0.16f));
        }
        WuxiaUI_DrawSkillNode(L.skillCenter[k], btnR, WUXIA_ICON_NONE, lbl, NULL,
                              col, ready, held, cd, cdTot, false);
    }

    EndMode2D();
    EndBlendMode();
}
