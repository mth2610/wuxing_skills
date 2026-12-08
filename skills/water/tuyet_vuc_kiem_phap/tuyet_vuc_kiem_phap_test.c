#include "skills/water/tuyet_vuc_kiem_phap/tuyet_vuc_kiem_phap.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "combat/combat.h"
#include "entities/entities.h"
#include "maps/map_manager.h"
#include "sandbox/auto_test.h"
#include "raymath.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

static const char *const kTvkpNames[TVKP_MOVE_COUNT] = {
    "TVKP_SO_TUYET_DIEM_KIEM",
    "TVKP_HAN_MANG_TIET_ANH",
    "TVKP_TAP_TUYET_LUOC_ANH",
    "TVKP_BANG_LUAN_TOA_DIA",
    "TVKP_THIEN_SUONG_TOAI_VUC",
    "TVKP_TUYET_KINH_HOAN_KIEM",
    "TVKP_TUYET_VUC_TINH_TAM",
};

static Vector3 TvkpTest_OnGround(float x, float z)
{
    return (Vector3){ x, MapManager_GetGroundHeightAt(x, z), z };
}

static bool TvkpTest_Cast(TvkpMove move, int owner, Vector3 target)
{
    const Agent *caster = Entity_GetAgent(owner);
    if (!caster) return false;
    int skill = Skill_GetIndexByName(kTvkpNames[move]);
    SkillParams params = { .level = 1, .quantity = 1, .sizeScale = 1.0f };
    Entity_SetLastCast(owner, skill, 1.0f);
    return CastSkill(skill, owner, caster->position, target, params);
}

static float TvkpTest_HP(int id)
{
    const Agent *a = Entity_GetAgent(id);
    return a ? a->health : 0.0f;
}

