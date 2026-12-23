// open_world/ow_story_ui.c
#include "open_world/ow_story_ui.h"
#include "open_world/ow_story.h"
#include "open_world/ow_cultivation.h"
#include "character/player_profile.h"
#include "game/game_screen.h"
#include "ui/ui.h"
#include "ui/ui_theme.h"
#include "raylib.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    int         realmId;
    const char *nameVN;
    const char *hubVN;
    const char *elemVN;
    int         recRealm;
    Color       accent;
    const char *descVN;
} TravelRealmCard;

static const TravelRealmCard kTravelCards[5] = {
    { 1, "Thanh Mộc Cốc (Sông Quao)", "Bạch Khê Thôn", "Mộc", CULT_PHAM_NHAN,
      { 82, 204, 132, 255 }, "Thôn nhỏ khởi đầu, rừng trúc cổ bi và Mộc Linh hộ pháp." },
    { 3, "Hoàng Thổ Đại Mạc (Ninh Thuận)", "Ốc Đảo Hoàng Sa", "Thổ", CULT_HAU_THIEN,
      { 226, 178, 92, 255 }, "Thạch Lâm cổ đạo, Bàn Thạch Bát Cực Quyền và dấu vết phản đồ." },
    { 0, "Hàn Đàm Mẫu Sơn (Mẫu Sơn)", "Hàn Đàm Trà Quán", "Thủy", CULT_TIEN_THIEN,
      { 74, 168, 232, 255 }, "Băng tuyết hàn đàm, Tuyết Vực Kiếm Pháp và chân tướng độc chưởng." },
    { 2, "Xích Hỏa Sơn (Lý Sơn)", "Vọng Hỏa Đồn", "Hỏa", CULT_TIEN_THIEN,
      { 226, 92, 72, 255 }, "Miệng núi lửa, Cổng Tò Vò, Hỏa Cước & Giáng Long kỳ ngộ." },
    { 4, "Kim Tuyệt Cốc (Phú Quốc)", "Suối Tranh Kiếm Đình", "Kim", CULT_TONG_SU,
      { 205, 218, 236, 255 }, "Kiếm đình cổ phế và quyết chiến Hắc Diện Tôn Giả." }
};

bool OWStoryUI_IsBlockingInput(void) {
    return OWStory_IsDialogueOpen() || OWStory_IsTravelMenuOpen();
}

static void DrawWrappedTextSimple(const char *text, float x, float y, float maxW,
                                  float fontSize, float lineHeight, Color color, int maxBytes) {
    if (!text || text[0] == '\0' || maxBytes <= 0) return;
    char buf[512];
    int len = (int)strlen(text);
    if (len > maxBytes) len = maxBytes;
    if (len >= (int)sizeof(buf)) len = (int)sizeof(buf) - 1;
    // Do not cut mid-UTF8 multibyte sequence
    while (len > 0 && ((unsigned char)text[len] & 0xC0u) == 0x80u) len--;
    memcpy(buf, text, (size_t)len);
    buf[len] = '\0';

    char line[256];
    int lineLen = 0;
    float curY = y;
    const char *p = buf;
    while (*p) {
        if (*p == '\n') {
            line[lineLen] = '\0';
            if (lineLen > 0) WuxiaUI_DrawText(line, x, curY, fontSize, color);
            curY += lineHeight;
            lineLen = 0;
            p++;
            continue;
        }
        // Read next word (up to space or newline)
        const char *wStart = p;
        while (*p && *p != ' ' && *p != '\n') p++;
        int wLen = (int)(p - wStart);
        char trial[256];
        int tLen = lineLen;
        if (tLen > 0 && tLen + 1 < (int)sizeof(trial)) {
            memcpy(trial, line, (size_t)tLen);
            trial[tLen++] = ' ';
        } else if (tLen > 0) {
            memcpy(trial, line, (size_t)tLen);
        }
        int copyW = (wLen < (int)sizeof(trial) - tLen - 1) ? wLen : ((int)sizeof(trial) - tLen - 1);
        if (copyW > 0) {
            memcpy(trial + tLen, wStart, (size_t)copyW);
            tLen += copyW;
        }
        trial[tLen] = '\0';

        if (lineLen > 0 && WuxiaUI_MeasureText(trial, fontSize) > maxW) {
            line[lineLen] = '\0';
            WuxiaUI_DrawText(line, x, curY, fontSize, color);
            curY += lineHeight;
            int freshW = (wLen < (int)sizeof(line) - 1) ? wLen : ((int)sizeof(line) - 1);
            memcpy(line, wStart, (size_t)freshW);
            lineLen = freshW;
        } else {
            memcpy(line, trial, (size_t)tLen);
            lineLen = tLen;
        }
        if (*p == ' ') p++;
    }
    if (lineLen > 0) {
        line[lineLen] = '\0';
        WuxiaUI_DrawText(line, x, curY, fontSize, color);
    }
}

