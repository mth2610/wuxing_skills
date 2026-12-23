// ui/ui_char_create.c
// Live 3D Character Creation — "Where Winds Meet" Open-Stage Ink-Wash Aesthetic.
#include "ui/ui_char_create.h"
#include "ui/ui.h"
#include "ui/ui_theme.h"
#include "character/appearance_recipe.h"
#include "character/modular_character.h"
#include "character/player_profile.h"
#include "character/wardrobe_system.h"
#include "core/surface_material.h"
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAX_HAIR_CHOICES 32
#define MAX_HEAD_CHOICES 24

static const char *const kEyebrowChoices[] = {
    "", "long_may_kiem_mi", "long_may_tuong_quan", "long_may_thu_sinh",
    "long_may_dao_nhan", "long_may_lieu_diep", "long_may_phuong_vi"
};
static const char *const kEyebrowLabels[] = {
    "Mày Gốc (Tự Nhiên)", "Kiếm Mi", "Tướng Quân Mi", "Thư Sinh Mi",
    "Đạo Nhân Mi", "Liễu Diệp Mi", "Phượng Vĩ Mi"
};
static const int kEyebrowCount = 7;

static const char *const kBeardChoices[] = {
    "", "rau_lang_tu", "rau_kiem_khach", "rau_tam_chom",
    "rau_quai_non_ngan", "rau_quai_non", "rau_son_duong", "rau_tien_ong"
};
static const char *const kBeardLabels[] = {
    "Không Râu", "Lãng Tử Nhẹ", "Kiếm Khách", "Tam Chòm",
    "Quai Nón Ngắn", "Quai Nón", "Sơn Dương", "Trường Tu"
};
static const int kBeardCount = 8;

static const char *const kNameSuggestions[4] = {
    "A Bá", "Thanh Phong", "Minh Nguyệt", "Lâm An"
};

static char            s_hairIds[MAX_HAIR_CHOICES][WARDROBE_ID_MAX_LEN];
static char            s_hairLabels[MAX_HAIR_CHOICES][WARDROBE_NAME_MAX_LEN];
static int             s_hairCount = 1;
static char            s_headIds[MAX_HEAD_CHOICES][WARDROBE_ID_MAX_LEN];
static char            s_headLabels[MAX_HEAD_CHOICES][WARDROBE_NAME_MAX_LEN];
static int             s_headCount = 1;
static int             s_lightMood = 0; // 0 = Sáng, 1 = Hoàng Hôn, 2 = Đêm Trăng

static bool            s_initialized = false;
static bool            s_allowBack = true;
static bool            s_nameFocused = true;
static bool            s_closeUp = false;
static int             s_subTab = 0; // 0 = Diện Mạo, 1 = Tạo Hình Ngũ Quan
static char            s_nameBuf[PLAYER_NAME_MAX_LEN] = PLAYER_DEFAULT_NAME;
static PlayerGender    s_gender = PLAYER_GENDER_MALE;
static int             s_presetIdx = 0;
static int             s_headIdx = 0;
static int             s_hairIdx = 0;
static int             s_eyebrowIdx = 0;
static int             s_beardIdx = 0;
static int             s_skinToneIdx = 1;
static int             s_hairColorIdx = 0;
static int             s_faceDetailId = FACE_DETAIL_NONE;
static float           s_morphs[FACE_MORPH_COUNT];
static int             s_draggingSlider = -1;

static float           s_previewYaw = 0.22f;
static bool            s_isDragging = false;
static float           s_dragStartX = 0.0f;
static float           s_dragStartYaw = 0.0f;
static float           s_camDist = 3.55f;
static float           s_camTargetY = 0.90f;
static float           s_camPosY = 1.18f;
static float           s_camOffsetX = 0.72f;
static float           s_elapsed = 0.0f;

static PlayerWardrobe  s_previewWardrobe = {0};
static ModularInstance s_previewInst = {0};
static bool            s_previewReady = false;

static void RebuildHairCatalog(void) {
    s_hairCount = 0;
    s_hairIds[0][0] = '\0';
    strncpy(s_hairLabels[0], "Tóc Ngắn (Mặc Định)", WARDROBE_NAME_MAX_LEN - 1);
    s_hairCount = 1;

    s_headCount = 0;
    s_headIds[0][0] = '\0';
    strncpy(s_headLabels[0], "Tự Nhiên (Mặc Định)", WARDROBE_NAME_MAX_LEN - 1);
    s_headCount = 1;

    int total = Wardrobe_GetCatalogCount();
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < total; ++i) {
            const WardrobeCatalogItem *it = Wardrobe_GetCatalogItemByIndex(i);
            if (!it) continue;
            if (it->slot == MODULAR_SLOT_HAIR && s_hairCount < MAX_HAIR_CHOICES) {
                bool isMh = (strncmp(it->id, "toc_mh_", 7) == 0);
                if ((pass == 0 && !isMh) || (pass == 1 && isMh)) continue;
                strncpy(s_hairIds[s_hairCount], it->id, WARDROBE_ID_MAX_LEN - 1);
                s_hairIds[s_hairCount][WARDROBE_ID_MAX_LEN - 1] = '\0';
                strncpy(s_hairLabels[s_hairCount], it->name[0] ? it->name : it->id, WARDROBE_NAME_MAX_LEN - 1);
                s_hairLabels[s_hairCount][WARDROBE_NAME_MAX_LEN - 1] = '\0';
                s_hairCount++;
            } else if (pass == 0 && it->slot == MODULAR_SLOT_HEAD && s_headCount < MAX_HEAD_CHOICES) {
                strncpy(s_headIds[s_headCount], it->id, WARDROBE_ID_MAX_LEN - 1);
                s_headIds[s_headCount][WARDROBE_ID_MAX_LEN - 1] = '\0';
                strncpy(s_headLabels[s_headCount], it->name[0] ? it->name : it->id, WARDROBE_NAME_MAX_LEN - 1);
                s_headLabels[s_headCount][WARDROBE_NAME_MAX_LEN - 1] = '\0';
                s_headCount++;
            }
        }
    }
}

