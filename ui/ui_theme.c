// ui/ui_theme.c
// "Where Winds Meet" UI Theme: warm sumi-ink wash, Xuan silk grain, huiwen filigree & calligraphic icons.
#include "ui/ui_theme.h"
#include "core/resource_manager.h"
#include "rlgl.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

// Emit filled 2D triangles/diamonds/lines inside RL_QUADS so shapes stay in the same
// rlgl batch as DrawRectangle instead of triggering RL_TRIANGLES flushes (raylib's
// DrawLineEx switches to RL_TRIANGLES on every single segment!).
static void DrawQuad4(Vector2 p0, Vector2 p1, Vector2 p2, Vector2 p3, Color col) {
    rlSetTexture(0);
    rlBegin(RL_QUADS);
    rlColor4ub(col.r, col.g, col.b, col.a);
    rlTexCoord2f(0.0f, 0.0f); rlVertex2f(p0.x, p0.y);
    rlTexCoord2f(0.0f, 0.0f); rlVertex2f(p1.x, p1.y);
    rlTexCoord2f(0.0f, 0.0f); rlVertex2f(p2.x, p2.y);
    rlTexCoord2f(0.0f, 0.0f); rlVertex2f(p3.x, p3.y);
    rlEnd();
}

static void DrawTriAsQuad(Vector2 p0, Vector2 p1, Vector2 p2, Color col) {
    DrawQuad4(p0, p1, p2, p2, col);
}

void WuxiaUI_DrawLineQuad(Vector2 a, Vector2 b, float thick, Color col) {
    float dx = b.x - a.x, dy = b.y - a.y;
    float lenSq = dx * dx + dy * dy;
    if (lenSq < 1e-6f || thick <= 0.0f) return;
    float halfT = 0.5f * thick / sqrtf(lenSq);
    float nx = -dy * halfT, ny = dx * halfT;
    DrawQuad4((Vector2){ a.x - nx, a.y - ny },
              (Vector2){ a.x + nx, a.y + ny },
              (Vector2){ b.x + nx, b.y + ny },
              (Vector2){ b.x - nx, b.y - ny }, col);
}

static void DrawKeycapBoxOnly(float x, float y, float w, float h, bool highlighted) {
    Rectangle r = { x, y, w, h };
    Color bg = highlighted ? (Color){ 58, 45, 26, 232 } : (Color){ 16, 14, 12, 208 };
    Color bd = highlighted ? WUXIA_GOLD_BRIGHT : ColorAlpha(WUXIA_GOLD_DIM, 0.62f);
    DrawRectangleRec(r, bg);
    WuxiaUI_DrawLineQuad((Vector2){ r.x + 2.0f, r.y }, (Vector2){ r.x + r.width - 2.0f, r.y }, 1.0f, bd);
    WuxiaUI_DrawLineQuad((Vector2){ r.x + 2.0f, r.y + r.height }, (Vector2){ r.x + r.width - 2.0f, r.y + r.height }, 1.0f, ColorAlpha(bd, 0.72f));
    WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y + 2.0f }, (Vector2){ r.x, r.y + r.height - 2.0f }, 1.0f, ColorAlpha(bd, 0.48f));
    WuxiaUI_DrawLineQuad((Vector2){ r.x + r.width, r.y + 2.0f }, (Vector2){ r.x + r.width, r.y + r.height - 2.0f }, 1.0f, ColorAlpha(bd, 0.48f));
}

#ifndef PI
#define PI 3.14159265358979323846f
#endif

static Font s_fontBodySm  = { 0 }; // 20px Be Vietnam Pro Medium (small HUD tags, keycaps, buttons)
static Font s_fontBodyMd  = { 0 }; // 30px Be Vietnam Pro Regular (body, cards, story prose)
static Font s_fontTitleLg = { 0 }; // 52px Philosopher Bold (calligraphic flared Wuxia display serif)
static bool s_wuxiaFontLoaded = false;

static Texture2D s_atlasTex     = { 0 };
static Texture2D s_paperTex     = { 0 };
static Texture2D s_inkWashTex   = { 0 };
static Texture2D s_mountainsTex = { 0 };
static bool      s_texturesLoaded = false;

static WuxiaUIContext s_ctx = { 0 };
#define MAX_HUD_EXCLUSION_RECTS 8
static Rectangle s_hudExclusionRects[MAX_HUD_EXCLUSION_RECTS];
static int       s_hudExclusionCount = 0;

// Exact sprite coordinates inside assets/textures/ui/wwm_ui_atlas.png (1024x1024)
static const Rectangle kRectCorner      = {   1.0f,   1.0f, 126.0f, 126.0f };
static const Rectangle kRectSealFrame   = { 129.0f,   1.0f, 126.0f, 126.0f };
static const Rectangle kRectCenterClasp = { 257.0f,   1.0f, 126.0f, 126.0f };
static const Rectangle kRectBrushHi     = { 385.0f,   1.0f, 382.0f,  62.0f };
static const Rectangle kRectBrushRule   = { 385.0f,  65.0f, 382.0f,  62.0f };
static const Rectangle kRectGlowMote    = { 769.0f,   1.0f, 126.0f, 126.0f };
static const Rectangle kRectInkRibbon   = {   1.0f, 129.0f, 510.0f, 126.0f };
static const Rectangle kRectCompassRim  = { 513.0f, 129.0f, 254.0f, 254.0f };
static const Rectangle kRectSkillRing   = { 769.0f, 129.0f, 254.0f, 254.0f };
static const Rectangle kRectSkillDiam   = {   1.0f, 257.0f, 254.0f, 254.0f };
static const Rectangle kRectMedRing     = { 257.0f, 257.0f, 254.0f, 254.0f };
static const Rectangle kRectPetal       = { 257.0f, 769.0f, 126.0f, 126.0f };
static const Rectangle kRectSpotlight   = { 513.0f, 769.0f, 254.0f, 254.0f };
static const Rectangle kRectBarInk      = { 769.0f, 769.0f, 254.0f, 126.0f };

static void EnsureTexturesLoaded(void) {
    if (s_texturesLoaded) return;
    s_texturesLoaded = true;
    s_atlasTex = ResourceManager_LoadTextureVariant(
        "assets/textures/ui/wwm_ui_atlas.png", false, TEXTURE_FILTER_BILINEAR, TEXTURE_WRAP_CLAMP);
    s_paperTex = ResourceManager_LoadTextureVariant(
        "assets/textures/ui/wwm_paper_grain.png", false, TEXTURE_FILTER_BILINEAR, TEXTURE_WRAP_REPEAT);
    s_inkWashTex = ResourceManager_LoadTextureVariant(
        "assets/textures/ui/wwm_ink_wash_blob.png", false, TEXTURE_FILTER_BILINEAR, TEXTURE_WRAP_CLAMP);
    s_mountainsTex = ResourceManager_LoadTextureVariant(
        "assets/textures/ui/wwm_mountains_wash.png", false, TEXTURE_FILTER_BILINEAR, TEXTURE_WRAP_CLAMP);
    TraceLog(LOG_INFO, "WUXIA_UI: Loaded atlas=%u paper=%u inkWash=%u backdrop=%u",
             s_atlasTex.id, s_paperTex.id, s_inkWashTex.id, s_mountainsTex.id);
}

void WuxiaUI_Init(void) {
    if (!s_wuxiaFontLoaded) {
        s_wuxiaFontLoaded = true;
        s_fontBodySm  = ResourceManager_LoadFont("assets/fonts/ui_font_med.ttf", 22);
        if (s_fontBodySm.texture.id == 0)
            s_fontBodySm = ResourceManager_LoadFont("assets/fonts/ui_font.ttf", 22);
        s_fontBodyMd  = ResourceManager_LoadFont("assets/fonts/ui_font.ttf", 30);
        s_fontTitleLg = ResourceManager_LoadFont("assets/fonts/wuxia_ui.ttf", 52);
        if (s_fontBodySm.texture.id == 0)  s_fontBodySm  = GetFontDefault();
        if (s_fontBodyMd.texture.id == 0)  s_fontBodyMd  = s_fontBodySm;
        if (s_fontTitleLg.texture.id == 0) s_fontTitleLg = s_fontBodyMd;
        TraceLog(LOG_INFO, "WUXIA_UI: Initialized 3-tier Vietnamese Wuxia font atlases (sm=%d, md=%d, lg=%d)",
                 s_fontBodySm.glyphCount, s_fontBodyMd.glyphCount, s_fontTitleLg.glyphCount);
    }
    EnsureTexturesLoaded();
}

void WuxiaUI_Shutdown(void) {
    // Fonts & textures are owned and freed by ResourceManager_Unload().
    s_fontBodySm  = (Font){ 0 };
    s_fontBodyMd  = (Font){ 0 };
    s_fontTitleLg = (Font){ 0 };
    s_atlasTex = s_paperTex = s_inkWashTex = s_mountainsTex = (Texture2D){ 0 };
    s_wuxiaFontLoaded = false;
    s_texturesLoaded  = false;
}

Font WuxiaUI_GetFont(void) {
    if (!s_wuxiaFontLoaded) WuxiaUI_Init();
    return s_fontBodyMd;
}

Font WuxiaUI_GetFontForSize(float fontSize, bool isTitle) {
    if (!s_wuxiaFontLoaded) WuxiaUI_Init();
    if (isTitle || fontSize >= 25.0f) return s_fontTitleLg;
    if (fontSize <= 14.5f) return s_fontBodySm;
    return s_fontBodyMd;
}

void WuxiaUI_BeginFrame(bool isTouchMode) {
    if (!s_wuxiaFontLoaded) WuxiaUI_Init();
    float sw = (float)GetScreenWidth();
    float sh = (float)GetScreenHeight();
    float s = sh / 720.0f;
    if (s < 0.78f) s = 0.78f;
    if (s > 1.45f) s = 1.45f;

    s_ctx.screenW = sw;
    s_ctx.screenH = sh;
    s_ctx.scale   = s;
    s_ctx.isTouchMode = isTouchMode;

#if defined(PLATFORM_ANDROID) || defined(__ANDROID__)
    float topPad = isTouchMode ? 90.0f : 14.0f;
#else
    float topPad = isTouchMode ? 24.0f : 14.0f;
#endif
    float sidePad = 16.0f * s;
    s_ctx.safeRect = (Rectangle){
        sidePad, topPad,
        sw - sidePad * 2.0f,
        sh - topPad - 14.0f * s
    };

    if (GetTouchPointCount() > 0) {
        s_ctx.pointerPos = GetTouchPosition(0);
    } else {
        s_ctx.pointerPos = GetMousePosition();
    }
    s_ctx.pointerPressed  = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    s_ctx.pointerDown     = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    s_ctx.pointerReleased = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    s_ctx.pointerConsumed = false;
    s_hudExclusionCount   = 0;
}

const WuxiaUIContext *WuxiaUI_GetContext(void) {
    if (s_ctx.screenW <= 0.0f) {
#if defined(PLATFORM_ANDROID) || defined(__ANDROID__)
        WuxiaUI_BeginFrame(true);
#else
        WuxiaUI_BeginFrame(false);
#endif
    }
    return &s_ctx;
}

bool WuxiaUI_IsPointerConsumed(void) { return s_ctx.pointerConsumed; }
void WuxiaUI_ConsumePointer(void)    { s_ctx.pointerConsumed = true; }

static float TextSpacing(Font f, float fontSize, bool isTitle) {
    if (!(f.texture.id > 0 && f.baseSize > 0)) return 1.0f;
    return isTitle ? (fontSize * 0.055f) : (fontSize * 0.025f);
}

float WuxiaUI_MeasureText(const char *text, float fontSize) {
    if (!text || !text[0]) return 0.0f;
    Font f = WuxiaUI_GetFontForSize(fontSize, false);
    return MeasureTextEx(f, text, fontSize, TextSpacing(f, fontSize, false)).x;
}

float WuxiaUI_MeasureTextTitle(const char *text, float fontSize) {
    if (!text || !text[0]) return 0.0f;
    Font f = WuxiaUI_GetFontForSize(fontSize, true);
    return MeasureTextEx(f, text, fontSize, TextSpacing(f, fontSize, true)).x;
}

static void DrawTextInternal(Font f, const char *text, float x, float y,
                             float fontSize, Color color, bool isTitle) {
    if (!text || !text[0]) return;
    float sp = TextSpacing(f, fontSize, isTitle);
    unsigned char a = color.a;
    if (isTitle && fontSize >= 20.0f) {
        // Soft wide warm-ink halo under display titles for effortless legibility over vistas
        Color halo = { 8, 7, 5, (unsigned char)(a * 0.42f) };
        DrawTextEx(f, text, (Vector2){ x, y + 2.2f }, fontSize, sp, halo);
        DrawTextEx(f, text, (Vector2){ x + 1.2f, y + 1.2f }, fontSize, sp, (Color){ 6, 5, 4, (unsigned char)(a * 0.72f) });
    } else {
        Color shadow = { 6, 5, 4, (unsigned char)(a * 0.78f) };
        DrawTextEx(f, text, (Vector2){ x + 0.8f, y + 1.1f }, fontSize, sp, shadow);
    }
    DrawTextEx(f, text, (Vector2){ x, y }, fontSize, sp, color);
}

