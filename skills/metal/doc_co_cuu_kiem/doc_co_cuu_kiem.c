#include "skills/metal/doc_co_cuu_kiem/doc_co_cuu_kiem.h"
#include "character/character_model.h"
#include "entities/entities.h"
#include "core/composition/visual_composer.h"
#include "core/time_fx.h"
#include "core/vfx_light.h"
#include "audio/audio_system.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* ============================================================================
 * ĐỘC CÔ CỬU KIẾM — TỔNG QUYẾT THỨC (Metal / Kim, Signature Tier 3)
 *
 * Full multi-layered wuxia sword choreography matching wr8MJJUyttA
 * (00:22.60–00:27.00 Phá Khí / Quy Kiếm + 00:30.00–00:35.20 Tổng Quyết Thức):
 *
 *   Beat 0 (0.00–0.28s, Khởi Thế & Tụ Khí):
 *     - Velvety dark royal-cobalt ink mist bed (VFX_INK_COBALT_MIST — zero white spiral)
 *     - Translucent azure qi-gathering orb around caster (00:22.667)
 *     - Giant luminous vertical spirit sword beam + twin curved energy wings (00:23.000)
 *
 *   Beat 1 (0.28–1.26s, Thất Ảnh Bố Trận — 7-Clone Star-Chord Flash-Dash):
 *     - Caster flash-steps across 7 perimeter points in heptagram order {0,3,6,2,5,1,4}
 *     - Each landing freezes a uniquely sword-posed spectral phantom (VFX_FrostEcho
 *       SPECTRAL_SWORD, ZERO T-pose, ZERO black shadow) with its glowing Jian blade
 *       anchored directly to the posed RightHand bone
 *     - Blazing single-core white-azure chord beam across center (VFX_SLASH_PRESET_AZURE_QI)
 *     - Sweeping tangential perimeter crescent slash + clash glint + sparkling qi motes
 *     - 3 sweeping wispy ground-level radial blue speed-line fans (VFX_SwordFanArc)
 *
 *   Beat 2 (1.42s, Vạn Kiếm Bạo Phát — Multi-Layer Climax, 1.42–2.05s):
 *     - Caster blinks back to center crouch & slams sword hilt (ual2_sword_ground_pound)
 *     - Ring of 7 translucent glowing azure qi-orbs at the clone perimeter (00:24.000)
 *     - Central turbulent white-ice wind-mist burst + radial needle shock-spikes + flare
 *       (zero flat giant billboard discs!)
 *     - 6 huge sweeping azure-white crescent slash arcs wrapping the arena (00:34.25–00:34.50)
 *     - 22 glowing tumbling blue calligraphy talisman sword-slips (00:34.50–00:34.88)
 *     - Expanding velvety dark-cobalt ink mist + sparkling azure qi-mote swarm
 *
 *   Beat 3 (1.68–3.05s, Phi Kiếm Quy Hoàn — Spinning Qi-Swords Return, 00:24.33–00:26.67):
 *     - 9 translucent pure-qi Jian swords (VFX_QiSwordOrbit) orbit continuously in
 *       inward-contracting spirals (2.25 revolutions, "quay vòng vòng") trailing curved
 *       luminous cyan-white comet ribbons + crackling VFX_LightningTrail arcs
 *     - All 9 swords converge into caster at 2.86s with a luminous azure absorption dome
 *       & clash flash, then settle cleanly to stance by 3.25s.
 *
 * Deliberate identity break from raw grey Metal: electric cobalt-azure &
 * ice-white sword-qi ink palette matching Độc Cô Cửu Kiếm in wr8MJJUyttA.
 * ============================================================================ */

#define DCCK_MAX_ACTIVE       4
#define DCCK_CLONE_COUNT      7
#define DCCK_MAX_HIT_TRACK    16

#define DCCK_TQT_DURATION     3.25f
#define DCCK_TQT_PILLAR_TIME  0.06f
#define DCCK_TQT_WINDUP       0.28f
#define DCCK_TQT_HOP_STEP     0.14f
#define DCCK_TQT_RETURN_TIME  1.28f
#define DCCK_TQT_BURST_TIME   1.42f
#define DCCK_TQT_ORBIT_TIME   1.66f
#define DCCK_TQT_CLONE_RING   3.85f
#define DCCK_TQT_AOE_RADIUS   4.50f

