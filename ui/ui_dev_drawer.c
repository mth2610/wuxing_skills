// ui/ui_dev_drawer.c
// Discrete Test Drawer & Launchpad — Unified "Where Winds Meet" Ink-Wash Styling.
#include "ui/ui_dev_drawer.h"
#include "ui/ui.h"
#include "ui/ui_hub.h"
#include "ui/ui_settings.h"
#include "ui/ui_theme.h"
#include "ui/ui_wardrobe.h"
#include "core/gfx_settings.h"
#include "character/player_profile.h"
#include "character/wardrobe_system.h"
#include "net/net_transport.h"
#include "post_process/post_fx.h"
#include "post_process/dof.h"
#include "post_process/motion_blur.h"
#include "post_process/ssr.h"
#include "post_process/ssgi.h"
#include "post_process/exposure_histogram.h"
#include "core/ibl_system.h"
#include "core/clustered_lights.h"
#include "environment/env_shadow.h"
#include "environment/atmosphere_lut.h"
#include "environment/volumetric/froxel_fog.h"
#include "environment/volumetric/volumetric_clouds.h"
#include "raylib.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
extern int rlvkGetPassTimings(const char **outNames, float *outMs, int maxCount) __attribute__((weak));
#endif

static bool s_open = false;
static bool s_devHudEnabled = true;
static int  s_homeSubMode = 0; // 0 = 4 main choices, 1 = Open World picker, 2 = MOBA picker
static bool s_homeJoinBoxOpen = false;

void UI_DevDrawer_Toggle(void) { s_open = !s_open; }
void UI_DevDrawer_Open(void)   { s_open = true; }
void UI_DevDrawer_Close(void)  { s_open = false; }
bool UI_DevDrawer_IsOpen(void) { return s_open; }

bool UI_DevDrawer_IsDevHudEnabled(void) { return s_devHudEnabled; }
void UI_DevDrawer_SetDevHudEnabled(bool enabled) { s_devHudEnabled = enabled; }

typedef struct {
    int         locId;
    const char *label;
    Color       color;
} DevMapEntry;

static const DevMapEntry kDevMaps[12] = {
    { UI_HUB_LOCATION_LAM_KINH,         "Bãi Dâu (Story)",  { 116, 168, 147, 255 } },
    { UI_HUB_LOCATION_LAM_KINH_CITADEL, "Thành Lam Kinh",   { 208, 172, 102, 255 } },
    { UI_HUB_LOCATION_NUI_MAT_RONG,     "Hang Mắt Rồng",    { 104, 166, 142, 255 } },
    { UI_HUB_LOCATION_CO_LOA,           "Thành Cổ Loa",     { 196, 146, 98, 255 } },
    { UI_HUB_LOCATION_DO_BAN,           "Thành Đồ Bàn",     { 192, 98, 70, 255 } },
    { UI_HUB_LOCATION_GIA_DINH,         "Thành Gia Định",   { 112, 158, 180, 255 } },
    { UI_HUB_LOCATION_HO_CITADEL,       "Thành nhà Hồ",     { 176, 168, 136, 255 } },
    { 1,                                "Sông Quao (Mộc)",  { 112, 178, 132, 255 } },
    { 3,                                "Ninh Thuận (Thổ)", { 208, 168, 102, 255 } },
    { 0,                                "Mẫu Sơn (Thủy)",   { 112, 162, 196, 255 } },
    { 2,                                "Lý Sơn (Hỏa)",     { 196, 92, 74, 255 } },
    { 4,                                "Phú Quốc (Kim)",   { 214, 206, 188, 255 } },
};