static int FindHeadIdx(const char *id) {
    if (!id || !id[0]) return 0;
    for (int i = 0; i < s_headCount; ++i) if (strcmp(s_headIds[i], id) == 0) return i;
    return 0;
}

static int FindHairIdx(const char *id) {
    if (!id || !id[0]) return 0;
    for (int i = 0; i < s_hairCount; ++i) if (strcmp(s_hairIds[i], id) == 0) return i;
    return 0;
}

static int FindConstIdx(const char *const *arr, int count, const char *id) {
    if (!id) id = "";
    for (int i = 0; i < count; ++i) if (strcmp(arr[i], id) == 0) return i;
    return 0;
}

static void EnsurePreviewInstance(void) {
    RebuildHairCatalog();
    if (!s_previewReady) {
        PlayerWardrobe_Init(&s_previewWardrobe, "char_create_preview");
        ModularInstance_Init(&s_previewInst, MODULAR_TIER_HERO);
        s_previewInst.useUniqueGpuBuffers = true;
        s_previewInst.position = (Vector3){ 0.0f, 0.0f, 0.0f };
        s_previewInst.scale = 1.0f;
        s_previewInst.tint = WHITE;
        s_previewReady = true;
    }
    PlayerWardrobe_UnlockItem(&s_previewWardrobe, "male_body");
    PlayerWardrobe_UnlockItem(&s_previewWardrobe, "female_body");
    PlayerWardrobe_UnlockItem(&s_previewWardrobe, "ao_so_nhap_nam");
    PlayerWardrobe_UnlockItem(&s_previewWardrobe, "quan_so_nhap_1");
    for (int i = 1; i < s_headCount; ++i) PlayerWardrobe_UnlockItem(&s_previewWardrobe, s_headIds[i]);
    for (int i = 1; i < s_hairCount; ++i) PlayerWardrobe_UnlockItem(&s_previewWardrobe, s_hairIds[i]);
    for (int i = 1; i < kEyebrowCount; ++i) PlayerWardrobe_UnlockItem(&s_previewWardrobe, kEyebrowChoices[i]);
    for (int i = 1; i < kBeardCount; ++i) PlayerWardrobe_UnlockItem(&s_previewWardrobe, kBeardChoices[i]);
}

static void SyncPreviewAppearance(void) {
    EnsurePreviewInstance();
    const char *bodyId = (s_gender == PLAYER_GENDER_FEMALE) ? "female_body" : "male_body";
    PlayerWardrobe_Unequip(&s_previewWardrobe, MODULAR_SLOT_FULL_OUTFIT);
    PlayerWardrobe_Unequip(&s_previewWardrobe, MODULAR_SLOT_WEAPON_R);
    PlayerWardrobe_Unequip(&s_previewWardrobe, MODULAR_SLOT_WEAPON_L);
    PlayerWardrobe_Unequip(&s_previewWardrobe, MODULAR_SLOT_MASK);
    PlayerWardrobe_Unequip(&s_previewWardrobe, MODULAR_SLOT_HEADGEAR);
    PlayerWardrobe_Unequip(&s_previewWardrobe, MODULAR_SLOT_BACK);

    PlayerWardrobe_Equip(&s_previewWardrobe, bodyId);
    PlayerWardrobe_Equip(&s_previewWardrobe, "ao_so_nhap_nam");
    PlayerWardrobe_Equip(&s_previewWardrobe, "quan_so_nhap_1");

    if (s_headIds[s_headIdx][0] != '\0') PlayerWardrobe_Equip(&s_previewWardrobe, s_headIds[s_headIdx]);
    else PlayerWardrobe_Unequip(&s_previewWardrobe, MODULAR_SLOT_HEAD);

    if (s_hairIds[s_hairIdx][0] != '\0') PlayerWardrobe_Equip(&s_previewWardrobe, s_hairIds[s_hairIdx]);
    else PlayerWardrobe_Unequip(&s_previewWardrobe, MODULAR_SLOT_HAIR);

    if (kEyebrowChoices[s_eyebrowIdx][0] != '\0') PlayerWardrobe_Equip(&s_previewWardrobe, kEyebrowChoices[s_eyebrowIdx]);
    else PlayerWardrobe_Unequip(&s_previewWardrobe, MODULAR_SLOT_EYEBROWS);

    if (kBeardChoices[s_beardIdx][0] != '\0') PlayerWardrobe_Equip(&s_previewWardrobe, kBeardChoices[s_beardIdx]);
    else PlayerWardrobe_Unequip(&s_previewWardrobe, MODULAR_SLOT_BEARD);

    PlayerWardrobe_ApplyToInstance(&s_previewWardrobe, &s_previewInst);
    Appearance_ApplyToInstance(&s_previewInst, s_skinToneIdx, s_hairColorIdx,
                               s_faceDetailId, s_morphs, FACE_MORPH_COUNT);
}

static void ApplyPreset(int idx) {
    if (idx < 0 || idx >= APPEARANCE_PRESET_PER_SEX) idx = 0;
    s_presetIdx = idx;
    const AppearancePresetDef *p = Appearance_GetPreset(s_gender == PLAYER_GENDER_FEMALE, idx);
    s_headIdx = FindHeadIdx(p->headId);
    s_hairIdx = FindHairIdx(p->hairId);
    s_eyebrowIdx = FindConstIdx(kEyebrowChoices, kEyebrowCount, p->eyebrowId);
    s_beardIdx = FindConstIdx(kBeardChoices, kBeardCount, p->beardId);
    s_skinToneIdx = p->skinToneIdx;
    s_hairColorIdx = p->hairColorIdx;
    s_faceDetailId = p->faceDetailId;
    memcpy(s_morphs, p->morphs.weights, sizeof(s_morphs));
    SyncPreviewAppearance();
}

