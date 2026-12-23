// ui/ui_wardrobe.c
// Interactive Wuxia Wardrobe & Equipment UI — Frameless "Where Winds Meet" Open-Stage Aesthetic.
#include "ui/ui_wardrobe.h"
#include "ui/ui.h"
#include "ui/ui_theme.h"
#include "character/wardrobe_system.h"
#include "character/modular_character.h"
#include "raymath.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

static bool        s_isOpen = false;
static ModularSlot s_selectedSlot = MODULAR_SLOT_TORSO;
static char        s_selectedItemId[WARDROBE_ID_MAX_LEN] = "";
static float       s_previewYaw = 0.0f;
static bool        s_isDragging = false;
static Vector2     s_dragStartMouse = {0};
static float       s_dragStartYaw = 0.0f;
static Camera3D    s_previewCamera;
static RenderTexture2D s_previewTarget;
static bool        s_cameraInit = false;
static bool        s_justOpened = false;
static float       s_listScroll = 0.0f;
static float       s_slotScroll = 0.0f;

static Color GetRarityColor(WardrobeRarity rarity) {
    switch (rarity) {
        case WARDROBE_RARITY_COMMON:    return (Color){ 214, 206, 192, 255 };
        case WARDROBE_RARITY_UNCOMMON:  return WUXIA_JADE;
        case WARDROBE_RARITY_RARE:      return WUXIA_AZURE;
        case WARDROBE_RARITY_EPIC:      return (Color){ 186, 140, 212, 255 };
        case WARDROBE_RARITY_LEGENDARY: return WUXIA_GOLD_BRIGHT;
        default:                        return WUXIA_TEXT_PRIMARY;
    }
}

static const char* GetRarityName(WardrobeRarity rarity) {
    switch (rarity) {
        case WARDROBE_RARITY_COMMON:    return "Phổ Thông";
        case WARDROBE_RARITY_UNCOMMON:  return "Tinh Xảo";
        case WARDROBE_RARITY_RARE:      return "Hiếm";
        case WARDROBE_RARITY_EPIC:      return "Sử Thi";
        case WARDROBE_RARITY_LEGENDARY: return "Truyền Thuyết";
        default:                        return "Vô Hệ";
    }
}

static Color GetElementColor(WardrobeElement elem) {
    switch (elem) {
        case WARDROBE_ELEM_METAL: return (Color){ 228, 208, 152, 255 };
        case WARDROBE_ELEM_WOOD:  return (Color){ 116, 184, 134, 255 };
        case WARDROBE_ELEM_WATER: return (Color){ 112, 162, 196, 255 };
        case WARDROBE_ELEM_FIRE:  return (Color){ 208, 102, 82, 255 };
        case WARDROBE_ELEM_EARTH: return (Color){ 204, 166, 108, 255 };
        case WARDROBE_ELEM_TAIJI: return WUXIA_TEXT_PRIMARY;
        default:                  return WUXIA_TEXT_MUTED;
    }
}

static const char* GetElementName(WardrobeElement elem) {
    switch (elem) {
        case WARDROBE_ELEM_METAL: return "KIM";
        case WARDROBE_ELEM_WOOD:  return "MỘC";
        case WARDROBE_ELEM_WATER: return "THỦY";
        case WARDROBE_ELEM_FIRE:  return "HỎA";
        case WARDROBE_ELEM_EARTH: return "THỔ";
        case WARDROBE_ELEM_TAIJI: return "THÁI CỰC";
        default:                  return "VÔ HỆ";
    }
}