void WuxiaUI_DrawText(const char *text, float x, float y, float fontSize, Color color) {
    if (!text || !text[0]) return;
    DrawTextInternal(WuxiaUI_GetFontForSize(fontSize, false), text, x, y, fontSize, color, false);
}

void WuxiaUI_DrawTextMedium(const char *text, float x, float y, float fontSize, Color color) {
    if (!text || !text[0]) return;
    if (!s_wuxiaFontLoaded) WuxiaUI_Init();
    DrawTextInternal(s_fontBodySm, text, x, y, fontSize, color, false);
}

void WuxiaUI_DrawTextTitle(const char *text, float x, float y, float fontSize, Color color) {
    if (!text || !text[0]) return;
    DrawTextInternal(WuxiaUI_GetFontForSize(fontSize, true), text, x, y, fontSize, color, true);
}

void WuxiaUI_DrawTextCentered(const char *text, Rectangle bounds, float fontSize, Color color) {
    if (!text || !text[0]) return;
    Font f = WuxiaUI_GetFontForSize(fontSize, false);
    float sp = TextSpacing(f, fontSize, false);
    Vector2 sz = MeasureTextEx(f, text, fontSize, sp);
    DrawTextInternal(f, text,
                     bounds.x + (bounds.width - sz.x) * 0.5f,
                     bounds.y + (bounds.height - sz.y) * 0.5f,
                     fontSize, color, false);
}

void WuxiaUI_DrawTextTitleCentered(const char *text, Rectangle bounds, float fontSize, Color color) {
    if (!text || !text[0]) return;
    Font f = WuxiaUI_GetFontForSize(fontSize, true);
    float sp = TextSpacing(f, fontSize, true);
    Vector2 sz = MeasureTextEx(f, text, fontSize, sp);
    DrawTextInternal(f, text,
                     bounds.x + (bounds.width - sz.x) * 0.5f,
                     bounds.y + (bounds.height - sz.y) * 0.5f,
                     fontSize, color, true);
}

void WuxiaUI_DrawTextRight(const char *text, float rightX, float y, float fontSize, Color color) {
    if (!text || !text[0]) return;
    WuxiaUI_DrawText(text, rightX - WuxiaUI_MeasureText(text, fontSize), y, fontSize, color);
}

void WuxiaUI_DrawTextWrapped(const char *text, Rectangle bounds, float fontSize, Color color, float lineSpacing) {
    if (!text || !text[0]) return;
    char lineBuf[384];
    lineBuf[0] = '\0';
    const char *ptr = text;
    float curY = bounds.y;
    float lineStep = fontSize + lineSpacing;

    while (*ptr != '\0') {
        while (*ptr == ' ') ptr++;
        if (*ptr == '\0') break;
        if (*ptr == '\n') {
            if (lineBuf[0] != '\0') {
                WuxiaUI_DrawText(lineBuf, bounds.x, curY, fontSize, color);
                lineBuf[0] = '\0';
            }
            curY += lineStep;
            ptr++;
            continue;
        }
        const char *wordStart = ptr;
        while (*ptr != '\0' && *ptr != ' ' && *ptr != '\n') ptr++;
        int wordLen = (int)(ptr - wordStart);
        char testBuf[384];
        if (lineBuf[0] == '\0') snprintf(testBuf, sizeof(testBuf), "%.*s", wordLen, wordStart);
        else snprintf(testBuf, sizeof(testBuf), "%s %.*s", lineBuf, wordLen, wordStart);
        if (WuxiaUI_MeasureText(testBuf, fontSize) > bounds.width && lineBuf[0] != '\0') {
            WuxiaUI_DrawText(lineBuf, bounds.x, curY, fontSize, color);
            curY += lineStep;
            if (curY + fontSize > bounds.y + bounds.height) return;
            snprintf(lineBuf, sizeof(lineBuf), "%.*s", wordLen, wordStart);
        } else {
            strncpy(lineBuf, testBuf, sizeof(lineBuf) - 1);
            lineBuf[sizeof(lineBuf) - 1] = '\0';
        }
    }
    if (lineBuf[0] != '\0' && curY <= bounds.y + bounds.height) {
        WuxiaUI_DrawText(lineBuf, bounds.x, curY, fontSize, color);
    }
}

// --- Texture-backed Sumi-Ink & Xuan-Silk Primitives ---
void WuxiaUI_DrawBackdropWash(float alpha) {
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float sw = ctx->screenW, sh = ctx->screenH;
    DrawRectangleGradientV(0, 0, (int)sw, (int)sh,
                           (Color){ 20, 18, 15, 255 }, (Color){ 9, 8, 7, 255 });
    if (s_mountainsTex.id != 0 && alpha > 0.01f) {
        float texAspect = (float)s_mountainsTex.width / fmaxf(1.0f, (float)s_mountainsTex.height);
        float scrAspect = sw / fmaxf(1.0f, sh);
        Rectangle src = { 0.0f, 0.0f, (float)s_mountainsTex.width, (float)s_mountainsTex.height };
        if (scrAspect > texAspect) {
            float cropH = (float)s_mountainsTex.width / scrAspect;
            src.y = ((float)s_mountainsTex.height - cropH) * 0.5f;
            src.height = cropH;
        } else {
            float cropW = (float)s_mountainsTex.height * scrAspect;
            src.x = ((float)s_mountainsTex.width - cropW) * 0.5f;
            src.width = cropW;
        }
        DrawTexturePro(s_mountainsTex, src, (Rectangle){ 0.0f, 0.0f, sw, sh },
                       (Vector2){ 0.0f, 0.0f }, 0.0f, ColorAlpha(WHITE, alpha));
    }
    WuxiaUI_DrawPaperOverlay((Rectangle){ 0.0f, 0.0f, sw, sh }, 0.032f * alpha);
}

void WuxiaUI_DrawPaperOverlay(Rectangle r, float alpha) {
    if (s_paperTex.id == 0 || r.width <= 1.0f || r.height <= 1.0f || alpha <= 0.002f) return;
    Rectangle src = { 0.0f, 0.0f, r.width * 0.9f, r.height * 0.9f };
    DrawTexturePro(s_paperTex, src, r, (Vector2){ 0.0f, 0.0f }, 0.0f,
                   ColorAlpha(WUXIA_PARCHMENT, alpha));
}

void WuxiaUI_DrawRadialSpotlight(Vector2 center, float radiusX, float radiusY, Color tint) {
    if (s_atlasTex.id != 0) {
        Rectangle dst = { center.x - radiusX, center.y - radiusY, radiusX * 2.0f, radiusY * 2.0f };
        DrawTexturePro(s_atlasTex, kRectSpotlight, dst, (Vector2){ 0.0f, 0.0f }, 0.0f, tint);
    } else {
        DrawCircleGradient(center, fmaxf(radiusX, radiusY), tint, ColorAlpha(tint, 0.0f));
    }
}

void WuxiaUI_DrawBrushHighlight(Rectangle r, Color tint) {
    if (r.width <= 2.0f || r.height <= 2.0f) return;
    if (s_atlasTex.id != 0) {
        DrawTexturePro(s_atlasTex, kRectBrushHi, r, (Vector2){ 0.0f, 0.0f }, 0.0f, tint);
    } else {
        DrawRectangleGradientH((int)r.x, (int)r.y, (int)r.width, (int)r.height,
                               tint, ColorAlpha(tint, 0.0f));
    }
}

void WuxiaUI_DrawHairlineDivider(float x, float y, float width, Color color, bool fadeBoth) {
    if (width <= 4.0f) return;
    if (fadeBoth) {
        float half = width * 0.5f;
        DrawRectangleGradientH((int)x, (int)y, (int)half, 1, ColorAlpha(color, 0.0f), color);
        DrawRectangleGradientH((int)(x + half), (int)y, (int)half, 1, color, ColorAlpha(color, 0.0f));
    } else {
        DrawRectangleGradientH((int)x, (int)y, (int)width, 1, color, ColorAlpha(color, 0.0f));
    }
}

void WuxiaUI_DrawListRowBg(Rectangle r, Color accent, bool selected, bool hovered, bool alternate) {
    if (selected) {
        WuxiaUI_DrawBrushHighlight(r, ColorAlpha(accent, 0.24f));
        DrawRectangleGradientH((int)r.x, (int)r.y, (int)(r.width * 0.55f), (int)r.height,
                               ColorAlpha((Color){ 46, 36, 24, 255 }, 0.68f),
                               ColorAlpha((Color){ 20, 17, 13, 255 }, 0.0f));
        DrawRectangle((int)r.x, (int)r.y + 3, 3, (int)r.height - 6, accent);
        WuxiaUI_DrawHairlineDivider(r.x, r.y, r.width, ColorAlpha(accent, 0.45f), false);
        WuxiaUI_DrawHairlineDivider(r.x, r.y + r.height - 1.0f, r.width, ColorAlpha(accent, 0.35f), false);
    } else if (hovered) {
        WuxiaUI_DrawBrushHighlight(r, ColorAlpha(WUXIA_GOLD, 0.13f));
        DrawRectangle((int)r.x, (int)r.y + 6, 2, (int)r.height - 12, ColorAlpha(WUXIA_GOLD, 0.72f));
        WuxiaUI_DrawHairlineDivider(r.x, r.y + r.height - 1.0f, r.width, ColorAlpha(WUXIA_GOLD_DIM, 0.28f), false);
    } else {
        if (alternate) {
            DrawRectangleGradientH((int)r.x, (int)r.y, (int)r.width, (int)r.height,
                                   ColorAlpha((Color){ 28, 24, 20, 255 }, 0.24f),
                                   ColorAlpha((Color){ 28, 24, 20, 255 }, 0.04f));
        }
        WuxiaUI_DrawHairlineDivider(r.x + 4.0f, r.y + r.height - 1.0f, r.width - 8.0f,
                                    ColorAlpha(WUXIA_BORDER_SUBTLE, 0.32f), false);
    }
}

void WuxiaUI_DrawSpecularRule(float x, float y, float width, Color accent, bool withCenterStar) {
    if (width <= 6.0f) return;
    if (s_atlasTex.id != 0) {
        Rectangle ruleDst = { x, y - 5.5f, width, 12.0f };
        DrawTexturePro(s_atlasTex, kRectBrushRule, ruleDst, (Vector2){ 0.0f, 0.0f }, 0.0f,
                       ColorAlpha(accent, 0.72f));
        if (withCenterStar) {
            float cx = x + width * 0.5f;
            float sz = 16.0f;
            DrawTexturePro(s_atlasTex, kRectCenterClasp,
                           (Rectangle){ cx - sz * 0.5f, y - sz * 0.5f + 0.5f, sz, sz },
                           (Vector2){ 0.0f, 0.0f }, 0.0f, ColorAlpha(WUXIA_GOLD_BRIGHT, 0.94f));
        }
        return;
    }
    float half = width * 0.5f;
    DrawRectangleGradientH((int)x, (int)y, (int)half, 1, ColorAlpha(accent, 0.0f), ColorAlpha(accent, 0.52f));
    DrawRectangleGradientH((int)(x + half), (int)y, (int)half, 1, ColorAlpha(accent, 0.52f), ColorAlpha(accent, 0.0f));
    if (withCenterStar) {
        WuxiaUI_DrawDiamond((Vector2){ x + half, y + 0.5f }, 3.4f, WUXIA_GOLD_BRIGHT, ColorAlpha(WUXIA_TEXT_PRIMARY, 0.85f));
    }
}

void WuxiaUI_DrawKeycap(float x, float y, const char *keyText, bool highlighted) {
    if (!keyText || !keyText[0]) return;
    float fontSize = 9.5f;
    float tw = WuxiaUI_MeasureText(keyText, fontSize);
    float w = tw + 10.0f;
    if (w < 17.0f) w = 17.0f;
    float h = 15.0f;
    Rectangle r = { x, y, w, h };
    Color bg = highlighted ? (Color){ 58, 45, 26, 232 } : (Color){ 16, 14, 12, 208 };
    Color bd = highlighted ? WUXIA_GOLD_BRIGHT : ColorAlpha(WUXIA_GOLD_DIM, 0.62f);
    DrawRectangleRec(r, bg);
    // Top and bottom notched bronze rules (lighter than full box)
    WuxiaUI_DrawLineQuad((Vector2){ r.x + 2.0f, r.y }, (Vector2){ r.x + r.width - 2.0f, r.y }, 1.0f, bd);
    WuxiaUI_DrawLineQuad((Vector2){ r.x + 2.0f, r.y + r.height }, (Vector2){ r.x + r.width - 2.0f, r.y + r.height }, 1.0f, ColorAlpha(bd, 0.72f));
    WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y + 2.0f }, (Vector2){ r.x, r.y + r.height - 2.0f }, 1.0f, ColorAlpha(bd, 0.48f));
    WuxiaUI_DrawLineQuad((Vector2){ r.x + r.width, r.y + 2.0f }, (Vector2){ r.x + r.width, r.y + r.height - 2.0f }, 1.0f, ColorAlpha(bd, 0.48f));
    WuxiaUI_DrawTextCentered(keyText, r, fontSize, highlighted ? WUXIA_GOLD_BRIGHT : WUXIA_PARCHMENT);
}

