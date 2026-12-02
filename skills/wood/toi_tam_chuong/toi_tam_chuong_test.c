#include "skills/wood/toi_tam_chuong/toi_tam_chuong.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "combat/combat.h"
#include "entities/entities.h"
#include "maps/map_manager.h"
#include "sandbox/auto_test.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

static const char *const kSkillNames[TTC_MOVE_COUNT] = {
    "TTC_THON_MACH_CHUONG", "TTC_DAN_CAN_CHUONG", "TTC_HOANH_MACH_CHUONG",
    "TTC_BE_CAN_CHUONG", "TTC_DOAN_MACH_CHUONG", "TTC_THU_MACH_HO_TAM",
    "TTC_DUONG_CAN_HOI_TUC",
};

static Vector3 OnGround(float x, float z)
{
    return (Vector3){ x, MapManager_GetGroundHeightAt(x, z), z };
}

static bool CastForTest(TtcMove move, int owner, Vector3 target)
{
    const Agent *caster = Entity_GetAgent(owner);
    if (!caster) return false;
    int skill = Skill_GetIndexByName(kSkillNames[move]);
    SkillParams params = { .level = 1, .quantity = 1, .sizeScale = 1.0f };
    Entity_SetLastCast(owner, skill, 1.0f);
    return CastSkill(skill, owner, caster->position, target, params);
}

static float Health(int agentId)
{
    const Agent *agent = Entity_GetAgent(agentId);
    return agent ? agent->health : 0.0f;
}

static AutoTestResult TestPalms(int frame, char *reason, int reasonSize)
{
    if (frame != 0) return AUTOTEST_PASS;
    const Vector3 start = OnGround(6.0f, 14.0f);
    const Vector3 close = OnGround(7.35f, 14.0f);
    const Vector3 far = OnGround(9.9f, 14.0f);
    int owner = Entity_SpawnAgent(start, 500.0f, ELEM_WOOD, TEAM_ALLY, ARCH_HERO);
    int victim = Entity_SpawnAgent(close, 500.0f, ELEM_WOOD, TEAM_ENEMY, ARCH_HERO);
    int ally = Entity_SpawnAgent(OnGround(6.0f, 15.0f), 500.0f, ELEM_WOOD, TEAM_ALLY, ARCH_HERO);
    const char *failed = NULL;

#define CHECK(condition, message) do { if (!(condition)) { failed = (message); goto cleanup; } } while (0)
    CHECK(owner >= 0 && victim >= 0 && ally >= 0, "TTC test agent setup failed");
    for (int i = 0; i < TTC_MOVE_COUNT; i++) {
        int skill = Skill_GetIndexByName(kSkillNames[i]);
        const VoHocSkillDef *def = VoHoc_FindByName(kSkillNames[i]);
        CHECK(skill >= 0 && def && fabsf(Skill_GetManaCost(skill) - def->mana) < 0.001f &&
              fabsf(Skill_GetCooldown(skill) - def->cooldown) < 0.001f, "TTC registry cost mismatch");
        Entity_SetEquippedSkill(owner, i, skill, ELEM_WOOD);
    }

    SkillManager_SetFreeCast(true);
    bool replay = CastForTest(TTC_THON_MACH, owner, close);
    SkillManager_SetFreeCast(false);
    Ttc_Update(TTC_THON_MACH, 0.24f);
    CHECK(replay && Health(victim) == 500.0f, "Client replay dealt gameplay damage");
    Ttc_Update(TTC_THON_MACH, 0.30f);

    CHECK(CastForTest(TTC_THON_MACH, owner, close), "Short palm cast failed");
    Ttc_Update(TTC_THON_MACH, 0.15f);
    CHECK(Health(victim) == 500.0f, "Short palm hit before release");
    Ttc_Update(TTC_THON_MACH, 0.09f);
    CHECK(Health(victim) < 500.0f && Entity_HasStatus(victim, STATUS_POISON) &&
          Entity_GetMarkStacks(victim, ELEM_WOOD) == 1, "Short palm or sap mark missed");

    Entity_SetPosition(victim, far);
    Entity_AddMark(victim, ELEM_WATER, 1, 3, 5.0f);
    CHECK(CastForTest(TTC_DAN_CAN, owner, far), "Vine projectile cast failed");
    float before = Health(victim);
    for (int i = 0; i < 60; i++) {
        Combat_BeginFrame();
        Combat_Update(1.0f / 60.0f);
        Ttc_Update(TTC_DAN_CAN, 1.0f / 60.0f);
    }
    const Agent *hit = Entity_GetAgent(victim);
    CHECK(hit && hit->health < before && hit->pullTimer > 0.0f && hit->rootTimer > 0.85f &&
          Entity_GetMarkStacks(victim, ELEM_WATER) == 0 &&
          Entity_GetMarkStacks(victim, ELEM_WOOD) == 2, "Vine projectile/Water interaction missed");

    Entity_SetPosition(victim, close);
    int finisher = Skill_GetIndexByName(kSkillNames[TTC_DOAN_MACH]);
    CHECK(CastForTest(TTC_DOAN_MACH, owner, close), "Finisher cast failed");
    SkillManager_TriggerCooldown(finisher, owner, 8.0f);
    float mana = Entity_GetAgent(owner)->mana;
    Ttc_Update(TTC_DOAN_MACH, 0.46f);
    CHECK(Entity_GetMarkStacks(victim, ELEM_WOOD) == 0 && Entity_IsRooted(victim) &&
          Entity_HasStatus(victim, STATUS_WEAKEN) && Entity_GetAgent(owner)->mana >= mana + 3.9f &&
          SkillManager_GetCooldownRemaining(finisher, owner) <= 7.01f, "Sap proc/full set bonus failed");

    Entity_SetPosition(victim, far);
    CHECK(CastForTest(TTC_HOANH_MACH, owner, far), "Fan cast failed");
    before = Health(victim);
    Ttc_Update(TTC_HOANH_MACH, 0.48f);
    CHECK(Health(victim) == before, "Fan hit ahead of its front");
    Ttc_Update(TTC_HOANH_MACH, 0.20f);
    CHECK(Health(victim) < before && Entity_HasStatus(victim, STATUS_BLEED), "Fan front missed");

    CHECK(CastForTest(TTC_BE_CAN, owner, far), "Ground cast failed");
    before = Health(victim);
    Ttc_Update(TTC_BE_CAN, 0.70f);
    CHECK(Health(victim) == before, "Ground attack ignored warning window");
    Ttc_Update(TTC_BE_CAN, 0.03f);
    CHECK(Health(victim) < before && Entity_GetAgent(victim)->rootTimer >= 1.19f,
          "Ground roots failed to erupt");

    Entity_ApplyRoot(owner, 1.0f);
    CHECK(CastForTest(TTC_HO_TAM, owner, start), "Bark guard cast failed");
    Ttc_Update(TTC_HO_TAM, 0.25f);
    CHECK(!Entity_IsRooted(owner) && Entity_GetShield(owner) >= 31.9f, "Shield/cleanse failed");

    Entity_ApplyDamage(owner, 70.0f, (Vector3){0});
    Entity_ApplyDamage(ally, 50.0f, (Vector3){0});
    Entity_TrySpendMana(ally, 40.0f);
    CHECK(CastForTest(TTC_HOI_TUC, owner, start), "Moss bed cast failed");
    float allyBefore = Health(ally);
    before = Health(owner);
    mana = Entity_GetAgent(ally)->mana;
    Ttc_Update(TTC_HOI_TUC, 4.40f);
    CHECK(fabsf(Health(owner) - before - 20.0f) < 0.01f &&
          fabsf(Health(ally) - allyBefore - 20.0f) < 0.01f &&
          fabsf(Entity_GetAgent(ally)->mana - mana - 16.0f) < 0.01f, "Moss bed pulse amount failed");
#undef CHECK

cleanup:
    for (int i = 0; i < TTC_MOVE_COUNT; i++) Ttc_Unload((TtcMove)i);
    Combat_BeginFrame();
    if (owner >= 0) Entity_ApplyDamage(owner, 1e9f, (Vector3){ 0 });
    if (victim >= 0) Entity_ApplyDamage(victim, 1e9f, (Vector3){ 0 });
    if (ally >= 0) Entity_ApplyDamage(ally, 1e9f, (Vector3){ 0 });
    if (!failed) return AUTOTEST_PASS;
    snprintf(reason, (size_t)reasonSize, "%s", failed);
    return AUTOTEST_FAIL;
}

