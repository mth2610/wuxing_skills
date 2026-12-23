// character/appearance_recipe.c
#include "character/appearance_recipe.h"

static const AppearanceSwatch kSkinTones[APPEARANCE_SKIN_TONE_COUNT] = {
    { "Sáng Ngọc", { 255, 248, 242, 255 } },
    { "Vàng Ấm",   { 252, 236, 218, 255 } },
    { "Mật Ong",   { 238, 212, 184, 255 } },
    { "Rám Nắng",  { 218, 188, 158, 255 } },
    { "Bánh Mật",  { 196, 166, 138, 255 } },
};

static const AppearanceSwatch kHairColors[APPEARANCE_HAIR_COLOR_COUNT] = {
    { "Huyền Mặc", { 255, 255, 255, 255 } }, // WHITE = keep original dark-ink hair texture
    { "Nâu Hạt Dẻ",{ 168, 108,  68, 255 } },
    { "Nâu Gụ",    { 134,  64,  46, 255 } },
    { "Hắc Lam",   {  64,  92, 160, 255 } },
    { "Muối Tiêu", { 176, 180, 188, 255 } },
    { "Bạc Sương", { 245, 248, 255, 255 } }, // paired with neutral bright strand base for true silver
};

static const char *const kMorphLabelsVN[FACE_MORPH_COUNT] = {
    "Rộng mặt",
    "Quai hàm",
    "Cằm",
    "Gò má",
    "Cỡ mắt",
    "Đuôi mắt",
    "Dài mũi",
    "Rộng mũi",
    "Khóe miệng",
    "Chân mày",
    "Tuổi tác"
};

static const AppearanceHeadArchetype kMaleHeads[APPEARANCE_HEAD_PER_SEX] = {
    { "head_m_youth",    "Thiếu Niên" },
    { "head_m_scholar",  "Thư Sinh" },
    { "head_m_hero",     "Đại Hiệp" },
    { "head_m_wanderer", "Lãng Tử" },
    { "head_m_rugged",   "Tráng Hán" },
    { "head_m_elder",    "Bô Lão" },
};

static const AppearanceHeadArchetype kFemaleHeads[APPEARANCE_HEAD_PER_SEX] = {
    { "head_f_maiden",   "Thiếu Nữ" },
    { "head_f_noble",    "Khuê Tú" },
    { "head_f_heroine",  "Nữ Hiệp" },
    { "head_f_village",  "Thôn Nữ" },
    { "head_f_cold",     "Lãnh Diễm" },
    { "head_f_elder",    "Bà Lão" },
};

static const AppearancePresetDef kMalePresets[APPEARANCE_PRESET_PER_SEX] = {
    { "thieu_hiep", "Thiếu Hiệp", "head_m_hero",     "toc_mh_duoi_ngua",     "", "",                1, 0, FACE_DETAIL_NONE,      {{ 0.0f,  0.1f,  0.0f,  0.1f,  0.1f,  0.15f,  0.0f,  0.0f,  0.0f,  0.0f,  0.0f }} },
    { "thon_dan",   "Thôn Dân",   "head_m_rugged",   "toc_mh_ngan_tu_nhien", "", "",                3, 0, FACE_DETAIL_WEATHERED, {{ 0.2f,  0.3f,  0.0f,  0.1f,  0.0f,  0.0f,   0.1f,  0.15f, 0.1f, -0.1f,  0.1f }} },
    { "thu_sinh",   "Thư Sinh",   "head_m_scholar",  "toc_mh_ngan_thu_sinh", "", "",                0, 0, FACE_DETAIL_NONE,      {{-0.25f,-0.25f, 0.1f,  0.0f,  0.15f, 0.1f,  -0.05f,-0.1f,  0.0f,  0.15f, 0.0f }} },
    { "lang_tu",    "Lãng Tử",    "head_m_wanderer", "toc_mh_lang_tu",       "", "rau_lang_tu",     2, 1, FACE_DETAIL_SCAR,      {{ 0.0f,  0.2f,  0.15f, 0.25f,-0.1f,  0.25f,  0.1f,  0.0f, -0.1f, -0.15f, 0.15f }} },
    { "tuong_quan", "Tướng Quân", "head_m_rugged",   "toc_mh_bui_co_trang",  "", "rau_quai_non",    3, 0, FACE_DETAIL_WEATHERED, {{ 0.35f, 0.55f, 0.1f,  0.2f, -0.1f,  0.1f,   0.15f, 0.2f,  0.15f,-0.25f, 0.25f }} },
    { "bo_lao",     "Bô Lão",     "head_m_elder",    "toc_mh_bui_co_trang",  "", "rau_tien_ong",    3, 5, FACE_DETAIL_ELDER,     {{-0.1f, -0.15f, 0.1f, -0.2f, -0.2f, -0.15f,  0.2f,  0.1f,  0.0f, -0.1f,  0.75f }} },
};