void WuxiaUI_DrawIcon(WuxiaIconId icon, Vector2 c, float r, Color col) {
    if (icon == WUXIA_ICON_NONE || r <= 1.0f) return;
    if (s_atlasTex.id != 0) {
        int idx = (int)icon - 1;
        if (idx >= 0 && idx < 18) {
            int gx = idx % 8;
            int gy = idx / 8;
            Rectangle src = { (float)(gx * 128 + 1), (float)(512 + gy * 128 + 1), 126.0f, 126.0f };
            float d = r * 2.24f; // icons fill ~80% of padded 128x128 cell
            Rectangle dst = { c.x - d * 0.5f, c.y - d * 0.5f, d, d };
            // Subtle warm shadow copy for readability over light areas
            DrawTexturePro(s_atlasTex, src, (Rectangle){ dst.x + 0.8f, dst.y + 1.2f, dst.width, dst.height },
                           (Vector2){ 0.0f, 0.0f }, 0.0f, ColorAlpha(WUXIA_INK_VOID, (float)col.a / 255.0f * 0.55f));
            DrawTexturePro(s_atlasTex, src, dst, (Vector2){ 0.0f, 0.0f }, 0.0f, col);
            return;
        }
    }
    // Minimal fallback if texture unavailable
    DrawRing(c, r * 0.55f, r * 0.72f, 0.0f, 360.0f, 16, col);
}

void WuxiaUI_DrawCompassBezel(Vector2 center, float radius, Color tint) {
    if (s_atlasTex.id != 0) {
        float d = radius * 2.18f;
        DrawTexturePro(s_atlasTex, kRectCompassRim,
                       (Rectangle){ center.x - d * 0.5f, center.y - d * 0.5f, d, d },
                       (Vector2){ 0.0f, 0.0f }, 0.0f, tint);
    } else {
        DrawRing(center, radius - 1.5f, radius, 0.0f, 360.0f, 36, tint);
    }
}

void WuxiaUI_DrawGradientScrim(Rectangle r, Color color, bool fadeRight) {
    if (r.width <= 1.0f || r.height <= 1.0f) return;
    if (s_inkWashTex.id != 0 && r.width <= 520.0f) {
        Rectangle src = { 0.0f, 0.0f, fadeRight ? (float)s_inkWashTex.width : -(float)s_inkWashTex.width,
                          (float)s_inkWashTex.height };
        DrawTexturePro(s_inkWashTex, src, r, (Vector2){ 0.0f, 0.0f }, 0.0f, color);
        return;
    }
    Color warm = { (unsigned char)(color.r > 18 ? color.r : 12),
                   (unsigned char)(color.g > 16 ? color.g : 11),
                   (unsigned char)(color.b > 14 ? color.b : 9),
                   color.a };
    Color zero = ColorAlpha(warm, 0.0f);
    if (fadeRight) DrawRectangleGradientH((int)r.x, (int)r.y, (int)r.width, (int)r.height, warm, zero);
    else           DrawRectangleGradientH((int)r.x, (int)r.y, (int)r.width, (int)r.height, zero, warm);
}

static void DrawCornerFiligree(Rectangle r, Color c, float size) {
    if (s_atlasTex.id != 0) {
        float sz = size;
        if (sz > r.width * 0.35f) sz = r.width * 0.35f;
        if (sz > r.height * 0.35f) sz = r.height * 0.35f;
        float pad = -3.0f;
        // Top-left
        DrawTexturePro(s_atlasTex, kRectCorner,
                       (Rectangle){ r.x + pad, r.y + pad, sz, sz }, (Vector2){ 0, 0 }, 0.0f, c);
        // Top-right (mirror X)
        DrawTexturePro(s_atlasTex, (Rectangle){ kRectCorner.x, kRectCorner.y, -kRectCorner.width, kRectCorner.height },
                       (Rectangle){ r.x + r.width - sz - pad, r.y + pad, sz, sz }, (Vector2){ 0, 0 }, 0.0f, c);
        // Bottom-left (mirror Y)
        DrawTexturePro(s_atlasTex, (Rectangle){ kRectCorner.x, kRectCorner.y, kRectCorner.width, -kRectCorner.height },
                       (Rectangle){ r.x + pad, r.y + r.height - sz - pad, sz, sz }, (Vector2){ 0, 0 }, 0.0f, c);
        // Bottom-right (mirror X & Y)
        DrawTexturePro(s_atlasTex, (Rectangle){ kRectCorner.x, kRectCorner.y, -kRectCorner.width, -kRectCorner.height },
                       (Rectangle){ r.x + r.width - sz - pad, r.y + r.height - sz - pad, sz, sz }, (Vector2){ 0, 0 }, 0.0f, c);
        return;
    }
    float arm = 10.0f;
    WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y }, (Vector2){ r.x + arm, r.y }, 1.6f, c);
    WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y }, (Vector2){ r.x, r.y + arm }, 1.6f, c);
    WuxiaUI_DrawLineQuad((Vector2){ r.x + r.width - arm, r.y }, (Vector2){ r.x + r.width, r.y }, 1.6f, c);
    WuxiaUI_DrawLineQuad((Vector2){ r.x + r.width, r.y }, (Vector2){ r.x + r.width, r.y + arm }, 1.6f, c);
    WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y + r.height - arm }, (Vector2){ r.x, r.y + r.height }, 1.6f, c);
    WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y + r.height }, (Vector2){ r.x + arm, r.y + r.height }, 1.6f, c);
    WuxiaUI_DrawLineQuad((Vector2){ r.x + r.width - arm, r.y + r.height }, (Vector2){ r.x + r.width, r.y + r.height }, 1.6f, c);
    WuxiaUI_DrawLineQuad((Vector2){ r.x + r.width, r.y + r.height - arm }, (Vector2){ r.x + r.width, r.y + r.height }, 1.6f, c);
}

void WuxiaUI_DrawPanelAlpha(Rectangle r, Color accent, bool withCorners, float bgAlpha) {
    // Soft outer ink drop-shadow halo for elevated depth
    DrawRectangleRec((Rectangle){ r.x - 3.0f, r.y - 2.0f, r.width + 6.0f, r.height + 6.0f },
                     ColorAlpha(WUXIA_INK_VOID, 0.34f * bgAlpha));
    Color top = ColorAlpha(WUXIA_BG_PANEL_TOP, 0.94f * bgAlpha);
    Color bot = ColorAlpha(WUXIA_BG_PANEL, 0.96f * bgAlpha);
    DrawRectangleGradientV((int)r.x, (int)r.y, (int)r.width, (int)r.height, top, bot);
    // Subtle Xuan paper / raw-silk texture grain
    WuxiaUI_DrawPaperOverlay(r, 0.036f * bgAlpha);
    // Warm inner vignette shimmer along top edge
    DrawRectangleGradientV((int)r.x + 1, (int)r.y + 1, (int)r.width - 2, (int)fminf(24.0f, r.height * 0.2f),
                           ColorAlpha(WUXIA_GOLD_BRIGHT, 0.055f), ColorAlpha(WUXIA_GOLD_BRIGHT, 0.0f));
    // Whisper-thin double hairline bronze frame
    DrawRectangleLinesEx(r, 1.0f, ColorAlpha(accent, 0.34f));
    if (r.width > 40.0f && r.height > 40.0f) {
        DrawRectangleLinesEx((Rectangle){ r.x + 3.0f, r.y + 3.0f, r.width - 6.0f, r.height - 6.0f },
                             1.0f, ColorAlpha(WUXIA_GOLD_DIM, 0.14f));
    }
    if (withCorners) {
        DrawCornerFiligree(r, ColorAlpha(accent, 0.88f), 32.0f);
    }
}

void WuxiaUI_DrawPanel(Rectangle r, Color accent, bool withCorners) {
    WuxiaUI_DrawPanelAlpha(r, accent, withCorners, 0.96f);
}

bool WuxiaUI_DrawButton(Rectangle r, const char *label, Color accent, bool active, float fontSize) {
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    Vector2 m = ctx->pointerPos;
    bool hov = CheckCollisionPointRec(m, r);
    bool down = hov && ctx->pointerDown;

    Rectangle dr = down ? (Rectangle){ r.x, r.y + 1.0f, r.width, r.height } : r;
    if (active) {
        Color top = { (unsigned char)fminf(255, accent.r * 0.26f + 36),
                      (unsigned char)fminf(255, accent.g * 0.24f + 29),
                      (unsigned char)fminf(255, accent.b * 0.22f + 20), 232 };
        Color bot = { (unsigned char)(top.r * 0.65f), (unsigned char)(top.g * 0.65f), (unsigned char)(top.b * 0.65f), 236 };
        DrawRectangleGradientV((int)dr.x, (int)dr.y, (int)dr.width, (int)dr.height, top, bot);
        WuxiaUI_DrawPaperOverlay(dr, 0.045f);
        WuxiaUI_DrawBrushHighlight(dr, ColorAlpha(accent, hov ? 0.30f : 0.18f));
        WuxiaUI_DrawLineQuad((Vector2){ dr.x, dr.y }, (Vector2){ dr.x + dr.width, dr.y }, 1.2f, ColorAlpha(accent, 0.85f));
        WuxiaUI_DrawLineQuad((Vector2){ dr.x, dr.y + dr.height }, (Vector2){ dr.x + dr.width, dr.y + dr.height }, 1.2f, ColorAlpha(accent, 0.72f));
        // Tiny side bevel accents instead of heavy box walls
        float endH = fminf(6.0f, dr.height * 0.28f);
        WuxiaUI_DrawLineQuad((Vector2){ dr.x, dr.y }, (Vector2){ dr.x, dr.y + endH }, 1.2f, ColorAlpha(accent, 0.85f));
        WuxiaUI_DrawLineQuad((Vector2){ dr.x + dr.width, dr.y }, (Vector2){ dr.x + dr.width, dr.y + endH }, 1.2f, ColorAlpha(accent, 0.85f));
        WuxiaUI_DrawLineQuad((Vector2){ dr.x, dr.y + dr.height - endH }, (Vector2){ dr.x, dr.y + dr.height }, 1.2f, ColorAlpha(accent, 0.72f));
        WuxiaUI_DrawLineQuad((Vector2){ dr.x + dr.width, dr.y + dr.height - endH }, (Vector2){ dr.x + dr.width, dr.y + dr.height }, 1.2f, ColorAlpha(accent, 0.72f));
    } else if (hov) {
        DrawRectangleGradientV((int)dr.x, (int)dr.y, (int)dr.width, (int)dr.height,
                               (Color){ 48, 40, 30, 215 }, (Color){ 28, 23, 18, 215 });
        WuxiaUI_DrawBrushHighlight(dr, ColorAlpha(accent, 0.20f));
        WuxiaUI_DrawLineQuad((Vector2){ dr.x, dr.y }, (Vector2){ dr.x + dr.width, dr.y }, 1.0f, ColorAlpha(accent, 0.75f));
        WuxiaUI_DrawLineQuad((Vector2){ dr.x, dr.y + dr.height }, (Vector2){ dr.x + dr.width, dr.y + dr.height }, 1.0f, ColorAlpha(accent, 0.65f));
    } else {
        DrawRectangleGradientV((int)dr.x, (int)dr.y, (int)dr.width, (int)dr.height,
                               ColorAlpha(WUXIA_BG_PANEL_TOP, 0.72f), ColorAlpha(WUXIA_BG_PANEL, 0.76f));
        WuxiaUI_DrawLineQuad((Vector2){ dr.x + 6.0f, dr.y }, (Vector2){ dr.x + dr.width - 6.0f, dr.y }, 1.0f, ColorAlpha(accent, 0.30f));
        WuxiaUI_DrawLineQuad((Vector2){ dr.x + 6.0f, dr.y + dr.height }, (Vector2){ dr.x + dr.width - 6.0f, dr.y + dr.height }, 1.0f, ColorAlpha(WUXIA_BORDER_SUBTLE, 0.45f));
    }

    Color txtCol = (hov || active) ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_PRIMARY;
    WuxiaUI_DrawTextCentered(label, dr, fontSize, txtCol);

    if (hov && (ctx->pointerPressed || ctx->pointerDown || ctx->pointerReleased)) {
        WuxiaUI_ConsumePointer();
    }
    return hov && ctx->pointerReleased;
}