static const char* GetSlotName(ModularSlot slot) {
    switch (slot) {
        case MODULAR_SLOT_FULL_OUTFIT: return "Nguyên Bộ";
        case MODULAR_SLOT_BASE_BODY:   return "Thân Hình";
        case MODULAR_SLOT_HEAD:        return "Diện Mạo";
        case MODULAR_SLOT_HAIR:        return "Mái Tóc";
        case MODULAR_SLOT_EYEBROWS:    return "Chân Mày";
        case MODULAR_SLOT_BEARD:       return "Râu & Tóc Mai";
        case MODULAR_SLOT_TORSO:       return "Y Phục";
        case MODULAR_SLOT_LEGS:        return "Hạ Phục";
        case MODULAR_SLOT_BOOTS:       return "Chiến Hài";
        case MODULAR_SLOT_BRACERS:     return "Hộ Uyển";
        case MODULAR_SLOT_HEADGEAR:    return "Nón & Mũ";
        case MODULAR_SLOT_MASK:        return "Mặt Nạ";
        case MODULAR_SLOT_WAIST:       return "Ngọc Bội & Đai";
        case MODULAR_SLOT_BACK:        return "Vỏ Kiếm & Áo Choàng";
        case MODULAR_SLOT_WEAPON_R:    return "Binh Khí";
        case MODULAR_SLOT_WEAPON_L:    return "Tả Binh Khí";
        default:                       return "Trang Bị";
    }
}

void UI_Wardrobe_Init(void) {
    WuxiaUI_Init();
    s_isOpen = false;
    s_selectedSlot = MODULAR_SLOT_TORSO;
    s_selectedItemId[0] = '\0';
    s_previewYaw = 0.0f;
    s_isDragging = false;

    s_previewCamera.position = (Vector3){ 0.0f, 0.96f, 3.85f };
    s_previewCamera.target   = (Vector3){ 0.0f, 0.90f, 0.0f };
    s_previewCamera.up       = (Vector3){ 0.0f, 1.0f, 0.0f };
    s_previewCamera.fovy     = 33.5f;
    s_previewCamera.projection = CAMERA_PERSPECTIVE;
    s_cameraInit = true;
}

void UI_Wardrobe_Toggle(PlayerWardrobe *pw, ModularInstance *inst) {
    if (s_isOpen) UI_Wardrobe_Close();
    else          UI_Wardrobe_Open(pw, inst);
}

void UI_Wardrobe_Open(PlayerWardrobe *pw, ModularInstance *inst) {
    (void)inst;
    if (!s_cameraInit) UI_Wardrobe_Init();
    s_isOpen = true;
    s_justOpened = true;
    s_listScroll = 0.0f;
    s_slotScroll = 0.0f;
    s_previewYaw = 0.0f;
    s_isDragging = false;

    if (pw) {
        const char *eq = PlayerWardrobe_GetEquippedId(pw, s_selectedSlot);
        if (eq && eq[0]) strncpy(s_selectedItemId, eq, sizeof(s_selectedItemId) - 1);
        else s_selectedItemId[0] = '\0';
    }
    TraceLog(LOG_INFO, "UI_WARDROBE: Opened wardrobe panel.");
}

void UI_Wardrobe_Close(void) {
    s_isOpen = false;
    s_isDragging = false;
    if (s_previewTarget.id != 0) {
        UnloadRenderTexture(s_previewTarget);
        s_previewTarget = (RenderTexture2D){0};
    }
    Wardrobe_SaveGlobal();
    TraceLog(LOG_INFO, "UI_WARDROBE: Closed wardrobe panel and saved loadout.");
}

bool UI_Wardrobe_IsOpen(void) { return s_isOpen; }
void UI_Wardrobe_SetPreviewYaw(float yaw) { s_previewYaw = yaw; }