void UI_CharCreate_Open(bool allowBack) {
    WuxiaUI_Init();
    s_allowBack = allowBack;
    s_initialized = true;
    s_nameFocused = true;
    s_closeUp = false;
    s_subTab = 0;
    s_isDragging = false;
    s_draggingSlider = -1;
    s_previewYaw = 0.22f;
    s_camDist = 3.55f;
    s_camTargetY = 0.90f;
    s_camPosY = 1.18f;
    s_elapsed = 0.0f;

    const PlayerProfile *prof = PlayerProfile_GetGlobal();
    const char *curName = (prof && prof->playerName[0]) ? prof->playerName : PLAYER_DEFAULT_NAME;
    strncpy(s_nameBuf, curName, sizeof(s_nameBuf) - 1);
    s_nameBuf[sizeof(s_nameBuf) - 1] = '\0';
    s_gender = (prof && prof->playerGender == PLAYER_GENDER_FEMALE)
        ? PLAYER_GENDER_FEMALE : PLAYER_GENDER_MALE;
    s_presetIdx = (prof && prof->facePreset < APPEARANCE_PRESET_PER_SEX) ? (int)prof->facePreset : 0;

    EnsurePreviewInstance();
    ApplyPreset(s_presetIdx);
    if (prof && prof->setupCompleted) {
        if (prof->skinToneIdx < APPEARANCE_SKIN_TONE_COUNT) s_skinToneIdx = (int)prof->skinToneIdx;
        if (prof->hairColorIdx < APPEARANCE_HAIR_COLOR_COUNT) s_hairColorIdx = (int)prof->hairColorIdx;
        if (prof->faceDetailId < FACE_DETAIL_COUNT) s_faceDetailId = (int)prof->faceDetailId;
        memcpy(s_morphs, prof->faceMorphs, sizeof(s_morphs));
        const PlayerWardrobe *gw = Wardrobe_GetGlobalPlayer();
        if (gw && gw->equippedIds[MODULAR_SLOT_HEAD][0] != '\0')
            s_headIdx = FindHeadIdx(gw->equippedIds[MODULAR_SLOT_HEAD]);
        SyncPreviewAppearance();
    }
}

void UI_CharCreate_Close(void) {
    s_isDragging = false;
    s_draggingSlider = -1;
}

void UI_CharCreate_Shutdown(void) {
    if (s_previewReady) {
        ModularInstance_ReleaseRenderCache(&s_previewInst);
        s_previewReady = false;
    }
}

void UI_CharCreate_DebugSetView(bool isFemale, const char *hairId, int hairColorIdx,
                                bool closeUp, float yaw, int lightMood) {
    if (!s_initialized) UI_CharCreate_Open(true);
    s_gender = isFemale ? PLAYER_GENDER_FEMALE : PLAYER_GENDER_MALE;
    s_headIdx = 0;
    s_eyebrowIdx = 0;
    s_beardIdx = 0;
    s_faceDetailId = FACE_DETAIL_NONE;
    s_skinToneIdx = isFemale ? 0 : 1;
    s_hairColorIdx = (hairColorIdx >= 0 && hairColorIdx < APPEARANCE_HAIR_COLOR_COUNT) ? hairColorIdx : 0;
    memset(s_morphs, 0, sizeof(s_morphs));
    s_hairIdx = FindHairIdx(hairId);
    s_closeUp = closeUp;
    s_previewYaw = yaw;
    s_lightMood = (lightMood >= 0 && lightMood <= 2) ? lightMood : 0;
    s_camDist = closeUp ? 1.34f : 3.55f;
    s_camTargetY = closeUp ? 1.62f : 0.90f;
    s_camPosY = closeUp ? 1.59f : 1.18f;
    s_camOffsetX = closeUp ? 0.24f : 0.72f;
    SyncPreviewAppearance();
}

void UI_CharCreate_DebugSetGroom(const char *eyebrowId, const char *beardId) {
    if (!s_initialized) UI_CharCreate_Open(true);
    s_eyebrowIdx = FindConstIdx(kEyebrowChoices, kEyebrowCount, eyebrowId);
    s_beardIdx   = FindConstIdx(kBeardChoices, kBeardCount, beardId);
    SyncPreviewAppearance();
}