bool WuxiaUI_DrawUnderlineTab(Rectangle r, const char *label, Color accent, bool active, float fontSize) {
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    bool hov = CheckCollisionPointRec(ctx->pointerPos, r);
    if (active) {
        DrawRectangleGradientV((int)r.x + 4, (int)r.y + 2, (int)r.width - 8, (int)r.height - 4,
                               ColorAlpha(accent, 0.0f), ColorAlpha(accent, 0.14f));
    } else if (hov) {
        DrawRectangleGradientV((int)r.x + 4, (int)r.y + 2, (int)r.width - 8, (int)r.height - 4,
                               ColorAlpha(WUXIA_GOLD, 0.0f), ColorAlpha(WUXIA_GOLD, 0.08f));
    }
    WuxiaUI_DrawTextCentered(label, (Rectangle){ r.x, r.y - 2.0f, r.width, r.height - 4.0f },
                             fontSize, active ? WUXIA_GOLD_BRIGHT : (hov ? WUXIA_TEXT_PRIMARY : WUXIA_TEXT_MUTED));
    if (active) {
        if (s_atlasTex.id != 0) {
            DrawTexturePro(s_atlasTex, kRectBrushRule,
                           (Rectangle){ r.x + 6.0f, r.y + r.height - 7.0f, r.width - 12.0f, 10.0f },
                           (Vector2){ 0, 0 }, 0.0f, accent);
        } else {
            WuxiaUI_DrawLineQuad((Vector2){ r.x + 8.0f, r.y + r.height - 2.0f },
                                 (Vector2){ r.x + r.width - 8.0f, r.y + r.height - 2.0f }, 2.0f, accent);
        }
        WuxiaUI_DrawDiamond((Vector2){ r.x + r.width * 0.5f, r.y + r.height - 2.0f },
                            3.0f, WUXIA_GOLD_BRIGHT, accent);
    } else if (hov) {
        WuxiaUI_DrawHairlineDivider(r.x + 12.0f, r.y + r.height - 2.0f, r.width - 24.0f, ColorAlpha(accent, 0.55f), true);
    }
    if (hov && (ctx->pointerPressed || ctx->pointerDown || ctx->pointerReleased)) {
        WuxiaUI_ConsumePointer();
    }
    return hov && ctx->pointerReleased;
}

bool WuxiaUI_DrawMenuRow(Rectangle r, WuxiaIconId icon, const char *title,
                         const char *subtitle, const char *hotkey,
                         Color accent, bool featured, bool locked) {
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    bool hov = CheckCollisionPointRec(ctx->pointerPos, r);
    bool showHi = !locked && (hov || featured);

    if (showHi) {
        WuxiaUI_DrawBrushHighlight(r, ColorAlpha(accent, hov ? 0.34f : 0.16f));
        DrawRectangle((int)r.x, (int)r.y + 6, 3, (int)r.height - 12, hov ? WUXIA_GOLD_BRIGHT : accent);
    }
    WuxiaUI_DrawHairlineDivider(r.x + 4.0f, r.y + r.height - 1.0f, r.width - 8.0f,
                                ColorAlpha(showHi ? accent : WUXIA_BORDER_SUBTLE, showHi ? 0.42f : 0.25f), false);

    float iconOff = 22.0f;
    Color iconCol = locked ? ColorAlpha(WUXIA_TEXT_MUTED, 0.55f) : (hov ? WUXIA_GOLD_BRIGHT : accent);
    WuxiaUI_DrawIcon(icon, (Vector2){ r.x + iconOff, r.y + r.height * 0.5f },
                     featured ? 14.5f : 12.5f, iconCol);

    float tx = r.x + 48.0f;
    Color tCol = locked ? ColorAlpha(WUXIA_TEXT_MUTED, 0.72f)
               : (hov ? WUXIA_GOLD_BRIGHT : (featured ? WUXIA_TEXT_PRIMARY : WUXIA_PARCHMENT));
    if (subtitle && subtitle[0]) {
        WuxiaUI_DrawTextTitle(title, tx, r.y + r.height * 0.5f - 18.0f, featured ? 19.5f : 17.0f, tCol);
        WuxiaUI_DrawText(subtitle, tx + 1.0f, r.y + r.height * 0.5f + 5.0f, 11.2f,
                         locked ? ColorAlpha(WUXIA_TEXT_MUTED, 0.55f) : WUXIA_TEXT_MUTED);
    } else {
        WuxiaUI_DrawTextTitle(title, tx, r.y + r.height * 0.5f - 10.0f, featured ? 19.5f : 17.5f, tCol);
    }

    if (locked) {
        WuxiaUI_DrawIcon(WUXIA_ICON_LOCK, (Vector2){ r.x + r.width - 18.0f, r.y + r.height * 0.5f }, 7.5f, WUXIA_TEXT_MUTED);
    } else if (!ctx->isTouchMode && hotkey && hotkey[0]) {
        float kw = WuxiaUI_MeasureText(hotkey, 9.5f) + 10.0f;
        WuxiaUI_DrawKeycap(r.x + r.width - kw - 6.0f, r.y + r.height * 0.5f - 7.5f, hotkey, hov);
    } else if (hov) {
        WuxiaUI_DrawDiamond((Vector2){ r.x + r.width - 14.0f, r.y + r.height * 0.5f }, 4.0f, WUXIA_GOLD_BRIGHT, accent);
    }

    if (hov && (ctx->pointerPressed || ctx->pointerDown || ctx->pointerReleased)) {
        WuxiaUI_ConsumePointer();
    }
    return !locked && hov && ctx->pointerReleased;
}

void WuxiaUI_DrawSectionHeader(float x, float y, float width, const char *title) {
    WuxiaUI_DrawDiamond((Vector2){ x + 3.5f, y + 7.5f }, 3.0f, WUXIA_GOLD, WUXIA_GOLD_BRIGHT);
    WuxiaUI_DrawTextMedium(title, x + 12.0f, y, 11.8f, WUXIA_GOLD);
    if (s_atlasTex.id != 0) {
        DrawTexturePro(s_atlasTex, kRectBrushRule,
                       (Rectangle){ x, y + 13.0f, width, 8.0f }, (Vector2){ 0, 0 }, 0.0f,
                       ColorAlpha(WUXIA_GOLD_DIM, 0.58f));
    } else {
        DrawRectangleGradientH((int)x, (int)(y + 16.0f), (int)width, 1,
                               ColorAlpha(WUXIA_GOLD, 0.44f), ColorAlpha(WUXIA_GOLD, 0.0f));
    }
}

bool WuxiaUI_DrawFeatureTile(Rectangle r, WuxiaIconId icon, const char *title,
                             const char *subtitle, const char *hotkey,
                             Color accent, bool featured, bool locked) {
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    bool hov = CheckCollisionPointRec(ctx->pointerPos, r);

    Color top = locked ? ColorAlpha(WUXIA_BG_PANEL, 0.62f)
              : (hov ? (Color){ 46, 38, 28, 224 }
                     : (featured ? (Color){ 32, 26, 20, 212 } : (Color){ 21, 18, 15, 198 }));
    Color bot = { (unsigned char)(top.r * 0.72f), (unsigned char)(top.g * 0.72f), (unsigned char)(top.b * 0.72f), top.a };
    DrawRectangleGradientV((int)r.x, (int)r.y, (int)r.width, (int)r.height, top, bot);
    WuxiaUI_DrawPaperOverlay(r, 0.032f);
    if (hov || featured) {
        WuxiaUI_DrawBrushHighlight(r, ColorAlpha(accent, hov ? 0.24f : 0.12f));
    }

    Color borderCol = locked ? ColorAlpha(WUXIA_BORDER_SUBTLE, 0.35f)
                    : (hov ? WUXIA_GOLD_BRIGHT : (featured ? ColorAlpha(accent, 0.72f) : ColorAlpha(WUXIA_BORDER_SUBTLE, 0.55f)));
    WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y }, (Vector2){ r.x + r.width, r.y }, 1.15f, borderCol);
    WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y + r.height }, (Vector2){ r.x + r.width, r.y + r.height }, 1.15f, borderCol);
    if (featured && !locked) {
        DrawCornerFiligree(r, ColorAlpha(accent, hov ? 0.95f : 0.68f), 22.0f);
    }

    if (!ctx->isTouchMode && hotkey && hotkey[0]) {
        float kw = WuxiaUI_MeasureText(hotkey, 9.5f) + 10.0f;
        WuxiaUI_DrawKeycap(r.x + r.width - kw - 8.0f, r.y + 8.0f, hotkey, hov);
    }

    bool compact = (r.height < 64.0f);
    bool wide    = (r.width >= r.height * 1.9f);
    Color iconCol = locked ? WUXIA_TEXT_MUTED : (hov ? WUXIA_GOLD_BRIGHT : accent);

    if (wide) {
        Vector2 ic = { r.x + 34.0f, r.y + r.height * 0.5f };
        WuxiaUI_DrawIcon(icon, ic, compact ? 13.5f : 16.5f, iconCol);
        float tx = r.x + 62.0f;
        float maxW = r.width - 78.0f;
        if (subtitle && subtitle[0]) {
            WuxiaUI_DrawTextTitle(title, tx, r.y + r.height * 0.5f - 18.0f, 16.5f,
                                  locked ? WUXIA_TEXT_MUTED : (hov ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_PRIMARY));
            WuxiaUI_DrawTextWrapped(subtitle, (Rectangle){ tx, r.y + r.height * 0.5f + 4.0f, maxW, 30.0f },
                                    11.0f, WUXIA_TEXT_MUTED, 2.0f);
        } else {
            WuxiaUI_DrawTextTitle(title, tx, r.y + r.height * 0.5f - 9.0f, 16.5f,
                                  locked ? WUXIA_TEXT_MUTED : (hov ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_PRIMARY));
        }
    } else {
        Vector2 ic = { r.x + r.width * 0.5f, r.y + r.height * 0.36f };
        WuxiaUI_DrawIcon(icon, ic, compact ? 13.0f : 16.0f, iconCol);
        WuxiaUI_DrawTextTitleCentered(title, (Rectangle){ r.x + 6.0f, r.y + r.height * 0.58f, r.width - 12.0f, 22.0f },
                                      14.0f, locked ? WUXIA_TEXT_MUTED : (hov ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_PRIMARY));
    }

    if (locked) {
        WuxiaUI_DrawIcon(WUXIA_ICON_LOCK, (Vector2){ r.x + r.width - 16.0f, r.y + 16.0f }, 7.0f, WUXIA_TEXT_MUTED);
    }

    if (hov && (ctx->pointerPressed || ctx->pointerDown || ctx->pointerReleased)) {
        WuxiaUI_ConsumePointer();
    }
    return !locked && hov && ctx->pointerReleased;
}

bool WuxiaUI_DrawIconPill(Rectangle r, WuxiaIconId icon, const char *label,
                          const char *hotkey, Color accent, bool active) {
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    bool hov = CheckCollisionPointRec(ctx->pointerPos, r);

    if (active) {
        DrawRectangleGradientV((int)r.x, (int)r.y, (int)r.width, (int)r.height,
                               ColorAlpha(accent, 0.24f), ColorAlpha(accent, 0.08f));
        WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y + r.height }, (Vector2){ r.x + r.width, r.y + r.height }, 1.6f, accent);
    } else if (hov) {
        DrawRectangleGradientV((int)r.x, (int)r.y, (int)r.width, (int)r.height,
                               ColorAlpha(WUXIA_GOLD, 0.14f), ColorAlpha(WUXIA_GOLD, 0.04f));
        WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y + r.height }, (Vector2){ r.x + r.width, r.y + r.height }, 1.1f, ColorAlpha(accent, 0.72f));
    } else {
        DrawRectangleRec(r, ColorAlpha(WUXIA_BG_PANEL, 0.62f));
        WuxiaUI_DrawLineQuad((Vector2){ r.x + 4.0f, r.y + r.height }, (Vector2){ r.x + r.width - 4.0f, r.y + r.height },
                             1.0f, ColorAlpha(WUXIA_BORDER_SUBTLE, 0.45f));
    }

    float iconR = r.height * 0.30f;
    if (iconR > 10.0f) iconR = 10.0f;
    Vector2 ic = (label && label[0])
        ? (Vector2){ r.x + 16.0f, r.y + r.height * 0.5f }
        : (Vector2){ r.x + r.width * 0.5f, r.y + r.height * 0.5f };
    WuxiaUI_DrawIcon(icon, ic, iconR, (hov || active) ? WUXIA_GOLD_BRIGHT : accent);

    if (label && label[0]) {
        WuxiaUI_DrawTextMedium(label, r.x + 31.0f, r.y + (r.height - 12.5f) * 0.5f, 12.5f,
                               (hov || active) ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_PRIMARY);
    }
    if (!ctx->isTouchMode && hotkey && hotkey[0]) {
        float kw = WuxiaUI_MeasureText(hotkey, 9.5f) + 10.0f;
        WuxiaUI_DrawKeycap(r.x + r.width - kw - 6.0f,
                           r.y + (r.height - 15.0f) * 0.5f, hotkey, hov || active);
    }

    if (hov && (ctx->pointerPressed || ctx->pointerDown || ctx->pointerReleased)) {
        WuxiaUI_ConsumePointer();
    }
    return hov && ctx->pointerReleased;
}