static Color SpeakerAccentColor(const char *speaker) {
    if (!speaker || !speaker[0]) return WUXIA_GOLD;
    if (strstr(speaker, "Tiểu Linh") || strstr(speaker, "Mộc Âm")) return WUXIA_JADE;
    if (strstr(speaker, "A Mây") || strstr(speaker, "Bà Sương") || strstr(speaker, "Liên")) return WUXIA_AZURE;
    if (strstr(speaker, "Vô Diện") || strstr(speaker, "Người Chép")) return WUXIA_CRIMSON;
    if (strstr(speaker, "Ông Từ") || strstr(speaker, "Ông Phác") || strstr(speaker, "Bác Ninh") || strstr(speaker, "Bà Chín"))
        return WUXIA_GOLD_BRIGHT;
    return WUXIA_GOLD;
}

static void DrawTitleCard(void) {
    const char *act = NULL;
    const char *title = NULL;
    float alpha = 0.0f;
    if (!OWStory_GetTitleCard(&act, &title, &alpha) || alpha <= 0.01f) return;

    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float sw = ctx->screenW;
    float sh = ctx->screenH;
    float s = ctx->scale;

    float bh = 128.0f * s;
    float by = sh * 0.25f - bh * 0.5f;
    DrawRectangleGradientV(0, (int)(by - 18.0f * s), (int)sw, (int)(18.0f * s),
                           BLANK, ColorAlpha((Color){ 6, 8, 13, 255 }, 0.78f * alpha));
    DrawRectangle(0, (int)by, (int)sw, (int)bh, ColorAlpha((Color){ 6, 8, 13, 255 }, 0.78f * alpha));
    DrawRectangleGradientV(0, (int)(by + bh), (int)sw, (int)(22.0f * s),
                           ColorAlpha((Color){ 6, 8, 13, 255 }, 0.78f * alpha), BLANK);

    float ruleW = fminf(sw * 0.58f, 640.0f * s) * (0.6f + 0.4f * alpha);
    float rx = sw * 0.5f - ruleW * 0.5f;
    WuxiaUI_DrawSpecularRule(rx, by + 6.0f * s, ruleW, ColorAlpha(WUXIA_GOLD, 0.90f * alpha), true);
    WuxiaUI_DrawSpecularRule(rx, by + bh - 8.0f * s, ruleW, ColorAlpha(WUXIA_GOLD, 0.75f * alpha), false);

    if (act && act[0]) {
        Rectangle r1 = { 0.0f, by + 18.0f * s, sw, 26.0f * s };
        WuxiaUI_DrawTextCentered(act, r1, 14.5f * s, ColorAlpha(WUXIA_GOLD, alpha));
    }
    if (title && title[0]) {
        Rectangle r2 = { 0.0f, by + 48.0f * s, sw, 54.0f * s };
        WuxiaUI_DrawTextCentered(title, r2, 30.0f * s, ColorAlpha(WUXIA_GOLD_BRIGHT, alpha));
    }
}

