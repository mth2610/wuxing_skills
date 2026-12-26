// ui/ui_settings.c
// Dedicated "Where Winds Meet" Graphics Settings Modal — Presets + Custom AAA Controls.
#include "ui/ui_settings.h"
#include "ui/ui.h"
#include "ui/ui_theme.h"
#include "core/gfx_quality.h"
#include "core/gfx_settings.h"
#include "post_process/render_scale.h"
#include "post_process/scene_targets.h"
#include "raylib.h"
#include <math.h>
#include <stdio.h>

static bool     s_open = false;
static int      s_tab = 0; // 0 = Hiển Thị & Hiệu Năng, 1 = Ánh Sáng & Bóng Đổ, 2 = Hậu Kỳ & Khí Quyển
static uint32_t s_lastSeenSaveCount = 0u;
static double   s_savedToastUntil = -1.0;

void UI_Settings_Open(void) {
    s_open = true;
    s_lastSeenSaveCount = GfxSettings_GetSaveCount();
}

void UI_Settings_OpenTab(int tabIndex) {
    s_open = true;
    s_tab = (tabIndex >= 0 && tabIndex <= 2) ? tabIndex : 0;
    s_lastSeenSaveCount = GfxSettings_GetSaveCount();
}

void UI_Settings_Close(void) { s_open = false; }
void UI_Settings_Toggle(void) {
    if (s_open) UI_Settings_Close();
    else UI_Settings_Open();
}
bool UI_Settings_IsOpen(void) { return s_open; }

static const char *PresetDescriptionVN(GfxPreset preset, GfxQuality resolvedTier) {
    switch (preset) {
        case GFX_PRESET_AUTO:
            return TextFormat("Tự Động (đang dùng: %s) · Tự điều chỉnh độ phân giải và tầng đồ họa để giữ khung hình mượt",
                              GfxQuality_GetName(resolvedTier));
        case GFX_PRESET_LOW:
            return "Thấp · Ưu tiên FPS tối đa (68% độ phân giải, bóng cơ bản, FXAA, sương mù tầng cao)";
        case GFX_PRESET_MED:
            return "Trung Bình · Cân bằng hiệu năng cho laptop & di động (78% độ phân giải, bóng trung bình, FXAA)";
        case GFX_PRESET_HIGH:
            return "Cao · Chuẩn AAA mặc định (100% độ phân giải, CSM 4 tầng, Contact Shadows, GTAO, SSR, Froxel 3D, TAA)";
        case GFX_PRESET_ULTRA:
            return "Tối Đa · Đỉnh cao điện ảnh (CSM + PCSS bóng mềm, SSR, SSGI gián tiếp, Mây Thể Tích, Froxel 3D)";
        case GFX_PRESET_CUSTOM:
        default:
            return "Tùy Chỉnh · Đang áp dụng thiết lập cá nhân của bạn (tự động lưu sau mỗi thay đổi)";
    }
}

