#include "skills/wood/ngu_doc_than_chuong/ngu_doc_than_chuong.h"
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

static const char *const kNdtcNames[NDTC_MOVE_COUNT] = {
    "NDTC_XA_ANH_DOC_CHUONG",
    "NDTC_NGO_CONG_LIEN_CHUONG",
    "NDTC_HAT_VI_QUET_DOC_CHUONG",
    "NDTC_TRI_CHU_DOC_CHUONG",
    "NDTC_THIEM_THU_PHE_TAM",
    "NDTC_BICH_DOC_HO_THAN",
    "NDTC_THANH_LINH_TAN_DOC",
};

static Vector3 NdtcTest_OnGround(float x, float z)
{
    return (Vector3){ x, MapManager_GetGroundHeightAt(x, z), z };
}

static bool NdtcTest_Cast(NdtcMove move, int owner, Vector3 target)
{
    const Agent *caster = Entity_GetAgent(owner);
    if (!caster) return false;
    int skill = Skill_GetIndexByName(kNdtcNames[move]);
    SkillParams params = { .level = 1, .quantity = 1, .sizeScale = 1.0f };
    Entity_SetLastCast(owner, skill, 1.0f);
    return CastSkill(skill, owner, caster->position, target, params);
}

static float NdtcTest_HP(int id)
{
    const Agent *a = Entity_GetAgent(id);
    return a ? a->health : 0.0f;
}

