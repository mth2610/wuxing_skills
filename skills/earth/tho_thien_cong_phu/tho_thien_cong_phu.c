#include "skills/earth/tho_thien_cong_phu/tho_thien_cong_phu.h"
#include "audio/audio_system.h"
#include "core/composition/visual_composer.h"
#include "entities/entities.h"
#include "raymath.h"
#include "skills/skill_manager.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef PI
#define PI 3.1415926535f
#endif

#define TTCP_MAX_ACTIVE_CASTS 16
#define TTCP_DASH_WAKE_STEP_M 0.68f
#define TTCP_DASH_WAKE_MAX    4
#define TTCP_SWEEP_ARC_STEPS  4

typedef struct {
    const char *skillName;
    const char *displayName;
    const char *animClip;
    float       castSecs;
    float       range;
    float       damage;
    float       knockback;
    float       dustScale;
    float       releasePhase;   /* normalized clip time [0..1] measured from humanoid_anims.glb */
    float       hitHeight;      /* world Y offset for strike dust */
    Color       vfxColor;
} TtcpMoveSpec;

typedef struct {
    bool     active;
    int      agentId;
    int      hitTargetId;       /* -1 if whiff or non-attack */
    TtcpMove move;
    Vector3  origin;
    Vector3  dir;
    Vector3  lastTrailPos;
    Vector3  hitFallbackPos;
    float    elapsed;
    float    duration;
    int      phaseMask;         /* bitmask of discrete choreography beats already fired */
    int      wakeCount;         /* distance-gated dash trail puffs emitted so far */
    int      sweepIdx;          /* angular step emitted during leg_sweep */
    bool     hitLanded;
} TtcpDustCast;

/* releasePhase values measured directly from assets/characters/animations/humanoid_anims.glb
 * (paired with Skill_RequestAnimExact so clip time == elapsed / castSecs). */
static const TtcpMoveSpec kTtcpSpecs[TTCP_MOVE_COUNT] = {
    [TTCP_DON_CUI] = {
        "TTCP_DON_CUI_QUYEN", "Đốn Củi Quyền", "punching",
        0.72f, 2.6f, 16.0f, 1.8f, 0.85f, 0.55f, 1.12f, { 225, 195, 130, 255 }
    },
    [TTCP_DAY_MAI_CHEO] = {
        "TTCP_DAY_MAI_CHEO_CHUONG", "Đẩy Mái Chèo Chưởng", "hook_punch",
        1.05f, 3.4f, 18.0f, 4.2f, 1.00f, 0.52f, 1.08f, { 210, 180, 115, 255 }
    },
    [TTCP_DA_GOC_DAU] = {
        "TTCP_DA_GOC_DAU_CUOC", "Đá Gốc Dâu Cước", "mma_kick",
        1.05f, 2.9f, 19.0f, 2.2f, 0.95f, 0.48f, 0.96f, { 205, 175, 105, 255 }
    },
    [TTCP_PHONG_TRAN_BO] = {
        "TTCP_PHONG_TRAN_BO", "Phong Trần Bộ", "flip_kick",
        1.05f, 4.2f, 20.0f, 3.2f, 1.15f, 0.49f, 1.10f, { 200, 195, 160, 255 }
    },
    [TTCP_LIEN_HOAN_THO] = {
        "TTCP_LIEN_HOAN_THO_QUYEN", "Tảo Địa Quét Cước", "leg_sweep",
        1.35f, 3.4f, 24.0f, 3.0f, 1.25f, 0.47f, 0.14f, { 235, 200, 125, 255 }
    },
    [TTCP_THU_TAN_BAI_DAU] = {
        "TTCP_THU_TAN_BAI_DAU", "Thủ Tấn Bãi Dâu", "wide_arm_spell_casting",
        1.65f, 0.0f, 0.0f, 0.0f, 1.05f, 0.46f, 0.85f, { 195, 165, 110, 255 }
    },
    [TTCP_DUONG_TUC] = {
        "TTCP_DUONG_TUC_KHINH_THAN", "Dưỡng Tức Khinh Thân", "spell_casting",
        1.85f, 0.0f, 0.0f, 0.0f, 1.15f, 0.20f, 0.40f, { 185, 205, 170, 255 }
    },
};