static void CommitSelectionToGlobals(void) {
    PlayerProfile_ResetNewJourney();
    PlayerProfile_ApplyIdentity(s_nameBuf, s_gender, (uint8_t)s_presetIdx);
    PlayerProfile_ApplyAppearance((uint8_t)s_skinToneIdx, (uint8_t)s_hairColorIdx,
                                  (uint8_t)s_faceDetailId, s_morphs, FACE_MORPH_COUNT);

    PlayerWardrobe *gw = Wardrobe_GetGlobalPlayer();
    if (gw) {
        const char *bodyId = (s_gender == PLAYER_GENDER_FEMALE) ? "female_body" : "male_body";
        PlayerWardrobe_UnlockItem(gw, bodyId);
        PlayerWardrobe_UnlockItem(gw, "ao_so_nhap_nam");
        PlayerWardrobe_UnlockItem(gw, "quan_so_nhap_1");
        if (s_headIds[s_headIdx][0] != '\0') PlayerWardrobe_UnlockItem(gw, s_headIds[s_headIdx]);
        if (s_hairIds[s_hairIdx][0] != '\0') PlayerWardrobe_UnlockItem(gw, s_hairIds[s_hairIdx]);
        if (kEyebrowChoices[s_eyebrowIdx][0] != '\0') PlayerWardrobe_UnlockItem(gw, kEyebrowChoices[s_eyebrowIdx]);
        if (kBeardChoices[s_beardIdx][0] != '\0') PlayerWardrobe_UnlockItem(gw, kBeardChoices[s_beardIdx]);

        PlayerWardrobe_Unequip(gw, MODULAR_SLOT_FULL_OUTFIT);
        PlayerWardrobe_Unequip(gw, MODULAR_SLOT_WEAPON_R);
        PlayerWardrobe_Unequip(gw, MODULAR_SLOT_WEAPON_L);
        PlayerWardrobe_Unequip(gw, MODULAR_SLOT_MASK);
        PlayerWardrobe_Unequip(gw, MODULAR_SLOT_HEADGEAR);
        PlayerWardrobe_Unequip(gw, MODULAR_SLOT_BACK);
        PlayerWardrobe_Unequip(gw, MODULAR_SLOT_WAIST);
        PlayerWardrobe_Unequip(gw, MODULAR_SLOT_BRACERS);

        PlayerWardrobe_Equip(gw, bodyId);
        PlayerWardrobe_Equip(gw, "ao_so_nhap_nam");
        PlayerWardrobe_Equip(gw, "quan_so_nhap_1");
        if (s_headIds[s_headIdx][0] != '\0') PlayerWardrobe_Equip(gw, s_headIds[s_headIdx]);
        else PlayerWardrobe_Unequip(gw, MODULAR_SLOT_HEAD);
        if (s_hairIds[s_hairIdx][0] != '\0') PlayerWardrobe_Equip(gw, s_hairIds[s_hairIdx]);
        else PlayerWardrobe_Unequip(gw, MODULAR_SLOT_HAIR);
        if (kEyebrowChoices[s_eyebrowIdx][0] != '\0') PlayerWardrobe_Equip(gw, kEyebrowChoices[s_eyebrowIdx]);
        else PlayerWardrobe_Unequip(gw, MODULAR_SLOT_EYEBROWS);
        if (kBeardChoices[s_beardIdx][0] != '\0') PlayerWardrobe_Equip(gw, kBeardChoices[s_beardIdx]);
        else PlayerWardrobe_Unequip(gw, MODULAR_SLOT_BEARD);

        strncpy(gw->playerId, PlayerProfile_GetDisplayName(), sizeof(gw->playerId) - 1);
        gw->playerId[sizeof(gw->playerId) - 1] = '\0';
        Wardrobe_ApplyGlobal();
        Appearance_ApplyToInstance(Wardrobe_GetGlobalModularInstance(),
                                   s_skinToneIdx, s_hairColorIdx, s_faceDetailId,
                                   s_morphs, FACE_MORPH_COUNT);
        Wardrobe_SaveGlobal();
    }
}

static void DrawStage3D(float dt, float panelLeftRatio) {
    float targetDist = s_closeUp ? 1.34f : 3.55f;
    float targetLookY = s_closeUp ? 1.62f : 0.90f;
    float targetPosY = s_closeUp ? 1.59f : 1.18f;
    float targetOffsetX = s_closeUp ? (0.34f * panelLeftRatio) : (0.98f * panelLeftRatio);
    float lerp = fminf(1.0f, dt * 6.5f);
    s_camDist += (targetDist - s_camDist) * lerp;
    s_camTargetY += (targetLookY - s_camTargetY) * lerp;
    s_camPosY += (targetPosY - s_camPosY) * lerp;
    s_camOffsetX += (targetOffsetX - s_camOffsetX) * lerp;

    Camera3D cam = {0};
    cam.position = (Vector3){ s_camOffsetX, s_camPosY, s_camDist };
    cam.target = (Vector3){ s_camOffsetX, s_camTargetY, 0.0f };
    cam.up = (Vector3){ 0.0f, 1.0f, 0.0f };
    cam.fovy = 34.0f;
    cam.projection = CAMERA_PERSPECTIVE;

    double prevNear = rlGetCullDistanceNear();
    double prevFar = rlGetCullDistanceFar();
    rlSetClipPlanes(0.08, 100.0);
    rlEnableDepthTest();
    BeginMode3D(cam);
    if (s_lightMood == 0) {
        SurfaceMaterial_SetStudioLightRig(cam, (Vector3){ 0.50f, 0.45f, 0.72f },
            (Color){ 255, 240, 224, 255 }, 0.76f,
            (Color){ 112, 124, 142, 255 }, (Color){ 72, 62, 56, 255 },
            (Color){ 235, 218, 192, 255 }, 0.24f, 4.0f);
    } else if (s_lightMood == 1) {
        SurfaceMaterial_SetStudioLightRig(cam, (Vector3){ -0.58f, 0.30f, 0.74f },
            (Color){ 255, 204, 158, 255 }, 0.80f,
            (Color){ 90, 92, 118, 255 }, (Color){ 68, 48, 38, 255 },
            (Color){ 248, 204, 156, 255 }, 0.28f, 3.8f);
    } else {
        SurfaceMaterial_SetStudioLightRig(cam, (Vector3){ 0.45f, 0.60f, 0.65f },
            (Color){ 176, 198, 232, 255 }, 0.68f,
            (Color){ 60, 74, 102, 255 }, (Color){ 36, 42, 54, 255 },
            (Color){ 152, 188, 235, 255 }, 0.30f, 4.2f);
    }

    // Refined lacquered stone dais with soft antique-bronze rings (zero wireframe cylinders)
    DrawCylinder((Vector3){ 0.0f, -0.14f, 0.0f }, 1.30f, 1.36f, 0.10f, 48, (Color){ 15, 13, 11, 255 });
    DrawCylinder((Vector3){ 0.0f, -0.045f, 0.0f }, 1.00f, 1.04f, 0.06f, 48, (Color){ 24, 20, 16, 255 });
    DrawCylinder((Vector3){ 0.0f, 0.0f, 0.0f }, 0.82f, 0.84f, 0.015f, 48, (Color){ 34, 28, 22, 255 });
    DrawCircle3D((Vector3){ 0.0f, 0.012f, 0.0f }, 0.84f, (Vector3){ 1.0f, 0.0f, 0.0f }, 90.0f, ColorAlpha(WUXIA_GOLD, 0.72f));
    DrawCircle3D((Vector3){ 0.0f, 0.012f, 0.0f }, 1.06f + 0.025f * sinf(s_elapsed * 1.15f),
                 (Vector3){ 1.0f, 0.0f, 0.0f }, 90.0f, ColorAlpha(WUXIA_GOLD_DIM, 0.38f));

    if (s_previewReady) {
        ModularInstance_Update(&s_previewInst, dt, false);
        s_previewInst.position = (Vector3){ 0.0f, 0.01f, 0.0f };
        s_previewInst.yaw = s_previewYaw;
        s_previewInst.scale = 1.0f;
        s_previewInst.tint = WHITE;
        ModularInstance_Draw(&s_previewInst);
    }

    EndMode3D();
    SurfaceMaterial_RestoreStudioDefaults();
    rlSetClipPlanes(prevNear, prevFar);
}