static AutoTestResult TestTuyetVucCombat(int frame, char *reason, int reasonSize)
{
    if (frame != 0) return AUTOTEST_PASS;

    const Vector3 start = TvkpTest_OnGround(6.0f, 14.0f);
    const Vector3 close = TvkpTest_OnGround(7.8f, 14.0f);
    const Vector3 mid   = TvkpTest_OnGround(10.5f, 14.0f);
    int owner  = Entity_SpawnAgent(start, 500.0f, ELEM_WATER, TEAM_ALLY,  ARCH_HERO);
    int victim = Entity_SpawnAgent(close, 500.0f, ELEM_FIRE,  TEAM_ENEMY, ARCH_HERO);
    const char *failed = NULL;

#define CHECK(cond, msg) do { if (!(cond)) { failed = (msg); goto cleanup; } } while (0)
    CHECK(owner >= 0 && victim >= 0, "TVKP agent spawn failed");
    Entity_Cleanse(victim);
    if (Entity_GetAgent(victim)->markImmune[ELEM_WATER] > 0.0f) {
        Entity_Update(3.1f);
        Entity_Heal(victim, 500.0f);
    }

    for (int i = 0; i < TVKP_MOVE_COUNT; i++) {
        int sid = Skill_GetIndexByName(kTvkpNames[i]);
        const VoHocSkillDef *def = VoHoc_FindByName(kTvkpNames[i]);
        CHECK(sid >= 0 && def &&
              fabsf(Skill_GetManaCost(sid) - def->mana) < 0.001f &&
              fabsf(Skill_GetCooldown(sid) - def->cooldown) < 0.001f,
              "TVKP registry/codex cost mismatch");
        Entity_SetEquippedSkill(owner, i, sid, ELEM_WATER);
    }

    /* 1. Free-cast isolation: visual preview deals zero gameplay damage */
    SkillManager_SetFreeCast(true);
    CHECK(TvkpTest_Cast(TVKP_SO_TUYET, owner, close), "Free-cast So Tuyet failed");
    SkillManager_SetFreeCast(false);
    for (int i = 0; i < 36; i++) Tvkp_Update(TVKP_SO_TUYET, 1.0f / 60.0f);
    CHECK(TvkpTest_HP(victim) == 500.0f, "Free-cast dealt gameplay damage");

    /* 2. Move 1 (Sơ Tuyết Điểm Kiếm): hits on Beat 3 thrust & applies +1 Tuyết Ấn */
    CHECK(TvkpTest_Cast(TVKP_SO_TUYET, owner, close), "So Tuyet cast failed");
    Tvkp_Update(TVKP_SO_TUYET, 0.12f);
    CHECK(TvkpTest_HP(victim) == 500.0f, "So Tuyet hit during windup");
    for (int i = 0; i < 24; i++) Tvkp_Update(TVKP_SO_TUYET, 1.0f / 60.0f);
    CHECK(TvkpTest_HP(victim) < 500.0f && Entity_GetMarkStacks(victim, ELEM_WATER) == 1,
          "So Tuyet failed to deal damage or apply Tuyet An");

    /* 3. Move 2 (Hàn Mang Tiệt Ảnh): 2 backflips -> aerial leap -> 5 frost-qi waves + Kim->Thủy Tương Sinh */
    Entity_SetPosition(victim, mid);
    Entity_AddMark(victim, ELEM_METAL, 1, 3, 5.0f);
    float hpBefore = TvkpTest_HP(victim);
    bool frozeVictim = false;
    Combat_BeginFrame();
    CHECK(TvkpTest_Cast(TVKP_HAN_MANG, owner, mid), "Han Mang cast failed");
    for (int i = 0; i < 105; i++) {
        Tvkp_Update(TVKP_HAN_MANG, 1.0f / 60.0f);
        Combat_Update(1.0f / 60.0f);
        Entity_Update(1.0f / 60.0f);
        if (Entity_IsFrozen(victim)) frozeVictim = true;
    }
    if (!(TvkpTest_HP(victim) < hpBefore &&
          Entity_GetMarkStacks(victim, ELEM_METAL) == 0 &&
          Entity_GetMarkStacks(victim, ELEM_WATER) == 0 &&
          frozeVictim)) {
        const Agent *oa = Entity_GetAgent(owner);
        const Agent *va = Entity_GetAgent(victim);
        snprintf(reason, (size_t)reasonSize,
                 "Han Mang failed: hp=%.1f/%.1f metal=%d water=%d froze=%d oa=%d(%.1f,%.1f,%.1f) va=%d(%.1f,%.1f,%.1f)",
                 TvkpTest_HP(victim), hpBefore,
                 Entity_GetMarkStacks(victim, ELEM_METAL),
                 Entity_GetMarkStacks(victim, ELEM_WATER),
                 (int)frozeVictim,
                 oa != NULL, oa ? oa->position.x : 0.0f, oa ? oa->position.y : 0.0f, oa ? oa->position.z : 0.0f,
                 va != NULL, va ? va->position.x : 0.0f, va ? va->position.y : 0.0f, va ? va->position.z : 0.0f);
        failed = reason;
        goto cleanup;
    }
    Entity_SetPosition(owner, start);

    /* 4. Move 4 (Băng Luân Tỏa Địa): C9 0.66s telegraph must NOT hit before 0.60s */
    Entity_Update(3.5f);
    Entity_SetPosition(victim, mid);
    Entity_Heal(victim, 500.0f);
    float hpPreCage = TvkpTest_HP(victim);
    CHECK(TvkpTest_Cast(TVKP_BANG_LUAN, owner, mid), "Bang Luan cast failed");
    Tvkp_Update(TVKP_BANG_LUAN, 0.50f);
    CHECK(TvkpTest_HP(victim) == hpPreCage, "Bang Luan hit before 0.66s C9 telegraph");
    Tvkp_Update(TVKP_BANG_LUAN, 0.22f);
    if (!(TvkpTest_HP(victim) < hpPreCage && Entity_IsRooted(victim))) {
        snprintf(reason, (size_t)reasonSize, "Bang Luan failed: hp=%.1f pre=%.1f rooted=%d",
                 TvkpTest_HP(victim), hpPreCage, (int)Entity_IsRooted(victim));
        failed = reason;
        goto cleanup;
    }

    /* 5. Move 6 (Tuyết Kính Hoàn Kiếm): Cleanse + Shield + Projectile Deflect */
    Entity_ApplyStatus(owner, STATUS_POISON, 2.0f, 3.0f, victim);
    CHECK(TvkpTest_Cast(TVKP_TUYET_KINH, owner, start), "Tuyet Kinh cast failed");
    Tvkp_Update(TVKP_TUYET_KINH, 0.25f);
    CHECK(!Entity_HasStatus(owner, STATUS_POISON) && Entity_GetShield(owner) > 15.0f,
          "Tuyet Kinh cleanse/shield failed");
    Combat_SubmitProjectile(victim, ELEM_FIRE, start, 0.5f, 15.0f, 0.0f, 99001);
    Tvkp_Update(TVKP_TUYET_KINH, 0.05f);
    const ClashEvent *evs = NULL;
    int evN = Combat_PeekEvents(&evs);
    bool deflected = false;
    for (int e = 0; e < evN; e++) {
        if (evs[e].skillInstanceId == 99001 && evs[e].outcome == CLASH_B_WINS) deflected = true;
    }
    CHECK(deflected, "Tuyet Kinh failed to deflect enemy projectile");

cleanup:
    for (int m = 0; m < TVKP_MOVE_COUNT; m++) Tvkp_Unload((TvkpMove)m);
    Combat_BeginFrame();
    if (owner >= 0)  Entity_ApplyDamage(owner,  1e9f, (Vector3){ 0 });
    if (victim >= 0) Entity_ApplyDamage(victim, 1e9f, (Vector3){ 0 });
    if (!failed) return AUTOTEST_PASS;
    snprintf(reason, (size_t)reasonSize, "%s", failed);
    return AUTOTEST_FAIL;
}