/* VO_HOC_BALANCE.md budget (Mana 26, CD 9.0, castSecs 0.38 -> B = 55.65 UL,
 * V = 0.5*(32.24 + 77.38) = 54.81 UL, deviation -1.5%): */
#define DCCK_TQT_CHORD_DMG    1.2f
#define DCCK_TQT_BURST_DMG    13.6f
#define DCCK_TQT_BLEED_TOTAL  6.0f
#define DCCK_TQT_VULN_SECS    2.5f
#define DCCK_TQT_KB_SPEED     2.4f

static const int kDcckStarOrder[DCCK_CLONE_COUNT] = { 0, 3, 6, 2, 5, 1, 4 };

typedef struct {
    const char *clipName;
    float       clipDur;
    float       apexTime;
    float       bladeYawOff;
    float       bladePitchDeg;
    float       bladeLen;
} DcckClonePoseSpec;

static const DcckClonePoseSpec kDcckClonePoses[DCCK_CLONE_COUNT] = {
    { "ual2_sword_dash",      0.70f, 0.34f,  0.10f,   5.0f, 1.95f },
    { "ual2_sword_light_a",   0.38f, 0.19f, -0.32f,  12.0f, 1.85f },
    { "ual2_sword_heavy_b",   0.48f, 0.24f,  0.04f,  -4.0f, 2.05f },
    { "ual2_sword_aerial_a",  0.40f, 0.20f,  0.38f,  32.0f, 1.80f },
    { "ual2_sword_regular_a", 0.46f, 0.22f, -0.24f,   8.0f, 1.90f },
    { "ual2_sword_aerial_b",  0.44f, 0.21f,  0.20f, -14.0f, 1.85f },
    { "ual2_sword_block",     0.65f, 0.26f, -0.14f,  16.0f, 1.90f }
};

typedef struct {
    bool     active;
    DcckMove move;
    int      ownerId;
    float    elapsed;
    float    duration;
    Vector3  center;
    Vector3  forward;
    float    yaw;
    Vector3  curPos;
    float    curYaw;
    int      hopCount;
    bool     pillarDone;
    bool     returnedCenter;
    bool     burstDone;
    bool     orbitDone;
    int      echoHandles[DCCK_CLONE_COUNT];
    int      inkHandle;
    int      pillarHandle;
    int      orbitHandle;
    int      burstHitIds[DCCK_MAX_HIT_TRACK];
    int      burstHitCount;
} DcckCastInst;

static DcckCastInst s_casts[DCCK_MAX_ACTIVE];

static float Dcck_GroundY(float x, float z)
{
    float g = VFX_GroundHeightFromMap(x, z, NULL);
    return (isfinite(g) && g >= -1000.0f) ? g : 0.0f;
}

static Vector3 Dcck_FlatDir(Vector3 from, Vector3 to)
{
    Vector3 d = { to.x - from.x, 0.0f, to.z - from.z };
    float l2 = d.x * d.x + d.z * d.z;
    if (l2 < 1e-6f) return (Vector3){ 0.0f, 0.0f, 1.0f };
    float inv = 1.0f / sqrtf(l2);
    return (Vector3){ d.x * inv, 0.0f, d.z * inv };
}

static Vector3 Dcck_AnchorPos(const DcckCastInst *c, int starIndex)
{
    float baseYaw = atan2f(c->forward.x, c->forward.z);
    float ang = baseYaw + (2.0f * PI) * ((float)starIndex / (float)DCCK_CLONE_COUNT);
    float wx = c->center.x + sinf(ang) * DCCK_TQT_CLONE_RING;
    float wz = c->center.z + cosf(ang) * DCCK_TQT_CLONE_RING;
    return (Vector3){ wx, Dcck_GroundY(wx, wz), wz };
}

static bool Dcck_WasHit(const int *ids, int count, int targetId)
{
    for (int i = 0; i < count; ++i) {
        if (ids[i] == targetId) return true;
    }
    return false;
}

static void Dcck_MarkHit(int *ids, int *count, int targetId)
{
    if (*count < DCCK_MAX_HIT_TRACK) ids[(*count)++] = targetId;
}