static const AppearancePresetDef kFemalePresets[APPEARANCE_PRESET_PER_SEX] = {
    { "nu_hiep",    "Nữ Hiệp",    "head_f_maiden",   "toc_mh_duoi_ngua",     "", "",                0, 0, FACE_DETAIL_BLUSH,     {{-0.15f,-0.2f,  0.05f, 0.15f, 0.2f,  0.2f,  -0.05f,-0.1f,  0.0f,  0.1f,  0.0f }} },
    { "thon_nu",    "Thôn Nữ",    "head_f_village",  "toc_mh_hai_bim",       "", "",                1, 0, FACE_DETAIL_BLUSH,     {{ 0.1f, -0.1f,  0.0f,  0.1f,  0.25f, 0.05f, -0.1f, -0.05f, 0.15f, 0.05f, 0.0f }} },
    { "phuong_mi",  "Phượng Mi",  "head_f_cold",     "toc_mh_van_bui_cao",   "", "",                0, 3, FACE_DETAIL_NONE,      {{-0.2f, -0.25f, 0.15f, 0.3f,  0.1f,  0.4f,   0.05f,-0.15f,-0.05f, 0.2f,  0.0f }} },
    { "thanh_tu",   "Thanh Tú",   "head_f_noble",    "toc_mh_dai_thuot_tha", "", "",                0, 1, FACE_DETAIL_NONE,      {{-0.2f, -0.2f,  0.0f,  0.0f,  0.3f,  0.0f,  -0.1f, -0.1f,  0.05f, 0.1f,  0.0f }} },
    { "anh_khi",    "Anh Khí",    "head_f_heroine",  "toc_mh_lang_tu",       "", "",                2, 0, FACE_DETAIL_SCAR,      {{ 0.0f,  0.1f,  0.1f,  0.2f,  0.0f,  0.3f,   0.1f,  0.0f, -0.1f, -0.15f, 0.05f }} },
    { "ba_lao",     "Bà Lão",     "head_f_elder",    "toc_mh_bui_co_trang",  "", "",                2, 5, FACE_DETAIL_ELDER,     {{ 0.15f, 0.0f, -0.05f,-0.15f,-0.15f,-0.15f,  0.1f,  0.1f,  0.1f, -0.1f,  0.65f }} },
};

const AppearanceSwatch *Appearance_GetSkinTone(int idx) {
    if (idx < 0 || idx >= APPEARANCE_SKIN_TONE_COUNT) idx = 0;
    return &kSkinTones[idx];
}

const AppearanceSwatch *Appearance_GetHairColor(int idx) {
    if (idx < 0 || idx >= APPEARANCE_HAIR_COLOR_COUNT) idx = 0;
    return &kHairColors[idx];
}

const AppearancePresetDef *Appearance_GetPreset(bool isFemale, int idx) {
    if (idx < 0 || idx >= APPEARANCE_PRESET_PER_SEX) idx = 0;
    return isFemale ? &kFemalePresets[idx] : &kMalePresets[idx];
}

const AppearanceHeadArchetype *Appearance_GetHeadArchetype(bool isFemale, int idx) {
    if (idx < 0 || idx >= APPEARANCE_HEAD_PER_SEX) idx = 0;
    return isFemale ? &kFemaleHeads[idx] : &kMaleHeads[idx];
}

const char *Appearance_GetMorphLabelVN(int channel) {
    if (channel < 0 || channel >= FACE_MORPH_COUNT) return "";
    return kMorphLabelsVN[channel];
}

void Appearance_ApplyToInstance(ModularInstance *inst, int skinToneIdx, int hairColorIdx,
                                int faceDetailId, const float *morphWeights, int morphCount) {
    if (!inst) return;
    Color skin = Appearance_GetSkinTone(skinToneIdx)->color;
    Color hair = Appearance_GetHairColor(hairColorIdx)->color;
    ModularInstance_SetSlotTint(inst, MODULAR_SLOT_BASE_BODY, skin);
    ModularInstance_SetSlotTint(inst, MODULAR_SLOT_HAIR, hair);
    ModularInstance_SetSlotTint(inst, MODULAR_SLOT_EYEBROWS, hair);
    ModularInstance_SetSlotTint(inst, MODULAR_SLOT_BEARD, hair);
    ModularInstance_SetFaceDetail(inst, faceDetailId);
    ModularInstance_SetFaceMorphWeights(inst, morphWeights, morphCount);
}