static void DrawDialogueOverlay(void) {
    StoryDialogueView v;
    OWStory_GetDialogueView(&v);
    if (!v.open) return;

    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float sw = ctx->screenW;
    float sh = ctx->screenH;
    float s = ctx->scale;

    // Cinematic letterbox strips framing story scenes
    float barH = 38.0f * s;
    DrawRectangle(0, 0, (int)sw, (int)barH, (Color){ 4, 6, 10, 215 });
    DrawRectangle(0, (int)(sh - 14.0f * s), (int)sw, (int)(14.0f * s), (Color){ 4, 6, 10, 215 });
    DrawLineEx((Vector2){ 0.0f, barH }, (Vector2){ sw, barH }, 1.0f, ColorAlpha(WUXIA_GOLD_DIM, 0.35f));

    bool isNarration = (!v.speakerName || v.speakerName[0] == '\0' || strcmp(v.speakerName, "Bãi Dâu") == 0);
    Color accent = v.isSteleInscription ? WUXIA_JADE : SpeakerAccentColor(v.speakerName);

    float boxW = fminf(820.0f * s, sw - 40.0f * s);
    float boxH = (v.choiceCount > 0 ? 228.0f : (isNarration ? 148.0f : 186.0f)) * s;
    Rectangle box = { sw * 0.5f - boxW * 0.5f, sh - boxH - 28.0f * s, boxW, boxH };
    WuxiaUI_DrawPanel(box, accent, true);

    int fullLen = v.fullText ? (int)strlen(v.fullText) : 0;
    int showBytes = (int)v.revealChars;
    if (showBytes < 1 && fullLen > 0) showBytes = 1;

    if (isNarration) {
        WuxiaUI_DrawSpecularRule(box.x + 28.0f * s, box.y + 18.0f * s, box.width - 56.0f * s,
                                 ColorAlpha(WUXIA_GOLD_DIM, 0.65f), true);
        DrawWrappedTextSimple(v.fullText, box.x + 36.0f * s, box.y + 34.0f * s,
                              box.width - 72.0f * s, 15.5f * s, 23.0f * s,
                              (Color){ 238, 228, 204, 255 }, showBytes);
    } else {
        // Speaker medallion + role-colored name ribbon
        WuxiaUI_DrawSpeakerMedallion((Vector2){ box.x + 38.0f * s, box.y + 32.0f * s },
                                     21.0f * s, v.speakerName, accent);
        const char *spk = v.speakerName;
        WuxiaUI_DrawTextTitle(spk, box.x + 70.0f * s, box.y + 14.0f * s, 20.0f * s, WUXIA_GOLD_BRIGHT);
        if (v.speakerTitle && v.speakerTitle[0]) {
            float nameW = WuxiaUI_MeasureTextTitle(spk, 20.0f * s);
            WuxiaUI_DrawText(TextFormat("·  %s", v.speakerTitle),
                             box.x + 82.0f * s + nameW, box.y + 20.0f * s, 13.0f * s, WUXIA_TEXT_MUTED);
        }
        WuxiaUI_DrawSpecularRule(box.x + 68.0f * s, box.y + 44.0f * s, box.width - 88.0f * s, accent, false);
        DrawWrappedTextSimple(v.fullText, box.x + 70.0f * s, box.y + 56.0f * s,
                              box.width - 98.0f * s, 15.2f * s, 22.5f * s, WUXIA_TEXT_PRIMARY, showBytes);
    }

    Rectangle closeBtn = { box.x + box.width - 78.0f * s, box.y + 12.0f * s, 64.0f * s, 26.0f * s };
    if (!v.timedScene && WuxiaUI_DrawButton(closeBtn, "ĐÓNG", WUXIA_CRIMSON, false, 12.0f * s)) {
        OWStory_CloseDialogue();
        return;
    }

    if (v.rewardPreview && v.rewardPreview[0]) {
        WuxiaUI_DrawText(v.rewardPreview, box.x + 70.0f * s, box.y + box.height - 64.0f * s,
                         12.5f * s, WUXIA_JADE);
    }

    if (v.choiceCount > 0) {
        float btnW = (box.width - 48.0f * s - (float)(v.choiceCount - 1) * 10.0f * s) / (float)v.choiceCount;
        float btnY = box.y + box.height - 46.0f * s;
        for (int i = 0; i < v.choiceCount; i++) {
            Rectangle cb = { box.x + 24.0f * s + (float)i * (btnW + 10.0f * s), btnY, btnW, 34.0f * s };
            const char *lbl = TextFormat("[%d] %s", i + 1, v.choiceLabels[i] ? v.choiceLabels[i] : "Tiếp tục");
            bool hotkey = (i == 0 && IsKeyPressed(KEY_ONE)) ||
                          (i == 1 && IsKeyPressed(KEY_TWO)) ||
                          (i == 2 && IsKeyPressed(KEY_THREE));
            if (WuxiaUI_DrawButton(cb, lbl, accent, i == 0, 13.0f * s) || hotkey) {
                OWStory_AdvanceDialogue(i);
                return;
            }
        }
    } else {
        Rectangle contBtn = { box.x + box.width - 196.0f * s, box.y + box.height - 42.0f * s, 174.0f * s, 30.0f * s };
        const char *label = v.timedScene ? "BỎ QUA [SPACE / TAB]" : "TIẾP TỤC [SPACE / F]";
        bool advanceKey = v.timedScene
            ? (IsKeyPressed(KEY_TAB) || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER))
            : (IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_F));
        if (WuxiaUI_DrawButton(contBtn, label, accent, true, 11.8f * s) || advanceKey) {
            OWStory_AdvanceDialogue(0);
            return;
        }
    }
}