static void Dcck_Cleanup(DcckCastInst *c)
{
    if (!c) return;
    for (int i = 0; i < DCCK_CLONE_COUNT; ++i) {
        if (c->echoHandles[i] > 0) {
            VFX_FrostEcho_Kill(c->echoHandles[i]);
            c->echoHandles[i] = 0;
        }
    }
    if (c->inkHandle > 0) {
        VFX_InkSpread_Kill(c->inkHandle);
        c->inkHandle = 0;
    }
    if (c->pillarHandle > 0) {
        VFX_IceSwordArray_Kill(c->pillarHandle);
        c->pillarHandle = 0;
    }
    if (c->orbitHandle > 0) {
        VFX_QiSwordOrbit_Kill(c->orbitHandle);
        c->orbitHandle = 0;
    }
    Skill_ClearAgentPoseOverride(c->ownerId);
}

static void Dcck_SetPose(int agentId, Vector3 pos, float yaw)
{
    SkillAgentPoseOverride pose = { 0 };
    pose.active = true;
    pose.overridePos = false;
    pose.position = pos;
    pose.yawRadians = yaw;
    pose.pivotY = 0.90f;
    Skill_SetAgentPoseOverride(agentId, &pose);
}

static void Dcck_SpawnVerticalSwordPillar(DcckCastInst *c)
{
    /* Giant sculpted 3D upright luminous cyan Jian + twin curved energy wings (00:23.000) */
    VFX_IceSwordArrayConfig sw = VFX_IceSwordArray_DefaultConfig();
    sw.mode = VFX_ICE_SWORD_SOLO_PLANT;
    sw.swordCount = 1;
    sw.swordScale = 1.65f;
    sw.emergeDuration = 0.08f;
    sw.holdEmbedSecs = 0.55f;
    sw.noGroundInk = true;
    sw.bladeColor = (Color){ 32, 138, 255, 240 }; // lint: allow-color
    sw.rimColor = (Color){ 232, 252, 255, 255 }; // lint: allow-color
    c->pillarHandle = VFX_IceSwordArray_Spawn(c->center, c->center, &sw);

    /* Twin vertical crescent energy wings flanking the central spirit blade */
    Vector3 right = { -c->forward.z, 0.0f, c->forward.x };
    for (int side = -1; side <= 1; side += 2) {
        VFX_SlashConfig wing = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AZURE_QI);
        wing.shape = VFX_SLASH_SHAPE_ARC;
        wing.origin = (Vector3){ c->center.x, c->center.y + 2.35f, c->center.z };
        wing.dir = Vector3Scale(right, (float)side);
        wing.planeNormal = c->forward;
        wing.radius = 1.55f;
        wing.width = 0.48f;
        wing.arcDeg = 142.0f * (float)side;
        wing.tiltDeg = 0.0f;
        wing.twist = 0.08f;
        wing.glow = 2.10f;
        wing.duration = 0.42f;
        VFX_Slash_Spawn(&wing);
    }

    VFX_OpticalFlareConfig fl = VFX_OpticalFlare_DefaultConfig();
    fl.variant = VFX_OPTICAL_FLARE_FLASH_CLASH;
    fl.starRadius = 1.05f;
    fl.intensity = 1.15f;
    VFX_OpticalFlare_Spawn((Vector3){ c->center.x, c->center.y + 1.10f, c->center.z }, &fl, 0.24f);
}