static void DrawPreview(ModularInstance *inst, Rectangle bounds, float dt) {
    int width = (int)bounds.width;
    int height = (int)bounds.height;
    if (width <= 0 || height <= 0) return;

    if (s_previewTarget.texture.width != width || s_previewTarget.texture.height != height) {
        if (s_previewTarget.id != 0) UnloadRenderTexture(s_previewTarget);
        s_previewTarget = LoadRenderTexture(width, height);
    }
    if (!IsRenderTextureValid(s_previewTarget)) return;

    // Dedicated viewport and depth buffer for clean 3D preview compositing
    BeginTextureMode(s_previewTarget);
    ClearBackground(BLANK);
    BeginMode3D(s_previewCamera);

    ModularInstance_Update(inst, dt, false);

    // Subtle lacquered stone dais with soft antique-gold halo rings (no harsh wireframes)
    DrawCylinder((Vector3){ 0.0f, -0.07f, 0.0f }, 1.18f, 1.24f, 0.05f, 48, (Color){ 16, 14, 12, 240 });
    DrawCylinder((Vector3){ 0.0f, -0.025f, 0.0f }, 0.92f, 0.96f, 0.03f, 48, (Color){ 28, 24, 19, 245 });
    DrawCircle3D((Vector3){ 0.0f, -0.004f, 0.0f }, 0.94f, (Vector3){ 1.0f, 0.0f, 0.0f }, 90.0f, ColorAlpha(WUXIA_GOLD, 0.65f));
    DrawCircle3D((Vector3){ 0.0f, -0.004f, 0.0f }, 1.16f, (Vector3){ 1.0f, 0.0f, 0.0f }, 90.0f, ColorAlpha(WUXIA_GOLD_DIM, 0.35f));

    Vector3 position = inst->position;
    float yaw = inst->yaw;
    float scale = inst->scale;
    Color tint = inst->tint;
    inst->position = (Vector3){ 0.0f, 0.0f, 0.0f };
    inst->yaw = s_previewYaw;
    inst->scale = 1.0f;
    inst->tint = WHITE;
    ModularInstance_Draw(inst);
    inst->position = position;
    inst->yaw = yaw;
    inst->scale = scale;
    inst->tint = tint;

    EndMode3D();
    EndTextureMode();
    DrawTexturePro(s_previewTarget.texture, (Rectangle){ 0.0f, 0.0f, (float)width, -(float)height },
                   bounds, (Vector2){ 0.0f, 0.0f }, 0.0f, WHITE);
}