static UIDevAction DrawOpenWorldGrid(float dx, float dy, float dw, float s, int *outParam, bool closeOverlayOnPick) {
    WuxiaUI_DrawSectionHeader(dx, dy, dw, "12 BẢN ĐỒ OPEN WORLD");
    dy += 24.0f * s;
    const int cols = 4;
    float mw = (dw - (cols - 1) * 8.0f) / cols;
    float mh = 40.0f * s;
    for (int i = 0; i < 12; i++) {
        int col = i % cols;
        int row = i / cols;
        Rectangle mr = { dx + col * (mw + 8.0f), dy + row * (mh + 8.0f), mw, mh };
        if (WuxiaUI_DrawButton(mr, kDevMaps[i].label, kDevMaps[i].color, i == 0, 12.2f * s)) {
            if (outParam) *outParam = kDevMaps[i].locId;
            if (closeOverlayOnPick) s_open = false;
            return UI_DEV_ACT_EXPLORE_LOCATION;
        }
    }
    dy += 3.0f * (mh + 8.0f) + 16.0f * s;

    WuxiaUI_DrawSectionHeader(dx, dy, dw, "NHẢY TRỰC TIẾP HỒI 1–14 (QUYỂN I · BÃI DÂU & LAM KINH)");
    dy += 24.0f * s;
    const int epCols = 7;
    float ew = (dw - (epCols - 1) * 6.0f) / epCols;
    float eh = 36.0f * s;
    for (int ep = 1; ep <= 14; ep++) {
        int col = (ep - 1) % epCols;
        int row = (ep - 1) / epCols;
        Rectangle er = { dx + col * (ew + 6.0f), dy + row * (eh + 6.0f), ew, eh };
        if (WuxiaUI_DrawButton(er, TextFormat("Hồi %d", ep), WUXIA_GOLD, false, 12.0f * s)) {
            if (outParam) *outParam = ep;
            if (closeOverlayOnPick) s_open = false;
            return UI_DEV_ACT_JUMP_EPISODE;
        }
    }
    return UI_DEV_ACT_NONE;
}