static float        s_stanceTimeLeft[MAX_AGENTS];
static bool         s_moveInited[TTCP_MOVE_COUNT];
static TtcpDustCast s_dustCasts[TTCP_MAX_ACTIVE_CASTS];
static int          s_nextCastSlot = 0;

static float Ttcp_GroundY(Vector3 p)
{
    return VFX_GroundHeightFromMap(p.x, p.z, NULL) + 0.04f;
}

static Vector3 Ttcp_SideXZ(Vector3 dir)
{
    return (Vector3){ -dir.z, 0.0f, dir.x };
}

static Vector3 Ttcp_CasterPos(const TtcpDustCast *c)
{
    const Agent *a = Entity_GetAgent(c->agentId);
    return (a && a->active) ? a->position : c->origin;
}

/* Light grounded earth/soil puff (foot plant, pivot, takeoff, landing, low sweep). */
static void Ttcp_EmitGroundDust(Vector3 worldPos, Vector3 wakeDir,
                                VFX_ImpactDustPreset preset,
                                float scale, float severity01,
                                float opacityMul, float drag, float speedMul,
                                float buoyancy, bool isWake)
{
    VFX_ImpactDustConfig cfg = VFX_ImpactDust_DefaultConfig();
    VFX_ImpactDust_ApplyPreset(&cfg, preset);
    cfg.variant = VFX_IMPACT_DUST_VARIANT_SHADER_DUST;
    cfg.medium = VFX_IMPACT_DUST_MEDIUM_EARTH;
    cfg.material = VC_MAT_EARTH;
    cfg.direction = wakeDir;
    cfg.scale = scale;
    cfg.severity01 = severity01;
    cfg.opacityMul = opacityMul;
    cfg.lifetimeMul = isWake ? 0.80f : 0.92f;
    cfg.hangDrag = drag;
    cfg.speedMul = speedMul;
    cfg.buoyancy = buoyancy;
    if (isWake) {
        cfg.coreRatio = 0.48f;
        cfg.ringRatio = 0.25f;
        cfg.streakRatio = 0.65f;
        cfg.gritRatio = 0.60f;
    }
    cfg.collideGround = true;
    cfg.useWorldGround = true;
    worldPos.y = Ttcp_GroundY(worldPos);
    VFX_ComposeImpactDustEx(worldPos, &cfg);
}

/* Crisp wuxia flour burst (mid-air punches, palms, kicks, light limb wakes). */
static void Ttcp_EmitFlourDust(Vector3 worldPos, Vector3 dir,
                               VFX_ImpactDustPreset preset,
                               float scale, float severity01,
                               float opacityMul, float streakRatio,
                               float gritRatio, float recoilRatio,
                               float buoyancy, bool isWake)
{
    VFX_ImpactDustConfig cfg = VFX_ImpactDust_DefaultConfig();
    VFX_ImpactDust_ApplyPreset(&cfg, preset);
    cfg.variant = VFX_IMPACT_DUST_VARIANT_SHADER_DUST;
    cfg.medium = VFX_IMPACT_DUST_MEDIUM_FLOUR;
    cfg.material = VC_MAT_EARTH;
    cfg.direction = dir;
    cfg.scale = scale;
    cfg.severity01 = severity01;
    cfg.opacityMul = opacityMul;
    cfg.lifetimeMul = isWake ? 0.76f : 0.92f;
    if (isWake) {
        cfg.coreRatio = 0.48f;
        cfg.ringRatio = 0.25f;
    }
    cfg.streakRatio = streakRatio;
    cfg.gritRatio = gritRatio;
    cfg.recoilRatio = recoilRatio;
    cfg.buoyancy = buoyancy;
    cfg.collideGround = false;
    VFX_ComposeImpactDustEx(worldPos, &cfg);
}