static void Dcck_SpawnPhantomHop(DcckCastInst *c, int hopIdx)
{
    const DcckClonePoseSpec *ps = &kDcckClonePoses[hopIdx % DCCK_CLONE_COUNT];
    int curStar = kDcckStarOrder[hopIdx];
    Vector3 anchor = Dcck_AnchorPos(c, curStar);
    Vector3 prevPos = (hopIdx == 0) ? c->center : Dcck_AnchorPos(c, kDcckStarOrder[hopIdx - 1]);
    Vector3 chordDir = Dcck_FlatDir(prevPos, anchor);
    Vector3 toCenter = Dcck_FlatDir(anchor, c->center);
    Vector3 tangent = { -toCenter.z, 0.0f, toCenter.x };
    float chestY = 0.96f;

    /* Keep caster anchored cleanly at center (no teleporting/camera jerk!);
     * rotate yaw smoothly toward the active phantom strike while executing sword form. */
    c->curPos = c->center;
    c->curYaw = atan2f(-toCenter.x, -toCenter.z);
    Dcck_SetPose(c->ownerId, c->center, c->curYaw);
    if (hopIdx == 0) {
        Skill_RequestAnim(c->ownerId, "ual2_sword_regular_a", 0.48f);
    } else if (hopIdx == 3) {
        Skill_RequestAnim(c->ownerId, "ual2_sword_light_a", 0.44f);
    } else if (hopIdx == 6) {
        Skill_RequestAnim(c->ownerId, "ual2_sword_block", 0.42f);
    }

    /* 1. Blazing single-core ice-white/electric-blue chord beam across center */
    VFX_SlashConfig lineCfg = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AZURE_QI);
    lineCfg.shape = VFX_SLASH_SHAPE_SEVER_LINE;
    lineCfg.origin = (Vector3){ prevPos.x, prevPos.y + chestY, prevPos.z };
    lineCfg.endPos = (Vector3){ anchor.x, anchor.y + chestY, anchor.z };
    lineCfg.dir = chordDir;
    lineCfg.width = 0.54f;
    lineCfg.glow = 2.25f;
    lineCfg.airEdge = 0.36f;
    lineCfg.duration = 0.62f;
    lineCfg.scale = 1.0f;
    VFX_Slash_Spawn(&lineCfg);

    /* 2. Electric cyan optical clash spark at arrival */
    VFX_OpticalFlareConfig fl = VFX_OpticalFlare_DefaultConfig();
    fl.variant = VFX_OPTICAL_FLARE_FLASH_CLASH;
    fl.starRadius = 0.78f;
    fl.intensity = 1.00f;
    fl.bloomBoost = 1.25f;
    VFX_OpticalFlare_Spawn((Vector3){ anchor.x, anchor.y + chestY, anchor.z }, &fl, 0.18f);

    /* 3. Wide graceful crescent slash curving tangentially along the arena ring */
    float sign = (hopIdx & 1) ? 1.0f : -1.0f;
    Vector3 arcCenter = Vector3Add(c->center, Vector3Scale(toCenter, -0.45f));
    VFX_SlashConfig arcCfg = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AZURE_QI);
    arcCfg.shape = VFX_SLASH_SHAPE_ARC;
    arcCfg.origin = (Vector3){ arcCenter.x, anchor.y + 0.74f, arcCenter.z };
    arcCfg.dir = Vector3Scale(toCenter, -1.0f);
    arcCfg.planeNormal = Vector3Normalize((Vector3){ tangent.x * 0.15f * sign, 1.0f, tangent.z * 0.15f * sign });
    arcCfg.radius = DCCK_TQT_CLONE_RING * 0.96f;
    arcCfg.width = 0.72f;
    arcCfg.arcDeg = 142.0f * sign;
    arcCfg.tiltDeg = 10.0f * sign;
    arcCfg.twist = 0.16f;
    arcCfg.glow = 2.10f;
    arcCfg.duration = 0.48f;
    arcCfg.scale = 1.0f;
    VFX_Slash_Spawn(&arcCfg);

    /* 4. Delicate wispy ground-level radial blue ink speed-line fan on 3 key angles */
    if (hopIdx == 1 || hopIdx == 3 || hopIdx == 5) {
        VFX_SwordFanConfig fan = VFX_SwordFan_DefaultConfig(VFX_SWORD_FAN_AZURE_INK);
        fan.innerRadius = 0.30f;
        fan.outerRadius = 4.35f;
        fan.arcDeg = 124.0f;
        fan.cupHeight = 0.05f;
        fan.ribCount = 32;
        fan.duration = 1.65f;
        fan.intensity = 1.05f;
        fan.inkDensity = 0.68f;
        fan.reverseSweep = (hopIdx == 3);
        fan.seed = (float)(hopIdx + 1) * 1.73f;
        Vector3 fanFwd = Vector3Normalize(Vector3Add(Vector3Scale(toCenter, 0.52f),
                                                     Vector3Scale(tangent, 0.85f * sign)));
        VFX_SwordFan_SpawnEx((Vector3){ anchor.x, anchor.y + 0.08f, anchor.z },
                             fanFwd, (Vector3){ 0.0f, 1.0f, 0.0f }, &fan);
    }

    /* 6. Combat-posed spectral azure sword-phantom clone with hand-anchored Jian */
    if (CharacterModel_IsLoaded()) {
        VFX_FrostEchoConfig fe = VFX_FrostEcho_DefaultConfig();
        fe.model = CharacterModel_GetModel();
        if (CharacterModel_IsGpuSkinningEnabled()) {
            CharacterModel_EnsureGpuSkinAttribs(&fe.model);
        }
        CharacterAnimState cloneAnim = { 0 };
        CharacterModel_ResetState(&cloneAnim);
        if (CharacterModel_TriggerByName(&cloneAnim, ps->clipName, ps->clipDur)) {
            CharacterModel_Update(&cloneAnim, ps->apexTime, false);
            CharacterModel_PoseBoneMatrices(fe.model, &cloneAnim);
            Matrix hm;
            if (CharacterModel_GetBoneTransform("RightHand", &cloneAnim, &hm) ||
                CharacterModel_GetBoneTransform("mixamorig:RightHand", &cloneAnim, &hm)) {
                fe.hasBladeHandPos = true;
                fe.bladeHandLocal = (Vector3){ hm.m12, hm.m13, hm.m14 };
            }
        }
        fe.style = VFX_FROST_ECHO_STYLE_SPECTRAL_SWORD;
        fe.skipGroundInk = true;
        fe.shatterOnEnd = false;
        fe.showSpectralBlade = true;
        fe.bladeYawOffRad = ps->bladeYawOff;
        fe.bladePitchDeg = ps->bladePitchDeg;
        fe.bladeLength = ps->bladeLen;
        fe.scale = 1.0f;
        fe.height = 1.78f;
        fe.radius = 0.42f;
        /* Keep all 7 phantoms alive cleanly through the climax burst & sword return */
        fe.holdSecs = 2.10f - 0.13f * (float)hopIdx;
        if (fe.holdSecs < 0.95f) fe.holdSecs = 0.95f;
        /* Luminous electric cyan-cobalt phantom silhouette (wr8MJJUyttA 00:33.6) */
        fe.bodyColor = (Color){ 18, 92, 210, 240 }; // lint: allow-color
        fe.rimColor = (Color){ 210, 248, 255, 255 }; // lint: allow-color
        c->echoHandles[hopIdx] = VFX_FrostEcho_Spawn(anchor, toCenter, &fe);
    }

    /* Chord graze hit across inner circle */
    int ids[16];
    int n = Entity_GetNearbyTargets(c->center, DCCK_TQT_AOE_RADIUS, ids, 16);
    for (int i = 0; i < n; ++i) {
        int tid = ids[i];
        if (tid == c->ownerId || !Entity_CanDamageTarget(c->ownerId, tid)) continue;
        const Agent *tgt = Entity_GetAgent(tid);
        if (!tgt || !tgt->active || tgt->health <= 0.0f) continue;
        Entity_ApplyDamageFrom(tid, c->ownerId, DCCK_TQT_CHORD_DMG, 1.0f, Vector3Scale(chordDir, 0.30f));
    }

    Audio_PlaySFXAt(SFX_MARTIAL_SWING, (Vector3){ anchor.x, anchor.y + chestY, anchor.z });
}