bool WuxiaUI_DrawMedallionButton(Vector2 center, float radius, WuxiaIconId icon,
                                 const char *label, const char *hotkey,
                                 Color accent, bool active) {
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    Vector2 m = ctx->pointerPos;
    float dx = m.x - center.x, dy = m.y - center.y;
    bool hov = (dx * dx + dy * dy <= (radius + 6.0f) * (radius + 6.0f));

    Color inner = active ? ColorAlpha(accent, 0.30f)
                : (hov ? (Color){ 42, 34, 24, 224 } : (Color){ 15, 13, 11, 186 });
    Color rim = (hov || active) ? WUXIA_GOLD_BRIGHT : ColorAlpha(accent, 0.72f);

    DrawCircleV(center, radius + 2.0f, ColorAlpha(WUXIA_INK_VOID, 0.45f));
    DrawCircleGradient(center, radius, inner, ColorAlpha(WUXIA_BG_PANEL, 0.90f));
    if (s_atlasTex.id != 0) {
        float d = radius * 2.16f;
        DrawTexturePro(s_atlasTex, kRectMedRing,
                       (Rectangle){ center.x - d * 0.5f, center.y - d * 0.5f, d, d },
                       (Vector2){ 0, 0 }, 0.0f, rim);
    } else {
        DrawRing(center, radius - 1.3f, radius, 0.0f, 360.0f, 32, rim);
    }

    WuxiaUI_DrawIcon(icon, center, radius * 0.44f, (hov || active) ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_PRIMARY);

    if (label && label[0]) {
        float lfs = fmaxf(9.5f, 10.2f * ctx->scale);
        float lw = WuxiaUI_MeasureText(label, lfs);
        WuxiaUI_DrawTextMedium(label, center.x - lw * 0.5f, center.y + radius + 3.0f,
                               lfs, (hov || active) ? WUXIA_GOLD_BRIGHT : WUXIA_PARCHMENT);
    }

    if (!ctx->isTouchMode && hotkey && hotkey[0]) {
        float kfs = 8.8f;
        float kw = WuxiaUI_MeasureText(hotkey, kfs) + 6.0f;
        if (kw < 14.0f) kw = 14.0f;
        Rectangle kr = { center.x + radius - kw * 0.72f, center.y - radius - 2.0f, kw, 12.5f };
        DrawRectangleRec(kr, (hov || active) ? (Color){ 58, 45, 26, 238 } : (Color){ 15, 13, 11, 224 });
        WuxiaUI_DrawLineQuad((Vector2){ kr.x, kr.y + kr.height }, (Vector2){ kr.x + kr.width, kr.y + kr.height },
                             1.0f, (hov || active) ? WUXIA_GOLD_BRIGHT : WUXIA_GOLD_DIM);
        WuxiaUI_DrawTextCentered(hotkey, kr, kfs, (hov || active) ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_MUTED);
    }

    if (hov && (ctx->pointerPressed || ctx->pointerDown || ctx->pointerReleased)) {
        WuxiaUI_ConsumePointer();
    }
    return hov && ctx->pointerReleased;
}

int WuxiaUI_DrawMedallionBatch(const WuxiaMedallionSpec *items, int count) {
    if (!items || count <= 0) return -1;
    if (count > 16) count = 16;
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    Vector2 m = ctx->pointerPos;
    bool hov[16];
    Color inner[16], rim[16];
    int clicked = -1;
    for (int i = 0; i < count; i++) {
        float dx = m.x - items[i].center.x, dy = m.y - items[i].center.y;
        float hr = items[i].radius + 6.0f;
        hov[i] = (dx * dx + dy * dy <= hr * hr);
        inner[i] = items[i].active ? ColorAlpha(items[i].accent, 0.30f)
                 : (hov[i] ? (Color){ 42, 34, 24, 224 } : (Color){ 15, 13, 11, 186 });
        rim[i] = (hov[i] || items[i].active) ? WUXIA_GOLD_BRIGHT : ColorAlpha(items[i].accent, 0.72f);
        if (hov[i] && (ctx->pointerPressed || ctx->pointerDown || ctx->pointerReleased)) {
            WuxiaUI_ConsumePointer();
        }
        if (hov[i] && ctx->pointerReleased && clicked < 0) clicked = i;
    }

    // Pass 1: RL_TRIANGLES circle fills (all medallions in 1 draw call)
    for (int i = 0; i < count; i++) {
        DrawCircleV(items[i].center, items[i].radius + 2.0f, ColorAlpha(WUXIA_INK_VOID, 0.45f));
        DrawCircleGradient(items[i].center, items[i].radius, inner[i], ColorAlpha(WUXIA_BG_PANEL, 0.90f));
        if (s_atlasTex.id == 0) {
            DrawRing(items[i].center, items[i].radius - 1.3f, items[i].radius, 0.0f, 360.0f, 32, rim[i]);
        }
    }

    // Pass 2: s_atlasTex bezels + icons (all medallions in 1 draw call)
    if (s_atlasTex.id != 0) {
        for (int i = 0; i < count; i++) {
            float d = items[i].radius * 2.16f;
            DrawTexturePro(s_atlasTex, kRectMedRing,
                           (Rectangle){ items[i].center.x - d * 0.5f, items[i].center.y - d * 0.5f, d, d },
                           (Vector2){ 0, 0 }, 0.0f, rim[i]);
            WuxiaUI_DrawIcon(items[i].icon, items[i].center, items[i].radius * 0.44f,
                             (hov[i] || items[i].active) ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_PRIMARY);
        }
    } else {
        for (int i = 0; i < count; i++) {
            WuxiaUI_DrawIcon(items[i].icon, items[i].center, items[i].radius * 0.44f,
                             (hov[i] || items[i].active) ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_PRIMARY);
        }
    }

    // Pass 3: RL_QUADS untextured hotkey pills (all medallions in 1 draw call)
    Rectangle hkRect[16] = {0};
    bool hasHk[16] = {0};
    if (!ctx->isTouchMode) {
        const float kfs = 8.8f;
        for (int i = 0; i < count; i++) {
            if (items[i].hotkey && items[i].hotkey[0]) {
                float kw = WuxiaUI_MeasureText(items[i].hotkey, kfs) + 6.0f;
                if (kw < 14.0f) kw = 14.0f;
                Rectangle kr = { items[i].center.x + items[i].radius - kw * 0.72f,
                                 items[i].center.y - items[i].radius - 2.0f, kw, 12.5f };
                hkRect[i] = kr;
                hasHk[i] = true;
                bool hi = hov[i] || items[i].active;
                DrawRectangleRec(kr, hi ? (Color){ 58, 45, 26, 238 } : (Color){ 15, 13, 11, 224 });
                WuxiaUI_DrawLineQuad((Vector2){ kr.x, kr.y + kr.height }, (Vector2){ kr.x + kr.width, kr.y + kr.height },
                                     1.0f, hi ? WUXIA_GOLD_BRIGHT : WUXIA_GOLD_DIM);
            }
        }
    }

    // Pass 4: s_fontBodySm labels + hotkeys (all medallions in 1 draw call)
    float lfs = fmaxf(9.5f, 10.2f * ctx->scale);
    for (int i = 0; i < count; i++) {
        bool hi = hov[i] || items[i].active;
        if (items[i].label && items[i].label[0]) {
            float lw = WuxiaUI_MeasureText(items[i].label, lfs);
            WuxiaUI_DrawTextMedium(items[i].label, items[i].center.x - lw * 0.5f,
                                   items[i].center.y + items[i].radius + 3.0f,
                                   lfs, hi ? WUXIA_GOLD_BRIGHT : WUXIA_PARCHMENT);
        }
        if (hasHk[i]) {
            WuxiaUI_DrawTextCentered(items[i].hotkey, hkRect[i], 8.8f,
                                     hi ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_MUTED);
        }
    }
    return clicked;
}

bool WuxiaUI_DrawTagChip(Rectangle r, const char *text, Color accent, bool active) {
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    bool hov = CheckCollisionPointRec(ctx->pointerPos, r);
    // Smoked-ink base ensures legibility even over bright robes/sunlit vistas
    DrawRectangleRec(r, ColorAlpha(WUXIA_INK_VOID, active ? 0.78f : (hov ? 0.74f : 0.64f)));
    if (active) {
        DrawRectangleRec(r, ColorAlpha(accent, 0.22f));
    } else if (hov) {
        DrawRectangleRec(r, ColorAlpha(WUXIA_GOLD, 0.14f));
    }
    WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y }, (Vector2){ r.x + r.width, r.y }, 1.0f,
                         ColorAlpha(accent, (hov || active) ? 0.90f : 0.45f));
    WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y + r.height }, (Vector2){ r.x + r.width, r.y + r.height }, 1.0f,
                         ColorAlpha(accent, (hov || active) ? 0.78f : 0.32f));
    if (text && text[0]) {
        float fs = fmaxf(10.0f, fminf(12.5f, r.height * 0.54f));
        WuxiaUI_DrawTextCentered(text, r, fs, (hov || active) ? WUXIA_GOLD_BRIGHT : accent);
    }
    if (hov && (ctx->pointerPressed || ctx->pointerDown || ctx->pointerReleased)) {
        WuxiaUI_ConsumePointer();
    }
    return hov && ctx->pointerReleased;
}

bool WuxiaUI_DrawSkillNode(Vector2 center, float radius, WuxiaIconId icon,
                           const char *shortLabel, const char *hotkey,
                           Color elemColor, bool ready, bool active,
                           float cooldownRemain, float cooldownTotal, bool isDiamond) {
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    Vector2 m = ctx->pointerPos;
    float dx = m.x - center.x, dy = m.y - center.y;
    bool hov = (dx * dx + dy * dy <= (radius * 1.15f) * (radius * 1.15f));

    Color inner = active
        ? (Color){ (unsigned char)fminf(255, elemColor.r * 0.38f + 42),
                   (unsigned char)fminf(255, elemColor.g * 0.34f + 34),
                   (unsigned char)fminf(255, elemColor.b * 0.30f + 22), 232 }
        : (ready ? (hov ? (Color){ 40, 34, 26, 226 } : (Color){ 16, 14, 12, 208 })
                 : (Color){ 10, 9, 8, 196 });
    Color outer = ColorAlpha(WUXIA_INK_VOID, 0.90f);
    Color rim   = active ? WUXIA_GOLD_BRIGHT : (ready ? (hov ? WUXIA_GOLD_BRIGHT : elemColor) : (Color){ 88, 82, 74, 155 });

    if (isDiamond) {
        Vector2 pts[4] = {
            { center.x, center.y - radius * 0.94f },
            { center.x + radius * 0.94f, center.y },
            { center.x, center.y + radius * 0.94f },
            { center.x - radius * 0.94f, center.y }
        };
        DrawQuad4(pts[0], pts[3], pts[2], pts[1], inner);
        if (s_atlasTex.id != 0) {
            float d = radius * 2.26f;
            DrawTexturePro(s_atlasTex, kRectSkillDiam,
                           (Rectangle){ center.x - d * 0.5f, center.y - d * 0.5f, d, d },
                           (Vector2){ 0, 0 }, 0.0f, rim);
        } else {
            for (int i = 0; i < 4; i++) WuxiaUI_DrawLineQuad(pts[i], pts[(i + 1) % 4], active ? 2.0f : 1.4f, rim);
        }
    } else {
        DrawCircleV(center, radius + 2.5f, ColorAlpha(WUXIA_INK_VOID, 0.42f));
        DrawCircleGradient(center, radius * 0.94f, inner, outer);
        if (s_atlasTex.id != 0) {
            float d = radius * 2.26f;
            DrawTexturePro(s_atlasTex, kRectSkillRing,
                           (Rectangle){ center.x - d * 0.5f, center.y - d * 0.5f, d, d },
                           (Vector2){ 0, 0 }, 0.0f, rim);
        } else {
            DrawRing(center, radius - 2.0f, radius, 0.0f, 360.0f, 36, rim);
        }
    }

    // Cooldown sweep indicator
    if (!ready && cooldownRemain > 0.05f) {
        float frac = (cooldownTotal > 0.05f) ? (cooldownRemain / cooldownTotal) : 0.5f;
        if (frac > 1.0f) frac = 1.0f;
        if (!isDiamond) {
            DrawRing(center, radius - 3.5f, radius, -90.0f, -90.0f + 360.0f * (1.0f - frac), 24, ColorAlpha(WUXIA_GOLD_BRIGHT, 0.55f));
        }
        const char *cdTxt = TextFormat("%.1f", cooldownRemain);
        float cdSize = fmaxf(11.0f, radius * 0.56f);
        WuxiaUI_DrawTextCentered(cdTxt, (Rectangle){ center.x - radius, center.y - radius * 0.5f, radius * 2.0f, radius },
                                 cdSize, WUXIA_GOLD_BRIGHT);
    } else {
        if (icon != WUXIA_ICON_NONE) {
            Vector2 ic = (shortLabel && shortLabel[0])
                ? (Vector2){ center.x, center.y - radius * 0.22f }
                : center;
            WuxiaUI_DrawIcon(icon, ic, radius * 0.34f, ready ? WUXIA_TEXT_PRIMARY : WUXIA_TEXT_MUTED);
        }
        if (shortLabel && shortLabel[0]) {
            float fs = (radius >= 34.0f) ? 12.2f : 10.2f;
            float maxW = isDiamond ? (radius * 1.16f) : (radius * 1.60f);
            Color txtCol = ready ? WUXIA_TEXT_PRIMARY : WUXIA_TEXT_MUTED;
            const char *sp = isDiamond ? strchr(shortLabel, ' ') : NULL;
            if (isDiamond && sp && WuxiaUI_MeasureText(shortLabel, fs) > maxW) {
                int len1 = (int)(sp - shortLabel);
                char line1[24], line2[24];
                snprintf(line1, sizeof(line1), "%.*s", len1, shortLabel);
                snprintf(line2, sizeof(line2), "%s", sp + 1);
                float fs2 = 10.2f;
                while ((WuxiaUI_MeasureText(line1, fs2) > maxW || WuxiaUI_MeasureText(line2, fs2) > maxW) && fs2 > 8.0f) fs2 -= 0.5f;
                WuxiaUI_DrawText(line1, center.x - WuxiaUI_MeasureText(line1, fs2) * 0.5f, center.y - fs2 * 1.02f, fs2, txtCol);
                WuxiaUI_DrawText(line2, center.x - WuxiaUI_MeasureText(line2, fs2) * 0.5f, center.y + fs2 * 0.05f, fs2, txtCol);
            } else {
                float lw = WuxiaUI_MeasureText(shortLabel, fs);
                float minFs = isDiamond ? 8.0f : 8.5f;
                while (lw > maxW && fs > minFs) { fs -= 0.5f; lw = WuxiaUI_MeasureText(shortLabel, fs); }
                float ty = (icon != WUXIA_ICON_NONE) ? (center.y + radius * 0.16f) : (center.y - fs * 0.52f);
                WuxiaUI_DrawText(shortLabel, center.x - lw * 0.5f, ty, fs, txtCol);
            }
        }
    }

    if (!ctx->isTouchMode && hotkey && hotkey[0]) {
        float kw = WuxiaUI_MeasureText(hotkey, 9.5f) + 10.0f;
        if (kw < 17.0f) kw = 17.0f;
        float ky = isDiamond ? (center.y + radius - 2.0f) : (center.y + radius + 1.0f);
        WuxiaUI_DrawKeycap(center.x - kw * 0.5f, ky, hotkey, active || hov);
    }

    if (hov && (ctx->pointerPressed || ctx->pointerDown || ctx->pointerReleased)) {
        WuxiaUI_ConsumePointer();
    }
    return hov && ctx->pointerReleased;
}