static void DrawTravelModal(void) {
    if (!OWStory_IsTravelMenuOpen()) return;
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float sw = ctx->screenW;
    float sh = ctx->screenH;
    float s = ctx->scale;
    const PlayerProfile *prof = PlayerProfile_GetGlobal();
    int curRealm = GameScreen_GetExploreRealm();

    DrawRectangle(0, 0, (int)sw, (int)sh, (Color){ 6, 8, 14, 210 });
    float pw = fminf(780.0f * s, sw - 32.0f * s);
    float ph = fminf(470.0f * s, sh - 40.0f * s);
    Rectangle p = { sw * 0.5f - pw * 0.5f, sh * 0.5f - ph * 0.5f, pw, ph };
    WuxiaUI_DrawPanel(p, WUXIA_GOLD, true);

    WuxiaUI_DrawDiamond((Vector2){ p.x + 22.0f * s, p.y + 24.0f * s }, 6.0f * s, WUXIA_GOLD, WUXIA_GOLD_BRIGHT);
    WuxiaUI_DrawTextTitle("DỊCH TRẠM NGŨ HÀNH — DU NGOẠN GIANG HỒ",
                          p.x + 36.0f * s, p.y + 12.0f * s, 19.0f * s, WUXIA_GOLD_BRIGHT);

    Rectangle closeBtn = { p.x + p.width - 84.0f * s, p.y + 10.0f * s, 70.0f * s, 28.0f * s };
    if (WuxiaUI_DrawButton(closeBtn, "ĐÓNG", WUXIA_CRIMSON, false, 12.5f * s) || IsKeyPressed(KEY_ESCAPE)) {
        OWStory_CloseTravelMenu();
        return;
    }

    WuxiaUI_DrawSpecularRule(p.x + 18.0f * s, p.y + 44.0f * s, p.width - 36.0f * s, WUXIA_GOLD, true);
    WuxiaUI_DrawText(
        TextFormat("Cảnh giới hiện tại: %s  ·  Có thể tự do ngao du 5 vùng (vùng cao hơn sẽ có Uy Áp Hung Hiểm)",
                   OWCultivation_GetRealmName((int)prof->cultivationRealm)),
        p.x + 20.0f * s, p.y + 52.0f * s, 12.5f * s, WUXIA_TEXT_MUTED);

    float rowY = p.y + 78.0f * s;
    float rowH = 70.0f * s;
    for (int i = 0; i < 5; i++) {
        const TravelRealmCard *c = &kTravelCards[i];
        Rectangle card = { p.x + 20.0f * s, rowY + (float)i * (rowH + 8.0f * s), p.width - 40.0f * s, rowH };
        bool isHere = (c->realmId == curRealm);
        bool danger = ((int)prof->cultivationRealm < c->recRealm);
        DrawRectangleRec(card, isHere ? (Color){ 28, 36, 46, 235 } : (Color){ 16, 20, 28, 220 });
        DrawRectangleLinesEx(card, 1.2f, isHere ? WUXIA_GOLD_BRIGHT : ColorAlpha(c->accent, 0.55f));

        WuxiaUI_DrawText(TextFormat("%d. %s  [%s]", i + 1, c->nameVN, c->elemVN),
                         card.x + 14.0f * s, card.y + 10.0f * s, 15.0f * s, c->accent);
        WuxiaUI_DrawText(c->descVN, card.x + 14.0f * s, card.y + 32.0f * s, 12.0f * s, WUXIA_TEXT_MUTED);

        const char *recTxt = danger
            ? TextFormat("Khuyến nghị: %s (Hung Hiểm!)", OWCultivation_GetRealmName(c->recRealm))
            : TextFormat("Khuyến nghị: %s (Phù Hợp)", OWCultivation_GetRealmName(c->recRealm));
        WuxiaUI_DrawText(recTxt, card.x + 14.0f * s, card.y + 49.0f * s, 11.5f * s,
                         danger ? (Color){ 245, 115, 95, 255 } : WUXIA_JADE);

        Rectangle goBtn = { card.x + card.width - 156.0f * s, card.y + 18.0f * s, 142.0f * s, 34.0f * s };
        const char *btnLbl = isHere ? "ĐANG Ở ĐÂY" : "KHỞI HÀNH";
        if (WuxiaUI_DrawButton(goBtn, btnLbl, isHere ? WUXIA_TEXT_MUTED : c->accent, !isHere, 13.0f * s)) {
            if (!isHere) {
                OWStory_RequestTravelToRealm(c->realmId);
                OWStory_CloseTravelMenu();
                return;
            }
        }
    }
}

void OWStoryUI_DrawOverlay(void) {
    DrawTitleCard();
    DrawDialogueOverlay();
    DrawTravelModal();
}