static AutoTestResult CaptureTuyetVucVisuals(int frame, char *reason, int reasonSize)
{
    (void)reason;
    (void)reasonSize;
    static const int kShotFrame[TVKP_MOVE_COUNT] = { 26, 60, 29, 44, 34, 28, 42 };
    const int framesPerMove = 84;
    int move    = frame / framesPerMove;
    int elapsed = frame % framesPerMove;
    if (move >= TVKP_MOVE_COUNT) {
        for (int i = 0; i < TVKP_MOVE_COUNT; i++) Tvkp_Unload((TvkpMove)i);
        return AUTOTEST_PASS;
    }
    if (elapsed == 0) {
        for (int i = 0; i < TVKP_MOVE_COUNT; i++) Tvkp_Unload((TvkpMove)i);
        const Agent *caster = Entity_GetAgent(0);
        Vector3 start  = caster ? caster->position : TvkpTest_OnGround(-10.5f, 4.4f);
        Vector3 target = TvkpTest_OnGround(start.x + 3.6f, start.z);
        SkillManager_SetFreeCast(true);
        Tvkp_Cast((TvkpMove)move, 0, start, target);
        SkillManager_SetFreeCast(false);
    }
    if (move == TVKP_BANG_LUAN && elapsed == 28) AutoTest_SaveScreenshot("TVKP_BANG_LUAN_TELEGRAPH");
    if (elapsed == kShotFrame[move]) AutoTest_SaveScreenshot(kTvkpNames[move]);
    return AUTOTEST_RUNNING;
}

void Tvkp_RegisterSelfTest(void)
{
    if (!AutoTest_IsEnabled()) return;
    AutoTest_Register("tuyet_vuc_kiem_phap_combat", TestTuyetVucCombat, 3);
    if (getenv("WUXING_TVKP_CAPTURE")) {
        AutoTest_Register("tuyet_vuc_kiem_phap_capture", CaptureTuyetVucVisuals, 650);
    }
}