int WuxiaUI_DrawSkillNodeBatch(const WuxiaSkillNodeSpec *items, int count) {
    if (!items || count <= 0) return -1;
    if (count > 16) count = 16;
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    Vector2 m = ctx->pointerPos;
    Color outer = ColorAlpha(WUXIA_INK_VOID, 0.90f);
    bool hov[16];
    Color inner[16], rim[16];
    int clicked = -1;

    for (int i = 0; i < count; i++) {
        float dx = m.x - items[i].center.x, dy = m.y - items[i].center.y;
        float hr = items[i].radius * 1.15f;
        hov[i] = (dx * dx + dy * dy <= hr * hr);
        Color ec = items[i].elemColor;
        inner[i] = items[i].active
            ? (Color){ (unsigned char)fminf(255, ec.r * 0.38f + 42),
                       (unsigned char)fminf(255, ec.g * 0.34f + 34),
                       (unsigned char)fminf(255, ec.b * 0.30f + 22), 232 }
            : (items[i].ready ? (hov[i] ? (Color){ 40, 34, 26, 226 } : (Color){ 16, 14, 12, 208 })
                              : (Color){ 10, 9, 8, 196 });
        rim[i] = items[i].active ? WUXIA_GOLD_BRIGHT
               : (items[i].ready ? (hov[i] ? WUXIA_GOLD_BRIGHT : ec) : (Color){ 88, 82, 74, 155 });
        if (hov[i] && (ctx->pointerPressed || ctx->pointerDown || ctx->pointerReleased)) {
            WuxiaUI_ConsumePointer();
        }
        if (hov[i] && ctx->pointerReleased && clicked < 0) clicked = i;
    }

    // Pass 1: RL_TRIANGLES circular fills, buff halos, and cooldown arcs (1 draw call)
    for (int i = 0; i < count; i++) {
        const WuxiaSkillNodeSpec *it = &items[i];
        if (it->drawBuffHalo) {
            DrawRing(it->center, it->radius + 2.0f, it->radius + 3.5f, 0.0f, 360.0f, 28,
                     ColorAlpha(WUXIA_JADE, it->buffHaloAlpha));
        }
        if (!it->isDiamond) {
            DrawCircleV(it->center, it->radius + 2.5f, ColorAlpha(WUXIA_INK_VOID, 0.42f));
            DrawCircleGradient(it->center, it->radius * 0.94f, inner[i], outer);
            if (s_atlasTex.id == 0) {
                DrawRing(it->center, it->radius - 2.0f, it->radius, 0.0f, 360.0f, 36, rim[i]);
            }
            if (!it->ready && it->cooldownRemain > 0.05f) {
                float frac = (it->cooldownTotal > 0.05f) ? (it->cooldownRemain / it->cooldownTotal) : 0.5f;
                if (frac > 1.0f) frac = 1.0f;
                DrawRing(it->center, it->radius - 3.5f, it->radius, -90.0f,
                         -90.0f + 360.0f * (1.0f - frac), 24, ColorAlpha(WUXIA_GOLD_BRIGHT, 0.55f));
            }
        }
    }

    // Pass 2: RL_QUADS diamond fills (under bezels)
    for (int i = 0; i < count; i++) {
        const WuxiaSkillNodeSpec *it = &items[i];
        if (it->isDiamond) {
            Vector2 pts[4] = {
                { it->center.x, it->center.y - it->radius * 0.94f },
                { it->center.x + it->radius * 0.94f, it->center.y },
                { it->center.x, it->center.y + it->radius * 0.94f },
                { it->center.x - it->radius * 0.94f, it->center.y }
            };
            DrawQuad4(pts[0], pts[3], pts[2], pts[1], inner[i]);
            if (s_atlasTex.id == 0) {
                for (int e = 0; e < 4; e++) WuxiaUI_DrawLineQuad(pts[e], pts[(e + 1) % 4], it->active ? 2.0f : 1.4f, rim[i]);
            }
        }
    }

    // Pass 3: s_atlasTex rings/diamonds + martial icons (1 draw call)
    for (int i = 0; i < count; i++) {
        const WuxiaSkillNodeSpec *it = &items[i];
        if (s_atlasTex.id != 0) {
            float d = it->radius * 2.26f;
            DrawTexturePro(s_atlasTex, it->isDiamond ? kRectSkillDiam : kRectSkillRing,
                           (Rectangle){ it->center.x - d * 0.5f, it->center.y - d * 0.5f, d, d },
                           (Vector2){ 0, 0 }, 0.0f, rim[i]);
        }
        bool onCd = (!it->ready && it->cooldownRemain > 0.05f);
        if (!onCd && it->icon != WUXIA_ICON_NONE) {
            Vector2 ic = (it->shortLabel && it->shortLabel[0])
                ? (Vector2){ it->center.x, it->center.y - it->radius * 0.22f }
                : it->center;
            WuxiaUI_DrawIcon(it->icon, ic, it->radius * 0.34f, it->ready ? WUXIA_TEXT_PRIMARY : WUXIA_TEXT_MUTED);
        }
    }

    // Pass 4: RL_QUADS keycap boxes on top of bezels (1 draw call)
    Rectangle kcRect[16] = {0};
    bool hasKc[16] = {0};
    if (!ctx->isTouchMode) {
        for (int i = 0; i < count; i++) {
            const WuxiaSkillNodeSpec *it = &items[i];
            if (it->hotkey && it->hotkey[0]) {
                float kw = WuxiaUI_MeasureText(it->hotkey, 9.5f) + 10.0f;
                if (kw < 17.0f) kw = 17.0f;
                float ky = it->isDiamond ? (it->center.y + it->radius - 2.0f) : (it->center.y + it->radius + 1.0f);
                kcRect[i] = (Rectangle){ it->center.x - kw * 0.5f, ky, kw, 15.0f };
                hasKc[i] = true;
                DrawKeycapBoxOnly(kcRect[i].x, kcRect[i].y, kcRect[i].width, kcRect[i].height,
                                  it->active || hov[i]);
            }
        }
    }

    // Pass 5: s_fontBodySm labels, cooldown readouts & hotkeys (1 draw call)
    for (int i = 0; i < count; i++) {
        const WuxiaSkillNodeSpec *it = &items[i];
        bool onCd = (!it->ready && it->cooldownRemain > 0.05f);
        if (onCd) {
            const char *cdTxt = TextFormat("%.1f", it->cooldownRemain);
            float cdSize = fmaxf(11.0f, it->radius * 0.56f);
            WuxiaUI_DrawTextCentered(cdTxt, (Rectangle){ it->center.x - it->radius, it->center.y - it->radius * 0.5f,
                                                         it->radius * 2.0f, it->radius },
                                     cdSize, WUXIA_GOLD_BRIGHT);
        } else if (it->shortLabel && it->shortLabel[0]) {
            float fs = (it->radius >= 34.0f) ? 12.2f : 10.2f;
            float maxW = it->isDiamond ? (it->radius * 1.16f) : (it->radius * 1.60f);
            Color txtCol = it->ready ? WUXIA_TEXT_PRIMARY : WUXIA_TEXT_MUTED;
            const char *sp = it->isDiamond ? strchr(it->shortLabel, ' ') : NULL;
            if (it->isDiamond && sp && WuxiaUI_MeasureText(it->shortLabel, fs) > maxW) {
                int len1 = (int)(sp - it->shortLabel);
                char line1[24], line2[24];
                snprintf(line1, sizeof(line1), "%.*s", len1, it->shortLabel);
                snprintf(line2, sizeof(line2), "%s", sp + 1);
                float fs2 = 10.2f;
                while ((WuxiaUI_MeasureText(line1, fs2) > maxW || WuxiaUI_MeasureText(line2, fs2) > maxW) && fs2 > 8.0f) fs2 -= 0.5f;
                WuxiaUI_DrawText(line1, it->center.x - WuxiaUI_MeasureText(line1, fs2) * 0.5f, it->center.y - fs2 * 1.02f, fs2, txtCol);
                WuxiaUI_DrawText(line2, it->center.x - WuxiaUI_MeasureText(line2, fs2) * 0.5f, it->center.y + fs2 * 0.05f, fs2, txtCol);
            } else {
                float lw = WuxiaUI_MeasureText(it->shortLabel, fs);
                float minFs = it->isDiamond ? 8.0f : 8.5f;
                while (lw > maxW && fs > minFs) { fs -= 0.5f; lw = WuxiaUI_MeasureText(it->shortLabel, fs); }
                float ty = (it->icon != WUXIA_ICON_NONE) ? (it->center.y + it->radius * 0.16f) : (it->center.y - fs * 0.52f);
                WuxiaUI_DrawText(it->shortLabel, it->center.x - lw * 0.5f, ty, fs, txtCol);
            }
        }
        if (hasKc[i]) {
            WuxiaUI_DrawTextCentered(it->hotkey, kcRect[i], 9.5f,
                                     (it->active || hov[i]) ? WUXIA_GOLD_BRIGHT : WUXIA_PARCHMENT);
        }
    }
    return clicked;
}

void WuxiaUI_DrawRibbon(Rectangle r, Color accent) {
    if (s_atlasTex.id != 0) {
        Rectangle washDst = { r.x - r.width * 0.08f, r.y - r.height * 0.14f, r.width * 1.16f, r.height * 1.28f };
        DrawTexturePro(s_atlasTex, kRectInkRibbon, washDst, (Vector2){ 0, 0 }, 0.0f,
                       ColorAlpha((Color){ 14, 12, 10, 255 }, 0.90f));
        WuxiaUI_DrawSpecularRule(r.x + r.width * 0.06f, r.y, r.width * 0.88f, accent, false);
        WuxiaUI_DrawSpecularRule(r.x + r.width * 0.06f, r.y + r.height, r.width * 0.88f, accent, true);
        return;
    }
    float fadeW = r.width * 0.16f;
    float midW = r.width - fadeW * 2.0f;
    DrawRectangleGradientH((int)r.x, (int)r.y, (int)fadeW, (int)r.height,
                           ColorAlpha(WUXIA_INK_VOID, 0.0f), ColorAlpha(WUXIA_BG_PANEL, 0.85f));
    DrawRectangle((int)(r.x + fadeW), (int)r.y, (int)midW, (int)r.height, ColorAlpha(WUXIA_BG_PANEL, 0.85f));
    DrawRectangleGradientH((int)(r.x + fadeW + midW), (int)r.y, (int)fadeW, (int)r.height,
                           ColorAlpha(WUXIA_BG_PANEL, 0.85f), ColorAlpha(WUXIA_INK_VOID, 0.0f));
    WuxiaUI_DrawHairlineDivider(r.x + fadeW * 0.5f, r.y, r.width - fadeW, ColorAlpha(accent, 0.55f), true);
    WuxiaUI_DrawHairlineDivider(r.x + fadeW * 0.5f, r.y + r.height, r.width - fadeW, ColorAlpha(accent, 0.55f), true);
}