static void Ttcp_QueueDustCast(int agentId, TtcpMove move, Vector3 origin,
                               Vector3 dir, float duration, bool hitLanded,
                               int hitTargetId, Vector3 hitFallbackPos)
{
    int slot = -1;
    for (int i = 0; i < TTCP_MAX_ACTIVE_CASTS; ++i) {
        if (s_dustCasts[i].active && s_dustCasts[i].agentId == agentId &&
            s_dustCasts[i].move == move) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        for (int i = 0; i < TTCP_MAX_ACTIVE_CASTS; ++i) {
            if (!s_dustCasts[i].active) { slot = i; break; }
        }
    }
    if (slot < 0) {
        slot = s_nextCastSlot++ % TTCP_MAX_ACTIVE_CASTS;
    }
    s_dustCasts[slot] = (TtcpDustCast){
        .active = true,
        .agentId = agentId,
        .hitTargetId = hitTargetId,
        .move = move,
        .origin = origin,
        .dir = dir,
        .lastTrailPos = origin,
        .hitFallbackPos = hitFallbackPos,
        .elapsed = 0.0f,
        .duration = fmaxf(duration, 0.35f),
        .phaseMask = 0,
        .wakeCount = 0,
        .sweepIdx = 0,
        .hitLanded = hitLanded,
    };
}

static Vector3 Ttcp_ResolveImpactPos(const TtcpDustCast *c, Vector3 cur)
{
    const TtcpMoveSpec *spec = &kTtcpSpecs[c->move];
    if (c->hitLanded) {
        const Agent *t = (c->hitTargetId >= 0) ? Entity_GetAgent(c->hitTargetId) : NULL;
        Vector3 p = (t && t->active) ? Vector3Lerp(cur, t->position, 0.72f) : c->hitFallbackPos;
        p.y = (c->move == TTCP_LIEN_HOAN_THO)
            ? Ttcp_GroundY(p) + 0.14f
            : ((t && t->active) ? t->position.y + spec->hitHeight : c->hitFallbackPos.y);
        return p;
    }
    float reach = (c->move == TTCP_PHONG_TRAN_BO) ? 1.00f
                : (c->move == TTCP_LIEN_HOAN_THO) ? spec->range * 0.45f
                : spec->range * 0.50f;
    Vector3 apex = Vector3Add(cur, Vector3Scale(c->dir, reach));
    apex.y = (c->move == TTCP_LIEN_HOAN_THO) ? Ttcp_GroundY(apex) + 0.10f : cur.y + spec->hitHeight;
    return apex;
}