UIDevAction UI_DevDrawer_UpdateDrawHome(int *outParam, char *joinCodeBuf,
                                        int joinCodeMax, const char *statusMsg) {
    if (outParam) *outParam = 0;
    WuxiaUI_BeginFrame(UI_IsTouchControlsEnabled());
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float sw = ctx->screenW;
    float sh = ctx->screenH;
    float s = ctx->scale;

    WuxiaUI_DrawBackdropWash(0.95f);
    WuxiaUI_DrawAmbientMotes((float)GetTime(), 22, WUXIA_GOLD_BRIGHT);

    if (UI_Settings_IsOpen()) {
        UI_Settings_UpdateDraw(false);
        return UI_DEV_ACT_NONE;
    }
    if (UI_Wardrobe_IsOpen()) {
        UI_Wardrobe_UpdateDraw(Wardrobe_GetGlobalPlayer(), Wardrobe_GetGlobalModularInstance(), GetFrameTime());
        return UI_DEV_ACT_NONE;
    }
    if (UI_Hub_IsModalOpen()) {
        UI_Hub_UpdateDrawModal();
        return UI_DEV_ACT_NONE;
    }

    float pw = fminf(980.0f * s, sw - 44.0f);
    float ph = fminf(600.0f * s, sh - 44.0f);
    Rectangle p = { sw * 0.5f - pw * 0.5f, sh * 0.5f - ph * 0.5f, pw, ph };
    WuxiaUI_DrawPanelAlpha(p, WUXIA_GOLD, true, 0.80f);

    float dx = p.x + 32.0f * s;
    float dw = p.width - 64.0f * s;

    // Header
    WuxiaUI_DrawInkSeal((Vector2){ dx + 18.0f * s, p.y + 36.0f * s }, 18.0f * s, "DEV", WUXIA_AZURE);
    WuxiaUI_DrawTextTitle("NGŨ HÀNH TỶ VÕ · TRUNG TÂM THỬ NGHIỆM",
                          dx + 50.0f * s, p.y + 18.0f * s, 25.0f * s, WUXIA_GOLD_BRIGHT);
    WuxiaUI_DrawText("Khởi chạy nhanh 4 chế độ kiểm thử · Không tải trước bản đồ 3D",
                     dx + 51.0f * s, p.y + 46.0f * s, 11.6f * s, WUXIA_TEXT_MUTED);

    if (s_homeSubMode != 0) {
        if (WuxiaUI_DrawIconPill((Rectangle){ p.x + p.width - 148.0f * s, p.y + 22.0f * s, 116.0f * s, 32.0f * s },
                                 WUXIA_ICON_CLOSE, "Quay lại", "ESC", WUXIA_GOLD, false) ||
            IsKeyPressed(KEY_ESCAPE)) {
            s_homeSubMode = 0;
            s_homeJoinBoxOpen = false;
            return UI_DEV_ACT_NONE;
        }
    } else {
        if (WuxiaUI_DrawIconPill((Rectangle){ p.x + p.width - 138.0f * s, p.y + 22.0f * s, 106.0f * s, 32.0f * s },
                                 WUXIA_ICON_CLOSE, "Thoát", "ESC", WUXIA_CRIMSON, false) ||
            IsKeyPressed(KEY_ESCAPE)) {
            return UI_DEV_ACT_EXIT;
        }
    }
    WuxiaUI_DrawSpecularRule(dx, p.y + 72.0f * s, dw, WUXIA_GOLD, true);

    float bodyY = p.y + 94.0f * s;

    if (s_homeSubMode == 0) {
        float gap = 22.0f * s;
        float tileW = (dw - gap) * 0.5f;
        float tileH = fminf(148.0f * s, (p.height - 246.0f * s) * 0.5f);

        if (WuxiaUI_DrawFeatureTile((Rectangle){ dx, bodyY, tileW, tileH },
                                    WUXIA_ICON_COMPASS, "1 · OPEN WORLD",
                                    "Chọn 12 bản đồ (Bãi Dâu, Lam Kinh, Cổ Loa, 5 vùng Ngũ Hành) & Hồi 1–14",
                                    "1", WUXIA_JADE, true, false) || IsKeyPressed(KEY_ONE)) {
            s_homeSubMode = 1;
            return UI_DEV_ACT_NONE;
        }
        if (WuxiaUI_DrawFeatureTile((Rectangle){ dx + tileW + gap, bodyY, tileW, tileH },
                                    WUXIA_ICON_CROSSED_SWORDS, "2 · ĐẤU TRƯỜNG MOBA",
                                    "Song Linh Hộ Pháp 1v1 / 2v2 · Online EOS · Boss Cổ Điển",
                                    "2", WUXIA_CRIMSON, false, false) || IsKeyPressed(KEY_TWO)) {
            s_homeSubMode = 2;
            return UI_DEV_ACT_NONE;
        }
        if (WuxiaUI_DrawFeatureTile((Rectangle){ dx, bodyY + tileH + gap, tileW, tileH },
                                    WUXIA_ICON_FIST, "3 · SKILL SANDBOX",
                                    "Thử nghiệm & tinh chỉnh võ học trực tiếp trên DEFAULT_ARENA",
                                    "3", WUXIA_GOLD_BRIGHT, false, false) || IsKeyPressed(KEY_THREE)) {
            return UI_DEV_ACT_SANDBOX;
        }
        if (WuxiaUI_DrawFeatureTile((Rectangle){ dx + tileW + gap, bodyY + tileH + gap, tileW, tileH },
                                    WUXIA_ICON_SPARK_EVENT, "4 · VFX TESTER",
                                    "Kiểm tra hiệu ứng hình ảnh & độ tương phản trên DEFAULT_ARENA",
                                    "4", WUXIA_AZURE, false, false) || IsKeyPressed(KEY_FOUR)) {
            return UI_DEV_ACT_VFX_TESTER;
        }

        float utilY = p.y + p.height - 118.0f * s;
        WuxiaUI_DrawHairlineDivider(dx, utilY - 12.0f * s, dw, ColorAlpha(WUXIA_GOLD_DIM, 0.35f), true);
        WuxiaUI_DrawTextMedium("LUỒNG CHƠI THẬT & CÔNG CỤ", dx, utilY - 2.0f * s, 10.8f * s, WUXIA_GOLD);
        utilY += 18.0f * s;

        float bw5 = (dw - 32.0f) / 5.0f;
        if (WuxiaUI_DrawButton((Rectangle){ dx, utilY, bw5, 34.0f * s },
                               "Màn Hình Chính", WUXIA_GOLD_BRIGHT, true, 11.6f * s)) {
            return UI_DEV_ACT_OPEN_REAL_TITLE;
        }
        if (WuxiaUI_DrawButton((Rectangle){ dx + (bw5 + 8.0f) * 1.0f, utilY, bw5, 34.0f * s },
                               "Tạo Nhân Vật", WUXIA_AZURE, false, 11.6f * s)) {
            return UI_DEV_ACT_OPEN_CHAR_CREATE;
        }
        if (WuxiaUI_DrawButton((Rectangle){ dx + (bw5 + 8.0f) * 2.0f, utilY, bw5, 34.0f * s },
                               "Tủ Đồ 3D [B]", WUXIA_AZURE, false, 11.6f * s) || IsKeyPressed(KEY_B)) {
            UI_Wardrobe_Open(Wardrobe_GetGlobalPlayer(), Wardrobe_GetGlobalModularInstance());
            return UI_DEV_ACT_NONE;
        }
        if (WuxiaUI_DrawButton((Rectangle){ dx + (bw5 + 8.0f) * 3.0f, utilY, bw5, 34.0f * s },
                               "Võ Học / Ký Sự", WUXIA_GOLD, false, 11.6f * s)) {
            UI_Hub_OpenModal(0);
            return UI_DEV_ACT_NONE;
        }
        if (WuxiaUI_DrawButton((Rectangle){ dx + (bw5 + 8.0f) * 4.0f, utilY, bw5, 34.0f * s },
                               "Cài Đặt Đồ Họa", WUXIA_JADE, false, 11.6f * s)) {
            UI_Settings_Open();
            return UI_DEV_ACT_NONE;
        }

        utilY += 42.0f * s;
        float tw3 = (dw - 16.0f) / 3.0f;
        bool devAll = PlayerProfile_IsDevUnlockAll();
        bool ch1Done = PlayerProfile_IsChapter1Completed();
        if (WuxiaUI_DrawButton((Rectangle){ dx, utilY, tw3, 30.0f * s },
                               s_devHudEnabled ? "HUD Test F5–F8: BẬT" : "HUD Test F5–F8: TẮT",
                               s_devHudEnabled ? WUXIA_JADE : WUXIA_TEXT_MUTED, s_devHudEnabled, 11.2f * s)) {
            s_devHudEnabled = !s_devHudEnabled;
        }
        if (WuxiaUI_DrawButton((Rectangle){ dx + (tw3 + 8.0f) * 1.0f, utilY, tw3, 30.0f * s },
                               devAll ? "Unlock All: BẬT" : "Unlock All: TẮT",
                               devAll ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_MUTED, devAll, 11.2f * s)) {
            PlayerProfile_SetDevUnlockAll(!devAll);
        }
        if (WuxiaUI_DrawButton((Rectangle){ dx + (tw3 + 8.0f) * 2.0f, utilY, tw3, 30.0f * s },
                               ch1Done ? "Ch.1 Xong: CÓ (Tắt)" : "Giả lập Ch.1 Xong",
                               ch1Done ? WUXIA_JADE : WUXIA_CRIMSON, ch1Done, 11.2f * s)) {
            if (ch1Done) PlayerProfile_ClearStoryFlag(PLAYER_STORY_FLAG_CH1_COMPLETED);
            else PlayerProfile_SetStoryFlag(PLAYER_STORY_FLAG_CH1_COMPLETED);
            PlayerProfile_SaveGlobal();
        }
    } else if (s_homeSubMode == 1) {
        UIDevAction act = DrawOpenWorldGrid(dx, bodyY, dw, s, outParam, false);
        if (act != UI_DEV_ACT_NONE) return act;
        WuxiaUI_DrawText("Mẹo: Vào Bãi Dâu giữ nguyên phím test F5 (mục tiêu), F6 (qua bước), F7/F8 (đổi hồi 1–14) khi HUD Test BẬT.",
                         dx, p.y + p.height - 46.0f * s, 11.5f * s, WUXIA_TEXT_MUTED);
    } else {
        WuxiaUI_DrawSectionHeader(dx, bodyY, dw, "CHẾ ĐỘ MOBA · SONG LINH HỘ PHÁP");
        float mTop = bodyY + 28.0f * s;
        float gap = 16.0f * s;
        float bw2 = (dw - gap) * 0.5f;
        if (WuxiaUI_DrawFeatureTile((Rectangle){ dx, mTop, bw2, 96.0f * s },
                                    WUXIA_ICON_CROSSED_SWORDS, "MOBA 1v1", "Song Linh Hộ Pháp (Offline vs Bot)",
                                    "1", WUXIA_GOLD_BRIGHT, true, false) ||
            (!s_homeJoinBoxOpen && IsKeyPressed(KEY_ONE))) {
            return UI_DEV_ACT_MOBA_1V1;
        }
        if (WuxiaUI_DrawFeatureTile((Rectangle){ dx + bw2 + gap, mTop, bw2, 96.0f * s },
                                    WUXIA_ICON_CROSSED_SWORDS, "MOBA 2v2", "Tổ Đội Tranh Trụ (Offline vs Bot)",
                                    "2", WUXIA_CRIMSON, false, false) ||
            (!s_homeJoinBoxOpen && IsKeyPressed(KEY_TWO))) {
            return UI_DEV_ACT_MOBA_2V2;
        }

        float row2Y = mTop + 116.0f * s;
        bool onlineUp = Net_OnlineAvailable();
        float bw3 = (dw - gap * 2.0f) / 3.0f;
        if (WuxiaUI_DrawFeatureTile((Rectangle){ dx, row2Y, bw3, 76.0f * s },
                                    WUXIA_ICON_SPARK_EVENT, "Tạo Phòng Online",
                                    onlineUp ? "Mời bạn qua mã phòng EOS" : "Chưa bật EOS",
                                    NULL, WUXIA_AZURE, false, !onlineUp)) {
            return UI_DEV_ACT_HOST_ONLINE;
        }
        if (WuxiaUI_DrawFeatureTile((Rectangle){ dx + bw3 + gap, row2Y, bw3, 76.0f * s },
                                    WUXIA_ICON_CHAT, "Vào Phòng Online",
                                    onlineUp ? "Nhập mã phòng để tham gia" : "Chưa bật EOS",
                                    NULL, WUXIA_JADE, false, !onlineUp)) {
            s_homeJoinBoxOpen = !s_homeJoinBoxOpen;
        }
        if (WuxiaUI_DrawFeatureTile((Rectangle){ dx + (bw3 + gap) * 2.0f, row2Y, bw3, 76.0f * s },
                                    WUXIA_ICON_SWORD, "Boss Cổ Điển",
                                    "Đấu Hắc Diện Tôn Giả",
                                    NULL, WUXIA_GOLD_DIM, false, false)) {
            return UI_DEV_ACT_BOSS_CLASSIC;
        }

        float extraY = row2Y + 94.0f * s;
        if (s_homeJoinBoxOpen && joinCodeBuf != NULL) {
            int len = (int)strlen(joinCodeBuf);
            int ch;
            while ((ch = GetCharPressed()) != 0) {
                if (ch >= 'a' && ch <= 'z') ch -= 32;
                if (((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) && len < joinCodeMax - 1) {
                    joinCodeBuf[len++] = (char)ch;
                    joinCodeBuf[len] = '\0';
                }
            }
            if (IsKeyPressed(KEY_BACKSPACE) && len > 0) joinCodeBuf[--len] = '\0';
            Rectangle jb = { dx, extraY, dw - 108.0f * s, 40.0f * s };
            DrawRectangleRec(jb, (Color){ 18, 16, 13, 240 });
            DrawLineEx((Vector2){ jb.x, jb.y + jb.height }, (Vector2){ jb.x + jb.width, jb.y + jb.height }, 1.5f, WUXIA_GOLD);
            WuxiaUI_DrawText(TextFormat("Mã phòng: %s_", joinCodeBuf), jb.x + 12.0f * s, jb.y + 11.0f * s, 14.5f * s, WUXIA_GOLD_BRIGHT);
            if (WuxiaUI_DrawButton((Rectangle){ dx + dw - 96.0f * s, extraY, 96.0f * s, 40.0f * s },
                                   "VÀO", WUXIA_JADE, len >= 3, 14.0f * s) ||
                (IsKeyPressed(KEY_ENTER) && len >= 3)) {
                if (len >= 3) return UI_DEV_ACT_JOIN_ONLINE;
            }
            extraY += 50.0f * s;
        }
        if (statusMsg && statusMsg[0] != '\0') {
            WuxiaUI_DrawTextWrapped(statusMsg, (Rectangle){ dx, extraY, dw, 44.0f * s }, 12.5f * s, WUXIA_CRIMSON, 3.0f);
        }
    }

    return UI_DEV_ACT_NONE;
}

UIDevAction UI_DevDrawer_UpdateDraw(int *outParam) {
    if (outParam) *outParam = 0;
    if (!s_open) return UI_DEV_ACT_NONE;

    WuxiaUI_BeginFrame(UI_IsTouchControlsEnabled());
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float sw = ctx->screenW;
    float sh = ctx->screenH;
    float s = ctx->scale;

    DrawRectangle(0, 0, (int)sw, (int)sh, ColorAlpha(WUXIA_INK_VOID, 0.80f));

    float pw = fminf(920.0f * s, sw - 32.0f);
    float ph = fminf(685.0f * s, sh - 24.0f);
    Rectangle p = { sw * 0.5f - pw * 0.5f, sh * 0.5f - ph * 0.5f, pw, ph };
    WuxiaUI_DrawPanelAlpha(p, WUXIA_GOLD, true, 0.94f);

    WuxiaUI_DrawInkSeal((Vector2){ p.x + 36.0f, p.y + 30.0f }, 16.0f, "DEV", WUXIA_AZURE);
    WuxiaUI_DrawTextTitle("PHÒNG THỬ NGHIỆM & CÔNG CỤ TEST", p.x + 62.0f, p.y + 15.0f, 23.0f, WUXIA_GOLD_BRIGHT);
    if (WuxiaUI_DrawButton((Rectangle){ p.x + p.width - 252.0f, p.y + 14.0f, 128.0f, 32.0f },
                           "Về Test Hub", WUXIA_GOLD_BRIGHT, true, 12.0f)) {
        s_open = false;
        s_homeSubMode = 0;
        return UI_DEV_ACT_RETURN_TEST_HUB;
    }
    if (WuxiaUI_DrawIconPill((Rectangle){ p.x + p.width - 116.0f, p.y + 14.0f, 100.0f, 32.0f },
                             WUXIA_ICON_CLOSE, "Đóng", "F12", WUXIA_CRIMSON, false) ||
        IsKeyPressed(KEY_ESCAPE)) {
        s_open = false;
        return UI_DEV_ACT_NONE;
    }
    WuxiaUI_DrawSpecularRule(p.x + 20.0f, p.y + 54.0f, p.width - 40.0f, WUXIA_GOLD, true);

    float dx = p.x + 22.0f;
    float dw = p.width - 44.0f;
    float dy = p.y + 68.0f;

    WuxiaUI_DrawSectionHeader(dx, dy, dw, "TRANG TEST & VÀO NHANH MOBA");
    dy += 24.0f;
    float bw5 = (dw - 32.0f) / 5.0f;
    if (WuxiaUI_DrawButton((Rectangle){ dx, dy, bw5, 38.0f }, "Skill Sandbox", WUXIA_GOLD, false, 12.5f)) {
        s_open = false; return UI_DEV_ACT_SANDBOX;
    }
    if (WuxiaUI_DrawButton((Rectangle){ dx + (bw5 + 8.0f) * 1.0f, dy, bw5, 38.0f }, "VFX Tester", WUXIA_AZURE, false, 12.5f)) {
        s_open = false; return UI_DEV_ACT_VFX_TESTER;
    }
    if (WuxiaUI_DrawButton((Rectangle){ dx + (bw5 + 8.0f) * 2.0f, dy, bw5, 38.0f }, "MOBA 1v1", WUXIA_JADE, false, 12.5f)) {
        s_open = false; return UI_DEV_ACT_MOBA_1V1;
    }
    if (WuxiaUI_DrawButton((Rectangle){ dx + (bw5 + 8.0f) * 3.0f, dy, bw5, 38.0f }, "MOBA 2v2", WUXIA_CRIMSON, false, 12.5f)) {
        s_open = false; return UI_DEV_ACT_MOBA_2V2;
    }
    if (WuxiaUI_DrawButton((Rectangle){ dx + (bw5 + 8.0f) * 4.0f, dy, bw5, 38.0f }, "Boss Cổ Điển", WUXIA_GOLD_DIM, false, 12.5f)) {
        s_open = false; return UI_DEV_ACT_BOSS_CLASSIC;
    }
    dy += 50.0f;

    UIDevAction gridAct = DrawOpenWorldGrid(dx, dy, dw, 1.0f, outParam, true);
    if (gridAct != UI_DEV_ACT_NONE) return gridAct;
    dy += 302.0f;

    WuxiaUI_DrawSectionHeader(dx, dy, dw, "CỜ TRẠNG THÁI & THỬ NGHIỆM");
    dy += 24.0f;
    float tw4 = (dw - 24.0f) / 4.0f;
    bool ch1Done = PlayerProfile_IsChapter1Completed();
    bool devAll = PlayerProfile_IsDevUnlockAll();
    bool setupDone = PlayerProfile_IsSetupCompleted();

    if (WuxiaUI_DrawButton((Rectangle){ dx, dy, tw4, 38.0f },
                           s_devHudEnabled ? "HUD Test F5-F8: BẬT" : "HUD Test F5-F8: TẮT",
                           s_devHudEnabled ? WUXIA_JADE : WUXIA_TEXT_MUTED, s_devHudEnabled, 11.5f)) {
        s_devHudEnabled = !s_devHudEnabled;
    }
    if (WuxiaUI_DrawButton((Rectangle){ dx + (tw4 + 8.0f) * 1.0f, dy, tw4, 38.0f },
                           devAll ? "Unlock All: BẬT" : "Unlock All: TẮT",
                           devAll ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_MUTED, devAll, 11.5f)) {
        PlayerProfile_SetDevUnlockAll(!devAll);
    }
    if (WuxiaUI_DrawButton((Rectangle){ dx + (tw4 + 8.0f) * 2.0f, dy, tw4, 38.0f },
                           ch1Done ? "Ch.1 Xong: CÓ (Tắt)" : "Giả lập Ch.1 Xong",
                           ch1Done ? WUXIA_JADE : WUXIA_CRIMSON, ch1Done, 11.5f)) {
        if (ch1Done) PlayerProfile_ClearStoryFlag(PLAYER_STORY_FLAG_CH1_COMPLETED);
        else PlayerProfile_SetStoryFlag(PLAYER_STORY_FLAG_CH1_COMPLETED);
        PlayerProfile_SaveGlobal();
    }
    if (WuxiaUI_DrawButton((Rectangle){ dx + (tw4 + 8.0f) * 3.0f, dy, tw4, 38.0f },
                           "Mở Tạo Nhân Vật", WUXIA_AZURE, false, 11.5f)) {
        s_open = false;
        return UI_DEV_ACT_OPEN_CHAR_CREATE;
    }
    dy += 48.0f;

    // AAA Phase 7 — Render Pipeline Telemetry, GPU Pass Profiler & Cinematic Toggles
    WuxiaUI_DrawSectionHeader(dx, dy, dw, "AAA RENDERING PIPELINE & GPU PASS PROFILER");
    dy += 22.0f;
    {
        static const char *kTmNames[3] = { "ACES", "AgX", "ACES 2.0" };
        PostFXTonemapMode curTm = PostFX_GetTonemapMode();
        DoFConfig dofCfg = DoF_GetConfig();
        bool mbOn = MotionBlur_IsEnabled();
        float bw3 = (dw - 16.0f) / 3.0f;
        if (WuxiaUI_DrawButton((Rectangle){ dx, dy, bw3, 30.0f },
                               TextFormat("Tonemap: %s", kTmNames[(int)curTm % 3]),
                               WUXIA_GOLD_BRIGHT, true, 11.2f)) {
            PostFXTonemapMode nextTm = (PostFXTonemapMode)(((int)curTm + 1) % 3);
            PostFX_SetTonemapMode(nextTm);
            GfxSettings_SetTonemapMode((int)nextTm);
        }
        if (WuxiaUI_DrawButton((Rectangle){ dx + bw3 + 8.0f, dy, bw3, 30.0f },
                               dofCfg.enabled ? "Bokeh DoF: ON" : "Bokeh DoF: OFF",
                               dofCfg.enabled ? WUXIA_JADE : WUXIA_TEXT_MUTED, dofCfg.enabled, 11.2f)) {
            dofCfg.enabled = !dofCfg.enabled;
            DoF_SetConfig(dofCfg);
            GfxSettings_SetDoFEnabled(dofCfg.enabled);
        }
        if (WuxiaUI_DrawButton((Rectangle){ dx + (bw3 + 8.0f) * 2.0f, dy, bw3, 30.0f },
                               mbOn ? "Motion Blur: ON" : "Motion Blur: OFF",
                               mbOn ? WUXIA_AZURE : WUXIA_TEXT_MUTED, mbOn, 11.2f)) {
            MotionBlur_SetEnabled(!mbOn);
            GfxSettings_SetMotionBlurEnabled(!mbOn);
        }
        dy += 34.0f;

        WuxiaUI_DrawText(TextFormat("Active: IBL:%d | Clust:%d | CSM:%d | SSR:%d | SSGI:%d | Atmo:%d | Froxel:%d | Clouds:%d | HistExp:%d",
                                    IBL_IsReady() ? 1 : 0, ClusteredLights_GetActiveLightCount(),
                                    EnvShadow_IsCSMActive() ? 1 : 0, SSR_IsActive() ? 1 : 0,
                                    SSGI_IsActive() ? 1 : 0, AtmosphereLUT_IsReady() ? 1 : 0,
                                    FroxelFog_IsActive() ? 1 : 0, VolumetricClouds_IsActive() ? 1 : 0,
                                    ExposureHistogram_IsReady() ? 1 : 0),
                         dx, dy, 11.0f, WUXIA_JADE);
        dy += 16.0f;

#if defined(__GNUC__) || defined(__clang__)
        if (rlvkGetPassTimings) {
            const char *passNames[8];
            float passMs[8];
            int nPass = rlvkGetPassTimings(passNames, passMs, 8);
            if (nPass > 0) {
                char line[256];
                int off = snprintf(line, sizeof(line), "GPU Pass ms: ");
                for (int i = 0; i < nPass && off < (int)sizeof(line) - 24; i++) {
                    off += snprintf(line + off, sizeof(line) - (size_t)off, "%s=%.2f  ",
                                    passNames[i] ? passNames[i] : "?", passMs[i]);
                }
                WuxiaUI_DrawText(line, dx, dy, 10.8f, WUXIA_GOLD);
            }
        }
#endif
        dy += 18.0f;
    }

    PlayerProfile *prof = PlayerProfile_GetGlobal();
    WuxiaUI_DrawText(TextFormat("Hồ sơ: %s  ·  Giới tính: %s  ·  Setup: %s  ·  MOBA: %s",
                                PlayerProfile_GetDisplayName(),
                                (prof->playerGender == PLAYER_GENDER_FEMALE) ? "Nữ" : "Nam",
                                setupDone ? "Đã xong" : "Lần đầu",
                                PlayerProfile_IsMobaUnlocked() ? "Đã mở" : "Đang khóa"),
                     dx, dy + 8.0f, 12.0f, WUXIA_TEXT_MUTED);
    if (WuxiaUI_DrawButton((Rectangle){ dx + dw - 180.0f, dy, 180.0f, 34.0f },
                           "Tạo Phòng Online (EOS)", WUXIA_AZURE, false, 11.5f)) {
        s_open = false;
        return UI_DEV_ACT_HOST_ONLINE;
    }

    return UI_DEV_ACT_NONE;
}