void WuxiaUI_DrawResourceBar(Rectangle r, float ratio, Color fillTop, Color fillBot, Color border,
                             const char *label, float fontSize) {
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;
    DrawRectangleRec(r, ColorAlpha(WUXIA_INK_VOID, 0.82f));
    int fw = (int)(r.width * ratio);
    if (fw > 0) {
        DrawRectangleGradientV((int)r.x, (int)r.y, fw, (int)r.height, fillTop, fillBot);
        DrawRectangle((int)r.x, (int)r.y, fw, 1, ColorAlpha(WUXIA_TEXT_PRIMARY, 0.30f));
    }
    DrawRectangleLinesEx(r, 1.0f, ColorAlpha(border, 0.52f));
    if (label && label[0]) {
        WuxiaUI_DrawText(label, r.x + 8.0f, r.y + (r.height - fontSize) * 0.5f, fontSize, WUXIA_TEXT_PRIMARY);
    }
}

void WuxiaUI_DrawSleekBar(Rectangle r, float ratio, float trailRatio,
                          Color fillStart, Color fillEnd, bool slanted) {
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;
    if (trailRatio < ratio) trailRatio = ratio;
    if (trailRatio > 1.0f) trailRatio = 1.0f;

    float tip = slanted ? fminf(r.height * 0.72f, 7.0f) : 0.0f;
    if (s_atlasTex.id != 0 && r.height >= 7.0f) {
        Rectangle halo = { r.x - 10.0f, r.y - 4.0f, r.width + 20.0f + tip, r.height + 8.0f };
        DrawTexturePro(s_atlasTex, kRectBarInk, halo, (Vector2){ 0, 0 }, 0.0f, ColorAlpha(WUXIA_INK_VOID, 0.52f));
    }
    DrawRectangleRec(r, (Color){ 12, 11, 9, 215 });
    if (slanted && tip > 0.5f) {
        DrawTriAsQuad((Vector2){ r.x + r.width, r.y },
                      (Vector2){ r.x + r.width, r.y + r.height },
                      (Vector2){ r.x + r.width + tip, r.y },
                      (Color){ 12, 11, 9, 215 });
    }
    int tw = (int)(r.width * trailRatio);
    if (tw > 0) {
        DrawRectangle((int)r.x, (int)r.y, tw, (int)r.height, ColorAlpha(WUXIA_GOLD_BRIGHT, 0.52f));
    }
    int fw = (int)(r.width * ratio);
    if (fw > 0) {
        DrawRectangleGradientH((int)r.x, (int)r.y, fw, (int)r.height, fillStart, fillEnd);
        if (slanted && tip > 0.5f && ratio > 0.02f) {
            DrawTriAsQuad((Vector2){ r.x + (float)fw, r.y },
                          (Vector2){ r.x + (float)fw, r.y + r.height },
                          (Vector2){ r.x + (float)fw + tip * ratio, r.y },
                          fillEnd);
        }
        DrawRectangle((int)r.x, (int)r.y, fw, 1, ColorAlpha(WUXIA_TEXT_PRIMARY, 0.36f));
    }
    Color bd = ColorAlpha(WUXIA_GOLD_DIM, 0.65f);
    if (slanted && tip > 0.5f) {
        WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y }, (Vector2){ r.x + r.width + tip, r.y }, 1.0f, bd);
        WuxiaUI_DrawLineQuad((Vector2){ r.x + r.width + tip, r.y }, (Vector2){ r.x + r.width, r.y + r.height }, 1.0f, bd);
        WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y + r.height }, (Vector2){ r.x + r.width, r.y + r.height }, 1.0f, ColorAlpha(bd, 0.72f));
        WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y }, (Vector2){ r.x, r.y + r.height }, 1.0f, bd);
    } else {
        DrawRectangleLinesEx(r, 1.0f, bd);
    }
}

void WuxiaUI_SetHudExclusionRects(const Rectangle *rects, int count) {
    if (!rects || count <= 0) { s_hudExclusionCount = 0; return; }
    if (count > MAX_HUD_EXCLUSION_RECTS) count = MAX_HUD_EXCLUSION_RECTS;
    for (int i = 0; i < count; i++) s_hudExclusionRects[i] = rects[i];
    s_hudExclusionCount = count;
}

bool WuxiaUI_IsPointInHudExclusion(Vector2 pt) {
    for (int i = 0; i < s_hudExclusionCount; i++) {
        if (CheckCollisionPointRec(pt, s_hudExclusionRects[i])) return true;
    }
    return false;
}

void WuxiaUI_DrawDiamond(Vector2 center, float radius, Color fill, Color border) {
    Vector2 pts[4] = {
        { center.x, center.y - radius },
        { center.x + radius, center.y },
        { center.x, center.y + radius },
        { center.x - radius, center.y }
    };
    DrawQuad4(pts[0], pts[3], pts[2], pts[1], fill);
    for (int i = 0; i < 4; i++) WuxiaUI_DrawLineQuad(pts[i], pts[(i + 1) % 4], 1.2f, border);
}

static int WuxiaUtf8CodepointLen(int cp) {
    if (cp < 0x80) return 1;
    if (cp < 0x800) return 2;
    if (cp < 0x10000) return 3;
    if (cp <= 0x10FFFF) return 4;
    return 0;
}

static int WuxiaUtf8Encode(int cp, char out[4]) {
    if (cp < 0 || cp > 0x10FFFF) return 0;
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) { out[0] = (char)(0xC0 | (cp >> 6)); out[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

static int WuxiaUtf8CountChars(const char *s) {
    int count = 0;
    if (!s) return 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) { if ((*p & 0xC0u) != 0x80u) count++; p++; }
    return count;
}

static int WuxiaUtf8PopLastCodepoint(char *buf) {
    int len = (int)strlen(buf);
    if (len <= 0) return 0;
    int i = len - 1;
    while (i > 0 && ((unsigned char)buf[i] & 0xC0u) == 0x80u) i--;
    buf[i] = '\0';
    return i;
}

bool WuxiaUI_DrawTextInputUtf8(Rectangle r, char *buf, int bufCap, int maxChars,
                               bool focused, const char *placeholder) {
    if (!buf || bufCap <= 1) return false;
    bool changed = false;
    if (focused) {
        int cp;
        while ((cp = GetCharPressed()) != 0) {
            if (cp < 0x20 || cp == 0x7F) continue;
            if (WuxiaUtf8CountChars(buf) >= maxChars) break;
            int need = WuxiaUtf8CodepointLen(cp);
            int curLen = (int)strlen(buf);
            if (need > 0 && curLen + need < bufCap) {
                char enc[4];
                int n = WuxiaUtf8Encode(cp, enc);
                memcpy(buf + curLen, enc, (size_t)n);
                buf[curLen + n] = '\0';
                changed = true;
            }
        }
        if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) {
            if (strlen(buf) > 0) { WuxiaUtf8PopLastCodepoint(buf); changed = true; }
        }
    }

    DrawRectangleGradientH((int)r.x, (int)r.y, (int)r.width, (int)r.height,
                           focused ? (Color){ 32, 26, 20, 224 } : (Color){ 20, 17, 14, 190 },
                           (Color){ 15, 13, 11, 165 });
    WuxiaUI_DrawPaperOverlay(r, 0.03f);
    DrawRectangle((int)r.x, (int)r.y + 4, 3, (int)r.height - 8, focused ? WUXIA_GOLD_BRIGHT : WUXIA_GOLD_DIM);
    WuxiaUI_DrawLineQuad((Vector2){ r.x, r.y + r.height }, (Vector2){ r.x + r.width, r.y + r.height },
                         focused ? 1.5f : 1.0f, focused ? WUXIA_GOLD_BRIGHT : ColorAlpha(WUXIA_GOLD_DIM, 0.55f));

    float fs = fmaxf(14.0f, fminf(18.0f, r.height * 0.44f));
    float ty = r.y + (r.height - fs) * 0.5f - 1.0f;
    float tx = r.x + 14.0f;
    if (buf[0] != '\0') {
        WuxiaUI_DrawTextTitle(buf, tx, ty, fs, WUXIA_GOLD_BRIGHT);
        if (focused && (fmod(GetTime(), 1.0) < 0.58)) {
            float tw = WuxiaUI_MeasureTextTitle(buf, fs);
            DrawRectangle((int)(tx + tw + 3.0f), (int)(ty + 1.0f), 2, (int)fs, WUXIA_GOLD_BRIGHT);
        }
    } else if (placeholder && placeholder[0]) {
        WuxiaUI_DrawText(placeholder, tx, ty, fs, ColorAlpha(WUXIA_TEXT_MUTED, 0.68f));
        if (focused && (fmod(GetTime(), 1.0) < 0.58)) {
            DrawRectangle((int)tx, (int)(ty + 1.0f), 2, (int)fs, WUXIA_GOLD_BRIGHT);
        }
    }
    return changed;
}

static void ExtractUtf8Initials(const char *name, char *out, size_t outCap) {
    if (!out || outCap < 3) return;
    out[0] = '\0';
    if (!name || !name[0]) return;
    const char *lastWord = name;
    for (const char *p = name; *p; p++) {
        if (*p == ' ' && p[1] != '\0' && p[1] != ' ') lastWord = p + 1;
    }
    const unsigned char *lu = (const unsigned char *)lastWord;
    bool lastIsLowerAscii = (lu[0] >= 'a' && lu[0] <= 'z');
    bool lastIsLowerUtf8  = (lu[0] == 0xC4u && lu[1] == 0x91u) || (lu[0] == 0xC3u && lu[1] >= 0xA0u);
    const char *src = (!lastIsLowerAscii && !lastIsLowerUtf8 && lastWord != name) ? lastWord : name;
    const unsigned char *u = (const unsigned char *)src;
    if (u[0] >= 'a' && u[0] <= 'z') { out[0] = (char)(u[0] - ('a' - 'A')); out[1] = '\0'; return; }
    if (u[0] == 0xC4u && u[1] == 0x91u) { out[0] = (char)0xC4u; out[1] = (char)0x90u; out[2] = '\0'; return; }
    size_t seq = 1;
    if ((*u & 0x80u) == 0u) seq = 1;
    else if ((*u & 0xE0u) == 0xC0u) seq = 2;
    else if ((*u & 0xF0u) == 0xE0u) seq = 3;
    else if ((*u & 0xF8u) == 0xF0u) seq = 4;
    if (seq + 1 > outCap) seq = 1;
    memcpy(out, src, seq);
    out[seq] = '\0';
}

void WuxiaUI_DrawSpeakerMedallion(Vector2 center, float radius, const char *speakerName, Color accent) {
    DrawCircleV(center, radius + 2.5f, ColorAlpha(WUXIA_INK_VOID, 0.72f));
    DrawCircleGradient(center, radius, (Color){ 32, 27, 22, 245 }, (Color){ 14, 12, 10, 248 });
    if (s_atlasTex.id != 0) {
        float d = radius * 2.18f;
        DrawTexturePro(s_atlasTex, kRectMedRing,
                       (Rectangle){ center.x - d * 0.5f, center.y - d * 0.5f, d, d },
                       (Vector2){ 0, 0 }, 0.0f, accent);
    } else {
        DrawCircleLinesV(center, radius, accent);
        DrawCircleLinesV(center, radius - 3.5f, ColorAlpha(WUXIA_GOLD_DIM, 0.55f));
    }
    char mono[8];
    ExtractUtf8Initials(speakerName, mono, sizeof(mono));
    if (mono[0] != '\0') {
        float fs = radius * 0.90f;
        float tw = WuxiaUI_MeasureTextTitle(mono, fs);
        WuxiaUI_DrawTextTitle(mono, center.x - tw * 0.5f, center.y - fs * 0.54f, fs, WUXIA_GOLD_BRIGHT);
    } else {
        WuxiaUI_DrawDiamond(center, radius * 0.36f, accent, WUXIA_GOLD_BRIGHT);
    }
}