static void Dcck_TriggerConvergenceBurst(DcckCastInst *c)
{
    Vector3 ground = { c->center.x, c->center.y + 0.06f, c->center.z };
    Vector3 chest = { c->center.x, c->center.y + 0.95f, c->center.z };

    Skill_RequestAnim(c->ownerId, "ual2_sword_ground_pound", 0.62f);

    /* 1. Expanding velvety dark royal-cobalt ink smoke bed (ZERO white snail spiral!) */
    VFX_InkSpreadConfig ink = VFX_InkSpread_DefaultConfig();
    ink.variant = VFX_INK_COBALT_MIST;
    ink.radius = DCCK_TQT_AOE_RADIUS * 1.32f;
    ink.inward = false;
    ink.density = 1.15f;
    ink.emission = 0.65f;
    ink.qiSwirl = 0.0f;
    VFX_InkSpread_SpawnEx(ground, &ink, 1.65f);

    /* 2. Ring of 7 translucent glowing azure qi-orbs around perimeter (wr8MJJUyttA 00:24.000) */
    for (int k = 0; k < DCCK_CLONE_COUNT; ++k) {
        Vector3 ap = Dcck_AnchorPos(c, k);
        VFX_ShockwaveDesc orb = VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_FROST);
        orb.shape = VFX_SHOCKWAVE_SHAPE_SPHERE;
        orb.polarDeg = 180.0f;
        orb.intensity = 1.45f;
        orb.bloomBoost = 1.40f;
        VFX_SpawnShockwaveEx((Vector3){ ap.x, ap.y + 1.08f, ap.z },
                             (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_ICE,
                             1.18f, 0.72f, &orb);
    }

    /* 3. Central turbulent white-ice wind-mist burst + radial needle shock-spikes + core flash
     *    (replaces flat giant billboard circles with true turbulent shader volume!) */
    VFX_ShockwaveDesc centerMist = VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_EIGHT_WINDS);
    centerMist.shape = VFX_SHOCKWAVE_SHAPE_SPHERE;
    centerMist.polarDeg = 90.0f;
    centerMist.intensity = 1.20f;
    centerMist.bloomBoost = 1.20f;
    VFX_SpawnShockwaveEx(ground, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_QI,
                         2.65f, 0.56f, &centerMist);

    VFX_NeedleBurst_Spawn(chest, (Vector3){ 0.0f, 1.0f, 0.0f },
                          DCCK_TQT_AOE_RADIUS * 0.96f, 0.42f, VFX_NEEDLE_FROST_CRYSTAL);

    VFX_OpticalFlareConfig fl = VFX_OpticalFlare_DefaultConfig();
    fl.variant = VFX_OPTICAL_FLARE_FLASH_ORIGINAL;
    fl.starRadius = 1.25f;
    fl.intensity = 1.25f;
    fl.bloomBoost = 1.35f;
    VFX_OpticalFlare_Spawn(chest, &fl, 0.30f);

    /* 4. Six huge sweeping azure-white crescent slash arcs wrapping the perimeter
     *    (wr8MJJUyttA 00:34.250–00:34.500) */
    for (int i = 0; i < 6; ++i) {
        float ang = c->yaw + (2.0f * PI / 6.0f) * (float)i + 0.18f;
        float sgn = (i & 1) ? 1.0f : -1.0f;
        Vector3 radial = { sinf(ang), 0.0f, cosf(ang) };
        Vector3 tang = { -radial.z, 0.0f, radial.x };
        VFX_SlashConfig sc = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AZURE_QI);
        sc.shape = VFX_SLASH_SHAPE_ARC;
        sc.origin = Vector3Add(c->center, (Vector3){ radial.x * 1.10f, 0.48f + 0.14f * (float)(i % 3), radial.z * 1.10f });
        sc.dir = radial;
        sc.planeNormal = Vector3Normalize((Vector3){ tang.x * 0.22f * sgn, 1.0f, tang.z * 0.22f * sgn });
        sc.radius = 2.85f + 0.35f * (float)(i % 2);
        sc.width = 0.80f;
        sc.arcDeg = 148.0f * sgn;
        sc.tiltDeg = 13.0f * sgn;
        sc.twist = 0.20f;
        sc.glow = 2.15f;
        sc.duration = 0.68f;
        sc.scale = 1.0f;
        VFX_Slash_Spawn(&sc);
    }

    /* 5. 22 glowing tumbling blue calligraphy talisman sword-slips (00:34.50–00:34.88) */
    VFX_Talisman_SpawnBurst(c->center, 22, VFX_TALISMAN_PALETTE_THUNDER, 7.4f, 1.35f);

    VFXLight_Spawn(chest, ELEMENT_COLOR_METAL, 6.5f, 0.45f, VFX_PRIORITY_HIGH_ULTIMATE);
    Audio_PlaySFXAt(SFX_CLASH, chest);
    Audio_PlaySFXAt(SFX_EXPLOSION, chest);

    /* Final convergence AoE hit */
    int ids[16];
    int n = Entity_GetNearbyTargets(c->center, DCCK_TQT_AOE_RADIUS, ids, 16);
    int hitAny = 0;
    for (int i = 0; i < n; ++i) {
        int tid = ids[i];
        if (tid == c->ownerId || Dcck_WasHit(c->burstHitIds, c->burstHitCount, tid)) continue;
        if (!Entity_CanDamageTarget(c->ownerId, tid)) continue;
        const Agent *tgt = Entity_GetAgent(tid);
        if (!tgt || !tgt->active || tgt->health <= 0.0f) continue;

        Dcck_MarkHit(c->burstHitIds, &c->burstHitCount, tid);
        Vector3 outDir = Dcck_FlatDir(c->center, tgt->position);
        Entity_ApplyDamageFrom(tid, c->ownerId, DCCK_TQT_BURST_DMG, 1.0f,
                               Vector3Scale(outDir, DCCK_TQT_KB_SPEED));
        Entity_ApplyStatus(tid, STATUS_BLEED, DCCK_TQT_BLEED_TOTAL / 3.0f, 3.0f, c->ownerId);
        Entity_ApplyStatus(tid, STATUS_VULNERABLE, 0.25f, DCCK_TQT_VULN_SECS, c->ownerId);
        hitAny++;
    }
    if (hitAny > 0) TimeFX_Hitstop(0.055f, 0.08f);
}

