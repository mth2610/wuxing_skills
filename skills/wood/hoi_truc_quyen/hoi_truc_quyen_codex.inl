/* Hồi Trúc Quyền — flex green bamboo against the body, release, then recoil.
 * Every strike lays one Trúc Ấn. Three knots bind for 0.45 s (1.2 UL each).
 * The effect amounts below also drive the actual contact event. */
{
    "DOT_TRUC_CHI", "Đột Trúc Chỉ", VH_SET_HOI_TRUC_QUYEN, 1, VH_ROLE_STRIKE,
    4, 2.1f, 0.16f, VH_RANGE_MELEE, VH_HIT_MELEE, VH_SHAPE_SINGLE, false, 1, 1, 14,
    {{VH_FX_DMG, VH_TGT_ENEMY, 14}, {VH_FX_TRUC_MARK, VH_TGT_ENEMY, 1}}, 2, 1
},
{
    "TAO_DIEP_CUOC", "Tảo Diệp Cước", VH_SET_HOI_TRUC_QUYEN, 1, VH_ROLE_STRIKE,
    6, 4, 0.34f, VH_RANGE_MELEE, VH_HIT_MELEE, VH_SHAPE_CONE, false, 1, 1, 13,
    {{VH_FX_DMG, VH_TGT_ENEMY, 13}, {VH_FX_SLOW, VH_TGT_ENEMY, 0.30f * 1.4f},
     {VH_FX_TRUC_MARK, VH_TGT_ENEMY, 1}}, 3, 2
},
{
    "CAU_TRUC_THU", "Câu Trúc Thủ", VH_SET_HOI_TRUC_QUYEN, 1, VH_ROLE_STRIKE,
    4, 4, 0.38f, VH_RANGE_MELEE, VH_HIT_MELEE, VH_SHAPE_SINGLE, false, 1, 1, 16,
    {{VH_FX_DMG, VH_TGT_ENEMY, 16}, {VH_FX_PULL, VH_TGT_ENEMY, 2},
     {VH_FX_TRUC_MARK, VH_TGT_ENEMY, 1}}, 3, 2
},
{
    "BAT_SAO_TRUU", "Bật Sao Trửu", VH_SET_HOI_TRUC_QUYEN, 1, VH_ROLE_STRIKE,
    4, 5, 0.32f, VH_RANGE_MELEE, VH_HIT_MELEE, VH_SHAPE_SINGLE, false, 1, 1, 20,
    {{VH_FX_DMG, VH_TGT_ENEMY, 20}, {VH_FX_LAUNCH, VH_TGT_ENEMY, 0.60f},
     {VH_FX_TRUC_MARK, VH_TGT_ENEMY, 1}}, 3, 2
},
{
    "SONG_CAN_PHACH", "Song Cán Phách", VH_SET_HOI_TRUC_QUYEN, 1, VH_ROLE_STRIKE,
    12, 8, 0.65f, VH_RANGE_MELEE, VH_HIT_MELEE, VH_SHAPE_CONE, false, 1, 1, 27,
    {{VH_FX_DMG, VH_TGT_ENEMY, 27}, {VH_FX_KB, VH_TGT_ENEMY, 4},
     {VH_FX_TRUC_MARK, VH_TGT_ENEMY, 1}}, 3, 3
},
{
    "KHEP_PHEN_THU", "Khép Phên Thủ", VH_SET_HOI_TRUC_QUYEN, 1, VH_ROLE_SUPPORT,
    5, 4, 0.12f, VH_RANGE_SELF, VH_HIT_SELF, VH_SHAPE_NONE, false, 1, 1, 0,
    {{VH_FX_SHIELD, VH_TGT_ALLY, 21}}, 1, 1
},
{
    "THOAT_TROC_BO", "Thoát Tróc Bộ", VH_SET_HOI_TRUC_QUYEN, 1, VH_ROLE_SUPPORT,
    4, 4, 0.10f, VH_RANGE_SELF, VH_HIT_SELF, VH_SHAPE_NONE, false, 1, 1, 0,
    {{VH_FX_CLEANSE, VH_TGT_ONCE, 1}, {VH_FX_HEAL, VH_TGT_ALLY, 6}}, 2, 1
},
