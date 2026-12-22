    {
        .skillName = "TVQ_DAN_LUU", .displayName = "Dẫn Lưu",
        .setId = VH_SET_TRIEU_VU_QUYEN, .element = 0, .role = VH_ROLE_STRIKE,
        .mana = 5.0f, .cooldown = 2.5f, .castSecs = 0.22f,
        .range = VH_RANGE_MELEE, .hit = VH_HIT_MELEE, .shape = VH_SHAPE_SINGLE,
        .uptimeEnemy = 1.0f, .uptimeAlly = 1.0f, .baseDamage = 16.0f,
        .fx = {
            { VH_FX_DMG, VH_TGT_ENEMY, 16.00f },
            { VH_FX_SLOW, VH_TGT_ENEMY, 0.20f },
        },
        .fxCount = 2, .vfxTier = 1
    },
    {
        .skillName = "TVQ_HOI_LAN", .displayName = "Hồi Lan",
        .setId = VH_SET_TRIEU_VU_QUYEN, .element = 0, .role = VH_ROLE_STRIKE,
        .mana = 7.0f, .cooldown = 4.3f, .castSecs = 0.34f,
        .range = VH_RANGE_MID, .hit = VH_HIT_WAVE, .shape = VH_SHAPE_SMALL,
        .uptimeEnemy = 1.0f, .uptimeAlly = 1.0f, .baseDamage = 15.0f,
        .fx = {
            { VH_FX_DMG, VH_TGT_ENEMY, 15.00f },
            { VH_FX_PULL, VH_TGT_ENEMY, 1.65f },
            { VH_FX_FROST_MARK, VH_TGT_ENEMY, 1.00f },
        },
        .fxCount = 3, .vfxTier = 2
    },
    {
        .skillName = "TVQ_TAO_TRIEU", .displayName = "Tảo Triều",
        .setId = VH_SET_TRIEU_VU_QUYEN, .element = 0, .role = VH_ROLE_STRIKE,
        .mana = 8.0f, .cooldown = 4.8f, .castSecs = 0.38f,
        .range = VH_RANGE_MELEE, .hit = VH_HIT_MELEE, .shape = VH_SHAPE_CONE,
        .uptimeEnemy = 1.0f, .uptimeAlly = 1.0f, .baseDamage = 18.0f,
        .fx = {
            { VH_FX_DMG, VH_TGT_ENEMY, 18.00f },
            { VH_FX_SLOW, VH_TGT_ENEMY, 0.40f },
        },
        .fxCount = 2, .vfxTier = 2
    },
    {
        .skillName = "TVQ_XUYEN_HA", .displayName = "Xuyên Hà",
        .setId = VH_SET_TRIEU_VU_QUYEN, .element = 0, .role = VH_ROLE_STRIKE,
        .mana = 9.0f, .cooldown = 5.3f, .castSecs = 0.46f,
        .range = VH_RANGE_MID, .hit = VH_HIT_WAVE, .shape = VH_SHAPE_LINE,
        .uptimeEnemy = 1.0f, .uptimeAlly = 1.0f, .baseDamage = 22.5f,
        .fx = {
            { VH_FX_DMG, VH_TGT_ENEMY, 22.50f },
            { VH_FX_FROST_MARK, VH_TGT_ENEMY, 1.00f },
        },
        .fxCount = 2, .vfxTier = 2
    },
    {
        .skillName = "TVQ_HAI_TRIEU", .displayName = "Hải Triều",
        .setId = VH_SET_TRIEU_VU_QUYEN, .element = 0, .role = VH_ROLE_STRIKE,
        .mana = 12.0f, .cooldown = 8.2f, .castSecs = 0.62f,
        .range = VH_RANGE_MID, .hit = VH_HIT_WAVE, .shape = VH_SHAPE_CONE,
        .uptimeEnemy = 1.0f, .uptimeAlly = 1.0f, .baseDamage = 27.0f,
        .fx = {
            { VH_FX_DMG, VH_TGT_ENEMY, 27.00f },
            { VH_FX_KB, VH_TGT_ENEMY, 2.00f },
            { VH_FX_FROST_MARK, VH_TGT_ENEMY, 1.00f },
        },
        .fxCount = 3, .vfxTier = 3
    },
    {
        .skillName = "TVQ_HU_THUY", .displayName = "Hư Thủy",
        .setId = VH_SET_TRIEU_VU_QUYEN, .element = 0, .role = VH_ROLE_SUPPORT,
        .mana = 6.0f, .cooldown = 3.0f, .castSecs = 0.28f,
        .range = VH_RANGE_SELF, .hit = VH_HIT_SELF, .shape = VH_SHAPE_NONE,
        .uptimeEnemy = 1.0f, .uptimeAlly = 1.0f, .baseDamage = 0.0f,
        .fx = {
            { VH_FX_SHIELD, VH_TGT_ALLY, 19.00f },
        },
        .fxCount = 1, .vfxTier = 1
    },
    {
        .skillName = "TVQ_LOC_VU", .displayName = "Lộc Vũ",
        .setId = VH_SET_TRIEU_VU_QUYEN, .element = 0, .role = VH_ROLE_SUPPORT,
        .mana = 9.0f, .cooldown = 6.0f, .castSecs = 0.50f,
        .range = VH_RANGE_SELF, .hit = VH_HIT_SELF, .shape = VH_SHAPE_NONE,
        .uptimeEnemy = 1.0f, .uptimeAlly = 1.0f, .baseDamage = 0.0f,
        .fx = {
            { VH_FX_CLEANSE, VH_TGT_ONCE, 1.00f },
            { VH_FX_HEAL, VH_TGT_ALLY, 18.00f },
        },
        .fxCount = 2, .vfxTier = 1
    },