static AutoTestResult CapturePalms(int frame, char *reason, int reasonSize)
{
    (void)reason;
    (void)reasonSize;
    static const int shotFrame[TTC_MOVE_COUNT] = { 18, 30, 36, 55, 34, 22, 48 };
    const int framesPerMove = 65;
    int move = frame / framesPerMove;
    int elapsed = frame % framesPerMove;
    if (move >= TTC_MOVE_COUNT) {
        Ttc_Unload(TTC_HOI_TUC);
        return AUTOTEST_PASS;
    }
    if (elapsed == 0) {
        const Agent *caster = Entity_GetAgent(0);
        Vector3 start = caster ? caster->position : OnGround(-10.5f, 4.4f);
        Vector3 target = OnGround(start.x + 3.6f, start.z);
        SkillManager_SetFreeCast(true);
        Ttc_Cast((TtcMove)move, 0, start, target);
        SkillManager_SetFreeCast(false);
    }
    if (move == TTC_BE_CAN && elapsed == 35) AutoTest_SaveScreenshot("TTC_BE_CAN_TELEGRAPH");
    if (elapsed == shotFrame[move]) AutoTest_SaveScreenshot(kSkillNames[move]);
    return AUTOTEST_RUNNING;
}

void Ttc_RegisterSelfTest(void)
{
    if (!AutoTest_IsEnabled()) return;
    AutoTest_Register("toi_tam_chuong_combat", TestPalms, 3);
    if (getenv("WUXING_TTC_CAPTURE")) {
        AutoTest_Register("toi_tam_chuong_capture", CapturePalms, 500);
    }
}