static AutoTestResult TestNguDocCombat(int frame, char *reason, int reasonSize)
{
    if (frame != 0) return AUTOTEST_PASS;

    const Vector3 start = NdtcTest_OnGround(6.0f, 14.0f);
    const Vector3 close = NdtcTest_OnGround(7.5f, 14.0f);
    const Vector3 mid   = NdtcTest_OnGround(10.0f, 14.0f);
    int owner  = Entity_SpawnAgent(start, 500.0f, ELEM_WOOD, TEAM_ALLY,  ARCH_HERO);
    int victim = Entity_SpawnAgent(close, 500.0f, ELEM_WOOD, TEAM_ENEMY, ARCH_HERO);
    int dummy2 = Entity_SpawnAgent(NdtcTest_OnGround(8.2f, 15.2f), 500.0f, ELEM_WOOD, TEAM_ENEMY, ARCH_HERO);
    const char *failed = NULL;

#define CHECK(cond, msg) do { if (!(cond)) { failed = (msg); goto cleanup; } } while (0)
    CHECK(owner >= 0 && victim >= 0 && dummy2 >= 0, "NDTC agent spawn failed");
    Entity_Cleanse(victim);
    Entity_Cleanse(dummy2);
    if (Entity_GetAgent(victim)->markImmune[ELEM_WOOD] > 0.0f ||
        Entity_GetAgent(dummy2)->markImmune[ELEM_WOOD] > 0.0f) {
        Entity_Update(3.1f);
        Entity_Heal(victim, 500.0f);
        Entity_Heal(dummy2, 500.0f);
    }

    for (int i = 0; i < NDTC_MOVE_COUNT; i++) {
        int sid = Skill_GetIndexByName(kNdtcNames[i]);
        const VoHocSkillDef *def = VoHoc_FindByName(kNdtcNames[i]);
        CHECK(sid >= 0 && def &&
              fabsf(Skill_GetManaCost(sid) - def->mana) < 0.001f &&
              fabsf(Skill_GetCooldown(sid) - def->cooldown) < 0.001f,
              "NDTC registry/codex cost mismatch");
        Entity_SetEquippedSkill(owner, i, sid, ELEM_WOOD);
    }

    /* 1. Free-cast isolation: visual preview deals zero gameplay damage */
    SkillManager_SetFreeCast(true);
    CHECK(NdtcTest_Cast(NDTC_XA_ANH, owner, close), "Free-cast Xa Anh failed");
    SkillManager_SetFreeCast(false);
    Ndtc_Update(NDTC_XA_ANH, 0.25f);
    CHECK(NdtcTest_HP(victim) == 500.0f, "Free-cast dealt gameplay damage");
    Ndtc_Update(NDTC_XA_ANH, 0.35f);

    /* 2. Move 1 (Xà Ảnh): no hit during wind-up, hits at release + applies Poison & +1 Mark */
    CHECK(NdtcTest_Cast(NDTC_XA_ANH, owner, close), "Xa Anh cast failed");
    Ndtc_Update(NDTC_XA_ANH, 0.14f);
    CHECK(NdtcTest_HP(victim) == 500.0f, "Xa Anh hit before wind-up ended");
    Ndtc_Update(NDTC_XA_ANH, 0.08f);
    if (!(NdtcTest_HP(victim) < 500.0f && Entity_HasStatus(victim, STATUS_POISON) &&
          Entity_GetMarkStacks(victim, ELEM_WOOD) == 1)) {
        const Agent *va = Entity_GetAgent(victim);
        snprintf(reason, (size_t)reasonSize, "Xa Anh missed: hp=%.1f poison=%d marks=%d immune=%.2f id=%d",
                 NdtcTest_HP(victim), (int)Entity_HasStatus(victim, STATUS_POISON),
                 Entity_GetMarkStacks(victim, ELEM_WOOD), va ? va->markImmune[ELEM_WOOD] : -1.0f, victim);
        failed = reason;
        goto cleanup;
    }

    /* 3. Move 2 (Ngô Công): flying projectile + Thủy->Mộc Tương Sinh triggers 3-stack Silence! */
    Entity_SetPosition(victim, mid);
    Entity_AddMark(victim, ELEM_WATER, 1, 3, 5.0f);
    float manaBefore = Entity_GetAgent(owner)->mana;
    CHECK(NdtcTest_Cast(NDTC_NGO_CONG, owner, mid), "Ngo Cong cast failed");
    float hpBefore = NdtcTest_HP(victim);
    for (int i = 0; i < 65; i++) {
        Ndtc_Update(NDTC_NGO_CONG, 1.0f / 60.0f);
        Combat_BeginFrame();
        Combat_Update(1.0f / 60.0f);
    }
    CHECK(NdtcTest_HP(victim) < hpBefore &&
          Entity_GetMarkStacks(victim, ELEM_WATER) == 0 &&
          Entity_GetMarkStacks(victim, ELEM_WOOD) == 0 &&
          Entity_IsSilenced(victim) &&
          Entity_GetAgent(owner)->mana > manaBefore - 13.5f + 5.5f,
          "Ngo Cong projectile / Water synergy / 3-stack Silence / Tiểu Thành failed");

    /* 3b. Move 2 Khinh Công airborne cast: dives along negative-Y 3D flightDir and hits ground target */
    Vector3 airOrigin = { start.x, start.y + 4.2f, start.z };
    Entity_SetPosition(owner, airOrigin);
    Entity_SetPosition(victim, mid);
    SkillManager_TriggerCooldown(Skill_GetIndexByName(kNdtcNames[NDTC_NGO_CONG]), owner, 0.0f);
    Entity_RestoreMana(owner, 40.0f);
    hpBefore = NdtcTest_HP(victim);
    CHECK(NdtcTest_Cast(NDTC_NGO_CONG, owner, mid), "Ngo Cong khinh cong airborne cast failed");
    for (int i = 0; i < 75; i++) {
        Ndtc_Update(NDTC_NGO_CONG, 1.0f / 60.0f);
        Combat_BeginFrame();
        Combat_Update(1.0f / 60.0f);
    }
    CHECK(NdtcTest_HP(victim) < hpBefore, "Ngo Cong khinh cong airborne downward dive missed ground target");
    Entity_SetPosition(owner, start);

    /* 4. Move 3 (Hạt Vĩ): progressive cone sweep hits mid target & slows */
    Entity_SetPosition(victim, NdtcTest_OnGround(9.4f, 14.0f));
    CHECK(NdtcTest_Cast(NDTC_HAT_VI, owner, NdtcTest_OnGround(9.4f, 14.0f)), "Hat Vi cast failed");
    hpBefore = NdtcTest_HP(victim);
    Ndtc_Update(NDTC_HAT_VI, 0.36f);
    CHECK(NdtcTest_HP(victim) == hpBefore, "Hat Vi hit ahead of sweep front");
    Ndtc_Update(NDTC_HAT_VI, 0.26f);
    CHECK(NdtcTest_HP(victim) < hpBefore && Entity_GetSpeedMult(victim) < 0.99f,
          "Hat Vi sweep damage/slow missed");

    /* 5. Move 4 (Tri Chu): C9 0.68s telegraph window respected, then roots + poisons */
    Entity_SetPosition(victim, mid);
    CHECK(NdtcTest_Cast(NDTC_TRI_CHU, owner, mid), "Tri Chu cast failed");
    hpBefore = NdtcTest_HP(victim);
    Ndtc_Update(NDTC_TRI_CHU, 0.64f);
    CHECK(NdtcTest_HP(victim) == hpBefore, "Tri Chu ignored 0.68s C9 telegraph");
    Ndtc_Update(NDTC_TRI_CHU, 0.08f);
    CHECK(NdtcTest_HP(victim) < hpBefore && Entity_IsRooted(victim),
          "Tri Chu eruption root/damage missed");

    /* 6. Move 5 (Thiềm Thừ): twin-palm slam + Weaken + Đại Thành CD refund & AoE mark spread */
    Entity_SetPosition(owner, start);
    Entity_SetPosition(victim, NdtcTest_OnGround(8.4f, 14.0f));
    int finId = Skill_GetIndexByName(kNdtcNames[NDTC_THIEM_THU]);
    CHECK(NdtcTest_Cast(NDTC_THIEM_THU, owner, NdtcTest_OnGround(8.4f, 14.0f)), "Thiem Thu cast failed");
    SkillManager_TriggerCooldown(finId, owner, 7.5f);
    hpBefore = NdtcTest_HP(victim);
    Ndtc_Update(NDTC_THIEM_THU, 0.44f);
    CHECK(NdtcTest_HP(victim) < hpBefore &&
          Entity_HasStatus(victim, STATUS_WEAKEN) &&
          SkillManager_GetCooldownRemaining(finId, owner) <= 5.0f &&
          Entity_GetMarkStacks(dummy2, ELEM_WOOD) >= 1,
          "Thiem Thu finisher / weaken / Đại Thành bonus failed");

    /* 7. Move 6 (Bích Độc): Cleanse + Shield + Haste + Projectile Deflect */
    Entity_ApplyRoot(owner, 1.0f);
    CHECK(NdtcTest_Cast(NDTC_BICH_DOC, owner, start), "Bich Doc cast failed");
    Ndtc_Update(NDTC_BICH_DOC, 0.24f);
    CHECK(!Entity_IsRooted(owner) && Entity_GetShield(owner) >= 29.5f &&
          Entity_GetSpeedMult(owner) > 1.25f, "Bich Doc cleanse/shield/haste failed");
    Combat_BeginFrame();
    Combat_SubmitProjectile(victim, ELEM_METAL, Vector3Add(Entity_GetAgent(owner)->position, (Vector3){ 1.0f, 0.9f, 0.0f }),
                            0.35f, 10.0f, 0.0f, 99999);
    Ndtc_Update(NDTC_BICH_DOC, 0.05f);
    const ClashEvent *evArr = NULL;
    int evCount = Combat_PeekEvents(&evArr);
    bool deflected = false;
    for (int i = 0; i < evCount; i++) {
        if (evArr[i].skillInstanceId == 99999 && evArr[i].outcome == CLASH_B_WINS) deflected = true;
    }
    CHECK(deflected, "Bich Doc failed to deflect incoming projectile");

    /* 8. Move 7 (Thanh Linh): 4-pulse self heal + enemy slow/poison */
    Entity_SetPosition(owner, start);
    Entity_SetPosition(victim, NdtcTest_OnGround(7.4f, 14.0f));
    Entity_ApplyDamage(owner, 60.0f, (Vector3){ 0 });
    float ownerHpBefore = NdtcTest_HP(owner);
    CHECK(NdtcTest_Cast(NDTC_THANH_LINH, owner, start), "Thanh Linh cast failed");
    Ndtc_Update(NDTC_THANH_LINH, 4.45f);
    CHECK(fabsf(NdtcTest_HP(owner) - ownerHpBefore - 30.0f) < 0.05f &&
          Entity_HasStatus(victim, STATUS_POISON), "Thanh Linh 4-pulse heal/poison failed");
#undef CHECK

cleanup:
    for (int i = 0; i < NDTC_MOVE_COUNT; i++) Ndtc_Unload((NdtcMove)i);
    Combat_BeginFrame();
    if (owner >= 0)  Entity_ApplyDamage(owner,  1e9f, (Vector3){ 0 });
    if (victim >= 0) Entity_ApplyDamage(victim, 1e9f, (Vector3){ 0 });
    if (dummy2 >= 0) Entity_ApplyDamage(dummy2, 1e9f, (Vector3){ 0 });
    if (!failed) return AUTOTEST_PASS;
    snprintf(reason, (size_t)reasonSize, "%s", failed);
    return AUTOTEST_FAIL;
}