static void Dcck_TriggerReturningQiSwords(DcckCastInst *c)
{
    /* Beat 3 (wr8MJJUyttA 00:24.33–00:26.67): 9 translucent pure-qi Jian swords orbit
     * continuously inward ("quay vòng vòng") with comet ribbons & crackling cyan trails,
     * converging back into caster at ~2.92s with a luminous absorption halo! */
    VFX_QiSwordOrbitConfig qso = VFX_QiSwordOrbit_DefaultConfig(VFX_QI_SWORD_ORBIT_DOC_CO);
    qso.swordCount = 9;
    qso.startRadius = DCCK_TQT_AOE_RADIUS * 1.12f;
    qso.endRadius = 0.20f;
    qso.revolutions = 2.25f;
    qso.swordLength = 1.48f;
    qso.baseHeight = 0.96f;
    qso.duration = 1.48f;
    qso.intensity = 1.35f;
    qso.bloomBoost = 1.35f;
    qso.lightningTails = true;
    qso.clockwise = false;
    c->orbitHandle = VFX_QiSwordOrbit_SpawnEx(c->center, &qso);

    /* Subtle ground ripple ring synced with the spinning swords */
    VFX_GroundPulseConfig gp = VFX_GroundPulse_DefaultConfig(VFX_GROUND_PULSE_WATER);
    gp.material = VC_MAT_WATER;
    gp.radius = DCCK_TQT_AOE_RADIUS * 1.08f;
    gp.duration = 1.25f;
    gp.intensity = 0.62f;
    gp.bloomBoost = 0.85f;
    gp.hideDetails = true;
    VFX_SpawnGroundPulseEx(c->center, &gp);

    Audio_PlaySFXAt(SFX_CAST_METAL, c->center);
}