static bool DrawCycleRow(Rectangle r, const char *label, const char *value,
                         int idx, int total, int *outIdx) {
    WuxiaUI_DrawHairlineDivider(r.x, r.y + r.height - 1.0f, r.width, ColorAlpha(WUXIA_BORDER_SUBTLE, 0.42f), false);
    WuxiaUI_DrawTextMedium(label, r.x + 2.0f, r.y + 3.0f, 10.2f, WUXIA_TEXT_MUTED);
    WuxiaUI_DrawTextRight(TextFormat("%d / %d", idx + 1, total), r.x + r.width - 2.0f, r.y + 3.0f, 9.8f, WUXIA_GOLD_DIM);

    float btnW = 28.0f;
    float btnH = r.height - 17.0f;
    if (btnH < 19.0f) btnH = 19.0f;
    float by = r.y + r.height - btnH - 2.0f;
    bool prevHit = WuxiaUI_DrawButton((Rectangle){ r.x, by, btnW, btnH }, "<", WUXIA_GOLD, false, 12.5f);
    bool nextHit = WuxiaUI_DrawButton((Rectangle){ r.x + r.width - btnW, by, btnW, btnH }, ">", WUXIA_GOLD, false, 12.5f);
    WuxiaUI_DrawTextCentered(value, (Rectangle){ r.x + btnW + 6.0f, by, r.width - btnW * 2.0f - 12.0f, btnH },
                             12.0f, WUXIA_TEXT_PRIMARY);
    if (prevHit && outIdx) { *outIdx = (idx - 1 + total) % total; return true; }
    if (nextHit && outIdx) { *outIdx = (idx + 1) % total; return true; }
    return false;
}

static bool DrawMorphSlider(Rectangle r, const char *label, int ch, float *val, const WuxiaUIContext *ctx) {
    WuxiaUI_DrawText(label, r.x, r.y + 3.0f, 11.2f, WUXIA_PARCHMENT);
    WuxiaUI_DrawTextRight(TextFormat("%+.2f", *val), r.x + r.width, r.y + 3.0f, 10.0f, WUXIA_GOLD_DIM);

    float trackX = r.x + 102.0f;
    float trackW = r.width - 150.0f;
    if (trackW < 80.0f) trackW = 80.0f;
    float cy = r.y + r.height * 0.5f;
    Rectangle hit = { trackX - 6.0f, r.y, trackW + 12.0f, r.height };

    bool changed = false;
    if (ctx->pointerPressed && CheckCollisionPointRec(ctx->pointerPos, hit)) {
        s_draggingSlider = ch;
        s_nameFocused = false;
    }
    if (s_draggingSlider == ch) {
        if (ctx->pointerDown) {
            float t = Clamp((ctx->pointerPos.x - trackX) / trackW, 0.0f, 1.0f);
            float nv = t * 2.0f - 1.0f;
            if (fabsf(nv - *val) > 0.005f) { *val = nv; changed = true; }
        } else {
            s_draggingSlider = -1;
        }
    }

    // Minimalist bronze hairline track + jade balance fill + diamond knob
    DrawLineEx((Vector2){ trackX, cy }, (Vector2){ trackX + trackW, cy }, 2.0f, ColorAlpha(WUXIA_BORDER_SUBTLE, 0.65f));
    float midX = trackX + trackW * 0.5f;
    DrawLineEx((Vector2){ midX, cy - 4.0f }, (Vector2){ midX, cy + 4.0f }, 1.0f, ColorAlpha(WUXIA_GOLD_DIM, 0.85f));
    float knobX = trackX + (*val * 0.5f + 0.5f) * trackW;
    DrawLineEx((Vector2){ midX, cy }, (Vector2){ knobX, cy }, 2.6f, WUXIA_JADE);
    WuxiaUI_DrawDiamond((Vector2){ knobX, cy }, 5.0f, WUXIA_GOLD_BRIGHT, WUXIA_GOLD);
    return changed;
}