static void Ttcp_EmitApexBurst(const TtcpDustCast *c, Vector3 cur)
{
    const TtcpMoveSpec *spec = &kTtcpSpecs[c->move];
    const Vector3 p = Ttcp_ResolveImpactPos(c, cur);
    const bool hit = c->hitLanded;
    if (hit) {
        Audio_PlaySFXAt(SFX_MELEE_HIT, p);
    }
    if (c->move == TTCP_LIEN_HOAN_THO) {
        Ttcp_EmitGroundDust(p, (Vector3){0.0f, 1.0f, 0.0f},
                            VFX_IMPACT_DUST_PRESET_GROUND_SLAM,
                            (hit ? 0.94f : 0.74f) * spec->dustScale,
                            hit ? 0.74f : 0.38f, hit ? 0.90f : 0.70f,
                            5.1f, hit ? 1.06f : 0.85f, -0.14f, !hit);
    } else if (c->move == TTCP_DAY_MAI_CHEO) {
        Ttcp_EmitFlourDust(p, c->dir, VFX_IMPACT_DUST_PRESET_PALM_STRIKE,
                           (hit ? 1.00f : 0.84f) * spec->dustScale,
                           hit ? 0.84f : 0.46f, hit ? 0.96f : 0.78f,
                           hit ? 0.88f : 0.78f, hit ? 0.90f : 0.66f,
                           hit ? 0.28f : 0.22f, 0.14f, !hit);
    } else if (c->move == TTCP_PHONG_TRAN_BO) {
        Ttcp_EmitFlourDust(p, c->dir, VFX_IMPACT_DUST_PRESET_KICK,
                           (hit ? 0.98f : 0.82f) * spec->dustScale,
                           hit ? 0.82f : 0.44f, hit ? 0.94f : 0.76f,
                           hit ? 0.92f : 0.86f, hit ? 0.90f : 0.68f,
                           hit ? 0.24f : 0.20f, 0.06f, !hit);
    } else if (c->move == TTCP_DA_GOC_DAU) {
        Vector3 kickDir = Vector3Normalize((Vector3){ c->dir.x, 0.16f, c->dir.z });
        Ttcp_EmitFlourDust(p, kickDir, VFX_IMPACT_DUST_PRESET_KICK,
                           (hit ? 0.88f : 0.76f) * spec->dustScale,
                           hit ? 0.76f : 0.42f, hit ? 0.90f : 0.76f,
                           hit ? 0.92f : 0.86f, hit ? 0.84f : 0.68f,
                           hit ? 0.18f : 0.14f, 0.04f, !hit);
    } else {
        Ttcp_EmitFlourDust(p, c->dir, VFX_IMPACT_DUST_PRESET_PUNCH,
                           (hit ? 0.80f : 0.68f) * spec->dustScale,
                           hit ? 0.72f : 0.40f, hit ? 0.88f : 0.74f,
                           hit ? 0.84f : 0.74f, hit ? 0.84f : 0.64f,
                           hit ? 0.22f : 0.18f, 0.06f, !hit);
    }
}