void WuxiaUI_DrawAmbientMotes(float timeSec, int count, Color tint) {
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float sw = ctx->screenW, sh = ctx->screenH;
    if (count <= 0) return;
    if (count > 80) count = 80;
    for (int i = 0; i < count; i++) {
        float seed = (float)(i + 1) * 12.9898f;
        float rx = fmodf(fabsf(sinf(seed * 78.233f) * 43758.5453f), 1.0f);
        float ry = fmodf(fabsf(sinf(seed * 39.425f) * 24634.6345f), 1.0f);
        float isLeaf = ((i % 4) == 0);
        float speed = isLeaf ? (0.018f + fmodf(fabsf(sinf(seed * 11.3f)), 0.016f))
                             : (0.010f + fmodf(fabsf(sinf(seed * 17.13f)), 0.020f));
        float driftX = isLeaf ? (timeSec * 16.0f + sinf(timeSec * 0.7f + seed) * 28.0f)
                              : (sinf(timeSec * 0.35f + seed) * 30.0f + timeSec * 6.0f * ((i & 1) ? 1.0f : 0.4f));
        float x = fmodf(rx * sw + driftX, sw);
        float y = isLeaf ? fmodf(ry * sh + timeSec * sh * speed, sh)
                         : fmodf(ry * sh - timeSec * sh * speed, sh);
        if (x < 0.0f) x += sw;
        if (y < 0.0f) y += sh;
        float pulse = 0.40f + 0.60f * sinf(timeSec * 1.25f + seed * 3.1f);
        if (s_atlasTex.id != 0) {
            if (isLeaf) {
                float sz = (9.0f + (float)(i % 3) * 3.0f) * ctx->scale;
                float rot = sinf(timeSec * 0.8f + seed) * 38.0f + (float)(i * 29 % 360);
                DrawTexturePro(s_atlasTex, kRectPetal,
                               (Rectangle){ x, y, sz, sz }, (Vector2){ sz * 0.5f, sz * 0.5f },
                               rot, ColorAlpha(WUXIA_PARCHMENT, 0.16f + 0.14f * pulse));
            } else {
                float sz = (10.0f + (float)(i % 3) * 5.0f) * ctx->scale;
                DrawTexturePro(s_atlasTex, kRectGlowMote,
                               (Rectangle){ x - sz * 0.5f, y - sz * 0.5f, sz, sz },
                               (Vector2){ 0, 0 }, 0.0f, ColorAlpha(tint, 0.24f * pulse + 0.12f));
            }
        } else {
            float rad = (1.1f + (float)(i % 3) * 0.8f) * ctx->scale;
            DrawCircleV((Vector2){ x, y }, rad, ColorAlpha(tint, 0.48f * pulse));
        }
    }
}

void WuxiaUI_DrawInkSeal(Vector2 center, float radius, const char *label, Color sealColor) {
    Rectangle box = { center.x - radius, center.y - radius, radius * 2.0f, radius * 2.0f };
    if (s_atlasTex.id != 0) {
        DrawRectangleRec((Rectangle){ box.x + 2.0f, box.y + 2.0f, box.width - 4.0f, box.height - 4.0f },
                         ColorAlpha(sealColor, 0.34f));
        DrawTexturePro(s_atlasTex, kRectSealFrame,
                       (Rectangle){ box.x - 1.5f, box.y - 1.5f, box.width + 3.0f, box.height + 3.0f },
                       (Vector2){ 0, 0 }, 0.0f, ColorAlpha(sealColor, 0.96f));
    } else {
        DrawRectangleRec(box, ColorAlpha(sealColor, 0.24f));
        DrawRectangleLinesEx(box, 2.0f, ColorAlpha(sealColor, 0.90f));
    }
    if (label && label[0]) {
        bool multiline = (strchr(label, '\n') != NULL);
        float fs = fmaxf(7.5f, radius * (multiline ? 0.31f : 0.42f));
        Rectangle inner = { box.x + radius * 0.20f, box.y + radius * 0.20f,
                            box.width - radius * 0.40f, box.height - radius * 0.40f };
        Font f = WuxiaUI_GetFontForSize(fs, true);
        if (multiline) {
            const char *nl = strchr(label, '\n');
            char line1[32], line2[32];
            int len1 = (int)(nl - label);
            if (len1 >= (int)sizeof(line1)) len1 = (int)sizeof(line1) - 1;
            memcpy(line1, label, (size_t)len1);
            line1[len1] = '\0';
            strncpy(line2, nl + 1, sizeof(line2) - 1);
            line2[sizeof(line2) - 1] = '\0';
            float sp = TextSpacing(f, fs, true);
            Vector2 s1 = MeasureTextEx(f, line1, fs, sp);
            Vector2 s2 = MeasureTextEx(f, line2, fs, sp);
            float lineH = fs * 1.02f;
            float topY = center.y - lineH;
            Color ink = ColorAlpha(WUXIA_TEXT_PRIMARY, 0.95f);
            DrawTextEx(f, line1, (Vector2){ center.x - s1.x * 0.5f, topY + (lineH - s1.y) * 0.5f }, fs, sp, ink);
            DrawTextEx(f, line2, (Vector2){ center.x - s2.x * 0.5f, topY + lineH + (lineH - s2.y) * 0.5f }, fs, sp, ink);
        } else {
            float sp = TextSpacing(f, fs, true);
            Vector2 sz = MeasureTextEx(f, label, fs, sp);
            DrawTextEx(f, label, (Vector2){ inner.x + (inner.width - sz.x) * 0.5f, inner.y + (inner.height - sz.y) * 0.5f },
                       fs, sp, ColorAlpha(WUXIA_TEXT_PRIMARY, 0.95f));
        }
    }
}

int WuxiaUI_DrawSegmentedRow(Rectangle row, const char *label, const char *hint,
                             const char *const *options, int optionCount,
                             int selectedIndex, Color accent, bool locked, bool alternate) {
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float s = ctx->scale;
    bool rowHov = !locked && CheckCollisionPointRec(ctx->pointerPos, row);
    WuxiaUI_DrawListRowBg(row, accent, false, rowHov, alternate);

    float padX = 14.0f * s;
    float ctrlW = fminf(row.width * 0.50f, 430.0f * s);
    if (optionCount <= 3) ctrlW = fminf(row.width * 0.44f, 340.0f * s);
    float ctrlX = row.x + row.width - padX - ctrlW;

    Color lblCol = locked ? ColorAlpha(WUXIA_TEXT_MUTED, 0.70f) : WUXIA_TEXT_PRIMARY;
    if (hint && hint[0] != '\0') {
        WuxiaUI_DrawTextMedium(label ? label : "", row.x + padX, row.y + 6.0f * s, 13.0f * s, lblCol);
        WuxiaUI_DrawText(hint, row.x + padX, row.y + 24.5f * s, 10.4f * s,
                         locked ? ColorAlpha(WUXIA_GOLD_DIM, 0.72f) : WUXIA_TEXT_MUTED);
    } else {
        float ly = row.y + (row.height - 13.5f * s) * 0.5f;
        WuxiaUI_DrawTextMedium(label ? label : "", row.x + padX, ly, 13.2f * s, lblCol);
    }

    if (!options || optionCount <= 0) return selectedIndex;

    float pillH = fminf(28.0f * s, row.height - 10.0f * s);
    float pillY = row.y + (row.height - pillH) * 0.5f;
    float gap = 5.0f * s;
    float pillW = (ctrlW - gap * (float)(optionCount - 1)) / (float)optionCount;

    int result = selectedIndex;
    for (int i = 0; i < optionCount; ++i) {
        Rectangle pr = { ctrlX + (float)i * (pillW + gap), pillY, pillW, pillH };
        bool active = (i == selectedIndex);
        bool hov = !locked && CheckCollisionPointRec(ctx->pointerPos, pr);

        Color fill = locked
            ? (Color){ 20, 18, 16, 150 }
            : (active ? ColorAlpha(accent, 0.30f)
                      : (hov ? (Color){ 42, 36, 28, 224 } : (Color){ 19, 17, 14, 210 }));
        Color border = locked
            ? ColorAlpha(WUXIA_BORDER_SUBTLE, 0.38f)
            : (active ? accent : (hov ? ColorAlpha(accent, 0.70f) : ColorAlpha(WUXIA_BORDER_SUBTLE, 0.55f)));
        Color txtCol = locked
            ? ColorAlpha(WUXIA_TEXT_MUTED, 0.65f)
            : (active ? WUXIA_GOLD_BRIGHT : (hov ? WUXIA_TEXT_PRIMARY : WUXIA_PARCHMENT));

        DrawRectangleRec(pr, fill);
        DrawRectangleLinesEx(pr, active ? 1.5f : 1.0f, border);
        if (active && !locked) {
            DrawRectangle((int)(pr.x + 2.0f), (int)(pr.y + pr.height - 2.5f),
                          (int)(pr.width - 4.0f), 2, accent);
        }
        float fs = (optionCount >= 6) ? (10.6f * s) : (optionCount >= 5 ? 11.0f * s : 11.6f * s);
        WuxiaUI_DrawTextCentered(options[i] ? options[i] : "", pr, fs, txtCol);

        if (hov && ctx->pointerReleased) {
            WuxiaUI_ConsumePointer();
            result = i;
        }
    }
    return result;
}

bool WuxiaUI_DrawToggleRow(Rectangle row, const char *label, const char *hint,
                           bool value, Color accent, bool locked, bool alternate) {
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float s = ctx->scale;
    bool rowHov = !locked && CheckCollisionPointRec(ctx->pointerPos, row);
    WuxiaUI_DrawListRowBg(row, accent, false, rowHov, alternate);

    float padX = 14.0f * s;
    Color lblCol = locked ? ColorAlpha(WUXIA_TEXT_MUTED, 0.70f) : WUXIA_TEXT_PRIMARY;
    if (hint && hint[0] != '\0') {
        WuxiaUI_DrawTextMedium(label ? label : "", row.x + padX, row.y + 6.0f * s, 13.0f * s, lblCol);
        WuxiaUI_DrawText(hint, row.x + padX, row.y + 24.5f * s, 10.4f * s,
                         locked ? ColorAlpha(WUXIA_GOLD_DIM, 0.72f) : WUXIA_TEXT_MUTED);
    } else {
        float ly = row.y + (row.height - 13.5f * s) * 0.5f;
        WuxiaUI_DrawTextMedium(label ? label : "", row.x + padX, ly, 13.2f * s, lblCol);
    }

    float ctrlW = 146.0f * s;
    float pillH = fminf(28.0f * s, row.height - 10.0f * s);
    float pillY = row.y + (row.height - pillH) * 0.5f;
    float ctrlX = row.x + row.width - padX - ctrlW;

    if (locked) {
        Rectangle lr = { ctrlX, pillY, ctrlW, pillH };
        DrawRectangleRec(lr, (Color){ 20, 18, 16, 150 });
        DrawRectangleLinesEx(lr, 1.0f, ColorAlpha(WUXIA_BORDER_SUBTLE, 0.45f));
        WuxiaUI_DrawTextCentered("Chỉ Vulkan", lr, 11.0f * s, ColorAlpha(WUXIA_TEXT_MUTED, 0.75f));
        return value;
    }

    float gap = 6.0f * s;
    float halfW = (ctrlW - gap) * 0.5f;
    Rectangle offR = { ctrlX, pillY, halfW, pillH };
    Rectangle onR  = { ctrlX + halfW + gap, pillY, halfW, pillH };

    bool offHov = CheckCollisionPointRec(ctx->pointerPos, offR);
    bool onHov  = CheckCollisionPointRec(ctx->pointerPos, onR);

    // TẮT pill
    bool offAct = !value;
    DrawRectangleRec(offR, offAct ? (Color){ 54, 42, 34, 224 } : (offHov ? (Color){ 36, 32, 26, 210 } : (Color){ 19, 17, 14, 210 }));
    DrawRectangleLinesEx(offR, offAct ? 1.4f : 1.0f,
                         offAct ? WUXIA_GOLD_DIM : (offHov ? WUXIA_BORDER_SUBTLE : ColorAlpha(WUXIA_BORDER_SUBTLE, 0.48f)));
    WuxiaUI_DrawTextCentered("TẮT", offR, 11.4f * s, offAct ? WUXIA_PARCHMENT : WUXIA_TEXT_MUTED);

    // BẬT pill
    bool onAct = value;
    DrawRectangleRec(onR, onAct ? ColorAlpha(accent, 0.30f) : (onHov ? (Color){ 36, 32, 26, 210 } : (Color){ 19, 17, 14, 210 }));
    DrawRectangleLinesEx(onR, onAct ? 1.5f : 1.0f,
                         onAct ? accent : (onHov ? ColorAlpha(accent, 0.65f) : ColorAlpha(WUXIA_BORDER_SUBTLE, 0.48f)));
    if (onAct) {
        DrawRectangle((int)(onR.x + 2.0f), (int)(onR.y + onR.height - 2.5f),
                      (int)(onR.width - 4.0f), 2, accent);
    }
    WuxiaUI_DrawTextCentered("BẬT", onR, 11.4f * s, onAct ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_MUTED);

    if (offHov && ctx->pointerReleased) {
        WuxiaUI_ConsumePointer();
        return false;
    }
    if (onHov && ctx->pointerReleased) {
        WuxiaUI_ConsumePointer();
        return true;
    }
    return value;
}
