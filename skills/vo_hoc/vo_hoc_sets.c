#include "skills/vo_hoc/vo_hoc_sets.h"
#include "entities/entities.h"
#include "skills/skill_manager.h"
#include "core/composition/visual_composer.h"
#include "raylib.h"
#include <math.h>

/* Per-agent ICD for Tiểu Thành Tụ Thạch Thành Sơn (6s) & Đại Thành Bất Động Như Sơn (10s) */
static double s_tuThachLastTime[MAX_AGENTS];
static double s_batDongLastTime[MAX_AGENTS];
/* Per-agent ICD for Giáng Long Tiểu Thành (6s) & Đại Thành (10s) */
static double s_longUyLastTime[MAX_AGENTS];
static double s_khangLongResetLastTime[MAX_AGENTS];
/* Per-agent ICD for Xích Dương Lưu Tinh Tiểu Thành (6s) & Đại Thành (10s) */
static double s_phanLucDuNhietLastTime[MAX_AGENTS];
static double s_luuTinhResetLastTime[MAX_AGENTS];
/* Per-agent ICD for Tuyết Vực Kiếm Pháp Tiểu Thành (6s) & Đại Thành (10s) */
static double s_suongHanLastTime[MAX_AGENTS];
static double s_toaiTuyetResetLastTime[MAX_AGENTS];
/* Per-agent ICD for Lăng Phong Kiếm Pháp Tiểu Thành (6s) & Đại Thành (10s) */
static double s_langPhongLastTime[MAX_AGENTS];
static double s_quangHanResetLastTime[MAX_AGENTS];
/* Per-agent ICD for Thập Hoàn Vũ Điệu Tiểu Thành (6s) & Đại Thành (10s) */
static double s_thapHoanLastTime[MAX_AGENTS];
static double s_baoPhaResetLastTime[MAX_AGENTS];
/* Per-agent ICD for Khô Mộc Kiếm Pháp Tiểu Thành (6s) & Đại Thành (10s) */
static double s_khoMocLastTime[MAX_AGENTS];
static double s_truyThienResetLastTime[MAX_AGENTS];

int VoHoc_GetAgentSetTier(int agentId, VoHocSetId setId) {
    const Agent *a = Entity_GetAgent(agentId);
    if (!a) return 0;
    int pieces = VoHoc_CountSetPieces(a->equippedSkills, AGENT_SKILL_SLOTS, setId);
    if (pieces >= VO_HOC_TIER_MAJOR_COUNT) return VO_HOC_TIER_MAJOR_COUNT;
    if (pieces >= VO_HOC_TIER_MINOR_COUNT) return VO_HOC_TIER_MINOR_COUNT;
    return 0;
}