void UI_Wardrobe_UpdateDraw(PlayerWardrobe *pw, ModularInstance *inst, float dt) {
    if (!s_isOpen || !pw || !inst) return;

    WuxiaUI_BeginFrame(UI_IsTouchControlsEnabled());
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    Vector2 mouse = ctx->pointerPos;
    bool clicked  = ctx->pointerReleased;
    float s       = ctx->scale;

    const bool openedThisFrame = s_justOpened;
    if (s_justOpened) {
        s_justOpened = false;
    } else if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_B)) {
        UI_Wardrobe_Close();
        return;
    }

    float screenW = ctx->screenW;
    float screenH = ctx->screenH;

    // 1. Atmospheric sumi-e karst mountain backdrop & subtle warm ambient motes
    WuxiaUI_DrawBackdropWash(0.95f);

    float leftW   = fminf(268.0f * s, screenW * 0.23f);
    float rightW  = fminf(400.0f * s, screenW * 0.34f);
    float stageX  = leftW;
    float stageW  = fmaxf(260.0f, screenW - leftW - rightW);
    Vector2 heroC = { stageX + stageW * 0.5f, screenH * 0.52f };

    // Soft warm candlelight halo behind the 3D hero silhouette
    WuxiaUI_DrawRadialSpotlight(heroC, stageW * 0.56f, screenH * 0.54f,
                                ColorAlpha((Color){ 168, 146, 112, 255 }, 0.16f));
    WuxiaUI_DrawAmbientMotes((float)GetTime(), 20, WUXIA_GOLD_BRIGHT);

    // Directional smoked-ink scrims framing the left & right floating rails (zero heavy box walls)
    WuxiaUI_DrawGradientScrim((Rectangle){ 0.0f, 0.0f, leftW + 100.0f * s, screenH },
                              ColorAlpha(WUXIA_INK_VOID, 0.78f), true);
    WuxiaUI_DrawGradientScrim((Rectangle){ screenW - rightW - 110.0f * s, 0.0f, rightW + 110.0f * s, screenH },
                              ColorAlpha(WUXIA_INK_VOID, 0.84f), false);

    // 2. Open Center 3D Character Stage (drag anywhere in the middle vista)
    Rectangle centerHit = { stageX + 10.0f, 76.0f * s, stageW - 20.0f, screenH - 120.0f * s };
    if (ctx->pointerPressed && CheckCollisionPointRec(mouse, centerHit)) {
        s_isDragging = true;
        s_dragStartMouse = mouse;
        s_dragStartYaw = s_previewYaw;
    }
    if (s_isDragging) {
        if (ctx->pointerDown) {
            s_previewYaw = s_dragStartYaw + (mouse.x - s_dragStartMouse.x) * 0.014f;
        } else {
            s_isDragging = false;
        }
    }
    DrawPreview(inst, (Rectangle){ stageX, 46.0f * s, stageW, screenH - 76.0f * s }, dt);

    // 3. Frameless Top Header Bar
    DrawRectangleGradientV(0, 0, (int)screenW, (int)(84.0f * s),
                           ColorAlpha(WUXIA_INK_VOID, 0.82f), ColorAlpha(WUXIA_INK_VOID, 0.0f));
    WuxiaUI_DrawInkSeal((Vector2){ 42.0f * s, 38.0f * s }, 18.0f * s, "Y\nPHỤC", WUXIA_CRIMSON);
    WuxiaUI_DrawTextTitle("TỦ ĐỒ HIỆP KHÁCH", 70.0f * s, 18.0f * s, 26.0f * s, WUXIA_GOLD_BRIGHT);
    WuxiaUI_DrawText("Bộ Sưu Tập Y Phục & Binh Khí Giang Hồ", 72.0f * s, 48.0f * s, 11.5f * s, WUXIA_TEXT_MUTED);
    WuxiaUI_DrawHairlineDivider(24.0f * s, 72.0f * s, screenW - 48.0f * s, ColorAlpha(WUXIA_GOLD_DIM, 0.36f), true);

    // Center Unboxed Stance Ribbon Crest
    CombatStance stance = PlayerWardrobe_GetCombatStance(pw);
    float bannerW = fminf(300.0f * s, screenW * 0.25f);
    Rectangle stanceRec = { stageX + stageW * 0.5f - bannerW * 0.5f, 16.0f * s, bannerW, 44.0f * s };
    Color stCol = (stance == COMBAT_STANCE_SWORD) ? WUXIA_GOLD_BRIGHT : WUXIA_AZURE;
    WuxiaUI_DrawRibbon(stanceRec, stCol);
    WuxiaUI_DrawTextTitleCentered((stance == COMBAT_STANCE_SWORD) ? "THẾ VÕ · KIẾM PHÁP" : "THẾ VÕ · QUYỀN CƯỚC",
                                  (Rectangle){ stanceRec.x, stanceRec.y + 3.0f * s, stanceRec.width, 22.0f * s },
                                  15.0f * s, stCol);
    WuxiaUI_DrawTextCentered((stance == COMBAT_STANCE_SWORD) ? "Trảm · Đâm · Đỡ · Gạt" : "Quyền · Chưởng · Cước · Khí",
                             (Rectangle){ stanceRec.x, stanceRec.y + 24.0f * s, stanceRec.width, 16.0f * s },
                             10.5f * s, WUXIA_TEXT_MUTED);

    if (WuxiaUI_DrawIconPill((Rectangle){ screenW - 142.0f * s, 21.0f * s, 114.0f * s, 34.0f * s },
                             WUXIA_ICON_CLOSE, "Đóng", ctx->isTouchMode ? NULL : "ESC",
                             WUXIA_CRIMSON, false) && !openedThisFrame) {
        UI_Wardrobe_Close();
        return;
    }

    // Bottom stage rotate hint
    Rectangle promptRec = { stageX + stageW * 0.5f - 140.0f * s, screenH - 40.0f * s, 280.0f * s, 24.0f * s };
    WuxiaUI_DrawHairlineDivider(promptRec.x, promptRec.y, promptRec.width, ColorAlpha(WUXIA_GOLD_DIM, 0.40f), true);
    WuxiaUI_DrawTextCentered(ctx->isTouchMode ? "Vuốt ngang để xoay 360°" : "Kéo chuột trái để xoay 360°",
                             promptRec, 11.2f * s, WUXIA_TEXT_MUTED);

    // 4. LEFT FLOATING RAIL: Slot Categories (frameless brush-highlighted rows!)
    float contentY = 86.0f * s;
    float contentH = screenH - contentY - 20.0f * s;
    float lx = 22.0f * s;
    float lw = leftW - 36.0f * s;
    WuxiaUI_DrawSectionHeader(lx, contentY, lw, "CÁC BỘ PHẬN");

    ModularSlot slots[] = {
        MODULAR_SLOT_FULL_OUTFIT,
        MODULAR_SLOT_BASE_BODY,
        MODULAR_SLOT_HEAD,
        MODULAR_SLOT_HAIR,
        MODULAR_SLOT_EYEBROWS,
        MODULAR_SLOT_BEARD,
        MODULAR_SLOT_TORSO,
        MODULAR_SLOT_LEGS,
        MODULAR_SLOT_BOOTS,
        MODULAR_SLOT_BRACERS,
        MODULAR_SLOT_HEADGEAR,
        MODULAR_SLOT_MASK,
        MODULAR_SLOT_WAIST,
        MODULAR_SLOT_BACK,
        MODULAR_SLOT_WEAPON_R
    };
    int slotCount = (int)(sizeof(slots) / sizeof(slots[0]));
    Rectangle slotClip = { lx - 4.0f, contentY + 28.0f * s, lw + 8.0f, contentH - 22.0f * s };
    float slotRowH = fminf(39.0f * s, (slotClip.height) / (float)slotCount);
    float maxSlotScroll = fmaxf(0.0f, (float)slotCount * slotRowH - slotClip.height);
    if (CheckCollisionPointRec(mouse, slotClip)) {
        s_slotScroll -= GetMouseWheelMove() * 44.0f;
    }
    if (s_slotScroll < 0.0f) s_slotScroll = 0.0f;
    if (s_slotScroll > maxSlotScroll) s_slotScroll = maxSlotScroll;

    bool hasFullOutfit = (pw->equippedIds[MODULAR_SLOT_FULL_OUTFIT][0] != '\0');
    BeginScissorMode((int)slotClip.x, (int)slotClip.y, (int)slotClip.width, (int)slotClip.height);
    for (int i = 0; i < slotCount; i++) {
        ModularSlot sl = slots[i];
        Rectangle rowRec = { lx, slotClip.y + (float)i * slotRowH - s_slotScroll, lw, slotRowH - 2.0f };
        if (rowRec.y + rowRec.height < slotClip.y || rowRec.y > slotClip.y + slotClip.height) continue;

        bool isSelected = (s_selectedSlot == sl);
        bool isHover = CheckCollisionPointRec(mouse, slotClip) && CheckCollisionPointRec(mouse, rowRec);
        if (clicked && isHover) {
            s_selectedSlot = sl;
            s_listScroll = 0.0f;
            const char *eq = PlayerWardrobe_GetEquippedId(pw, sl);
            if (eq && eq[0]) strncpy(s_selectedItemId, eq, sizeof(s_selectedItemId) - 1);
            else s_selectedItemId[0] = '\0';
        }

        WuxiaUI_DrawListRowBg(rowRec, WUXIA_GOLD, isSelected, isHover, false);
        if (isSelected) {
            WuxiaUI_DrawDiamond((Vector2){ rowRec.x + rowRec.width - 10.0f, rowRec.y + rowRec.height * 0.5f },
                                3.5f, WUXIA_GOLD_BRIGHT, WUXIA_GOLD);
        }

        WuxiaUI_DrawTextMedium(GetSlotName(sl), rowRec.x + 12.0f, rowRec.y + 4.0f * s, 10.5f * s,
                               isSelected ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_MUTED);

        bool isSuppressed = (hasFullOutfit && (sl == MODULAR_SLOT_TORSO || sl == MODULAR_SLOT_LEGS));
        const char *equippedId = PlayerWardrobe_GetEquippedId(pw, sl);
        if (isSuppressed) {
            WuxiaUI_DrawText("Ẩn bởi Nguyên Bộ", rowRec.x + 12.0f, rowRec.y + 19.0f * s, 11.2f * s, WUXIA_GOLD_DIM);
        } else if (equippedId && equippedId[0] != '\0') {
            const WardrobeCatalogItem *cat = Wardrobe_GetCatalogItem(equippedId);
            const char *dispName = cat ? cat->name : equippedId;
            WuxiaUI_DrawText(dispName, rowRec.x + 12.0f, rowRec.y + 19.0f * s, 12.6f * s,
                             cat ? GetRarityColor(cat->rarity) : WUXIA_TEXT_PRIMARY);
        } else {
            WuxiaUI_DrawText("— Để trống", rowRec.x + 12.0f, rowRec.y + 19.0f * s, 11.5f * s,
                             ColorAlpha(WUXIA_TEXT_MUTED, 0.58f));
        }
    }
    EndScissorMode();

    // 5. RIGHT FLOATING RAIL: Item Catalog & Details (zero box soup!)
    float rx = screenW - rightW + 10.0f * s;
    float rw = rightW - 34.0f * s;
    float detailsH = 216.0f * s;
    float gridH = contentH - detailsH - 22.0f * s;

    WuxiaUI_DrawSectionHeader(rx, contentY, rw, TextFormat("KHO ĐỒ · %s", GetSlotName(s_selectedSlot)));

    Rectangle listClip = { rx - 4.0f, contentY + 28.0f * s, rw + 8.0f, gridH - 28.0f * s };
    bool listHover = CheckCollisionPointRec(mouse, listClip);
    if (listHover) s_listScroll -= GetMouseWheelMove() * 48.0f;
    if (s_listScroll < 0.0f) s_listScroll = 0.0f;

    int totalCat = Wardrobe_GetCatalogCount();
    int itemCount = (s_selectedSlot != MODULAR_SLOT_BASE_BODY) ? 1 : 0;
    for (int i = 0; i < totalCat; i++) {
        const WardrobeCatalogItem *it = Wardrobe_GetCatalogItemByIndex(i);
        if (it && it->slot == s_selectedSlot) itemCount++;
    }
    float cardH = 54.0f * s;
    float contentListH = (float)itemCount * cardH;
    float maxScroll = fmaxf(0.0f, contentListH - listClip.height);
    if (s_listScroll > maxScroll) s_listScroll = maxScroll;

    float cardY = listClip.y - s_listScroll;
    BeginScissorMode((int)listClip.x, (int)listClip.y, (int)listClip.width, (int)listClip.height);

    bool canUnequipSlot = (s_selectedSlot != MODULAR_SLOT_BASE_BODY);
    if (canUnequipSlot) {
        Rectangle emptyCard = { rx, cardY, rw - 8.0f, cardH - 3.0f };
        if (emptyCard.y + emptyCard.height >= listClip.y && emptyCard.y <= listClip.y + listClip.height) {
            bool isEquippedEmpty = (PlayerWardrobe_GetEquippedId(pw, s_selectedSlot)[0] == '\0');
            bool hoverEmpty = listHover && CheckCollisionPointRec(mouse, emptyCard);
            if (clicked && hoverEmpty) {
                PlayerWardrobe_Unequip(pw, s_selectedSlot);
                PlayerWardrobe_ApplyToInstance(pw, inst);
                Wardrobe_SaveGlobal();
                s_selectedItemId[0] = '\0';
            }
            WuxiaUI_DrawListRowBg(emptyCard, WUXIA_CRIMSON, isEquippedEmpty, hoverEmpty, false);
            const char *emptyTitle = (s_selectedSlot == MODULAR_SLOT_WEAPON_R) ? "Tay Không — Tháo binh khí"
                                   : (s_selectedSlot == MODULAR_SLOT_FULL_OUTFIT) ? "Mặc Đồ Ghép Món — Tháo Nguyên Bộ"
                                   : "Không trang bị — Để trống";
            WuxiaUI_DrawText(emptyTitle, emptyCard.x + 14.0f, emptyCard.y + (emptyCard.height - 13.0f * s) * 0.5f,
                             12.8f * s, isEquippedEmpty ? WUXIA_CRIMSON : WUXIA_TEXT_MUTED);
        }
        cardY += cardH;
    }

    int visIdx = 1;
    for (int i = 0; i < totalCat; i++) {
        const WardrobeCatalogItem *item = Wardrobe_GetCatalogItemByIndex(i);
        if (!item || item->slot != s_selectedSlot) continue;

        Rectangle cardRec = { rx, cardY, rw - 8.0f, cardH - 3.0f };
        if (cardRec.y + cardRec.height >= listClip.y && cardRec.y <= listClip.y + listClip.height) {
            bool isOwned = PlayerWardrobe_HasItem(pw, item->id);
            bool isEquipped = (strcmp(PlayerWardrobe_GetEquippedId(pw, s_selectedSlot), item->id) == 0);
            bool isCardSelected = (strcmp(s_selectedItemId, item->id) == 0);
            bool cardHover = listHover && CheckCollisionPointRec(mouse, cardRec);

            if (clicked && cardHover) {
                strncpy(s_selectedItemId, item->id, sizeof(s_selectedItemId) - 1);
                if (!isEquipped) {
                    PlayerWardrobe_UnlockItem(pw, item->id);
                    PlayerWardrobe_Equip(pw, item->id);
                    PlayerWardrobe_ApplyToInstance(pw, inst);
                    Wardrobe_SaveGlobal();
                }
            }

            Color accent = isEquipped ? WUXIA_JADE : (isCardSelected ? WUXIA_GOLD_BRIGHT : GetElementColor(item->element));
            WuxiaUI_DrawListRowBg(cardRec, accent, isEquipped || isCardSelected, cardHover, (visIdx & 1) == 0);

            Color elemCol = GetElementColor(item->element);
            WuxiaUI_DrawDiamond((Vector2){ cardRec.x + 16.0f, cardRec.y + 16.0f * s }, 4.2f,
                                elemCol, WUXIA_GOLD_BRIGHT);
            WuxiaUI_DrawTextMedium(GetElementName(item->element), cardRec.x + 27.0f, cardRec.y + 8.5f * s,
                                   10.0f * s, elemCol);
            WuxiaUI_DrawText(item->name, cardRec.x + 14.0f, cardRec.y + 24.5f * s, 14.0f * s,
                             isOwned ? GetRarityColor(item->rarity) : WUXIA_TEXT_MUTED);

            const char *tag = isEquipped ? "ĐANG DÙNG" : (isOwned ? "TRANG BỊ" : "CHƯA MỞ");
            Color tagCol = isEquipped ? WUXIA_JADE : (isOwned ? WUXIA_GOLD : ColorAlpha(WUXIA_TEXT_MUTED, 0.72f));
            WuxiaUI_DrawTextRight(tag, cardRec.x + cardRec.width - 10.0f, cardRec.y + 19.0f * s, 10.8f * s, tagCol);
        }
        cardY += cardH;
        visIdx++;
    }
    EndScissorMode();

    // Minimalist hairline scrollbar
    if (maxScroll > 1.0f) {
        float trackX = rx + rw - 2.0f;
        float thumbH = fmaxf(26.0f, listClip.height * (listClip.height / contentListH));
        float thumbY = listClip.y + (s_listScroll / maxScroll) * (listClip.height - thumbH);
        DrawRectangle((int)trackX, (int)listClip.y, 2, (int)listClip.height, ColorAlpha(WUXIA_BORDER_SUBTLE, 0.30f));
        DrawRectangle((int)trackX, (int)thumbY, 2, (int)thumbH, WUXIA_GOLD);
    }

    // 6. BOTTOM-RIGHT DETAILS SECTION (clean rule separation, warm literary layout)
    float dy = contentY + gridH + 14.0f * s;
    WuxiaUI_DrawSpecularRule(rx, dy, rw, WUXIA_GOLD, true);
    dy += 14.0f * s;

    const WardrobeCatalogItem *selItem = (s_selectedItemId[0] != '\0') ? Wardrobe_GetCatalogItem(s_selectedItemId) : NULL;
    if (selItem) {
        bool isEquipped = (strcmp(PlayerWardrobe_GetEquippedId(pw, selItem->slot), selItem->id) == 0);
        bool isOwned = PlayerWardrobe_HasItem(pw, selItem->id);
        Color rc = GetRarityColor(selItem->rarity);

        WuxiaUI_DrawDiamond((Vector2){ rx + 6.0f, dy + 11.0f * s }, 4.5f, rc, WUXIA_GOLD_BRIGHT);
        WuxiaUI_DrawTextTitle(selItem->name, rx + 18.0f, dy - 1.0f, 19.5f * s, rc);

        const char *typeStr = (selItem->itemType == ITEM_TYPE_FULL_OUTFIT) ? "Nguyên Bộ" : "Món Lẻ";
        WuxiaUI_DrawText(TextFormat("%s  ·  %s  ·  %s",
                                    GetRarityName(selItem->rarity), GetElementName(selItem->element), typeStr),
                         rx, dy + 25.0f * s, 11.0f * s, WUXIA_TEXT_MUTED);
        WuxiaUI_DrawText(isOwned ? TextFormat("Lai lịch: %s", selItem->source)
                                 : TextFormat("Điều kiện: %s", selItem->unlockHint[0] ? selItem->unlockHint : selItem->source),
                         rx, dy + 42.0f * s, 11.0f * s, isOwned ? WUXIA_GOLD : WUXIA_CRIMSON);

        WuxiaUI_DrawTextWrapped(selItem->description,
                                (Rectangle){ rx, dy + 62.0f * s, rw, 56.0f * s },
                                12.0f * s, WUXIA_PARCHMENT, 4.0f);

        char statsSummary[192] = "";
        if (selItem->stats.bonusHealth > 0.0f)
            snprintf(statsSummary + strlen(statsSummary), sizeof(statsSummary) - strlen(statsSummary), "+%.0f Sinh Lực   ", selItem->stats.bonusHealth);
        if (selItem->stats.bonusMana > 0.0f)
            snprintf(statsSummary + strlen(statsSummary), sizeof(statsSummary) - strlen(statsSummary), "+%.0f Chân Khí   ", selItem->stats.bonusMana);
        if (selItem->stats.speedMultiplier > 1.0f)
            snprintf(statsSummary + strlen(statsSummary), sizeof(statsSummary) - strlen(statsSummary), "+%.0f%% Thân Pháp   ", (selItem->stats.speedMultiplier - 1.0f) * 100.0f);
        if (selItem->stats.elementalBonus > 0.0f)
            snprintf(statsSummary + strlen(statsSummary), sizeof(statsSummary) - strlen(statsSummary), "+%.0f%% Sát Thương   ", selItem->stats.elementalBonus * 100.0f);
        if (selItem->stats.elementalResist > 0.0f)
            snprintf(statsSummary + strlen(statsSummary), sizeof(statsSummary) - strlen(statsSummary), "+%.0f%% Kháng Thủ   ", selItem->stats.elementalResist * 100.0f);

        if (statsSummary[0] != '\0') {
            WuxiaUI_DrawTextMedium(statsSummary, rx, dy + 122.0f * s, 11.5f * s, WUXIA_JADE);
        }
        if (selItem->stats.specialPerk[0] != '\0') {
            WuxiaUI_DrawText(selItem->stats.specialPerk, rx, dy + 139.0f * s, 11.0f * s, WUXIA_AZURE);
        }

        Rectangle actBtn = { rx, screenH - 58.0f * s, rw, 38.0f * s };
        if (isEquipped) {
            if (selItem->slot != MODULAR_SLOT_BASE_BODY) {
                if (WuxiaUI_DrawButton(actBtn, "THÁO TRANG BỊ", WUXIA_CRIMSON, false, 13.0f * s)) {
                    PlayerWardrobe_Unequip(pw, selItem->slot);
                    PlayerWardrobe_ApplyToInstance(pw, inst);
                    Wardrobe_SaveGlobal();
                }
            }
        } else if (isOwned) {
            if (WuxiaUI_DrawButton(actBtn, "TRANG BỊ NGAY", WUXIA_GOLD, true, 13.0f * s)) {
                PlayerWardrobe_Equip(pw, selItem->id);
                PlayerWardrobe_ApplyToInstance(pw, inst);
                Wardrobe_SaveGlobal();
            }
        } else {
            if (WuxiaUI_DrawButton(actBtn, "MỞ KHÓA & TRANG BỊ", WUXIA_AZURE, false, 13.0f * s)) {
                PlayerWardrobe_UnlockItem(pw, selItem->id);
                PlayerWardrobe_Equip(pw, selItem->id);
                PlayerWardrobe_ApplyToInstance(pw, inst);
                Wardrobe_SaveGlobal();
            }
        }
    } else {
        WuxiaUI_DrawTextTitle("Chưa chọn trang bị", rx, dy + 8.0f * s, 18.0f * s, WUXIA_TEXT_MUTED);
        WuxiaUI_DrawTextWrapped("Chọn một vật phẩm trong danh sách bên trên để xem lai lịch và thuộc tính.",
                                (Rectangle){ rx, dy + 38.0f * s, rw, 56.0f * s }, 12.2f * s, WUXIA_TEXT_MUTED, 4.0f);
    }
}