bool UI_Settings_UpdateDraw(bool liveSceneBehind) {
    if (!s_open) return false;

    WuxiaUI_BeginFrame(UI_IsTouchControlsEnabled());
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float sw = ctx->screenW;
    float sh = ctx->screenH;
    float s = ctx->scale;

    if (IsKeyPressed(KEY_ESCAPE)) {
        s_open = false;
        return true;
    }

    // Translucent backdrop: lighter over live 3D gameplay so quality changes preview in real time.
    if (!liveSceneBehind) {
        WuxiaUI_DrawBackdropWash(0.30f);
    }
    DrawRectangle(0, 0, (int)sw, (int)sh,
                  ColorAlpha(WUXIA_INK_VOID, liveSceneBehind ? 0.54f : 0.72f));

    float pw = fminf(920.0f * s, sw - 32.0f);
    float ph = fminf(610.0f * s, sh - 32.0f);
    Rectangle p = { sw * 0.5f - pw * 0.5f, sh * 0.5f - ph * 0.5f, pw, ph };
    WuxiaUI_DrawPanelAlpha(p, WUXIA_GOLD, true, liveSceneBehind ? 0.90f : 0.94f);

    const GfxSettings *cur = GfxSettings_Get();
    GfxSettings edited = *cur;
    bool editedChanged = false;
    bool hasVulkan = GfxSettings_HasVulkanCompute();

    uint32_t saveNow = GfxSettings_GetSaveCount();
    if (saveNow != s_lastSeenSaveCount) {
        s_lastSeenSaveCount = saveNow;
        s_savedToastUntil = GetTime() + 2.6;
    }

    float dx = p.x + 24.0f * s;
    float dw = p.width - 48.0f * s;

    // --- HEADER ---
    WuxiaUI_DrawInkSeal((Vector2){ dx + 16.0f * s, p.y + 29.0f * s }, 15.0f * s, "ĐỒ\nHỌA", WUXIA_CRIMSON);
    WuxiaUI_DrawTextTitle("CÀI ĐẶT ĐỒ HỌA", dx + 42.0f * s, p.y + 13.0f * s, 23.0f * s, WUXIA_GOLD_BRIGHT);

    int sceneW = SceneTargets_GetWidth() > 0 ? SceneTargets_GetWidth() : (int)sw;
    int sceneH = SceneTargets_GetHeight() > 0 ? SceneTargets_GetHeight() : (int)sh;
    int scalePct = (int)lroundf(RenderScale_GetScale() * 100.0f);
    const char *tele = TextFormat("%d FPS  ·  %d×%d (%d%%)  ·  %s",
                                  GetFPS(), sceneW, sceneH, scalePct,
                                  hasVulkan ? "Vulkan 1.1" : "OpenGL");
    WuxiaUI_DrawTextRight(tele, p.x + p.width - 134.0f * s, p.y + 21.0f * s, 11.6f * s, WUXIA_JADE);

    if (WuxiaUI_DrawIconPill((Rectangle){ p.x + p.width - 122.0f * s, p.y + 13.0f * s, 98.0f * s, 30.0f * s },
                             WUXIA_ICON_CLOSE, "Đóng", ctx->isTouchMode ? NULL : "ESC", WUXIA_CRIMSON, false)) {
        s_open = false;
        return true;
    }
    WuxiaUI_DrawSpecularRule(dx, p.y + 52.0f * s, dw, WUXIA_GOLD, true);

    // --- MASTER PRESET BAR ---
    float py = p.y + 60.0f * s;
    WuxiaUI_DrawTextMedium("MỨC ĐỒ HỌA TỔNG THỂ", dx, py, 11.2f * s, WUXIA_GOLD);
    if (cur->preset == GFX_PRESET_CUSTOM) {
        WuxiaUI_DrawTagChip((Rectangle){ dx + 168.0f * s, py - 2.0f * s, 88.0f * s, 18.0f * s },
                            "TÙY CHỈNH", WUXIA_GOLD_BRIGHT, true);
    } else if (cur->preset == GFX_PRESET_AUTO) {
        WuxiaUI_DrawTagChip((Rectangle){ dx + 168.0f * s, py - 2.0f * s, 94.0f * s, 18.0f * s },
                            "TỰ ĐỘNG", WUXIA_JADE, true);
    }
    py += 20.0f * s;

    static const char *kPresetLabels[5] = {
        "Tự Động", "Thấp", "Trung Bình", "Cao", "Tối Đa"
    };
    static const Color kPresetColors[5] = {
        WUXIA_JADE, WUXIA_TEXT_MUTED, WUXIA_AZURE, WUXIA_GOLD, WUXIA_GOLD_BRIGHT
    };
    float pGap = 8.0f * s;
    float pBtnW = (dw - pGap * 4.0f) / 5.0f;
    float pBtnH = 34.0f * s;
    for (int i = 0; i < 5; ++i) {
        Rectangle br = { dx + (float)i * (pBtnW + pGap), py, pBtnW, pBtnH };
        bool active = ((int)cur->preset == i);
        if (WuxiaUI_DrawButton(br, kPresetLabels[i], kPresetColors[i], active, 13.0f * s)) {
            GfxSettings_ApplyPreset((GfxPreset)i);
            cur = GfxSettings_Get();
            edited = *cur;
        }
    }
    py += pBtnH + 6.0f * s;
    WuxiaUI_DrawText(PresetDescriptionVN(cur->preset, GfxQuality_Get()),
                     dx + 2.0f * s, py, 11.0f * s, WUXIA_TEXT_MUTED);
    py += 20.0f * s;

    // --- 3 CATEGORY TABS ---
    float tabW = (dw - 16.0f * s) / 3.0f;
    float tabH = 34.0f * s;
    WuxiaUI_DrawHairlineDivider(dx, py + tabH, dw, ColorAlpha(WUXIA_BORDER_SUBTLE, 0.45f), true);
    if (WuxiaUI_DrawUnderlineTab((Rectangle){ dx, py, tabW, tabH },
                                 "Hiển Thị & Hiệu Năng", WUXIA_GOLD, s_tab == 0, 13.5f * s)) {
        s_tab = 0;
    }
    if (WuxiaUI_DrawUnderlineTab((Rectangle){ dx + (tabW + 8.0f * s), py, tabW, tabH },
                                 "Ánh Sáng & Bóng Đổ", WUXIA_JADE, s_tab == 1, 13.5f * s)) {
        s_tab = 1;
    }
    if (WuxiaUI_DrawUnderlineTab((Rectangle){ dx + (tabW + 8.0f * s) * 2.0f, py, tabW, tabH },
                                 "Hậu Kỳ & Khí Quyển", WUXIA_AZURE, s_tab == 2, 13.5f * s)) {
        s_tab = 2;
    }

    float ry = py + tabH + 10.0f * s;
    float rowH = 48.0f * s;
    float rowGap = 4.0f * s;

    if (s_tab == 0) {
        // Tab 0: Display & Performance
        static const char *kScaleOpts[GFX_RENDER_SCALE_COUNT] = { "68%", "72%", "78%", "85%", "92%", "100%" };
        int scaleIdx = GfxSettings_GetRenderScaleIndex(edited.renderScale);
        int newScaleIdx = WuxiaUI_DrawSegmentedRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Tỷ Lệ Độ Phân Giải (Render Scale)",
            "Giảm tỷ lệ giúp tăng FPS rõ rệt trên GPU tích hợp, giữ nguyên độ nét UI",
            kScaleOpts, GFX_RENDER_SCALE_COUNT, scaleIdx, WUXIA_GOLD, false, false);
        if (newScaleIdx != scaleIdx) {
            edited.renderScale = GfxSettings_GetRenderScaleRung(newScaleIdx);
            edited.adaptiveScale = false; // Manual scale choice turns off auto-scaling
            editedChanged = true;
        }
        ry += rowH + rowGap;

        bool newAdapt = WuxiaUI_DrawToggleRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Tự Động Co Giãn Độ Phân Giải",
            "Tự hạ bậc độ phân giải khi khung hình vượt 16 ms để giữ ổn định 60 FPS",
            edited.adaptiveScale, WUXIA_JADE, false, true);
        if (newAdapt != edited.adaptiveScale) {
            edited.adaptiveScale = newAdapt;
            editedChanged = true;
        }
        ry += rowH + rowGap;

        static const char *kFpsOpts[GFX_FPS_CAP_COUNT] = { "30", "45", "60", "120", "Không GH" };
        int fpsIdx = GfxSettings_GetFpsCapIndex(edited.fpsCap);
        int newFpsIdx = WuxiaUI_DrawSegmentedRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Giới Hạn Khung Hình (FPS)",
            "Phím tắt nhanh trong trận: [F4] · Khuyên dùng 60 FPS để ổn định nhiệt",
            kFpsOpts, GFX_FPS_CAP_COUNT, fpsIdx, WUXIA_GOLD, false, false);
        if (newFpsIdx != fpsIdx) {
            edited.fpsCap = GfxSettings_GetFpsCapOption(newFpsIdx);
            editedChanged = true;
        }
        ry += rowH + rowGap;

        static const char *kAaOpts[4] = { "Tắt", "FXAA", "SMAA", "TAA" };
        static const GfxAAMode kAaModes[4] = { GFX_AA_OFF, GFX_AA_FXAA, GFX_AA_SMAA, GFX_AA_TAA };
        int aaIdx = 0;
        for (int i = 0; i < 4; ++i) {
            if (kAaModes[i] == edited.aaMode) { aaIdx = i; break; }
        }
        int newAaIdx = WuxiaUI_DrawSegmentedRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Chống Răng Cưa (Anti-Aliasing)",
            "SMAA sắc nét tối đa, không nhòe · TAA khử răng cưa chuyển động + RCAS · FXAA nhẹ",
            kAaOpts, 4, aaIdx, WUXIA_AZURE, false, true);
        if (newAaIdx != aaIdx && newAaIdx >= 0 && newAaIdx < 4) {
            edited.aaMode = kAaModes[newAaIdx];
            editedChanged = true;
        }
        ry += rowH + rowGap;

        static const char *kTmOpts[3] = { "ACES", "AgX", "ACES 2.0" };
        int tmIdx = edited.tonemapMode;
        int newTmIdx = WuxiaUI_DrawSegmentedRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Tông Màu Điện Ảnh (Tone Mapping)",
            "ACES chuẩn cổ điển · AgX giữ độ trong vùng sáng · ACES 2.0 rực màu võ học",
            kTmOpts, 3, tmIdx, WUXIA_GOLD_BRIGHT, false, false);
        if (newTmIdx != tmIdx) {
            edited.tonemapMode = newTmIdx;
            editedChanged = true;
        }
        ry += rowH + 12.0f * s;

        // GPU Load Meter Card
        float load01 = GfxSettings_EstimateGpuLoad01(&edited);
        const char *loadLabel = (load01 < 0.35f) ? "Nhẹ (Tối ưu pin & FPS)"
                              : (load01 < 0.62f) ? "Cân Bằng (Ổn định 60 FPS)"
                              : (load01 < 0.84f) ? "Cao (Chuẩn AAA Desktop)"
                              : "Rất Nặng (GPU rời khuyến nghị)";
        Color loadCol = (load01 < 0.35f) ? WUXIA_JADE
                      : (load01 < 0.62f) ? WUXIA_AZURE
                      : (load01 < 0.84f) ? WUXIA_GOLD_BRIGHT
                      : WUXIA_CRIMSON;
        Rectangle meterBox = { dx, ry, dw, 50.0f * s };
        DrawRectangleRec(meterBox, (Color){ 18, 16, 13, 180 });
        DrawRectangleLinesEx(meterBox, 1.0f, ColorAlpha(WUXIA_BORDER_SUBTLE, 0.45f));
        WuxiaUI_DrawTextMedium("Ước Tính Tải GPU", meterBox.x + 14.0f * s, meterBox.y + 8.0f * s, 11.8f * s, WUXIA_PARCHMENT);
        WuxiaUI_DrawTextRight(loadLabel, meterBox.x + meterBox.width - 14.0f * s, meterBox.y + 8.0f * s, 11.4f * s, loadCol);
        WuxiaUI_DrawSleekBar((Rectangle){ meterBox.x + 14.0f * s, meterBox.y + 30.0f * s, meterBox.width - 28.0f * s, 8.0f * s },
                             load01, load01, WUXIA_JADE, loadCol, true);
    } else if (s_tab == 1) {
        // Tab 1: Lighting, Shadows & Reflections
        static const char *kShadOpts[5] = { "Tắt", "Thấp", "Trung Bình", "Cao", "Tối Đa" };
        int shIdx = (int)edited.shadowQuality;
        int newShIdx = WuxiaUI_DrawSegmentedRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Chất Lượng Bóng Đổ (CSM / PCSS)",
            "Cao bật CSM 4 tầng ổn định góc xoay · Tối Đa bổ sung bóng mềm PCSS",
            kShadOpts, 5, shIdx, WUXIA_GOLD, false, false);
        if (newShIdx != shIdx) {
            edited.shadowQuality = (GfxShadowLevel)newShIdx;
            editedChanged = true;
        }
        ry += rowH + rowGap;

        bool newCs = WuxiaUI_DrawToggleRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Bóng Tiếp Xúc Vi Mô (Contact Shadows)",
            "Khắc sâu bóng chân nhân vật, bậc đá và tán lá nơi shadow map khó chạm tới",
            edited.contactShadows, WUXIA_JADE, !hasVulkan, true);
        if (newCs != edited.contactShadows) {
            edited.contactShadows = newCs;
            editedChanged = true;
        }
        ry += rowH + rowGap;

        bool newGtao = WuxiaUI_DrawToggleRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Khử Tối Viền (GTAO Ambient Occlusion)",
            "Tạo chiều sâu tự nhiên ở khe tường, nếp áo và gốc cây (chỉ áp lên ánh sáng môi trường)",
            edited.gtaoEnabled, WUXIA_JADE, false, false);
        if (newGtao != edited.gtaoEnabled) {
            edited.gtaoEnabled = newGtao;
            editedChanged = true;
        }
        ry += rowH + rowGap;

        bool newSsr = WuxiaUI_DrawToggleRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Phản Chiếu Mặt Nước & Đá Ướt (SSR)",
            "Dò tia Hi-Z phản chiếu phong cảnh, kiến trúc và ánh chiêu thức trên mặt nước",
            edited.ssrEnabled, WUXIA_AZURE, !hasVulkan, true);
        if (newSsr != edited.ssrEnabled) {
            edited.ssrEnabled = newSsr;
            editedChanged = true;
        }
        ry += rowH + rowGap;

        bool newSsgi = WuxiaUI_DrawToggleRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Ánh Sáng Gián Tiếp (SSGI 1-Bounce)",
            "Lan màu hắt sáng từ lửa chiêu thức, sân đá và rừng trúc (khuyến nghị GPU mạnh)",
            edited.ssgiEnabled, WUXIA_GOLD_BRIGHT, !hasVulkan, false);
        if (newSsgi != edited.ssgiEnabled) {
            edited.ssgiEnabled = newSsgi;
            editedChanged = true;
        }
        ry += rowH + rowGap;

        static const char *kTierOpts[4] = { "Thấp", "Trung Bình", "Cao", "Tối Đa" };
        int tierIdx = (int)edited.baseQuality - (int)GFX_LOW;
        if (tierIdx < 0) tierIdx = 0;
        if (tierIdx > 3) tierIdx = 3;
        int newTierIdx = WuxiaUI_DrawSegmentedRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Chi Tiết Vật Liệu & Cây Cỏ Thế Giới",
            "Điều chỉnh mật độ cỏ hoa, tầm hiển thị cây cối, ánh sáng cụm Forward+ và PBR",
            kTierOpts, 4, tierIdx, WUXIA_GOLD, false, true);
        if (newTierIdx != tierIdx) {
            edited.baseQuality = (GfxQuality)(GFX_LOW + newTierIdx);
            edited.autoQuality = false;
            editedChanged = true;
        }
    } else {
        // Tab 2: Post-Processing & Atmosphere
        static const char *kFogOpts[3] = { "Tắt", "Tầng Cao", "Thể Tích 3D" };
        int fogIdx = (int)edited.fogQuality;
        int newFogIdx = WuxiaUI_DrawSegmentedRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Sương Mù & Tia Nắng (Fog / Froxel 3D)",
            "Thể Tích 3D dùng lưới Froxel phản xạ ánh mặt trời & chiêu thức xuyên màn sương",
            kFogOpts, 3, fogIdx, WUXIA_AZURE, false, false);
        if (newFogIdx != fogIdx) {
            edited.fogQuality = (GfxFogLevel)newFogIdx;
            editedChanged = true;
        }
        ry += rowH + rowGap;

        bool newClouds = WuxiaUI_DrawToggleRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Mây Thể Tích (Volumetric Clouds)",
            "Tái tạo mây tầng có viền ánh bạc và bóng mây chuyển động trên bầu trời",
            edited.volumetricClouds, WUXIA_AZURE, !hasVulkan, true);
        if (newClouds != edited.volumetricClouds) {
            edited.volumetricClouds = newClouds;
            editedChanged = true;
        }
        ry += rowH + rowGap;

        bool newBloom = WuxiaUI_DrawToggleRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Quầng Sáng HDR (Dual-Filter Bloom)",
            "Tạo hào quang mềm quanh kiếm khí, hỏa cầu và đèn lồng mà không lóa nền sáng",
            edited.bloomEnabled, WUXIA_GOLD_BRIGHT, false, false);
        if (newBloom != edited.bloomEnabled) {
            edited.bloomEnabled = newBloom;
            editedChanged = true;
        }
        ry += rowH + rowGap;

        bool newDof = WuxiaUI_DrawToggleRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Xóa Phông Điện Ảnh (Bokeh DoF)",
            "Làm mờ hậu cảnh theo thấu kính quang học — đẹp khi ngắm cảnh & chụp ảnh",
            edited.dofEnabled, WUXIA_JADE, false, true);
        if (newDof != edited.dofEnabled) {
            edited.dofEnabled = newDof;
            editedChanged = true;
        }
        ry += rowH + rowGap;

        bool newMb = WuxiaUI_DrawToggleRow(
            (Rectangle){ dx, ry, dw, rowH },
            "Mờ Chuyển Động (Per-Object Motion Blur)",
            "Tạo vệt tốc độ theo vận tốc nhân vật & chiêu thức khi lướt khinh công",
            edited.motionBlurEnabled, WUXIA_AZURE, false, false);
        if (newMb != edited.motionBlurEnabled) {
            edited.motionBlurEnabled = newMb;
            editedChanged = true;
        }
        ry += rowH + 12.0f * s;

        Rectangle tipBox = { dx, ry, dw, 48.0f * s };
        DrawRectangleRec(tipBox, (Color){ 18, 16, 13, 170 });
        DrawRectangleLinesEx(tipBox, 1.0f, ColorAlpha(WUXIA_BORDER_SUBTLE, 0.40f));
        WuxiaUI_DrawText("Mẹo: Mọi thay đổi áp dụng ngay lập tức lên khung cảnh 3D phía sau và tự động lưu vào assets/saves/gfx_settings.json.",
                         tipBox.x + 14.0f * s, tipBox.y + 16.0f * s, 11.2f * s, WUXIA_TEXT_MUTED);
    }

    if (editedChanged) {
        edited.autoQuality = false;
        GfxSettings_UpdateCustom(&edited);
    }

    // --- FOOTER ---
    float footY = p.y + p.height - 54.0f * s;
    WuxiaUI_DrawHairlineDivider(dx, footY - 8.0f * s, dw, ColorAlpha(WUXIA_GOLD_DIM, 0.35f), true);

    if (WuxiaUI_DrawButton((Rectangle){ dx, footY, 178.0f * s, 34.0f * s },
                           "Khôi Phục Mặc Định", WUXIA_GOLD_DIM, false, 12.0f * s)) {
        GfxSettings_ResetDefaults();
    }

    if (GfxSettings_IsPersistenceEnabled() && GetTime() < s_savedToastUntil) {
        WuxiaUI_DrawText("Đã lưu cấu hình đồ họa",
                         dx + 194.0f * s, footY + 10.0f * s, 11.6f * s, WUXIA_JADE);
    } else if (!GfxSettings_IsPersistenceEnabled()) {
        WuxiaUI_DrawText("Chế độ chỉ đọc (không ghi file cấu hình)",
                         dx + 194.0f * s, footY + 10.0f * s, 11.2f * s, WUXIA_TEXT_MUTED);
    }

    if (WuxiaUI_DrawButton((Rectangle){ dx + dw - 134.0f * s, footY, 134.0f * s, 34.0f * s },
                           ctx->isTouchMode ? "Xong" : "Xong [ESC]", WUXIA_GOLD_BRIGHT, true, 12.8f * s)) {
        s_open = false;
    }

    // Consume all pointer clicks inside the modal panel so nothing behind activates.
    if (CheckCollisionPointRec(ctx->pointerPos, p) &&
        (ctx->pointerPressed || ctx->pointerDown || ctx->pointerReleased)) {
        WuxiaUI_ConsumePointer();
    }
    return true;
}