static void Ttcp_StepDustCast(TtcpDustCast *c, float dt)
{
    const TtcpMoveSpec *spec = &kTtcpSpecs[c->move];
    const Vector3 cur = Ttcp_CasterPos(c);
    const Vector3 side = Ttcp_SideXZ(c->dir);
    const Vector3 back = Vector3Negate(c->dir);
    c->elapsed += dt;
    const float t = c->elapsed;
    const float apexTime = spec->releasePhase * spec->castSecs;

    switch (c->move) {
    case TTCP_DON_CUI: {
        /* punching: LHand holds back until u=0.35, snaps to +0.76m at u=0.55. */
        if (!(c->phaseMask & 2) && t >= apexTime) {
            c->phaseMask |= 2;
            Ttcp_EmitApexBurst(c, cur);
        }
        break;
    }

    case TTCP_DAY_MAI_CHEO: {
        /* hook_punch: RHand winds back to -0.41m through u=0.40, whips forward at u=0.41..0.52. */
        if (!(c->phaseMask & 1) && t >= 0.44f * spec->castSecs) {
            c->phaseMask |= 1;
            Vector3 midArc = Vector3Add(cur, Vector3Add(Vector3Scale(side, 0.34f),
                                                        Vector3Scale(c->dir, 0.56f)));
            midArc.y = cur.y + 1.02f;
            Ttcp_EmitFlourDust(midArc, c->dir, VFX_IMPACT_DUST_PRESET_PALM_STRIKE,
                               0.60f * spec->dustScale, 0.30f, 0.64f,
                               0.72f, 0.52f, 0.10f, 0.10f, true);
        }
        if (!(c->phaseMask & 4) && t >= apexTime) {
            c->phaseMask |= 4;
            Ttcp_EmitApexBurst(c, cur);
        }
        break;
    }

    case TTCP_DA_GOC_DAU: {
        /* mma_kick: RFoot stays planted through u=0.30, whips up/forward at u=0.38..0.48. */
        if (!(c->phaseMask & 1) && t >= 0.38f * spec->castSecs) {
            c->phaseMask |= 1;
            Vector3 midArc = Vector3Add(cur, Vector3Add(Vector3Scale(side, -0.22f),
                                                        Vector3Scale(c->dir, 0.60f)));
            midArc.y = cur.y + 0.62f;
            Vector3 kickDir = Vector3Normalize((Vector3){ c->dir.x, 0.26f, c->dir.z });
            Ttcp_EmitFlourDust(midArc, kickDir, VFX_IMPACT_DUST_PRESET_KICK,
                               0.58f * spec->dustScale, 0.30f, 0.64f,
                               0.84f, 0.54f, 0.10f, 0.05f, true);
        }
        if (!(c->phaseMask & 4) && t >= apexTime) {
            c->phaseMask |= 4;
            Ttcp_EmitApexBurst(c, cur);
        }
        break;
    }

    case TTCP_PHONG_TRAN_BO: {
        /* flip_kick: dash wake while travelling, apex at u=0.49, feet land at u=0.74. */
        if (t >= 0.06f && t <= 0.44f && c->wakeCount < TTCP_DASH_WAKE_MAX) {
            Vector3 delta = Vector3Subtract(cur, c->lastTrailPos);
            delta.y = 0.0f;
            if (Vector3Length(delta) >= TTCP_DASH_WAKE_STEP_M) {
                float u = (float)c->wakeCount / (float)(TTCP_DASH_WAKE_MAX - 1);
                Vector3 trailDir = Vector3Normalize(Vector3Add(Vector3Scale(back, 0.90f),
                                                               (Vector3){0.0f, 0.24f, 0.0f}));
                VFX_ImpactDustConfig wcfg = VFX_ImpactDust_DefaultConfig();
                VFX_ImpactDust_ApplyPreset(&wcfg, VFX_IMPACT_DUST_PRESET_KICK);
                wcfg.variant = VFX_IMPACT_DUST_VARIANT_SHADER_DUST;
                wcfg.shape = VFX_IMPACT_DUST_SHAPE_BACK_WAKE;
                wcfg.medium = VFX_IMPACT_DUST_MEDIUM_EARTH;
                wcfg.material = VC_MAT_EARTH;
                wcfg.direction = Vector3Negate(trailDir);
                wcfg.scale = Lerp(0.66f, 0.44f, u) * spec->dustScale;
                wcfg.severity01 = Lerp(0.36f, 0.22f, u);
                wcfg.opacityMul = Lerp(0.70f, 0.48f, u);
                wcfg.lifetimeMul = 0.78f;
                wcfg.speedMul = Lerp(1.00f, 0.70f, u);
                wcfg.hangDrag = 5.5f;
                wcfg.coreRatio = 0.45f;
                wcfg.ringRatio = 0.25f;
                wcfg.streakRatio = 0.65f;
                wcfg.gritRatio = 0.55f;
                wcfg.collideGround = true;
                wcfg.useWorldGround = true;
                Vector3 wp = { cur.x, Ttcp_GroundY(cur), cur.z };
                VFX_ComposeImpactDustEx(wp, &wcfg);
                c->lastTrailPos = cur;
                c->wakeCount++;
            }
        }
        if (!(c->phaseMask & 2) && t >= apexTime) {
            c->phaseMask |= 2;
            Ttcp_EmitApexBurst(c, cur);
        }
        if (!(c->phaseMask & 4) && t >= 0.74f * spec->castSecs) {
            c->phaseMask |= 4;
            Ttcp_EmitGroundDust(cur, (Vector3){0.0f, 1.0f, 0.0f},
                                VFX_IMPACT_DUST_PRESET_FOOTSTEP, 0.80f * spec->dustScale,
                                0.42f, 0.70f, 5.3f, 0.90f, -0.06f, true);
        }
        break;
    }

    case TTCP_LIEN_HOAN_THO: {
        /* leg_sweep: crouch wind-up through u=0.35; RFoot sweeps across u=0.37..0.50 (peak u=0.47). */
        static const float sweepPhases[TTCP_SWEEP_ARC_STEPS] = { 0.37f, 0.42f, 0.47f, 0.52f };
        while (c->sweepIdx < TTCP_SWEEP_ARC_STEPS && t >= sweepPhases[c->sweepIdx] * spec->castSecs) {
            float u = (float)c->sweepIdx / (float)(TTCP_SWEEP_ARC_STEPS - 1);
            float baseYaw = atan2f(c->dir.z, c->dir.x);
            float angle = baseYaw + (-2.0f + u * 4.0f);
            Vector3 rad = { cosf(angle), 0.0f, sinf(angle) };
            Vector3 tangent = Vector3Normalize((Vector3){ -sinf(angle), 0.16f, cosf(angle) });
            Vector3 arcPt = Vector3Add(cur, Vector3Scale(rad, 1.24f));
            arcPt.y = Ttcp_GroundY(arcPt) + 0.06f;

            VFX_ImpactDustConfig scfg = VFX_ImpactDust_DefaultConfig();
            VFX_ImpactDust_ApplyPreset(&scfg, VFX_IMPACT_DUST_PRESET_KICK);
            scfg.variant = VFX_IMPACT_DUST_VARIANT_SHADER_DUST;
            scfg.medium = VFX_IMPACT_DUST_MEDIUM_EARTH;
            scfg.material = VC_MAT_EARTH;
            scfg.direction = tangent;
            scfg.coneAngleDeg = 32.0f;
            scfg.scale = Lerp(0.56f, 0.70f, sinf(u * PI)) * spec->dustScale;
            scfg.severity01 = Lerp(0.28f, 0.40f, sinf(u * PI));
            scfg.opacityMul = 0.70f;
            scfg.lifetimeMul = 0.78f;
            scfg.hangDrag = 5.5f;
            scfg.speedMul = 0.85f;
            scfg.buoyancy = 0.05f;
            scfg.recoilRatio = 0.06f;
            scfg.coreRatio = 0.46f;
            scfg.ringRatio = 0.22f;
            scfg.streakRatio = 0.62f;
            scfg.gritRatio = 0.65f;
            scfg.collideGround = true;
            scfg.useWorldGround = true;
            VFX_ComposeImpactDustEx(arcPt, &scfg);
            c->sweepIdx++;
        }
        if (!(c->phaseMask & 1) && t >= apexTime) {
            c->phaseMask |= 1;
            Ttcp_EmitApexBurst(c, cur);
        }
        break;
    }

    case TTCP_THU_TAN_BAI_DAU: {
        /* wide_arm_spell_casting: arms spread widest around u=0.46..0.52. */
        if (!(c->phaseMask & 1) && t >= apexTime) {
            c->phaseMask |= 1;
            for (int s = -1; s <= 1; s += 2) {
                Vector3 arm = Vector3Add(cur, Vector3Scale(side, 0.54f * (float)s));
                arm.y = cur.y + 1.15f;
                Ttcp_EmitFlourDust(arm, Vector3Scale(side, (float)s),
                                   VFX_IMPACT_DUST_PRESET_PUNCH,
                                   0.48f * spec->dustScale, 0.24f, 0.54f,
                                   0.35f, 0.35f, 0.0f, 0.10f, true);
            }
        }
        break;
    }

    case TTCP_DUONG_TUC: {
        /* spell_casting: hand cycles crest at u=0.20 and u=0.50. */
        static const float risePhases[2] = { 0.20f, 0.50f };
        for (int i = 0; i < 2; ++i) {
            int bit = 1 << i;
            if (!(c->phaseMask & bit) && t >= risePhases[i] * spec->castSecs) {
                c->phaseMask |= bit;
                float ang = (float)i * PI + 0.4f;
                Vector3 pt = { cur.x + cosf(ang) * 0.48f, cur.y + 0.28f + 0.22f * (float)i,
                               cur.z + sinf(ang) * 0.48f };
                Ttcp_EmitFlourDust(pt, (Vector3){0.0f, 1.0f, 0.0f},
                                   VFX_IMPACT_DUST_PRESET_PUNCH,
                                   0.54f * spec->dustScale, 0.22f, 0.48f,
                                   0.0f, 0.32f, 0.0f, 0.42f, true);
            }
        }
        break;
    }

    default:
        break;
    }

    if (c->elapsed >= c->duration) {
        c->active = false;
    }
}