void Dcck_Init(DcckMove move)
{
    (void)move;
}

void Dcck_Unload(DcckMove move)
{
    for (int i = 0; i < DCCK_MAX_ACTIVE; ++i) {
        if (s_casts[i].active && s_casts[i].move == move) {
            Dcck_Cleanup(&s_casts[i]);
            s_casts[i].active = false;
        }
    }
}

void Dcck_Cast(DcckMove move, int agentId, Vector3 start, Vector3 target)
{
    if (move != DCCK_TONG_QUYET_THUC) return;
    int slot = -1;
    for (int i = 0; i < DCCK_MAX_ACTIVE; ++i) {
        if (!s_casts[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        Dcck_Cleanup(&s_casts[0]);
    }

    const Agent *caster = Entity_GetAgent(agentId);
    Vector3 origin = caster ? caster->position : start;
    origin.y = Dcck_GroundY(origin.x, origin.z);
    Vector3 fwd = Dcck_FlatDir(origin, target);

    DcckCastInst *c = &s_casts[slot];
    memset(c, 0, sizeof(*c));
    c->active = true;
    c->move = move;
    c->ownerId = agentId;
    c->duration = DCCK_TQT_DURATION;
    c->center = origin;
    c->forward = fwd;
    c->yaw = atan2f(fwd.x, fwd.z);
    c->curPos = origin;
    c->curYaw = c->yaw;

    /* Beat 0: Sword crouch + velvety cobalt ink bed + azure qi-gathering orb (00:22.667) */
    Skill_RequestAnim(agentId, "ual1_sword_enter", 0.58f);
    Dcck_SetPose(agentId, c->curPos, c->curYaw);

    VFX_InkSpreadConfig ink = VFX_InkSpread_DefaultConfig();
    ink.variant = VFX_INK_COBALT_MIST;
    ink.radius = DCCK_TQT_CLONE_RING * 1.24f;
    ink.inward = true;
    ink.density = 1.05f;
    ink.emission = 0.55f;
    ink.qiSwirl = 0.0f;
    c->inkHandle = VFX_InkSpread_SpawnEx((Vector3){ c->center.x, c->center.y + 0.05f, c->center.z },
                                         &ink, 1.55f);

    VFX_ShockwaveDesc gatherOrb = VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_FROST);
    gatherOrb.shape = VFX_SHOCKWAVE_SHAPE_SPHERE;
    gatherOrb.polarDeg = 120.0f;
    gatherOrb.inward = true;
    gatherOrb.intensity = 1.10f;
    VFX_SpawnShockwaveEx((Vector3){ c->center.x, c->center.y + 0.85f, c->center.z },
                         (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_ICE,
                         1.55f, 0.34f, &gatherOrb);

    VFXLight_Spawn((Vector3){ c->center.x, c->center.y + 0.85f, c->center.z },
                   ELEMENT_COLOR_METAL, 4.2f, 0.45f, VFX_PRIORITY_HIGH_ULTIMATE);
    Audio_PlaySFXAt(SFX_CAST_METAL, c->center);
}

void Dcck_Update(DcckMove move, float dt)
{
    if (!isfinite(dt) || dt <= 0.0f) return;
    for (int i = 0; i < DCCK_MAX_ACTIVE; ++i) {
        DcckCastInst *c = &s_casts[i];
        if (!c->active || c->move != move) continue;

        c->elapsed += dt;

        if (!c->pillarDone && c->elapsed >= DCCK_TQT_PILLAR_TIME) {
            c->pillarDone = true;
            Dcck_SpawnVerticalSwordPillar(c);
        }
        if (c->pillarHandle > 0 && c->elapsed >= 0.48f) {
            VFX_IceSwordArray_Kill(c->pillarHandle);
            c->pillarHandle = 0;
        }

        /* Beat 1: Flash-step through 7 perimeter points in heptagram star order */
        while (c->hopCount < DCCK_CLONE_COUNT &&
               c->elapsed >= DCCK_TQT_WINDUP + (float)c->hopCount * DCCK_TQT_HOP_STEP) {
            Dcck_SpawnPhantomHop(c, c->hopCount);
            c->hopCount++;
        }

        /* Hold center sword stance right before climax */
        if (!c->returnedCenter && c->elapsed >= DCCK_TQT_RETURN_TIME) {
            c->returnedCenter = true;
            c->curPos = c->center;
            c->curYaw = c->yaw;
            Skill_RequestAnim(c->ownerId, "ual1_sword_enter", 0.32f);
        }

        Dcck_SetPose(c->ownerId, c->center, c->curYaw);

        /* Beat 2: Multi-layer convergence burst */
        if (!c->burstDone && c->elapsed >= DCCK_TQT_BURST_TIME) {
            c->burstDone = true;
            Dcck_TriggerConvergenceBurst(c);
        }

        /* Beat 3: 9 pure-qi swords spiral continuously inward ("quay vòng vòng") */
        if (!c->orbitDone && c->elapsed >= DCCK_TQT_ORBIT_TIME) {
            c->orbitDone = true;
            Dcck_TriggerReturningQiSwords(c);
        }

        if (c->elapsed >= c->duration) {
            Dcck_Cleanup(c);
            c->active = false;
        }
    }
}

void Dcck_Draw(DcckMove move)
{
    (void)move;
}