static AutoTestResult CaptureNguDocVisuals(int frame, char *reason, int reasonSize)
{
    (void)reason;
    (void)reasonSize;
    /* Shot frame per move tuned to capture release/impact apex */
    static const int kShotFrame[NDTC_MOVE_COUNT] = { 16, 28, 30, 50, 32, 24, 52 };
    const int framesPerMove = 72;
    int move = frame / framesPerMove;
    int elapsed = frame % framesPerMove;
    if (move >= NDTC_MOVE_COUNT) {
        for (int i = 0; i < NDTC_MOVE_COUNT; i++) Ndtc_Unload((NdtcMove)i);
        return AUTOTEST_PASS;
    }
    if (elapsed == 0) {
        const Agent *caster = Entity_GetAgent(0);
        Vector3 start = caster ? caster->position : NdtcTest_OnGround(-10.5f, 4.4f);
        Vector3 target = NdtcTest_OnGround(start.x + 3.6f, start.z);
        SkillManager_SetFreeCast(true);
        Ndtc_Cast((NdtcMove)move, 0, start, target);
        SkillManager_SetFreeCast(false);
    }
    if (move == NDTC_TRI_CHU && elapsed == 28) AutoTest_SaveScreenshot("NDTC_TRI_CHU_TELEGRAPH");
    if (elapsed == kShotFrame[move]) AutoTest_SaveScreenshot(kNdtcNames[move]);
    return AUTOTEST_RUNNING;
}

void Ndtc_RegisterSelfTest(void)
{
    if (!AutoTest_IsEnabled()) return;
    AutoTest_Register("ngu_doc_than_chuong_combat", TestNguDocCombat, 3);
    if (getenv("WUXING_NDTC_CAPTURE")) {
        AutoTest_Register("ngu_doc_than_chuong_capture", CaptureNguDocVisuals, 560);
    }
}