bool Ttcp_IsActive(int agentId)
{
    return agentId >= 0 && agentId < MAX_AGENTS && s_stanceTimeLeft[agentId] > 0.0f;
}

void Ttcp_ResetState(void)
{
    memset(s_stanceTimeLeft, 0, sizeof(s_stanceTimeLeft));
    memset(s_dustCasts, 0, sizeof(s_dustCasts));
    s_nextCastSlot = 0;
}

void Ttcp_InitMove(TtcpMove move, int width, int height)
{
    (void)width;
    (void)height;
    if (move < 0 || move >= TTCP_MOVE_COUNT) return;
    s_moveInited[move] = true;
    int idx = Skill_GetIndexByName(kTtcpSpecs[move].skillName);
    if (idx >= 0) {
        /* Raw physical starter kung-fu: always costs 0 mana. */
        RegisterSkillManaCost(idx, 0.0f);
        RegisterSkillCastAnimSeconds(idx, kTtcpSpecs[move].castSecs);
    }
}

void Ttcp_CastMove(TtcpMove move, int agentId, Vector3 startPos, Vector3 targetPos, SkillParams params)
{
    (void)params;
    if (move < 0 || move >= TTCP_MOVE_COUNT) return;
    const TtcpMoveSpec *spec = &kTtcpSpecs[move];
    const Agent *caster = Entity_GetAgent(agentId);
    Vector3 origin = caster ? caster->position : startPos;
    bool replay = SkillManager_IsFreeCast();

    Vector3 dir = Vector3Subtract(targetPos, origin);
    dir.y = 0.0f;
    float len = Vector3Length(dir);
    if (len < 0.001f) {
        float yaw = caster ? caster->facingYaw : 0.0f;
        dir = (Vector3){ sinf(yaw), 0.0f, cosf(yaw) };
    } else {
        dir = Vector3Scale(dir, 1.0f / len);
    }

    /* Use Exact playback so clip normalized time matches elapsed / castSecs 1:1. */
    Skill_RequestAnimExact(agentId, spec->animClip, spec->castSecs);
    if (agentId >= 0 && agentId < MAX_AGENTS) {
        s_stanceTimeLeft[agentId] = fmaxf(s_stanceTimeLeft[agentId], spec->castSecs);
    }
    AddFloatingText((Vector3){ origin.x, origin.y + 1.85f, origin.z },
                    spec->displayName, spec->vfxColor, 15.0f, 0.85f);

    Vector3 groundPt = { origin.x, Ttcp_GroundY(origin), origin.z };
    Vector3 back = Vector3Negate(dir);

    if (move == TTCP_PHONG_TRAN_BO && !replay) {
        Entity_Dash(agentId, dir, 13.5f);
    }

    if (move == TTCP_THU_TAN_BAI_DAU) {
        if (!replay) {
            Entity_ArmDodgeGrace(agentId, 1.25f);
            Entity_Heal(agentId, 8.0f);
        }
        /* Beat 1: horse-stance root stomp. */
        Ttcp_EmitGroundDust(groundPt, (Vector3){0.0f, 1.0f, 0.0f},
                            VFX_IMPACT_DUST_PRESET_GROUND_SLAM, 0.84f * spec->dustScale,
                            0.48f, 0.72f, 5.2f, 0.92f, -0.12f, true);
        Ttcp_QueueDustCast(agentId, move, origin, dir, spec->castSecs, false, -1, groundPt);
        return;
    }

    if (move == TTCP_DUONG_TUC) {
        if (!replay) {
            Entity_Heal(agentId, 14.0f);
            Entity_RestoreMana(agentId, 20.0f);
            Entity_ApplyAoEBuff(origin, 2.5f, 1.28f, 3.5f, caster ? caster->team : TEAM_ALLY);
        }
        /* Beat 1: calm stance settle ring. */
        Ttcp_EmitGroundDust(groundPt, (Vector3){0.0f, 1.0f, 0.0f},
                            VFX_IMPACT_DUST_PRESET_FOOTSTEP, 0.78f * spec->dustScale,
                            0.32f, 0.58f, 5.5f, 0.76f, 0.04f, true);
        Ttcp_QueueDustCast(agentId, move, origin, dir, spec->castSecs, false, -1, groundPt);
        return;
    }

    /* Beat 1 for offensive moves: grounded takeoff / plant dust (only on dash kickoff
     * and ground-rooting moves; punches/kicks keep wind-up clean until apex). */
    if (move == TTCP_PHONG_TRAN_BO) {
        Ttcp_EmitGroundDust(groundPt, Vector3Normalize((Vector3){ back.x, 0.30f, back.z }),
                            VFX_IMPACT_DUST_PRESET_GROUND_SLAM, 0.86f * spec->dustScale,
                            0.50f, 0.78f, 5.1f, 1.04f, -0.10f, true);
    }

    Vector3 hitCenter = Vector3Add(origin, Vector3Scale(dir, spec->range * 0.55f));
    bool landed = false;
    int hitTargetId = -1;
    Vector3 primaryHitPos = hitCenter;
    primaryHitPos.y = origin.y + spec->hitHeight;

    if (!replay) {
        float hitRadius = spec->range * 0.65f;
        int ids[16];
        int count = Entity_GetNearbyTargets(hitCenter, hitRadius, ids, 16);
        float bestDistSq = 1e30f;
        for (int i = 0; i < count; ++i) {
            int tid = ids[i];
            if (tid == agentId) continue;
            const Agent *t = Entity_GetAgent(tid);
            if (!t || !t->active) continue;
            if (caster && t->team == caster->team && !caster->duelFlag) continue;

            Vector3 kb = Vector3Scale(dir, spec->knockback);
            Entity_ApplyDamageFrom(tid, agentId, spec->damage, 1.0f, kb);
            if (!landed || Vector3DistanceSqr(origin, t->position) < bestDistSq) {
                bestDistSq = Vector3DistanceSqr(origin, t->position);
                hitTargetId = tid;
                primaryHitPos = Vector3Lerp(origin, t->position, 0.72f);
                primaryHitPos.y = (move == TTCP_LIEN_HOAN_THO)
                    ? Ttcp_GroundY(t->position) + 0.14f
                    : t->position.y + spec->hitHeight;
            }
            landed = true;
            if (move == TTCP_LIEN_HOAN_THO) {
                Entity_ApplyStun(tid, 0.65f);
            } else if (move == TTCP_DA_GOC_DAU) {
                Entity_ApplyStatus(tid, STATUS_WEAKEN, 0.20f, 2.2f, agentId);
            }
        }
    }

    /* Defer hit SFX + flour impact burst to spec->releasePhase * castSecs so
     * contact dust never pops before the punch/kick reaches full extension. */
    Ttcp_QueueDustCast(agentId, move, origin, dir, spec->castSecs, landed, hitTargetId, primaryHitPos);
}

void Ttcp_UpdateMove(TtcpMove move, float dt, Vector3 enemyPos, float enemyRadius)
{
    (void)enemyPos;
    (void)enemyRadius;
    if (move != TTCP_DON_CUI || dt <= 0.0f) return;
    for (int id = 0; id < MAX_AGENTS; ++id) {
        if (s_stanceTimeLeft[id] > 0.0f) {
            s_stanceTimeLeft[id] = fmaxf(0.0f, s_stanceTimeLeft[id] - dt);
        }
    }
    for (int i = 0; i < TTCP_MAX_ACTIVE_CASTS; ++i) {
        if (s_dustCasts[i].active) {
            Ttcp_StepDustCast(&s_dustCasts[i], dt);
        }
    }
}

void Ttcp_DrawMove(TtcpMove move)
{
    (void)move;
}

void Ttcp_UnloadMove(TtcpMove move)
{
    if (move < 0 || move >= TTCP_MOVE_COUNT) return;
    s_moveInited[move] = false;
    bool anyLeft = false;
    for (int i = 0; i < TTCP_MOVE_COUNT; ++i) {
        if (s_moveInited[i]) { anyLeft = true; break; }
    }
    if (!anyLeft) Ttcp_ResetState();
}