static bool DrawPigmentSwatch(Vector2 center, float r, Color fill, bool selected, const WuxiaUIContext *ctx) {
    float dx = ctx->pointerPos.x - center.x;
    float dy = ctx->pointerPos.y - center.y;
    bool hov = (dx * dx + dy * dy <= (r + 4.0f) * (r + 4.0f));
    if (selected || hov) {
        DrawCircleLinesV(center, r + 3.5f, selected ? WUXIA_GOLD_BRIGHT : ColorAlpha(WUXIA_GOLD, 0.65f));
    }
    DrawCircleV(center, r, fill);
    DrawCircleLinesV(center, r, ColorAlpha(WUXIA_INK_VOID, 0.55f));
    return hov && ctx->pointerReleased;
}

UICharCreateAction UI_CharCreate_UpdateDraw(float dt) {
    if (!s_initialized) UI_CharCreate_Open(true);
    s_elapsed += dt;

    WuxiaUI_BeginFrame(UI_IsTouchControlsEnabled());
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float sw = ctx->screenW;
    float sh = ctx->screenH;
    float s = ctx->scale;

    // Painted sumi-e karst mountain backdrop softly tinted by lighting mood
    WuxiaUI_DrawBackdropWash(0.95f);
    if (s_lightMood == 1) {
        DrawRectangle(0, 0, (int)sw, (int)sh, ColorAlpha((Color){ 110, 56, 30, 255 }, 0.14f));
    } else if (s_lightMood == 2) {
        DrawRectangle(0, 0, (int)sw, (int)sh, ColorAlpha((Color){ 28, 46, 76, 255 }, 0.22f));
    }

    float panelW = fminf(446.0f * s, sw * 0.43f);
    if (panelW < 340.0f) panelW = fminf(340.0f, sw - 24.0f);
    float panelX = sw - panelW;
    float stageW = panelX;

    // Warm halo spotlight right behind the hero silhouette
    Color haloCol = (s_lightMood == 1) ? ColorAlpha((Color){ 214, 150, 96, 255 }, 0.20f)
                  : (s_lightMood == 2) ? ColorAlpha((Color){ 118, 152, 198, 255 }, 0.18f)
                                       : ColorAlpha((Color){ 176, 154, 120, 255 }, 0.16f);
    WuxiaUI_DrawRadialSpotlight((Vector2){ stageW * 0.50f, sh * 0.46f },
                                stageW * 0.58f, sh * 0.56f, haloCol);

    DrawStage3D(dt, panelW / fmaxf(1.0f, sw) * 2.15f);
    WuxiaUI_DrawAmbientMotes(s_elapsed, 24, WUXIA_GOLD_BRIGHT);

    // Directional right ink-wash scrim hosting the frameless customization rail
    WuxiaUI_DrawGradientScrim((Rectangle){ panelX - 130.0f * s, 0.0f, panelW + 130.0f * s, sh },
                              ColorAlpha(WUXIA_INK_VOID, 0.88f), false);

    Rectangle stageHit = { 0.0f, 70.0f * s, fmaxf(120.0f, stageW - 16.0f), sh - 170.0f * s };
    if (ctx->pointerPressed && CheckCollisionPointRec(ctx->pointerPos, stageHit)) {
        s_isDragging = true;
        s_nameFocused = false;
        s_dragStartX = ctx->pointerPos.x;
        s_dragStartYaw = s_previewYaw;
    }
    if (s_isDragging) {
        if (ctx->pointerDown) s_previewYaw = s_dragStartYaw + (ctx->pointerPos.x - s_dragStartX) * 0.011f;
        else s_isDragging = false;
    }

    // Top-left poetic header (clean, zero dev jargon)
    WuxiaUI_DrawInkSeal((Vector2){ ctx->safeRect.x + 22.0f * s, ctx->safeRect.y + 22.0f * s },
                        18.0f * s, "KHAI\nDANH", WUXIA_CRIMSON);
    WuxiaUI_DrawTextTitle("KHAI DANH TÂN HIỆP", ctx->safeRect.x + 50.0f * s, ctx->safeRect.y + 4.0f,
                          27.0f * s, WUXIA_GOLD_BRIGHT);
    WuxiaUI_DrawText("Khởi đầu tại Làng Bãi Dâu — Bên dòng sông Chu",
                     ctx->safeRect.x + 51.0f * s, ctx->safeRect.y + 34.0f * s, 11.8f * s, WUXIA_TEXT_MUTED);
    if (s_allowBack && (WuxiaUI_DrawIconPill((Rectangle){ ctx->safeRect.x, ctx->safeRect.y + 58.0f * s, 116.0f * s, 28.0f * s },
                                             WUXIA_ICON_CLOSE, "Quay lại", "ESC", WUXIA_TEXT_MUTED, false) ||
                        IsKeyPressed(KEY_ESCAPE))) {
        return UI_CHAR_CREATE_BACK;
    }

    // Soft bottom ink vignette so camera chips & quote stay crisp over bright robes
    DrawRectangleGradientV(0, (int)(sh - 132.0f * s), (int)stageW, (int)(132.0f * s),
                           ColorAlpha(WUXIA_INK_VOID, 0.0f), ColorAlpha(WUXIA_INK_VOID, 0.80f));

    // Bottom stage camera & lighting chips (minimalist floating strip)
    float viewY = sh - 92.0f * s;
    float totalChipW = 434.0f * s;
    float viewX = fmaxf(ctx->safeRect.x, stageW * 0.5f - totalChipW * 0.5f);
    if (WuxiaUI_DrawTagChip((Rectangle){ viewX, viewY, 88.0f * s, 24.0f * s }, "Toàn Thân", WUXIA_GOLD, !s_closeUp))
        s_closeUp = false;
    if (WuxiaUI_DrawTagChip((Rectangle){ viewX + 94.0f * s, viewY, 88.0f * s, 24.0f * s }, "Cận Mặt", WUXIA_JADE, s_closeUp))
        s_closeUp = true;
    if (WuxiaUI_DrawTagChip((Rectangle){ viewX + 198.0f * s, viewY, 68.0f * s, 24.0f * s }, "Sáng", WUXIA_GOLD_BRIGHT, s_lightMood == 0))
        s_lightMood = 0;
    if (WuxiaUI_DrawTagChip((Rectangle){ viewX + 272.0f * s, viewY, 86.0f * s, 24.0f * s }, "Hoàng Hôn", WUXIA_GOLD, s_lightMood == 1))
        s_lightMood = 1;
    if (WuxiaUI_DrawTagChip((Rectangle){ viewX + 364.0f * s, viewY, 68.0f * s, 24.0f * s }, "Trăng", WUXIA_AZURE, s_lightMood == 2))
        s_lightMood = 2;

    WuxiaUI_DrawTextCentered("Kéo chuột trên nhân vật để xoay 360°",
                             (Rectangle){ ctx->safeRect.x, viewY + 29.0f * s, fmaxf(200.0f, stageW - 12.0f), 16.0f * s },
                             10.5f * s, ColorAlpha(WUXIA_TEXT_MUTED, 0.72f));
    WuxiaUI_DrawTextCentered("\"Mưa thế này đi đâu cho khổ — vào ăn bát cơm nóng.\"",
                             (Rectangle){ ctx->safeRect.x, sh - 36.0f * s, fmaxf(240.0f, stageW - 12.0f), 20.0f * s },
                             11.2f * s, ColorAlpha(WUXIA_GOLD_BRIGHT, 0.78f));

    // --- RIGHT FRAMELESS CUSTOMIZATION RAIL ---
    float dx = panelX + 20.0f * s;
    float dw = panelW - 44.0f * s;
    float dy = ctx->safeRect.y + 10.0f * s;

    // 1. Name input
    WuxiaUI_DrawSectionHeader(dx, dy, dw, "DANH XƯNG HIỆP KHÁCH");
    dy += 22.0f * s;
    Rectangle nameRect = { dx, dy, dw, 36.0f * s };
    if (ctx->pointerPressed && CheckCollisionPointRec(ctx->pointerPos, nameRect)) s_nameFocused = true;
    WuxiaUI_DrawTextInputUtf8(nameRect, s_nameBuf, (int)sizeof(s_nameBuf), 24, s_nameFocused, PLAYER_DEFAULT_NAME);
    dy += 42.0f * s;
    float chipW = (dw - 18.0f) / 4.0f;
    for (int i = 0; i < 4; i++) {
        Rectangle cr = { dx + i * (chipW + 6.0f), dy, chipW, 21.0f * s };
        if (WuxiaUI_DrawTagChip(cr, kNameSuggestions[i], WUXIA_GOLD_DIM, strcmp(s_nameBuf, kNameSuggestions[i]) == 0)) {
            strncpy(s_nameBuf, kNameSuggestions[i], sizeof(s_nameBuf) - 1);
            s_nameBuf[sizeof(s_nameBuf) - 1] = '\0';
        }
    }
    dy += 30.0f * s;

    // 2. Gender underline tabs + Sub-tab underline tabs (zero clunky stacked boxes!)
    float gW = (dw - 10.0f) * 0.5f;
    if (WuxiaUI_DrawUnderlineTab((Rectangle){ dx, dy, gW, 30.0f * s }, "Nam Hiệp",
                                  WUXIA_AZURE, s_gender == PLAYER_GENDER_MALE, 14.0f * s)) {
        if (s_gender != PLAYER_GENDER_MALE) { s_gender = PLAYER_GENDER_MALE; s_nameFocused = false; ApplyPreset(s_presetIdx); }
    }
    if (WuxiaUI_DrawUnderlineTab((Rectangle){ dx + gW + 10.0f, dy, gW, 30.0f * s }, "Nữ Hiệp",
                                  WUXIA_JADE, s_gender == PLAYER_GENDER_FEMALE, 14.0f * s)) {
        if (s_gender != PLAYER_GENDER_FEMALE) { s_gender = PLAYER_GENDER_FEMALE; s_nameFocused = false; ApplyPreset(s_presetIdx); }
    }
    dy += 39.0f * s;

    if (WuxiaUI_DrawUnderlineTab((Rectangle){ dx, dy, gW, 28.0f * s }, "Diện Mạo & Tóc", WUXIA_GOLD, s_subTab == 0, 12.8f * s))
        s_subTab = 0;
    if (WuxiaUI_DrawUnderlineTab((Rectangle){ dx + gW + 10.0f, dy, gW, 28.0f * s }, "Tạo Hình Ngũ Quan", WUXIA_JADE, s_subTab == 1, 12.8f * s)) {
        s_subTab = 1;
        s_closeUp = true;
    }
    dy += 36.0f * s;

    if (s_subTab == 0) {
        // 6 curated full look presets
        float prW = (dw - 14.0f) / 3.0f;
        float prH = 26.0f * s;
        for (int i = 0; i < APPEARANCE_PRESET_PER_SEX; i++) {
            const AppearancePresetDef *pd = Appearance_GetPreset(s_gender == PLAYER_GENDER_FEMALE, i);
            Rectangle pr = { dx + (i % 3) * (prW + 7.0f), dy + (i / 3) * (prH + 5.0f), prW, prH };
            if (WuxiaUI_DrawButton(pr, pd->labelVN, WUXIA_GOLD, s_presetIdx == i, 11.2f * s)) {
                s_nameFocused = false; s_closeUp = true; ApplyPreset(i);
            }
        }
        dy += 2.0f * (prH + 5.0f) + 8.0f * s;

        int nextIdx = 0;
        float rowH = 38.0f * s;
        if (DrawCycleRow((Rectangle){ dx, dy, dw, rowH }, "DIỆN MẠO", s_headLabels[s_headIdx],
                         s_headIdx, s_headCount, &nextIdx)) {
            s_headIdx = nextIdx; s_nameFocused = false; s_closeUp = true; SyncPreviewAppearance();
        }
        dy += rowH + 4.0f * s;
        if (DrawCycleRow((Rectangle){ dx, dy, dw, rowH }, "MÁI TÓC", s_hairLabels[s_hairIdx],
                         s_hairIdx, s_hairCount, &nextIdx)) {
            s_hairIdx = nextIdx; s_nameFocused = false; s_closeUp = true; SyncPreviewAppearance();
        }
        dy += rowH + 4.0f * s;
        if (DrawCycleRow((Rectangle){ dx, dy, dw, rowH }, "LÔNG MÀY", kEyebrowLabels[s_eyebrowIdx],
                         s_eyebrowIdx, kEyebrowCount, &nextIdx)) {
            s_eyebrowIdx = nextIdx; s_nameFocused = false; s_closeUp = true; SyncPreviewAppearance();
        }
        dy += rowH + 4.0f * s;
        if (DrawCycleRow((Rectangle){ dx, dy, dw, rowH }, "RÂU & TÓC MAI", kBeardLabels[s_beardIdx],
                         s_beardIdx, kBeardCount, &nextIdx)) {
            s_beardIdx = nextIdx; s_nameFocused = false; s_closeUp = true; SyncPreviewAppearance();
        }
        dy += rowH + 4.0f * s;
        if (DrawCycleRow((Rectangle){ dx, dy, dw, rowH }, "NÉT MẶT & SẸO", FaceDetail_GetLabelVN(s_faceDetailId),
                         s_faceDetailId, FACE_DETAIL_COUNT, &nextIdx)) {
            s_faceDetailId = nextIdx; s_nameFocused = false; s_closeUp = true; SyncPreviewAppearance();
        }
        dy += rowH + 10.0f * s;

        // Circular dye-powder swatches (Where Winds Meet aesthetic)
        float swR = 11.0f * s;
        float swStart = dx + 82.0f * s;
        WuxiaUI_DrawTextMedium("MÀU DA", dx, dy + 3.0f, 10.5f, WUXIA_TEXT_MUTED);
        for (int i = 0; i < APPEARANCE_SKIN_TONE_COUNT; ++i) {
            const AppearanceSwatch *swDef = Appearance_GetSkinTone(i);
            if (DrawPigmentSwatch((Vector2){ swStart + i * (swR * 2.0f + 12.0f), dy + swR }, swR,
                                  swDef->color, s_skinToneIdx == i, ctx)) {
                s_skinToneIdx = i; s_nameFocused = false; SyncPreviewAppearance();
            }
        }
        dy += swR * 2.0f + 14.0f * s;

        WuxiaUI_DrawTextMedium("MÀU TÓC", dx, dy + 3.0f, 10.5f, WUXIA_TEXT_MUTED);
        for (int i = 0; i < APPEARANCE_HAIR_COLOR_COUNT; ++i) {
            const AppearanceSwatch *hcDef = Appearance_GetHairColor(i);
            Color vis = (i == 0) ? (Color){ 32, 29, 26, 255 } : hcDef->color;
            if (DrawPigmentSwatch((Vector2){ swStart + i * (swR * 2.0f + 12.0f), dy + swR }, swR,
                                  vis, s_hairColorIdx == i, ctx)) {
                s_hairColorIdx = i; s_nameFocused = false; s_closeUp = true; SyncPreviewAppearance();
            }
        }
    } else {
        float slH = fminf(26.0f * s, (sh - dy - 106.0f * s) / (float)FACE_MORPH_COUNT);
        bool anyMoved = false;
        for (int c = 0; c < FACE_MORPH_COUNT; ++c) {
            if (DrawMorphSlider((Rectangle){ dx, dy + c * slH, dw, slH },
                                Appearance_GetMorphLabelVN(c), c, &s_morphs[c], ctx)) {
                anyMoved = true;
            }
        }
        if (anyMoved) {
            Appearance_ApplyToInstance(&s_previewInst, s_skinToneIdx, s_hairColorIdx,
                                       s_faceDetailId, s_morphs, FACE_MORPH_COUNT);
        }
        if (WuxiaUI_DrawButton((Rectangle){ dx, dy + FACE_MORPH_COUNT * slH + 10.0f * s, 140.0f * s, 28.0f * s },
                               "Đặt Lại Ngũ Quan", WUXIA_TEXT_MUTED, false, 11.2f * s)) {
            memset(s_morphs, 0, sizeof(s_morphs));
            Appearance_ApplyToInstance(&s_previewInst, s_skinToneIdx, s_hairColorIdx,
                                       s_faceDetailId, s_morphs, FACE_MORPH_COUNT);
        }
    }

    float btnY = sh - 66.0f * s;
    WuxiaUI_DrawSpecularRule(dx, btnY - 12.0f * s, dw, WUXIA_GOLD, true);
    bool confirm = WuxiaUI_DrawButton((Rectangle){ dx, btnY, dw, 44.0f * s },
                                      "BƯỚC VÀO BÃI DÂU  [ENTER]", WUXIA_GOLD_BRIGHT, true, 15.0f * s);
    if (!confirm && IsKeyPressed(KEY_ENTER) && s_nameBuf[0] != '\0') confirm = true;

    if (confirm) {
        CommitSelectionToGlobals();
        s_isDragging = false;
        return UI_CHAR_CREATE_CONFIRM;
    }
    return UI_CHAR_CREATE_NONE;
}