bool VoHoc_ApplyEarthMark(int casterId, int targetId, int stacks) {
    if (stacks <= 0) return false;
    int tier = VoHoc_GetAgentSetTier(casterId, VH_SET_BAN_THACH_BAT_CUC_QUYEN);

    /* Tương Sinh: Hỏa (2) -> Thổ (3) (Nung Thạch): target has Fire mark or Burn -> +1 Chấn Ấn */
    int bonus = 0;
    if (Entity_GetMarkStacks(targetId, 2) > 0) {
        Entity_ConsumeMarks(targetId, 2);
        bonus = 1;
    } else if (Entity_HasStatus(targetId, STATUS_BURN)) {
        bonus = 1;
    }

    int total = Entity_AddMark(targetId, 3, stacks + bonus, 3, 4.0f);
    if (total >= 3) {
        Entity_ConsumeMarks(targetId, 3);
        /* 0.75s airtime: v_y = 0.5 * g * t = 0.5 * 9.81 * 0.75 ~= 3.68 m/s */
        Entity_ApplyLaunch(targetId, 3.68f, (Vector3){ 0.0f, 0.0f, 0.0f });
        Entity_SetMarkImmune(targetId, 3, 3.0f);

        const Agent *tgt = Entity_GetAgent(targetId);
        if (tgt) {
            Vector3 gp = { tgt->position.x, VFX_GroundHeightFromMap(tgt->position.x, tgt->position.z, NULL) + 0.04f, tgt->position.z };
            VFX_ComposeEarthCrackRadial(gp, 1.65f, NULL);
VFX_ComposeDebrisShards((Vector3){ tgt->position.x, tgt->position.y + 0.25f, tgt->position.z },
                                    (Vector3){ 0.0f, 4.2f, 0.0f }, VC_MAT_EARTH, 0.16f, 8);
        }

        if (tier >= VO_HOC_TIER_MINOR_COUNT && casterId >= 0 && casterId < MAX_AGENTS) {
            double now = GetTime();
            if (s_tuThachLastTime[casterId] <= 0.0 || (now - s_tuThachLastTime[casterId]) >= 6.0) {
                s_tuThachLastTime[casterId] = now;
                Entity_AddShield(casterId, 14.0f, 3.0f);
                Entity_RestoreMana(casterId, 6.0f);
                const Agent *ca = Entity_GetAgent(casterId);
                if (ca) {
                    VFX_SpawnShockRing((Vector3){ ca->position.x, ca->position.y + 0.95f, ca->position.z },
                                       (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_EARTH, 1.25f, 0.28f);
                }
            }
        }
        return true;
    }
    return false;
}

bool VoHoc_OnBangSonConsume(int casterId, int targetId, int bangSonSkillIndex,
                            Vector3 impactPos, float *outMult) {
    int consumed = Entity_ConsumeMarks(targetId, 3);
    if (outMult) {
        *outMult = 1.0f + 0.12f * (float)consumed;
    }
    if (consumed >= 3 && VoHoc_GetAgentSetTier(casterId, VH_SET_BAN_THACH_BAT_CUC_QUYEN) >= VO_HOC_TIER_MAJOR_COUNT) {
        if (casterId >= 0 && casterId < MAX_AGENTS) {
            double now = GetTime();
            if (s_batDongLastTime[casterId] <= 0.0 || (now - s_batDongLastTime[casterId]) >= 10.0) {
                s_batDongLastTime[casterId] = now;
                float baseCd = Skill_GetCooldown(bangSonSkillIndex);
                SkillManager_TriggerCooldown(bangSonSkillIndex, casterId, baseCd * 0.60f);
            }
        }
        Entity_ApplyAoEDamageFrom(casterId, impactPos, 2.2f, 8.0f, 2.5f);
        VFX_ComposeEarthCrackRadial(impactPos, 2.4f, NULL);
return true;
    }
    return false;
}

/* A Fire hit can spend Wood sap on a stack, mana, or both, up to 10% of its V. */
static int ConsumeWoodFeed(int casterId, int targetId)
{
    bool marked = Entity_GetMarkStacks(targetId, 1) > 0;
    if (!marked && !Entity_HasStatus(targetId, STATUS_POISON)) return 0;
    const Agent *caster = Entity_GetAgent(casterId);
    const Agent *target = Entity_GetAgent(targetId);
    if (!caster || !target || target->markImmune[2] > 0.0f) return 0;
    const VoHocSkillDef *cast = VoHoc_FindByName(GetRegisteredSkillName(caster->lastCastSkillIndex));
    if (!cast || cast->element != 2) return 0;

    const float stackValue = 12.5f * 0.85f / 3.0f;
    float budget = 0.10f * VoHoc_Evaluate(cast).value;
    int bonus = budget >= stackValue ? 1 : 0;
    if (marked) Entity_ConsumeMarks(targetId, 1);
    Entity_RestoreMana(casterId, fminf(5.0f, (budget - (float)bonus * stackValue) / 0.50f));
    return bonus;
}

bool VoHoc_ApplyDragonMark(int casterId, int targetId, int stacks) {
    if (stacks <= 0) return false;
    int tier = VoHoc_GetAgentSetTier(casterId, VH_SET_GIANG_LONG_THAP_BAT_CHUONG);

    int bonus = ConsumeWoodFeed(casterId, targetId);

    int total = Entity_AddMark(targetId, 2, stacks + bonus, 3, 4.5f);
    if (total >= 3) {
        Entity_ConsumeMarks(targetId, 2);
        Entity_ApplyStatus(targetId, STATUS_BURN, 12.5f / 3.0f, 3.0f, casterId);
        Entity_SetMarkImmune(targetId, 2, 3.0f);

        const Agent *tgt = Entity_GetAgent(targetId);
        if (tgt) {
            Vector3 burstPos = { tgt->position.x, tgt->position.y + 0.95f, tgt->position.z };
            VFX_ComposeDragonSlam(burstPos, 0.85f, false);
        }

        if (tier >= VO_HOC_TIER_MINOR_COUNT && casterId >= 0 && casterId < MAX_AGENTS) {
            double now = GetTime();
            if (s_longUyLastTime[casterId] <= 0.0 || (now - s_longUyLastTime[casterId]) >= 6.0) {
                s_longUyLastTime[casterId] = now;
                Entity_RestoreMana(casterId, 8.0f);
                SkillManager_ReduceAgentCooldowns(casterId, 0.8f);
            }
        }
        return true;
    }
    return false;
}

bool VoHoc_OnKhangLongConsume(int casterId, int targetId, int khangLongSkillIndex,
                              int tiemLongSkillIndex, float *outMult) {
    int consumed = Entity_ConsumeMarks(targetId, 2);
    if (consumed > 3) consumed = 3;
    if (outMult) {
        *outMult = 1.0f + 0.12f * (float)consumed;
    }
    if (consumed >= 3 && VoHoc_GetAgentSetTier(casterId, VH_SET_GIANG_LONG_THAP_BAT_CHUONG) >= VO_HOC_TIER_MAJOR_COUNT) {
        if (casterId >= 0 && casterId < MAX_AGENTS) {
            double now = GetTime();
            if (s_khangLongResetLastTime[casterId] <= 0.0 || (now - s_khangLongResetLastTime[casterId]) >= 10.0) {
                s_khangLongResetLastTime[casterId] = now;
                float baseCd = Skill_GetCooldown(khangLongSkillIndex);
                SkillManager_TriggerCooldown(khangLongSkillIndex, casterId, baseCd * 0.50f);
                if (tiemLongSkillIndex >= 0) {
                    SkillManager_TriggerCooldown(tiemLongSkillIndex, casterId, 0.0f);
                }
                return true;
            }
        }
    }
    return false;
}

bool VoHoc_ApplySolarMark(int casterId, int targetId, int stacks) {
    if (stacks <= 0) return false;
    int tier = VoHoc_GetAgentSetTier(casterId, VH_SET_XICH_DUONG_LUU_TINH_CHUONG);

    int bonus = ConsumeWoodFeed(casterId, targetId);

    int total = Entity_AddMark(targetId, 2, stacks + bonus, 3, 4.5f);
    if (total >= 3) {
        Entity_ConsumeMarks(targetId, 2);
        Entity_ApplyStatus(targetId, STATUS_BURN, 6.0f / 3.0f, 3.0f, casterId);
        Entity_SetMarkImmune(targetId, 2, 3.0f);

        const Agent *tgt = Entity_GetAgent(targetId);
        if (tgt) {
            Vector3 burstPos = { tgt->position.x, tgt->position.y + 0.92f, tgt->position.z };
            VFX_ComposeEmberBurst(burstPos, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_FIRE, 1.05f, 0.95f);
            VFX_ShockwaveDesc sw = VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_SOLAR_INFERNO);
            sw.intensity = 1.05f;
            VFX_SpawnShockwaveEx((Vector3){ tgt->position.x, tgt->position.y + 0.08f, tgt->position.z },
                                 (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_FIRE, 1.45f, 0.28f, &sw);
        }

        if (tier >= VO_HOC_TIER_MINOR_COUNT && casterId >= 0 && casterId < MAX_AGENTS) {
            double now = GetTime();
            if (s_phanLucDuNhietLastTime[casterId] <= 0.0 || (now - s_phanLucDuNhietLastTime[casterId]) >= 6.0) {
                s_phanLucDuNhietLastTime[casterId] = now;
                Entity_RestoreMana(casterId, 8.0f);
                Entity_AddModifier(casterId, 1.20f, 2.0f);
            }
        }
        return true;
    }
    return false;
}

bool VoHoc_OnLuuTinhConsume(int casterId, int targetId, int luuTinhSkillIndex,
                            int diemChuongSkillIndex, float *outMult) {
    int consumed = Entity_ConsumeMarks(targetId, 2);
    if (consumed > 3) consumed = 3;
    if (outMult) {
        *outMult = 1.0f + 0.10f * (float)consumed;
    }
    if (consumed >= 3 && VoHoc_GetAgentSetTier(casterId, VH_SET_XICH_DUONG_LUU_TINH_CHUONG) >= VO_HOC_TIER_MAJOR_COUNT) {
        if (casterId >= 0 && casterId < MAX_AGENTS) {
            double now = GetTime();
            if (s_luuTinhResetLastTime[casterId] <= 0.0 || (now - s_luuTinhResetLastTime[casterId]) >= 10.0) {
                s_luuTinhResetLastTime[casterId] = now;
                float baseCd = Skill_GetCooldown(luuTinhSkillIndex);
                SkillManager_TriggerCooldown(luuTinhSkillIndex, casterId, baseCd * 0.55f);
                if (diemChuongSkillIndex >= 0) {
                    SkillManager_TriggerCooldown(diemChuongSkillIndex, casterId, 0.0f);
                }
                return true;
            }
        }
    }
    return false;
}

bool VoHoc_ApplyFrostMark(int casterId, int targetId, int stacks) {
    if (stacks <= 0) return false;
    int tier = VoHoc_GetAgentSetTier(casterId, VH_SET_TUYET_VUC_KIEM_PHAP);
    float duration = (tier >= VO_HOC_TIER_MINOR_COUNT) ? 6.0f : 4.5f;

    /* Tương Sinh: Kim (4) -> Thủy (0): consume Metal mark for +1 Tuyết Ấn, -0.8s CD, +15% Haste */
    int bonus = 0;
    if (Entity_GetMarkStacks(targetId, 4) > 0) {
        Entity_ConsumeMarks(targetId, 4);
        SkillManager_ReduceAgentCooldowns(casterId, 0.8f);
        Entity_AddModifier(casterId, 1.15f, 1.5f);
        bonus = 1;
    }

    int total = Entity_AddMark(targetId, 0, stacks + bonus, 3, duration);
    if (total >= 3) {
        Entity_ConsumeMarks(targetId, 0);
        Entity_ApplyFreeze(targetId, 0.40f);
        Entity_SetMarkImmune(targetId, 0, 3.0f);

        const Agent *tgt = Entity_GetAgent(targetId);
        if (tgt) {
            Vector3 gp = { tgt->position.x, VFX_GroundHeightFromMap(tgt->position.x, tgt->position.z, NULL) + 0.04f, tgt->position.z };
            VFX_FreezePatch_Spawn(gp, 1.45f, 0.14f, 0.65f, 0.35f,
                                  (Color){ 40, 118, 196, 220 }, (Color){ 215, 246, 255, 235 });
            VFX_CrystalShatter_Spawn((Vector3){ tgt->position.x, tgt->position.y + 0.95f, tgt->position.z },
                                     (Vector3){ 0.0f, 1.0f, 0.0f }, 3.8f, 8, 0.13f, VFX_CRYSTAL_STYLE_ICE);
            VFX_SpawnShockRing((Vector3){ tgt->position.x, tgt->position.y + 0.90f, tgt->position.z },
                               (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_ICE, 1.35f, 0.28f);
        }

        if (tier >= VO_HOC_TIER_MINOR_COUNT && casterId >= 0 && casterId < MAX_AGENTS) {
            double now = GetTime();
            if (s_suongHanLastTime[casterId] <= 0.0 || (now - s_suongHanLastTime[casterId]) >= 6.0) {
                s_suongHanLastTime[casterId] = now;
                Entity_RestoreMana(casterId, 8.0f);
                Entity_AddModifier(casterId, 1.20f, 2.0f);
            }
        }
        return true;
    }
    return false;
}

float VoHoc_OnThienSuongConsume(int casterId, int targetId, int thienSuongSkillIndex,
                                int soTuyetSkillIndex, float *outMult) {
    bool wasFrozen = Entity_IsFrozen(targetId);
    int consumed = Entity_ConsumeMarks(targetId, 0);
    if (consumed > 3) consumed = 3;
    if (outMult) {
        *outMult = 1.0f + 0.12f * (float)consumed;
    }
    float bonusDmg = 0.0f;
    if ((consumed >= 3 || wasFrozen) &&
        VoHoc_GetAgentSetTier(casterId, VH_SET_TUYET_VUC_KIEM_PHAP) >= VO_HOC_TIER_MAJOR_COUNT) {
        bonusDmg = 10.0f; /* Toái Băng */
        const Agent *tgt = Entity_GetAgent(targetId);
        if (tgt) {
            VFX_CrystalShatter_Spawn((Vector3){ tgt->position.x, tgt->position.y + 1.0f, tgt->position.z },
                                     (Vector3){ 0.0f, 1.0f, 0.0f }, 5.0f, 12, 0.16f, VFX_CRYSTAL_STYLE_ICE);
        }
        if (casterId >= 0 && casterId < MAX_AGENTS) {
            double now = GetTime();
            if (s_toaiTuyetResetLastTime[casterId] <= 0.0 || (now - s_toaiTuyetResetLastTime[casterId]) >= 10.0) {
                s_toaiTuyetResetLastTime[casterId] = now;
                float baseCd = Skill_GetCooldown(thienSuongSkillIndex);
                SkillManager_TriggerCooldown(thienSuongSkillIndex, casterId, baseCd * 0.60f);
                if (soTuyetSkillIndex >= 0) {
                    SkillManager_TriggerCooldown(soTuyetSkillIndex, casterId, 0.0f);
                }
            }
        }
    }
    return bonusDmg;
}

bool VoHoc_ApplySteelMark(int casterId, int targetId, int stacks) {
    if (stacks <= 0) return false;
    int tier = VoHoc_GetAgentSetTier(casterId, VH_SET_LANG_PHONG_KIEM_PHAP);
    float duration = (tier >= VO_HOC_TIER_MINOR_COUNT) ? 6.0f : 4.5f;

    /* Tương Sinh: Thổ (3) -> Kim (4): consume Earth mark for +1 Kiếm Ngân & +15% Haste */
    int bonus = 0;
    if (Entity_GetMarkStacks(targetId, 3) > 0) {
        Entity_ConsumeMarks(targetId, 3);
        Entity_AddModifier(casterId, 1.15f, 1.5f);
        bonus = 1;
    }

    int total = Entity_AddMark(targetId, 4, stacks + bonus, 3, duration);
    if (total >= 3) {
        Entity_ConsumeMarks(targetId, 4);
        Entity_ApplyStatus(targetId, STATUS_BLEED, 2.0f, 3.0f, casterId); /* 6.0 HP Bleed */
        Entity_SetMarkImmune(targetId, 4, 3.0f);

        const Agent *tgt = Entity_GetAgent(targetId);
        if (tgt) {
            Vector3 fp = { tgt->position.x, tgt->position.y + 1.0f, tgt->position.z };
            VFX_SteelGlint_Spawn(fp, (Vector3){ 0.8f, 0.3f, 0.5f }, 1.15f, 0.24f);
        }

        if (tier >= VO_HOC_TIER_MINOR_COUNT && casterId >= 0 && casterId < MAX_AGENTS) {
            double now = GetTime();
            if (s_langPhongLastTime[casterId] <= 0.0 || (now - s_langPhongLastTime[casterId]) >= 6.0) {
                s_langPhongLastTime[casterId] = now;
                Entity_RestoreMana(casterId, 8.0f);
                Entity_AddModifier(casterId, 1.20f, 2.0f);
            }
        }
        return true;
    }
    return false;
}

float VoHoc_OnQuangHanConsume(int casterId, int targetId, int quangHanSkillIndex, float *outMult) {
    int consumed = Entity_ConsumeMarks(targetId, 4);
    if (consumed > 3) consumed = 3;
    if (outMult) {
        *outMult = 1.0f + 0.12f * (float)consumed;
    }
    float bonusDmg = 0.0f;
    if (consumed >= 3 &&
        VoHoc_GetAgentSetTier(casterId, VH_SET_LANG_PHONG_KIEM_PHAP) >= VO_HOC_TIER_MAJOR_COUNT) {
        bonusDmg = 10.0f;
        const Agent *tgt = Entity_GetAgent(targetId);
        if (tgt) {
            Vector3 fp = { tgt->position.x, tgt->position.y + 1.05f, tgt->position.z };
            VFX_SteelGlint_Spawn(fp, (Vector3){ 1.0f, 0.2f, 0.0f }, 1.55f, 0.28f);
        }
        if (casterId >= 0 && casterId < MAX_AGENTS) {
            double now = GetTime();
            if (s_quangHanResetLastTime[casterId] <= 0.0 || (now - s_quangHanResetLastTime[casterId]) >= 10.0) {
                s_quangHanResetLastTime[casterId] = now;
                float baseCd = Skill_GetCooldown(quangHanSkillIndex);
                SkillManager_TriggerCooldown(quangHanSkillIndex, casterId, baseCd * 0.60f);
            }
        }
    }
    return bonusDmg;
}

bool VoHoc_ApplyRingMark(int casterId, int targetId, int stacks) {
    if (stacks <= 0) return false;
    int tier = VoHoc_GetAgentSetTier(casterId, VH_SET_THAP_HOAN_VU_DIEU);
    float duration = (tier >= VO_HOC_TIER_MINOR_COUNT) ? 6.0f : 4.5f;

    /* Tương Sinh: Thổ (3) -> Kim (4): consume Earth mark for +1 Hoàn Ấn & +15% Haste */
    int bonus = 0;
    if (Entity_GetMarkStacks(targetId, 3) > 0) {
        Entity_ConsumeMarks(targetId, 3);
        Entity_AddModifier(casterId, 1.15f, 1.5f);
        bonus = 1;
    }

    int total = Entity_AddMark(targetId, 4, stacks + bonus, 3, duration);
    if (total > 0 && total < 3) {
        const Agent *tgt = Entity_GetAgent(targetId);
        if (tgt) {
            Vector3 fp = { tgt->position.x, tgt->position.y + 0.98f, tgt->position.z };
            VFX_TenRings_SpawnPulse(fp, (Vector3){ 0.0f, 1.0f, 0.0f }, VFX_TEN_RINGS_HAN_THIET,
                                    (total == 1) ? 0.52f : 0.72f, 0.22f,
                                    (total == 1) ? 0.50f : 0.68f, false);
        }
    }
    if (total >= 3) {
        Entity_ConsumeMarks(targetId, 4);
        Entity_ApplyStatus(targetId, STATUS_BLEED, 2.0f, 3.0f, casterId); /* 6.0 HP Bleed */
        Entity_SetMarkImmune(targetId, 4, 3.0f);

        const Agent *tgt = Entity_GetAgent(targetId);
        if (tgt) {
            Vector3 fp = { tgt->position.x, tgt->position.y + 1.0f, tgt->position.z };
            VFX_SteelGlint_Spawn(fp, (Vector3){ 0.8f, 0.3f, 0.5f }, 1.15f, 0.24f);
            VFX_TenRings_SpawnPulse(fp, (Vector3){ 0.0f, 1.0f, 0.0f }, VFX_TEN_RINGS_HOLY,
                                    1.25f, 0.26f, 0.85f, false);
        }

        if (tier >= VO_HOC_TIER_MINOR_COUNT && casterId >= 0 && casterId < MAX_AGENTS) {
            double now = GetTime();
            if (s_thapHoanLastTime[casterId] <= 0.0 || (now - s_thapHoanLastTime[casterId]) >= 6.0) {
                s_thapHoanLastTime[casterId] = now;
                Entity_RestoreMana(casterId, 8.0f);
                Entity_AddModifier(casterId, 1.20f, 2.0f);
            }
        }
        return true;
    }
    return false;
}

float VoHoc_OnBaoPhaConsume(int casterId, int targetId, int baoPhaSkillIndex, float *outMult) {
    int consumed = Entity_ConsumeMarks(targetId, 4);
    if (consumed > 3) consumed = 3;
    if (outMult) {
        *outMult = 1.0f + 0.12f * (float)consumed;
    }
    float bonusDmg = 0.0f;
    if (consumed >= 3 &&
        VoHoc_GetAgentSetTier(casterId, VH_SET_THAP_HOAN_VU_DIEU) >= VO_HOC_TIER_MAJOR_COUNT) {
        bonusDmg = 10.0f;
        const Agent *tgt = Entity_GetAgent(targetId);
        if (tgt) {
            Vector3 fp = { tgt->position.x, tgt->position.y + 1.05f, tgt->position.z };
            VFX_SteelGlint_Spawn(fp, (Vector3){ 1.0f, 0.2f, 0.0f }, 1.55f, 0.28f);
            VFX_TenRings_SpawnPulse(fp, (Vector3){ 0.0f, 1.0f, 0.0f }, VFX_TEN_RINGS_HOLY,
                                    1.75f, 0.30f, 0.95f, false);
        }
        if (casterId >= 0 && casterId < MAX_AGENTS) {
            double now = GetTime();
            if (s_baoPhaResetLastTime[casterId] <= 0.0 || (now - s_baoPhaResetLastTime[casterId]) >= 10.0) {
                s_baoPhaResetLastTime[casterId] = now;
                float baseCd = Skill_GetCooldown(baoPhaSkillIndex);
                SkillManager_TriggerCooldown(baoPhaSkillIndex, casterId, baseCd * 0.60f);
            }
        }
    }
    return bonusDmg;
}

bool VoHoc_ApplyDryWoodMark(int casterId, int targetId, int stacks) {
    if (stacks <= 0) return false;
    int tier = VoHoc_GetAgentSetTier(casterId, VH_SET_KHO_MOC_KIEM_PHAP);
    float duration = (tier >= VO_HOC_TIER_MINOR_COUNT) ? 6.0f : 4.5f;

    /* Tương Sinh: Thủy (0) -> Mộc (1): consume Water mark for +1 Khô Ấn & +4 Mana */
    int bonus = 0;
    if (Entity_GetMarkStacks(targetId, 0) > 0) {
        Entity_ConsumeMarks(targetId, 0);
        Entity_RestoreMana(casterId, 4.0f);
        bonus = 1;
    }

    int total = Entity_AddMark(targetId, 1, stacks + bonus, 3, duration);
    if (total >= 3) {
        Entity_ConsumeMarks(targetId, 1);
        Entity_ApplyRoot(targetId, 0.95f);
        Entity_ApplyStatus(targetId, STATUS_BLEED, 1.5f, 3.0f, casterId); /* 4.5 HP Bleed */
        Entity_SetMarkImmune(targetId, 1, 3.0f);

        const Agent *tgt = Entity_GetAgent(targetId);
        if (tgt) {
            VFX_FoliageSpawnParams lp = VFX_FoliageSpawnParams_Default();
            lp.kind            = BOTANICAL_KIND_LEAF;
            lp.leafShape       = WOOD_LEAF_SHAPE_MAPLE;
            lp.style           = WOOD_VINE_STYLE_GOLDEN_AMBER;
            lp.origin          = (Vector3){ tgt->position.x, tgt->position.y + 0.65f, tgt->position.z };
            lp.radius          = 0.55f;
            lp.count           = 12;
            lp.attached        = false;
            lp.initialVelocity = (Vector3){ 0.0f, 1.4f, 0.0f };
            lp.velocitySpread  = 1.5f;
            lp.mass            = 0.0f;
            lp.size            = 0.12f;
            lp.growth          = 1.0f;
            lp.lifetime        = 2.6f;
            lp.bodyMaterial    = BODY_LAMINA_LEAF_DRY;
            VFX_FoliageSystem_SpawnCluster(&lp);
        }

        if (tier >= VO_HOC_TIER_MINOR_COUNT && casterId >= 0 && casterId < MAX_AGENTS) {
            double now = GetTime();
            if (s_khoMocLastTime[casterId] <= 0.0 || (now - s_khoMocLastTime[casterId]) >= 6.0) {
                s_khoMocLastTime[casterId] = now;
                Entity_RestoreMana(casterId, 8.0f);
                Entity_AddModifier(casterId, 1.18f, 2.0f);
            }
        }
        return true;
    }
    return false;
}

float VoHoc_OnTruyThienConsume(int casterId, int targetId, int truyThienSkillIndex, float *outMult) {
    int consumed = Entity_ConsumeMarks(targetId, 1);
    if (consumed > 3) consumed = 3;
    if (outMult) {
        *outMult = 1.0f + 0.10f * (float)consumed;
    }
    float bonusDmg = 0.0f;
    if (consumed >= 3 &&
        VoHoc_GetAgentSetTier(casterId, VH_SET_KHO_MOC_KIEM_PHAP) >= VO_HOC_TIER_MAJOR_COUNT) {
        bonusDmg = 10.0f;
        if (casterId >= 0 && casterId < MAX_AGENTS) {
            double now = GetTime();
            if (s_truyThienResetLastTime[casterId] <= 0.0 || (now - s_truyThienResetLastTime[casterId]) >= 10.0) {
                s_truyThienResetLastTime[casterId] = now;
                float baseCd = Skill_GetCooldown(truyThienSkillIndex);
                SkillManager_TriggerCooldown(truyThienSkillIndex, casterId, baseCd * 0.60f);
            }
        }
    }
    return bonusDmg;
}
