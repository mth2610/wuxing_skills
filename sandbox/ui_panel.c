#include "sandbox/ui_panel.h"
#include "sandbox/auto_test.h"
#include "sandbox/sandbox_core.h"
#include "sandbox/vfx_recorder.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "skills/skills_vfx_manifest.h"
#include "ui/ui_wardrobe.h"
#include "entities/entities.h"
#include "core/particles/gpu/particle_gpu_legacy.h"
#include "core/tuning.h"
#include "core/resource_manager.h"
#include "environment/environment_system.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// Real TTF font instead of raylib's small-size-unreadable default bitmap
// font — ResourceManager_LoadFont loads full Vietnamese Unicode codepoints.
// s_uiFontSm (20px) keeps 11–16px Vietnamese diacritics razor-sharp.
static Font s_uiFont;
static Font s_uiFontSm;

static Font UIPickFont(float fontSize) {
  if (fontSize <= 16.0f && s_uiFontSm.texture.id > 0) return s_uiFontSm;
  return s_uiFont;
}
static void UIText(const char *text, float x, float y, float fontSize, Color color) {
  DrawTextEx(UIPickFont(fontSize), text, (Vector2){x, y}, fontSize, 0.8f, color);
}
static float UITextWidth(const char *text, float fontSize) {
  return MeasureTextEx(UIPickFont(fontSize), text, fontSize, 0.8f).x;
}

// Draws UTF-8 text truncated cleanly with "..." if wider than maxWidth.
static void UITextClipped(const char *text, float x, float y, float fontSize, float maxWidth, Color color) {
  if (!text || text[0] == '\0') return;
  if (UITextWidth(text, fontSize) <= maxWidth) {
    UIText(text, x, y, fontSize, color);
    return;
  }
  char buf[128];
  size_t len = strlen(text);
  if (len >= sizeof(buf) - 4) len = sizeof(buf) - 4;
  memcpy(buf, text, len);
  buf[len] = '\0';
  while (len > 0) {
    // Step back to a UTF-8 lead byte so we never cut a Vietnamese glyph in half.
    len--;
    while (len > 0 && ((unsigned char)buf[len] & 0xC0) == 0x80) len--;
    buf[len] = '\0';
    char trial[132];
    snprintf(trial, sizeof(trial), "%s...", buf);
    if (UITextWidth(trial, fontSize) <= maxWidth) {
      UIText(trial, x, y, fontSize, color);
      return;
    }
  }
}

static Rectangle rectQty[5];
static Rectangle rectSize[3];
static float sizes[3] = {1.0f, 1.5f, 2.0f};

static Rectangle rectAnchor[2];
static Rectangle rectPath[3];
static Rectangle rectPortalToggle;
static Rectangle togglePanelBtn;
static Rectangle backBtn;
static Rectangle wardrobeBtn;
static Rectangle helpBtn;
static Rectangle dummyToggleBtn;
static Rectangle recBtn;
static Rectangle headerBar;
static bool s_wardrobeArmed = false;
static bool s_helpOpen = false;
static bool s_dummyBarOpen = false;
static bool s_recArmed = false;
static float s_uiTelemetryFps = 0.0f;
static float s_uiTelemetryFrameMs = 0.0f;

void UIPanel_SetPerformanceTelemetry(float fps, float frameTimeMs) {
  s_uiTelemetryFps = fps;
  s_uiTelemetryFrameMs = frameTimeMs;
}

bool UIPanel_IsHelpOpen(void) {
  return s_helpOpen;
}

static void UIDrawSleekButton(Rectangle rect, const char *label, bool active, bool hover) {
  Color bg = active ? (Color){43, 86, 112, 250}
                    : (hover ? (Color){36, 46, 59, 245} : (Color){24, 30, 39, 240});
  Color border = active ? SKYBLUE : (hover ? (Color){120, 145, 170, 255} : (Color){74, 88, 106, 255});
  DrawRectangleRounded(rect, 0.16f, 4, bg);
  DrawRectangleRoundedLines(rect, 0.16f, 4, border);
  float tw = UITextWidth(label, 12.0f);
  UIText(label, rect.x + (rect.width - tw) * 0.5f, rect.y + (rect.height - 12.0f) * 0.5f, 12.0f, RAYWHITE);
}

// --- Training dummy CC test buttons (entities/entities.h §12) ---
static Rectangle dummyStunBtn;
static Rectangle dummyLaunchBtn;
static Rectangle dummyPullBtn;
static Rectangle dummyResetBtn;

// --- Time-of-day (Sun position) slider on top control bar ---
static Rectangle sunTimeSlider;
static bool isDraggingSunSlider = false;
static float sunTimeNorm = 0.35f; // Initial default morning/day (~0.35)

// =============================================================================
// Hierarchical Vietnamese Skill Picker (Hệ -> Bộ Võ Học -> Chiêu Thức)
// =============================================================================
#define PICKER_ELEM_COUNT 6 // 0=Thủy, 1=Mộc, 2=Hỏa, 3=Thổ, 4=Kim, 5=Thái Cực
#define PICKER_TAB_COUNT  7 // 0=Tất cả, 1..6=elements 0..5
#define PICKER_MAX_GROUPS 32
#define PICKER_MAX_ITEMS  128

static int skillOrder[PICKER_MAX_ITEMS];

typedef struct {
  char displayName[96];
  const char *setName;
  const char *roleLabel;
  VoHocSetId setId;
  int element;        // 0..5
  bool isSupport;
  bool isVoHoc;
  float mana;
  float cooldown;
} SkillDisplayMeta;

typedef struct {
  int element;
  VoHocSetId setId;
  const char *setName;
  int skillCount;
  Rectangle headerRect; // content-space (before scroll)
} SkillPickerGroup;

typedef struct {
  int skillIdx;
  Rectangle cardRect;   // content-space (before scroll)
  SkillDisplayMeta meta;
} SkillPickerItem;

static Rectangle s_pickerCard;
static Rectangle s_pickerViewport;
static Rectangle s_pickerFooter;
static Rectangle s_pickerScrollTrack;
static Rectangle s_elemTabRects[PICKER_TAB_COUNT];
static int s_elemTabCounts[PICKER_TAB_COUNT];
static int s_selectedElementFilter = -1; // -1 = Tất cả, 0..5 = specific element
static float s_pickerScrollY = 0.0f;
static float s_pickerContentH = 0.0f;
static bool s_isDraggingPickerScroll = false;
static float s_pickerScrollDragOffset = 0.0f;
static int s_hoverSkillIdx = -1;
static int s_activeSkillIdxForLayout = 0;

static Color Picker_VfxCatColor(SkillVfxCategory cat) {
  switch (cat) {
    case SKILL_VFX_CAT_COMPOSITION: return (Color){ 242, 198, 108, 255 };
    case SKILL_VFX_CAT_LIQUID:      return (Color){  88, 192, 248, 255 };
    case SKILL_VFX_CAT_PARTICLE:    return (Color){ 246, 134,  92, 255 };
    case SKILL_VFX_CAT_TRAIL:       return (Color){  92, 228, 224, 255 };
    case SKILL_VFX_CAT_MODEL:       return (Color){ 214, 152, 248, 255 };
    case SKILL_VFX_CAT_MOTION:      return (Color){ 102, 224, 156, 255 };
    case SKILL_VFX_CAT_LIGHT_CAM:   return (Color){ 252, 232, 128, 255 };
    default:                        return (Color){ 190, 200, 214, 255 };
  }
}

static float Picker_ComputeVfxFooterHeight(int skillIdx, float panelW) {
  const char *regName = GetRegisteredSkillName(skillIdx);
  const SkillVfxManifestEntry *vfx = SkillVfxManifest_Find(regName);
  if (!vfx || vfx->count <= 0) {
    return 54.0f;
  }
  float innerW = fmaxf(120.0f, panelW - 24.0f);
  float curX = 0.0f;
  int rows = 1;
  const float gapX = 5.0f;
  for (int i = 0; i < vfx->count; i++) {
    float pillW = UITextWidth(vfx->tags[i].label, 11.5f) + 20.0f;
    if (curX > 0.0f && curX + pillW > innerW) {
      rows++;
      curX = 0.0f;
    }
    curX += pillW + gapX;
  }
  float h = 44.0f + rows * 24.0f + 8.0f;
  if (h > 168.0f) h = 168.0f;
  return h;
}

static SkillPickerGroup s_pickerGroups[PICKER_MAX_GROUPS];
static int s_pickerGroupCount = 0;
static SkillPickerItem s_pickerItems[PICKER_MAX_ITEMS];
static int s_pickerItemCount = 0;

static const char *Picker_ElementName(int elem) {
  switch (elem) {
    case 0: return "Thủy";
    case 1: return "Mộc";
    case 2: return "Hỏa";
    case 3: return "Thổ";
    case 4: return "Kim";
    case 5: return "Thái Cực";
    default: return "Khác";
  }
}

static Color Picker_ElementColor(int elem) {
  switch (elem) {
    case 0: return (Color){ 64, 174, 240, 255 }; // Thủy
    case 1: return (Color){ 68, 212, 134, 255 }; // Mộc
    case 2: return (Color){ 242, 98, 76, 255 };  // Hỏa
    case 3: return (Color){ 234, 158, 62, 255 }; // Thổ
    case 4: return (Color){ 186, 202, 216, 255 };// Kim
    case 5: return (Color){ 182, 118, 238, 255 };// Thái Cực
    default: return (Color){ 226, 192, 118, 255 };
  }
}

static int Picker_InferElementFromColor(Color c) {
  const Color kRef[PICKER_ELEM_COUNT] = {
    ELEMENT_COLOR_WATER,
    ELEMENT_COLOR_WOOD,
    ELEMENT_COLOR_FIRE,
    ELEMENT_COLOR_EARTH,
    ELEMENT_COLOR_METAL,
    ELEMENT_COLOR_TAIJI,
  };
  int bestElem = 0;
  int bestDist = 999999;
  for (int i = 0; i < PICKER_ELEM_COUNT; i++) {
    int dr = (int)c.r - (int)kRef[i].r;
    int dg = (int)c.g - (int)kRef[i].g;
    int db = (int)c.b - (int)kRef[i].b;
    int d = dr * dr + dg * dg + db * db;
    if (d < bestDist) {
      bestDist = d;
      bestElem = i;
    }
  }
  return bestElem;
}

static void Picker_ResolveSkillMeta(int skillIdx, SkillDisplayMeta *out) {
  memset(out, 0, sizeof(*out));
  const char *regName = GetRegisteredSkillName(skillIdx);
  if (!regName) regName = "UNKNOWN";

  const VoHocSkillDef *vh = VoHoc_FindByName(regName);
  if (vh != NULL) {
    snprintf(out->displayName, sizeof(out->displayName), "%s",
             vh->displayName ? vh->displayName : regName);
    out->setId = vh->setId;
    out->setName = VoHoc_GetSetName(vh->setId);
    out->element = (vh->element >= 0 && vh->element < PICKER_ELEM_COUNT)
                       ? vh->element
                       : Picker_InferElementFromColor(GetRegisteredSkillColor(skillIdx));
    out->isSupport = (vh->role == VH_ROLE_SUPPORT);
    out->roleLabel = out->isSupport ? "Trợ" : "Đả";
    out->isVoHoc = true;
    out->mana = vh->mana;
    out->cooldown = vh->cooldown;
    return;
  }

  // Standalone / legacy skills not in VoHoc codex
  typedef struct {
    const char *regName;
    const char *viName;
    int element;
  } BasicSkillMap;

  static const BasicSkillMap kBasicMap[] = {
    { "TIDAL_STREAM",        "Triều Lưu Xung Kích",   0 },
    { "ICE_CRYSTAL_LANCE",   "Băng Tinh Thương",      0 },
    { "WATER_SHIELD",        "Thủy Kính Hộ Thuẫn",    0 },
    { "WATER_PROJECTILE",    "Thủy Tiễn",             0 },
    { "VINE_SNARE",          "Đằng Mạn Triền Nhiễu",  1 },
    { "WOOD_ROOTS",          "Cổ Mộc Trói Buộc",      1 },
    { "INFERNO_SURGE",       "Liệt Diễm Cuồng Triều", 2 },
    { "FIRE_BALL",           "Hỏa Cầu Thuật",         2 },
    { "EARTH_DISC_VOLLEY",   "Thạch Luân Liên Kích",  3 },
    { "EARTH_PILLAR_PRISON", "Thạch Trụ Lao Ngục",    3 },
    { "SAND_STORM",          "Cuồng Sa Bão Táp",      3 },
    { "METAL_BLADE_STORM",   "Kiếm Nhận Cuồng Phong", 4 },
    { "METAL_PROJECTILE",    "Kim Châm Phi Đao",      4 },
    { "GALAXY_SPIRAL",       "Ngân Hà Toàn Qua",      5 },
    { "LIGHTNING",           "Thiên Lôi Dẫn",         5 },
    { "WIND_STORM",          "Cửu Tiêu Cuồng Phong",  5 },
  };

  out->setId = VH_SET_NONE;
  out->setName = "Chiêu Thức Cơ Bản";
  out->roleLabel = "Cơ bản";
  out->isSupport = false;
  out->isVoHoc = false;
  out->mana = 0.0f;
  out->cooldown = 0.0f;

  for (int i = 0; i < (int)(sizeof(kBasicMap) / sizeof(kBasicMap[0])); i++) {
    if (strcmp(regName, kBasicMap[i].regName) == 0) {
      snprintf(out->displayName, sizeof(out->displayName), "%s", kBasicMap[i].viName);
      out->element = kBasicMap[i].element;
      return;
    }
  }

  // Fallback: prettify SNAKE_CASE into Title Case and infer element from color
  out->element = Picker_InferElementFromColor(GetRegisteredSkillColor(skillIdx));
  bool capNext = true;
  size_t wi = 0;
  for (size_t ri = 0; regName[ri] != '\0' && wi + 1 < sizeof(out->displayName); ri++) {
    char c = regName[ri];
    if (c == '_') {
      out->displayName[wi++] = ' ';
      capNext = true;
    } else if (capNext) {
      out->displayName[wi++] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
      capNext = false;
    } else {
      out->displayName[wi++] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    }
  }
  out->displayName[wi] = '\0';
}

static float Picker_MaxScroll(void) {
  float m = s_pickerContentH - s_pickerViewport.height;
  return m > 0.0f ? m : 0.0f;
}

static void SkillPicker_BuildLayout(float topY, float rightColX) {
  float sh = (float)GetScreenHeight();
  float panelX = 12.0f;
  float panelY = topY + 76.0f;
  float maxAvailW = rightColX - panelX - 18.0f;
  float panelW = fminf(576.0f, maxAvailW);
  if (panelW < 360.0f) panelW = fmaxf(320.0f, maxAvailW);
  float panelH = fmaxf(260.0f, sh - panelY - 14.0f);

  s_pickerCard = (Rectangle){ panelX, panelY, panelW, panelH };

  // Element filter tabs row (below 34px title header)
  float tabPadX = 10.0f;
  float tabGap = 5.0f;
  float tabY = panelY + 36.0f;
  float tabH = 28.0f;
  float availTabW = panelW - tabPadX * 2.0f - tabGap * (PICKER_TAB_COUNT - 1);
  // Slightly wider tabs for "Tất cả" (0) and "Thái Cực" (6)
  static const float kTabWeights[PICKER_TAB_COUNT] = { 1.15f, 0.92f, 0.88f, 0.90f, 0.88f, 0.86f, 1.32f };
  float totalWeight = 0.0f;
  for (int t = 0; t < PICKER_TAB_COUNT; t++) totalWeight += kTabWeights[t];
  float tx = panelX + tabPadX;
  for (int t = 0; t < PICKER_TAB_COUNT; t++) {
    float tw = availTabW * (kTabWeights[t] / totalWeight);
    s_elemTabRects[t] = (Rectangle){ tx, tabY, tw, tabH };
    tx += tw + tabGap;
  }

  float footerH = Picker_ComputeVfxFooterHeight(s_activeSkillIdxForLayout, panelW);
  s_pickerFooter = (Rectangle){ panelX, panelY + panelH - footerH, panelW, footerH };

  float vpY = tabY + tabH + 8.0f;
  float vpH = fmaxf(80.0f, s_pickerFooter.y - vpY - 4.0f);
  s_pickerViewport = (Rectangle){ panelX + 10.0f, vpY, panelW - 24.0f, vpH };
  s_pickerScrollTrack = (Rectangle){ s_pickerViewport.x + s_pickerViewport.width + 5.0f,
                                     vpY + 2.0f, 5.0f, fmaxf(20.0f, vpH - 4.0f) };

  // Resolve metadata for all registered skills & count per element
  int skillCount = GetRegisteredSkillCount();
  if (skillCount > PICKER_MAX_ITEMS) skillCount = PICKER_MAX_ITEMS;

  SkillDisplayMeta metas[PICKER_MAX_ITEMS];
  for (int t = 0; t < PICKER_TAB_COUNT; t++) s_elemTabCounts[t] = 0;
  for (int i = 0; i < skillCount; i++) {
    int idx = skillOrder[i];
    if (idx < 0 || idx >= skillCount) idx = i;
    Picker_ResolveSkillMeta(idx, &metas[i]);
    s_elemTabCounts[0]++;
    if (metas[i].element >= 0 && metas[i].element < PICKER_ELEM_COUNT) {
      s_elemTabCounts[metas[i].element + 1]++;
    }
  }

  // Group hierarchically: Element (0..5) -> Martial Arts Set (named sets first, then VH_SET_NONE)
  s_pickerGroupCount = 0;
  s_pickerItemCount = 0;

  int cols = (s_pickerViewport.width >= 420.0f) ? 2 : 1;
  float colGap = 8.0f;
  float rowGap = 6.0f;
  float cardW = (s_pickerViewport.width - colGap * (cols - 1)) / (float)cols;
  float cardH = 38.0f;
  float headerH = 26.0f;
  float curY = 2.0f;

  for (int elem = 0; elem < PICKER_ELEM_COUNT; elem++) {
    if (s_selectedElementFilter >= 0 && s_selectedElementFilter != elem) continue;

    for (int pass = 1; pass <= VH_SET_COUNT; pass++) {
      VoHocSetId setId = pass < VH_SET_COUNT ? (VoHocSetId)pass : VH_SET_NONE;
      int matchedSlots[PICKER_MAX_ITEMS];
      int matchedCount = 0;
      const char *resolvedSetName = NULL;

      for (int i = 0; i < skillCount; i++) {
        if (metas[i].element == elem && metas[i].setId == setId) {
          matchedSlots[matchedCount++] = i;
          if (!resolvedSetName) resolvedSetName = metas[i].setName;
        }
      }
      if (matchedCount == 0) continue;

      if (s_pickerGroupCount < PICKER_MAX_GROUPS) {
        SkillPickerGroup *g = &s_pickerGroups[s_pickerGroupCount++];
        g->element = elem;
        g->setId = setId;
        g->setName = resolvedSetName ? resolvedSetName : "Chiêu Thức Cơ Bản";
        g->skillCount = matchedCount;
        g->headerRect = (Rectangle){ s_pickerViewport.x, curY, s_pickerViewport.width, headerH };
      }
      curY += headerH + 6.0f;

      for (int m = 0; m < matchedCount; m++) {
        if (s_pickerItemCount >= PICKER_MAX_ITEMS) break;
        int slot = matchedSlots[m];
        int col = m % cols;
        int row = m / cols;
        SkillPickerItem *it = &s_pickerItems[s_pickerItemCount++];
        it->skillIdx = skillOrder[slot];
        if (it->skillIdx < 0 || it->skillIdx >= skillCount) it->skillIdx = slot;
        it->meta = metas[slot];
        it->cardRect = (Rectangle){
          s_pickerViewport.x + col * (cardW + colGap),
          curY + row * (cardH + rowGap),
          cardW,
          cardH
        };
      }

      int rows = (matchedCount + cols - 1) / cols;
      curY += rows * (cardH + rowGap) + 8.0f;
    }
  }

  s_pickerContentH = curY + 4.0f;
  float maxS = Picker_MaxScroll();
  if (s_pickerScrollY > maxS) s_pickerScrollY = maxS;
  if (s_pickerScrollY < 0.0f) s_pickerScrollY = 0.0f;
}

// --- Sandbox live-tuning panel (RegisterSkillTunables consumers only) ---
// Refreshed whenever the selected skill changes; drag a slider to write
// through SkillTunableEntry.value (constant-kind) or SkillCurve.stops[k].value
// (curve-kind, one slider per fixed keyframe t = 0/25/50/75/100%) directly
// into the skill's own static storage, click Save to persist to that skill's
// .tuning file (core/tuning.h) via SkillTunables_Flatten. Entries are grouped
// by SkillTunableEntry.phase (a section header per distinct tag, in
// registration order) — entries with phase == NULL render ungrouped, at the
// top, with no header (today's behavior for any skill that doesn't opt in).
static SkillTunableEntry currentTunables[MAX_SKILL_TUNABLES];
static int currentTunableCount = 0;
static int lastTunableSkillIndex = -2; // -2: "never synced" (distinct from -1 = no skill)
static Rectangle rectTunableSave;

// One draggable slot per slider: constant-kind entries get 1 slot
// (keyIndex == -1, bound to *value); curve-kind entries get SKILL_CURVE_KEYS
// slots (keyIndex 0..4, bound to curve->stops[keyIndex].value).
typedef struct {
  int entryIndex;
  int keyIndex; // -1 = constant-kind; else index into curve->stops
  Rectangle rect;
} TunableSliderSlot;
static TunableSliderSlot tunableSlots[MAX_SKILL_TUNABLES * SKILL_CURVE_KEYS];
static int tunableSlotCount = 0;
static int draggedTunableSlot = -1;

// Row-top Y per entry (content-space, i.e. BEFORE the scroll offset — see
// tunableScrollY), content-space here meaning relative to the CURRENT tab
// only (see tab system below) — switching tabs rebuilds this from scratch.
static float entryRowY[MAX_SKILL_TUNABLES];

// One tab per distinct SkillTunableEntry.phase seen (in registration order);
// entries with phase == NULL (legacy/ungrouped) share one "GENERAL" tab.
// Replaces the old single-scroll-list-with-inline-headers layout — with
// skills now carrying 100-185 tunables across 4+ phases, scrolling past
// three other phases to reach the fourth was the opposite of "gọn gàng".
#define TUNABLE_MAX_TABS 16
static const char *tunableTabNames[TUNABLE_MAX_TABS]; // NULL entries render as "GENERAL"
static int tunableTabCount = 0;
static int activeTunableTab = 0;
static Rectangle tunableTabRects[TUNABLE_MAX_TABS];

// Tuning panel geometry — single column, vertically scrollable within the
// active tab. A column-wrapping layout was tried first but still ran off
// both the bottom AND right edge on a real (smaller-than-assumed) window —
// a scrollbar is the only approach that's correct regardless of window size
// or how many tunables a phase ends up with.
// Top Y values tightened (was 340/380) to match the compacted control block
// above (Quantity..GPU status now ends around y=240 instead of y=340).
#define TUNABLE_PANEL_X (UIPanel_RightColX() + 14.0f)
#define TUNABLE_TAB_ROW_TOP (UIPanel_TopY() + 266.0f)
#define TUNABLE_TAB_ROW_H 28.0f
#define TUNABLE_PANEL_TOP (UIPanel_TopY() + 302.0f)
#define TUNABLE_LABEL_ROW_H 20.0f
#define TUNABLE_SLIDER_ROW_H 26.0f
#define TUNABLE_ROW_GAP 12.0f
#define TUNABLE_BOTTOM_MARGIN 16.0f

static float UIPanel_TopY(void) {
#if defined(PLATFORM_ANDROID)
  return 92.0f;
#else
  return 16.0f;
#endif
}

static float UIPanel_RightColX(void) {
  float w = (float)GetScreenWidth();
  float x = w - 506.0f;
  return (x > 690.0f) ? x : 690.0f;
}

static float tunableScrollY = 0.0f;   // 0 = scrolled to top
static float tunableContentH = 0.0f;  // total content height (content-space)

static float TunableViewportH(void) {
  float h = (float)GetScreenHeight() - TUNABLE_PANEL_TOP - TUNABLE_BOTTOM_MARGIN;
  return (h > 0.0f) ? h : 0.0f;
}
// Slider width now fills most of the available window width (was a fixed
// 380px) — "expand to the max of the box" for real drag room, instead of a
// cramped fixed-width column. Leaves room for the scrollbar (~20px) and a
// right margin; floors at 200px so a very narrow window doesn't invert.
static float TunableSliderWidth(void) {
  float w = (float)GetScreenWidth() - TUNABLE_PANEL_X - 60.0f;
  return (w > 200.0f) ? w : 200.0f;
}
static float TunableMaxScroll(void) {
  float over = tunableContentH - TunableViewportH();
  return (over > 0.0f) ? over : 0.0f;
}
// The mouse-collidable/drawable rect for slot/header index N is its stored
// content-space rect shifted up by the current scroll offset.
static Rectangle TunableScrolled(Rectangle r) {
  r.y -= tunableScrollY;
  return r;
}

// Pilot skills only (see plan: fire_ball, thunder_orb_skill) — extend this
// list as more skills adopt RegisterSkillTunables.
static const char *TunableConfigPathForSkill(int skillIndex) {
  const char *name = GetRegisteredSkillName(skillIndex);
  if (name == NULL) return NULL;
  if (strcmp(name, "FIRE") == 0) return "skills/fire/fire_ball/fire_ball.tuning";
  if (strcmp(name, "THUNDER_ORB") == 0) return "skills/metal/thunder_orb_skill/thunder_orb_skill.tuning";
  if (strcmp(name, "METAL_WIRE_ORB") == 0) return "skills/metal/metal_wire_orb_skill/metal_wire_orb_skill.tuning";
  return NULL;
}

static bool TunableSamePhase(const char *a, const char *b) {
  if (a == NULL || b == NULL) return a == b;
  return strcmp(a, b) == 0;
}

// Lays out only the entries belonging to tunableTabNames[activeTunableTab]
// (NULL = the "GENERAL" bucket for legacy ungrouped entries). Called on
// skill change AND every tab click — cheap (at most MAX_SKILL_TUNABLES
// entries to scan).
static void RefreshTunableTabContent(void) {
  draggedTunableSlot = -1;
  tunableSlotCount = 0;
  tunableScrollY = 0.0f;

  const char *tab = (tunableTabCount > 0) ? tunableTabNames[activeTunableTab] : NULL;
  float y = TUNABLE_PANEL_TOP;

  for (int i = 0; i < currentTunableCount; i++) {
    const SkillTunableEntry *e = &currentTunables[i];
    if (!TunableSamePhase(e->phase, tab)) continue;

    entryRowY[i] = y;
    y += TUNABLE_LABEL_ROW_H;

    if (e->curve != NULL) {
      float gap = 6.0f;
      float slotW = (TunableSliderWidth() - gap * (SKILL_CURVE_KEYS - 1)) / SKILL_CURVE_KEYS;
      for (int k = 0; k < SKILL_CURVE_KEYS; k++) {
        tunableSlots[tunableSlotCount++] = (TunableSliderSlot){
            i, k, (Rectangle){TUNABLE_PANEL_X + k * (slotW + gap), y, slotW, TUNABLE_SLIDER_ROW_H}};
      }
    } else {
      tunableSlots[tunableSlotCount++] = (TunableSliderSlot){
          i, -1, (Rectangle){TUNABLE_PANEL_X, y, TunableSliderWidth(), TUNABLE_SLIDER_ROW_H}};
    }
    y += TUNABLE_SLIDER_ROW_H + TUNABLE_ROW_GAP;
  }

  tunableContentH = y - TUNABLE_PANEL_TOP;
}

static void RefreshTunableLayout(int skillIndex) {
  currentTunableCount = Skill_GetTunables(skillIndex, currentTunables, MAX_SKILL_TUNABLES);
  lastTunableSkillIndex = skillIndex;

  // Build the tab list: one per distinct phase, in first-seen order.
  tunableTabCount = 0;
  const char *lastPhase = (const char *)1; // sentinel, never equals a real phase or NULL on the first iteration
  for (int i = 0; i < currentTunableCount; i++) {
    const char *phase = currentTunables[i].phase;
    if (i == 0 || !TunableSamePhase(phase, lastPhase)) {
      bool alreadyListed = false;
      for (int t = 0; t < tunableTabCount; t++)
        if (TunableSamePhase(tunableTabNames[t], phase)) { alreadyListed = true; break; }
      if (!alreadyListed && tunableTabCount < TUNABLE_MAX_TABS)
        tunableTabNames[tunableTabCount++] = phase;
      lastPhase = phase;
    }
  }

  // Lay out the tab bar buttons themselves (position only depends on tab
  // count/labels, not on which tab is active).
  float tabX = TUNABLE_PANEL_X;
  for (int t = 0; t < tunableTabCount; t++) {
    const char *label = tunableTabNames[t] != NULL ? tunableTabNames[t] : "GENERAL";
    float w = UITextWidth(label, 14) + 24.0f;
    tunableTabRects[t] = (Rectangle){tabX, TUNABLE_TAB_ROW_TOP, w, TUNABLE_TAB_ROW_H};
    tabX += w + 8.0f;
  }

  activeTunableTab = 0;
  RefreshTunableTabContent();

  // Fixed position (on the title row, above the tab bar) — doesn't scroll
  // with content or shift with however many tabs this skill has.
  rectTunableSave = (Rectangle){TUNABLE_PANEL_X + 420.0f, TUNABLE_TAB_ROW_TOP - 44.0f, 130, 34};
}

static void UIPanel_UpdateLayout(void) {
  float w = (float)GetScreenWidth();
  float top = UIPanel_TopY();
  headerBar = (Rectangle){12.0f, top, w - 24.0f, 40.0f};

  float rightEdge = headerBar.x + headerBar.width - 6.0f;
  float btnY = top + 5.0f;
  float backW = 62.0f, helpW = 62.0f, wardW = 86.0f, skillW = 68.0f, dummyW = 68.0f;
  float gap = 6.0f;

  backBtn = (Rectangle){rightEdge - backW, btnY, backW, 30.0f};
  helpBtn = (Rectangle){backBtn.x - gap - helpW, btnY, helpW, 30.0f};
  wardrobeBtn = (Rectangle){helpBtn.x - gap - wardW, btnY, wardW, 30.0f};
  togglePanelBtn = (Rectangle){wardrobeBtn.x - gap - skillW, btnY, skillW, 30.0f};
  dummyToggleBtn = (Rectangle){togglePanelBtn.x - gap - dummyW, btnY, dummyW, 30.0f};

  float leftStart = headerBar.x + 12.0f + 135.0f + 125.0f;
  float sliderW = dummyToggleBtn.x - 10.0f - leftStart;
  if (sliderW < 130.0f) sliderW = 130.0f;
  if (sliderW > 220.0f) sliderW = 220.0f;
  sunTimeSlider = (Rectangle){dummyToggleBtn.x - 10.0f - sliderW, btnY, sliderW, 30.0f};

  float recW = 156.0f;
  recBtn = (Rectangle){w - 12.0f - recW, top + 46.0f, recW, 28.0f};

  // Dummy CC bar below header left
  dummyStunBtn   = (Rectangle){12.0f, top + 46.0f, 76.0f, 26.0f};
  dummyLaunchBtn = (Rectangle){94.0f, top + 46.0f, 82.0f, 26.0f};
  dummyPullBtn   = (Rectangle){182.0f, top + 46.0f, 74.0f, 26.0f};
  dummyResetBtn  = (Rectangle){262.0f, top + 46.0f, 78.0f, 26.0f};

  // Right-side skill params block (below Rec button so zero overlap)
  float rx = UIPanel_RightColX() + 74.0f;
  float ry = top + 84.0f;
  for (int i = 0; i < 5; i++) {
    rectQty[i] = (Rectangle){rx + i * 48.0f, ry, 42.0f, 26.0f};
  }
  for (int i = 0; i < 3; i++) {
    rectSize[i] = (Rectangle){rx + i * 82.0f, ry + 32.0f, 76.0f, 26.0f};
  }
  for (int i = 0; i < 2; i++) {
    rectAnchor[i] = (Rectangle){rx + i * 136.0f, ry + 64.0f, 130.0f, 26.0f};
  }
  for (int i = 0; i < 3; i++) {
    rectPath[i] = (Rectangle){rx + i * 92.0f, ry + 96.0f, 86.0f, 26.0f};
  }
  rectPortalToggle = (Rectangle){UIPanel_RightColX() + 14.0f, ry + 128.0f, 150.0f, 26.0f};

  SkillPicker_BuildLayout(top, UIPanel_RightColX());
}

static AutoTestResult AutoTest_SkillPickerLayout(int frame, char *reason, int reasonSize) {
  (void)frame;
  int previousFilter = s_selectedElementFilter;
  float previousScroll = s_pickerScrollY;
  bool ok = true;

  for (int filter = -1; filter < PICKER_ELEM_COUNT; filter++) {
    s_selectedElementFilter = filter;
    UIPanel_UpdateLayout();
    int expected = s_elemTabCounts[filter + 1];
    if (s_pickerItemCount != expected) {
      snprintf(reason, (size_t)reasonSize, "%s tab has %d cards, expected %d",
               filter < 0 ? "Tất cả" : Picker_ElementName(filter), s_pickerItemCount, expected);
      ok = false;
      break;
    }
    // A tab total alone cannot catch a missing registration.
    static const struct { int element; VoHocSetId school; } cases[] = {
      {0, VH_SET_TRIEU_VU_QUYEN}, {0, VH_SET_HAN_BANG_CHUONG_PHAP},
      {1, VH_SET_NGU_DOC_THAN_CHUONG}
    };
    for (size_t c = 0; ok && c < sizeof(cases) / sizeof(cases[0]); ++c) {
      if (filter != cases[c].element) continue;
      VoHocSetId school = cases[c].school;
      int strikes = 0, supports = 0;
      for (int i = 0; i < s_pickerItemCount; ++i) {
        const SkillPickerItem *card = &s_pickerItems[i];
        if (card->meta.setId != school) continue;
        if (card->meta.isSupport) ++supports;
        else ++strikes;
        float available = card->cardRect.width - 37.0f - UITextWidth(card->meta.roleLabel, 11.0f);
        if (UITextWidth(card->meta.displayName, 13.5f) > available) {
          snprintf(reason, (size_t)reasonSize, "Clipped card: %s", card->meta.displayName);
          ok = false;
          break;
        }
      }
      if (!ok) break;
      if (strikes != AGENT_STRIKE_SLOTS || supports != AGENT_BUFF_SLOTS) {
        snprintf(reason, (size_t)reasonSize, "%s cards: %d strikes and %d supports",
                 VoHoc_GetSetName(school), strikes, supports);
        ok = false;
        break;
      }
    }
  }

  s_selectedElementFilter = previousFilter;
  s_pickerScrollY = previousScroll;
  UIPanel_UpdateLayout();
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

void InitUIPanel(void) {
  s_uiFont = ResourceManager_LoadFont("assets/fonts/ui_font.ttf", 32);
  s_uiFontSm = ResourceManager_LoadFont("assets/fonts/ui_font.ttf", 20);
  for (int i = 0; i < PICKER_MAX_ITEMS; i++) {
    skillOrder[i] = i;
  }
  UIPanel_UpdateLayout();
  if (AutoTest_IsEnabled()) {
    AutoTest_Register("sandbox_skill_picker", AutoTest_SkillPickerLayout, 1);
  }
}

void UpdateUIPanel(Vector2 mousePos, UIPanelState *state) {
  s_activeSkillIdxForLayout = state->activeSkillIndex;
  UIPanel_UpdateLayout();
  VFXRecorder_TickToast(GetFrameTime());
  if (IsKeyPressed(KEY_O)) {
    VFXRecorder_Toggle(60);
  }
  state->clickedOnUI = false;
  state->requestedBackToMenu = false;
  s_hoverSkillIdx = -1;

  if (CheckCollisionPointRec(mousePos, headerBar)) {
    state->clickedOnUI = true;
  }

  // Robust touch tap for the top buttons: arm while the touch is DOWN over the button, fire on
  // RELEASE over it. IsMouseButtonPressed (down-edge) was unreliable on Android here - on the
  // down frame GetMousePosition can still be the stale/previous position (and the top-edge is a
  // system-gesture zone), so the edge and the over-button test miss even though the button then
  // highlights. Arming off the level state (IsMouseButtonDown) + firing on release is immune to
  // that: the release position is settled over the button.
  bool downNow = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
  static bool s_toggleArmed = false, s_backArmed = false;

  // Touch targets are padded well beyond the small visual rect. Measured via TOUCHDBG: taps aimed
  // at these top-row buttons register ~15-20px LOW on this device (a top-region vertical touch bias
  // that does NOT affect center-screen buttons - the main menu works untouched), so a visual-sized
  // 32px hit rect barely catches the finger. Keep the small visual (matches the other top buttons,
  // per request) but expand the HIT area down to cover where taps actually land (~y+50).
  // Vertical-only padding: taps are accurate in X (measured x≈120-132, well inside) but land
  // ~15-20px low in Y, so widening X would only risk overlapping the neighbouring buttons.
  Rectangle toggleHit = { togglePanelBtn.x, togglePanelBtn.y - 8,
                          togglePanelBtn.width, togglePanelBtn.height + 34 };
  Rectangle backHit   = { backBtn.x, backBtn.y - 8,
                          backBtn.width, backBtn.height + 34 };

  bool isOverToggleBtn = CheckCollisionPointRec(mousePos, toggleHit);
  if (isOverToggleBtn) {
    state->clickedOnUI = true;
    if (downNow) s_toggleArmed = true;
  }
  if (s_toggleArmed && !downNow) {
    s_toggleArmed = false;
    if (isOverToggleBtn) {
      state->isPanelOpen = !state->isPanelOpen;
      return;
    }
  }

  bool isOverBackBtn = CheckCollisionPointRec(mousePos, backHit);
  if (isOverBackBtn) {
    state->clickedOnUI = true;
    if (downNow) s_backArmed = true;
  }
  if (s_backArmed && !downNow) {
    s_backArmed = false;
    if (isOverBackBtn) {
      state->requestedBackToMenu = true;
      return;
    }
  }

  Rectangle wardrobeHit = { wardrobeBtn.x, wardrobeBtn.y - 8,
                            wardrobeBtn.width, wardrobeBtn.height + 34 };
  bool isOverWardrobeBtn = CheckCollisionPointRec(mousePos, wardrobeHit);
  if (isOverWardrobeBtn) {
    state->clickedOnUI = true;
    if (downNow) s_wardrobeArmed = true;
  }
  if (s_wardrobeArmed && !downNow) {
    s_wardrobeArmed = false;
    if (isOverWardrobeBtn) {
      PlayerWardrobe *pw = Sandbox_GetPlayerWardrobe();
      ModularInstance *inst = Sandbox_GetPlayerModularInstance();
      if (pw && inst) UI_Wardrobe_Toggle(pw, inst);
      return;
    }
  }

  static bool s_helpArmed = false, s_dummyToggleArmed = false;
  Rectangle helpHit = { helpBtn.x, helpBtn.y - 8, helpBtn.width, helpBtn.height + 34 };
  bool isOverHelp = CheckCollisionPointRec(mousePos, helpHit);
  if (isOverHelp) { state->clickedOnUI = true; if (downNow) s_helpArmed = true; }
  if (s_helpArmed && !downNow) {
    s_helpArmed = false;
    if (isOverHelp) { s_helpOpen = !s_helpOpen; return; }
  }

  Rectangle dummyTogHit = { dummyToggleBtn.x, dummyToggleBtn.y - 8, dummyToggleBtn.width, dummyToggleBtn.height + 34 };
  bool isOverDummyTog = CheckCollisionPointRec(mousePos, dummyTogHit);
  if (isOverDummyTog) { state->clickedOnUI = true; if (downNow) s_dummyToggleArmed = true; }
  if (s_dummyToggleArmed && !downNow) {
    s_dummyToggleArmed = false;
    if (isOverDummyTog) { s_dummyBarOpen = !s_dummyBarOpen; return; }
  }

  bool isOverRec = CheckCollisionPointRec(mousePos, recBtn);
  if (isOverRec) { state->clickedOnUI = true; if (downNow) s_recArmed = true; }
  if (s_recArmed && !downNow) {
    s_recArmed = false;
    if (isOverRec) { VFXRecorder_Toggle(60); return; }
  }

  // --- Training dummy CC test buttons (entities/entities.h §12) ---
  if (s_dummyBarOpen) {
  int dummyId = Sandbox_GetTrainingDummyAgentId();
  if (CheckCollisionPointRec(mousePos, dummyStunBtn)) {
    state->clickedOnUI = true;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
      Entity_ApplyStun(dummyId, 2.0f);
    }
  }
  if (CheckCollisionPointRec(mousePos, dummyLaunchBtn)) {
    state->clickedOnUI = true;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
      Entity_ApplyLaunch(dummyId, 5.5f, (Vector3){ 0.0f, 0.0f, -2.0f });
    }
  }
  if (CheckCollisionPointRec(mousePos, dummyPullBtn)) {
    state->clickedOnUI = true;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
      const Agent *playerAgent = Entity_GetAgent(Sandbox_GetPlayerAgentId());
      if (playerAgent != NULL) {
        Entity_ApplyPull(dummyId, playerAgent->position, 3.5f, 1.0f);
      }
    }
  }
  if (CheckCollisionPointRec(mousePos, dummyResetBtn)) {
    state->clickedOnUI = true;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
      Sandbox_ResetTrainingDummy();
    }
  }
  }

  // --- Time-of-day / Sun position slider interaction ---
  if (CheckCollisionPointRec(mousePos, sunTimeSlider)) {
    state->clickedOnUI = true;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
      isDraggingSunSlider = true;
    }
  }
  if (isDraggingSunSlider) {
    state->clickedOnUI = true;
    if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
      float t = (mousePos.x - sunTimeSlider.x) / sunTimeSlider.width;
      if (t < 0.0f) t = 0.0f;
      if (t > 1.0f) t = 1.0f;
      sunTimeNorm = t;

      // Update solar lighting trajectory dynamically:
      // t = 0.0: Sunrise (East) -> t = 0.5: Noon (High South) -> t = 1.0: Sunset (West)
      float solarAngle = sunTimeNorm * PI; // 0 to 180 degrees arc
      float sunElevation = sinf(solarAngle);
      float sunAzimuth = cosf(solarAngle);
      // Normalized sun direction vector (points from sun into scene):
      Vector3 sunDir = Vector3Normalize((Vector3){ -sunAzimuth * 0.8f, -fmaxf(0.18f, sunElevation), 0.55f });
      Environment_SetSunDirection(sunDir);

      // Dynamically calculate sunlight and ambient color based on elevation
      float warmSunset = powf(1.0f - sunElevation, 2.0f);
      unsigned char sunR = 255;
      unsigned char sunG = (unsigned char)(240.0f - 85.0f * warmSunset);
      unsigned char sunB = (unsigned char)(210.0f - 130.0f * warmSunset);
      Environment_SetSunColor((Color){sunR, sunG, sunB, 255});
      Environment_SetSunIntensity(1.4f + 1.6f * sunElevation);

      unsigned char ambR = (unsigned char)(60.0f + 25.0f * sunElevation);
      unsigned char ambG = (unsigned char)(75.0f + 25.0f * sunElevation);
      unsigned char ambB = (unsigned char)(95.0f + 30.0f * sunElevation);
      Environment_SetAmbientColor((Color){ambR, ambG, ambB, 255});
    } else {
      isDraggingSunSlider = false;
    }
  }

  // Nếu bảng điều khiển đang đóng, dừng xử lý các nút bấm khác để click xuyên qua đất
  if (!state->isPanelOpen) {
    return;
  }

  // Tự động sử dụng số lượng kỹ năng đã đăng ký thực tế (tối đa PICKER_MAX_ITEMS)
  int availableCount = GetRegisteredSkillCount();
  if (availableCount > PICKER_MAX_ITEMS) availableCount = PICKER_MAX_ITEMS;

  bool activeValid = false;
  for (int i = 0; i < availableCount; i++) {
    if (state->activeSkillIndex == skillOrder[i]) {
      activeValid = true;
      break;
    }
  }
  if (!activeValid && availableCount > 0) {
    state->activeSkillIndex = skillOrder[0];
  }

  // --- Hierarchical Skill Picker interaction ---
  bool overPickerCard = CheckCollisionPointRec(mousePos, s_pickerCard);
  if (overPickerCard || s_isDraggingPickerScroll) {
    state->clickedOnUI = true;
  }

  // Mouse wheel scroll inside picker viewport
  if (CheckCollisionPointRec(mousePos, s_pickerViewport) ||
      CheckCollisionPointRec(mousePos, s_pickerScrollTrack)) {
    float wheel = GetMouseWheelMove();
    if (wheel != 0.0f) {
      s_pickerScrollY -= wheel * 42.0f;
      float maxS = Picker_MaxScroll();
      if (s_pickerScrollY < 0.0f) s_pickerScrollY = 0.0f;
      if (s_pickerScrollY > maxS) s_pickerScrollY = maxS;
    }
  }

  // Scrollbar drag
  float pickerMaxScroll = Picker_MaxScroll();
  if (pickerMaxScroll > 0.0f) {
    float thumbH = fmaxf(28.0f, s_pickerScrollTrack.height * (s_pickerViewport.height / s_pickerContentH));
    float thumbY = s_pickerScrollTrack.y +
                   (s_pickerScrollTrack.height - thumbH) * (s_pickerScrollY / pickerMaxScroll);
    Rectangle thumbHit = { s_pickerScrollTrack.x - 5.0f, thumbY, s_pickerScrollTrack.width + 10.0f, thumbH };
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mousePos, thumbHit)) {
      s_isDraggingPickerScroll = true;
      s_pickerScrollDragOffset = mousePos.y - thumbY;
    }
    if (s_isDraggingPickerScroll) {
      if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        float denom = fmaxf(1.0f, s_pickerScrollTrack.height - thumbH);
        float t = (mousePos.y - s_pickerScrollDragOffset - s_pickerScrollTrack.y) / denom;
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        s_pickerScrollY = t * pickerMaxScroll;
      } else {
        s_isDraggingPickerScroll = false;
      }
    }
  } else {
    s_isDraggingPickerScroll = false;
  }

  // Element filter tabs click
  if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
    for (int t = 0; t < PICKER_TAB_COUNT; t++) {
      if (CheckCollisionPointRec(mousePos, s_elemTabRects[t])) {
        int newFilter = (t == 0) ? -1 : (t - 1);
        if (newFilter != s_selectedElementFilter) {
          s_selectedElementFilter = newFilter;
          s_pickerScrollY = 0.0f;
          SkillPicker_BuildLayout(UIPanel_TopY(), UIPanel_RightColX());
        }
        state->clickedOnUI = true;
        break;
      }
    }
  }

  // Skill cards hover & click (clipped to viewport)
  if (CheckCollisionPointRec(mousePos, s_pickerViewport) && !s_isDraggingPickerScroll) {
    for (int i = 0; i < s_pickerItemCount; i++) {
      Rectangle r = s_pickerItems[i].cardRect;
      r.y = s_pickerViewport.y + r.y - s_pickerScrollY;
      if (r.y + r.height < s_pickerViewport.y || r.y > s_pickerViewport.y + s_pickerViewport.height) {
        continue;
      }
      if (CheckCollisionPointRec(mousePos, r)) {
        s_hoverSkillIdx = s_pickerItems[i].skillIdx;
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
          state->activeSkillIndex = s_pickerItems[i].skillIdx;
          state->clickedOnUI = true;
        }
        break;
      }
    }
  }

  // Right-side parameter controls hover/click
  bool isMouseOverRightUI = false;
  for (int i = 0; i < 5; i++)
    if (CheckCollisionPointRec(mousePos, rectQty[i])) isMouseOverRightUI = true;
  for (int i = 0; i < 3; i++)
    if (CheckCollisionPointRec(mousePos, rectSize[i])) isMouseOverRightUI = true;
  for (int i = 0; i < 2; i++)
    if (CheckCollisionPointRec(mousePos, rectAnchor[i])) isMouseOverRightUI = true;
  for (int i = 0; i < 3; i++)
    if (CheckCollisionPointRec(mousePos, rectPath[i])) isMouseOverRightUI = true;
  if (CheckCollisionPointRec(mousePos, rectPortalToggle)) isMouseOverRightUI = true;
  if (isMouseOverRightUI) {
    state->clickedOnUI = true;
  }

  if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
    for (int i = 0; i < 5; i++) {
      if (CheckCollisionPointRec(mousePos, rectQty[i])) {
        state->currentParams.quantity = i + 1;
      }
    }
    for (int i = 0; i < 3; i++) {
      if (CheckCollisionPointRec(mousePos, rectSize[i])) {
        state->currentParams.sizeScale = sizes[i];
      }
    }
    for (int i = 0; i < 2; i++) {
      if (CheckCollisionPointRec(mousePos, rectAnchor[i])) {
        state->currentParams.anchorType = (CastAnchorType)i;
      }
    }
    for (int i = 0; i < 3; i++) {
      if (CheckCollisionPointRec(mousePos, rectPath[i])) {
        state->currentParams.pathType = (CastPathType)i;
      }
    }
    if (CheckCollisionPointRec(mousePos, rectPortalToggle)) {
      state->currentParams.showPortal = !state->currentParams.showPortal;
    }
  }

  // --- Sandbox live-tuning panel ---
  if (state->activeSkillIndex != lastTunableSkillIndex) {
    RefreshTunableLayout(state->activeSkillIndex);
  }

  for (int t = 0; t < tunableTabCount; t++) {
    if (CheckCollisionPointRec(mousePos, tunableTabRects[t])) {
      state->clickedOnUI = true;
      if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && t != activeTunableTab) {
        activeTunableTab = t;
        RefreshTunableTabContent();
      }
    }
  }

  Rectangle tunableViewport = {TUNABLE_PANEL_X - 10.0f, TUNABLE_PANEL_TOP - 10.0f,
                                TunableSliderWidth() + 40.0f, TunableViewportH() + 20.0f};
  bool overTunablePanel = currentTunableCount > 0 && CheckCollisionPointRec(mousePos, tunableViewport);
  if (overTunablePanel) {
    float wheel = GetMouseWheelMove();
    if (wheel != 0.0f) {
      state->clickedOnUI = true;
      tunableScrollY -= wheel * 40.0f;
      float maxScroll = TunableMaxScroll();
      if (tunableScrollY < 0.0f) tunableScrollY = 0.0f;
      if (tunableScrollY > maxScroll) tunableScrollY = maxScroll;
    }
  }

  for (int i = 0; i < tunableSlotCount; i++) {
    if (CheckCollisionPointRec(mousePos, TunableScrolled(tunableSlots[i].rect))) {
      state->clickedOnUI = true;
      if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) draggedTunableSlot = i;
    }
  }
  if (currentTunableCount > 0 && CheckCollisionPointRec(mousePos, rectTunableSave)) {
    state->clickedOnUI = true;
  }

  if (draggedTunableSlot != -1) {
    state->clickedOnUI = true;
    if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
      TunableSliderSlot *slot = &tunableSlots[draggedTunableSlot];
      SkillTunableEntry *e = &currentTunables[slot->entryIndex];
      Rectangle r = slot->rect; // scroll only shifts y, unused below — x/width are scroll-invariant
      float t = (mousePos.x - r.x) / r.width;
      if (t < 0.0f) t = 0.0f;
      if (t > 1.0f) t = 1.0f;
      float val = e->min + t * (e->max - e->min);
      if (slot->keyIndex < 0) *e->value = val;
      else e->curve->stops[slot->keyIndex].value = val;
    } else {
      draggedTunableSlot = -1;
    }
  }

  if (currentTunableCount > 0 && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&
      CheckCollisionPointRec(mousePos, rectTunableSave)) {
    const char *path = TunableConfigPathForSkill(state->activeSkillIndex);
    if (path != NULL) {
      static char flatKeys[SKILL_TUNABLES_MAX_FLAT_KEYS][TUNING_MAX_KEY_LEN];
      static float flatValues[SKILL_TUNABLES_MAX_FLAT_KEYS];
      static const char *flatKeyPtrs[SKILL_TUNABLES_MAX_FLAT_KEYS];
      int n = SkillTunables_Flatten(currentTunables, currentTunableCount, flatKeys,
                                     flatValues, SKILL_TUNABLES_MAX_FLAT_KEYS);
      for (int i = 0; i < n; i++) flatKeyPtrs[i] = flatKeys[i];
      Tuning_SaveFloats(path, flatKeyPtrs, flatValues, n);
    }
  }
}

void DrawUIPanel(const UIPanelState *state) {
  s_activeSkillIdxForLayout = state->activeSkillIndex;
  UIPanel_UpdateLayout();
  rlDrawRenderBatchActive();
  EndShaderMode();
  BeginBlendMode(BLEND_ALPHA);

  rlMatrixMode(RL_PROJECTION);
  rlLoadIdentity();
  rlOrtho(0.0, (double)GetScreenWidth(), (double)GetScreenHeight(), 0.0, -1.0,
          1.0);

  rlMatrixMode(RL_MODELVIEW);
  rlLoadIdentity();
  rlSetTexture(0);

  Vector2 mousePos = GetMousePosition();

  // Unified sleek dark-slate top header (matching VFX Test Screen)
  DrawRectangleRounded(headerBar, 0.12f, 4, (Color){15, 20, 27, 230});
  {
    SkillDisplayMeta activeMeta;
    Picker_ResolveSkillMeta(state->activeSkillIndex, &activeMeta);
    Color elemCol = Picker_ElementColor(activeMeta.element);
    DrawCircle((int)(headerBar.x + 14.0f), (int)(headerBar.y + headerBar.height * 0.5f), 4.0f, elemCol);
    const char *activeLabel = activeMeta.displayName[0] ? activeMeta.displayName : "SKILL SANDBOX";
    float maxTitleW = fmaxf(120.0f, sunTimeSlider.x - (headerBar.x + 26.0f) - 125.0f);
    UITextClipped(activeLabel, headerBar.x + 24.0f, headerBar.y + 12.0f, 14.0f, maxTitleW, (Color){244, 238, 226, 255});
    float nameW = fminf(UITextWidth(activeLabel, 14.0f), maxTitleW);
    UIText(TextFormat("%.0f FPS  %.1f ms", s_uiTelemetryFps, s_uiTelemetryFrameMs),
           headerBar.x + 36.0f + nameW, headerBar.y + 13.0f, 12.0f, (Color){155, 168, 184, 230});
  }

  // Header buttons
  UIDrawSleekButton(dummyToggleBtn, "Dummy", s_dummyBarOpen, CheckCollisionPointRec(mousePos, dummyToggleBtn));
  UIDrawSleekButton(togglePanelBtn, "Skills", state->isPanelOpen, CheckCollisionPointRec(mousePos, togglePanelBtn));
  UIDrawSleekButton(wardrobeBtn, "Tu Do (B)", UI_Wardrobe_IsOpen(), CheckCollisionPointRec(mousePos, wardrobeBtn));
  UIDrawSleekButton(helpBtn, "Help", s_helpOpen, CheckCollisionPointRec(mousePos, helpBtn));
  UIDrawSleekButton(backBtn, "Back", false, CheckCollisionPointRec(mousePos, backBtn));

  // Optional Dummy CC strip below header left
  if (s_dummyBarOpen) {
    struct { Rectangle rect; const char *label; } dummyBtns[4] = {
      { dummyStunBtn,   "Stun" },
      { dummyLaunchBtn, "Launch" },
      { dummyPullBtn,   "Pull" },
      { dummyResetBtn,  "Reset" },
    };
    for (int i = 0; i < 4; i++) {
      UIDrawSleekButton(dummyBtns[i].rect, dummyBtns[i].label, false, CheckCollisionPointRec(mousePos, dummyBtns[i].rect));
    }
  }

  // Video recorder button below header right (matching VFX Test Screen)
  {
    bool rec = VFXRecorder_IsRecording();
    if (rec) {
      float pulse = 0.5f + 0.5f * sinf((float)GetTime() * 6.0f);
      Color recBg = (Color){(unsigned char)(155 + 50 * pulse), 28, 28, 245};
      DrawRectangleRounded(recBtn, 0.16f, 4, recBg);
      DrawRectangleRoundedLines(recBtn, 0.16f, 4, (Color){255, 110, 110, 255});
      const char *lbl = TextFormat("Stop %.1fs (%df)", VFXRecorder_GetElapsedSeconds(), VFXRecorder_GetFrameCount());
      float lw = UITextWidth(lbl, 12.0f);
      UIText(lbl, recBtn.x + (recBtn.width - lw) * 0.5f, recBtn.y + 8.0f, 12.0f, RAYWHITE);
    } else {
      UIDrawSleekButton(recBtn, "  Rec Video (O)", false, CheckCollisionPointRec(mousePos, recBtn));
      DrawCircle((int)(recBtn.x + 14.0f), (int)(recBtn.y + recBtn.height * 0.5f), 4.5f, (Color){230, 65, 65, 255});
    }
    float toastT = VFXRecorder_GetLastSavedTimer();
    if (!rec && toastT > 0.0f && VFXRecorder_GetLastSavedPath()[0]) {
      float alpha = fminf(1.0f, toastT);
      Rectangle toast = {recBtn.x - 180.0f, recBtn.y + recBtn.height + 4.0f, recBtn.width + 180.0f, 22.0f};
      DrawRectangleRounded(toast, 0.2f, 4, (Color){18, 44, 30, (unsigned char)(225 * alpha)});
      DrawRectangleRoundedLines(toast, 0.2f, 4, (Color){70, 200, 120, (unsigned char)(240 * alpha)});
      const char *savedTxt = TextFormat("Saved: %s", VFXRecorder_GetLastSavedPath());
      UIText(savedTxt, toast.x + 8.0f, toast.y + 5.0f, 11.0f, (Color){180, 255, 205, (unsigned char)(255 * alpha)});
    }
  }

  // Sun Time-of-Day slider inside header
  {
    bool isOver = CheckCollisionPointRec(mousePos, sunTimeSlider);
    DrawRectangleRounded(sunTimeSlider, 0.16f, 4, (Color){20, 26, 35, 235});
    DrawRectangleRoundedLines(sunTimeSlider, 0.16f, 4, isOver || isDraggingSunSlider ? SKYBLUE : (Color){55, 68, 85, 255});

    float trackX = sunTimeSlider.x + 68.0f;
    float trackW = fmaxf(36.0f, sunTimeSlider.width - 78.0f);
    float trackY = sunTimeSlider.y + sunTimeSlider.height * 0.5f;
    DrawRectangleRounded((Rectangle){trackX, trackY - 3.0f, trackW, 6.0f}, 0.5f, 2, (Color){38, 48, 62, 240});
    DrawRectangleRounded((Rectangle){trackX, trackY - 3.0f, fmaxf(4.0f, sunTimeNorm * trackW), 6.0f}, 0.5f, 2, (Color){245, 175, 75, 255});

    float knobX = trackX + sunTimeNorm * trackW;
    DrawCircle((int)knobX, (int)trackY, 6.0f, (Color){255, 235, 170, 255});
    DrawCircleLines((int)knobX, (int)trackY, 6.0f, (Color){30, 40, 55, 255});

    const char *timeLabel = "Dawn";
    if (sunTimeNorm > 0.18f && sunTimeNorm < 0.38f) timeLabel = "Morn";
    else if (sunTimeNorm >= 0.38f && sunTimeNorm < 0.62f) timeLabel = "Noon";
    else if (sunTimeNorm >= 0.62f && sunTimeNorm < 0.82f) timeLabel = "Pm";
    else if (sunTimeNorm >= 0.82f) timeLabel = "Dusk";
    UIText(TextFormat("Sun %s", timeLabel), sunTimeSlider.x + 6.0f, sunTimeSlider.y + 9.0f, 11.0f, (Color){255, 218, 130, 255});
  }

  // Nếu bảng điều khiển đang đóng, không vẽ gì thêm
  if (!state->isPanelOpen) {
    EndBlendMode();
    return;
  }

  // ===========================================================================
  // Hierarchical Vietnamese Skill Picker Card (Hệ -> Bộ Võ Học -> Chiêu Thức)
  // ===========================================================================
  {
    const Color kGold = (Color){ 226, 192, 118, 255 };
    const Color kTextPrimary = (Color){ 242, 238, 228, 255 };
    const Color kTextMuted = (Color){ 152, 165, 182, 235 };

    // Main dark ink card matching right-side panel
    DrawRectangleRounded(s_pickerCard, 0.025f, 6, (Color){ 13, 18, 25, 236 });
    DrawRectangleRoundedLines(s_pickerCard, 0.025f, 6, (Color){ 64, 78, 96, 220 });
    // Subtle top gold accent hairline
    DrawRectangle((int)(s_pickerCard.x + 14.0f), (int)(s_pickerCard.y + 1.0f),
                  (int)(s_pickerCard.width - 28.0f), 2, ColorAlpha(kGold, 0.65f));

    // Title bar inside card
    UIText("BẢNG CHIÊU THỨC", s_pickerCard.x + 14.0f, s_pickerCard.y + 10.0f, 15.0f, kGold);
    const char *countStr = (s_selectedElementFilter < 0)
                               ? TextFormat("%d chiêu • 6 hệ", s_pickerItemCount)
                               : TextFormat("Hệ %s • %d chiêu",
                                            Picker_ElementName(s_selectedElementFilter),
                                            s_pickerItemCount);
    float countW = UITextWidth(countStr, 12.0f);
    UIText(countStr, s_pickerCard.x + s_pickerCard.width - countW - 14.0f,
           s_pickerCard.y + 12.0f, 12.0f, kTextMuted);

    // Level 1: Element filter tabs (Tất cả | Thủy | Mộc | Hỏa | Thổ | Kim | Thái Cực)
    for (int t = 0; t < PICKER_TAB_COUNT; t++) {
      Rectangle r = s_elemTabRects[t];
      int elemId = (t == 0) ? -1 : (t - 1);
      bool isActive = (s_selectedElementFilter == elemId);
      bool isHover = CheckCollisionPointRec(mousePos, r);
      Color accent = (elemId < 0) ? kGold : Picker_ElementColor(elemId);
      const char *label = (elemId < 0) ? "Tất cả" : Picker_ElementName(elemId);

      Color bg = isActive ? ColorAlpha(accent, 0.24f)
                          : (isHover ? (Color){ 30, 38, 50, 235 } : (Color){ 20, 26, 35, 220 });
      Color border = isActive ? accent
                              : (isHover ? ColorAlpha(accent, 0.65f) : (Color){ 52, 64, 80, 195 });
      DrawRectangleRounded(r, 0.22f, 4, bg);
      DrawRectangleRoundedLines(r, 0.22f, 4, border);

      if (isActive) {
        DrawRectangle((int)(r.x + 6.0f), (int)(r.y + r.height - 2.5f),
                      (int)fmaxf(4.0f, r.width - 12.0f), 2, accent);
      }

      float fs = 12.5f;
      float tw = UITextWidth(label, fs);
      float dotSpace = (elemId >= 0) ? 9.0f : 0.0f;
      float startX = r.x + (r.width - (tw + dotSpace)) * 0.5f;
      if (elemId >= 0) {
        DrawCircle((int)(startX + 3.0f), (int)(r.y + r.height * 0.5f), 3.0f, accent);
        startX += dotSpace;
      }
      Color txtCol = isActive ? WHITE : (s_elemTabCounts[t] > 0 ? kTextPrimary : (Color){ 105, 114, 128, 200 });
      UIText(label, startX, r.y + (r.height - fs) * 0.5f, fs, txtCol);
    }

    // Divider below tabs
    DrawLine((int)(s_pickerCard.x + 10.0f), (int)(s_pickerViewport.y - 4.0f),
             (int)(s_pickerCard.x + s_pickerCard.width - 10.0f), (int)(s_pickerViewport.y - 4.0f),
             (Color){ 48, 60, 76, 175 });

    // Level 2: Scrollable list grouped by Martial Arts Set (Bộ Võ Học)
    rlDrawRenderBatchActive();
    BeginScissorMode((int)s_pickerViewport.x, (int)s_pickerViewport.y,
                     (int)s_pickerViewport.width, (int)s_pickerViewport.height);

    // Draw set section headers
    for (int g = 0; g < s_pickerGroupCount; g++) {
      const SkillPickerGroup *grp = &s_pickerGroups[g];
      Rectangle hr = grp->headerRect;
      hr.y = s_pickerViewport.y + hr.y - s_pickerScrollY;
      if (hr.y + hr.height < s_pickerViewport.y - 4.0f ||
          hr.y > s_pickerViewport.y + s_pickerViewport.height + 4.0f) {
        continue;
      }

      Color elemCol = Picker_ElementColor(grp->element);
      // Subtle tinted header ribbon
      DrawRectangleRounded(hr, 0.16f, 4, ColorAlpha(elemCol, 0.10f));
      DrawRectangle((int)hr.x, (int)(hr.y + 3.0f), 3, (int)(hr.height - 6.0f), elemCol);

      // Compact element pill inside header (especially helpful when viewing "Tất cả")
      const char *elemTag = Picker_ElementName(grp->element);
      float tagW = UITextWidth(elemTag, 11.0f) + 12.0f;
      Rectangle tagRect = { hr.x + 9.0f, hr.y + 4.0f, tagW, hr.height - 8.0f };
      DrawRectangleRounded(tagRect, 0.35f, 4, ColorAlpha(elemCol, 0.22f));
      DrawRectangleRoundedLines(tagRect, 0.35f, 4, ColorAlpha(elemCol, 0.72f));
      UIText(elemTag, tagRect.x + 6.0f, tagRect.y + (tagRect.height - 11.0f) * 0.5f, 11.0f, elemCol);

      // Martial Arts Set name in Vietnamese
      const char *cntLbl = TextFormat("%d chiêu", grp->skillCount);
      float cntW = UITextWidth(cntLbl, 11.5f);
      float titleX = tagRect.x + tagRect.width + 8.0f;
      float titleMaxW = fmaxf(40.0f, (hr.x + hr.width - cntW - 12.0f) - titleX);
      Color setTitleCol = (grp->setId == VH_SET_NONE) ? (Color){ 198, 208, 222, 245 } : (Color){ 246, 226, 174, 255 };
      UITextClipped(grp->setName, titleX, hr.y + (hr.height - 13.5f) * 0.5f, 13.5f, titleMaxW, setTitleCol);
      UIText(cntLbl, hr.x + hr.width - cntW - 8.0f, hr.y + (hr.height - 11.5f) * 0.5f, 11.5f, kTextMuted);
    }

    // Draw skill cards
    for (int i = 0; i < s_pickerItemCount; i++) {
      const SkillPickerItem *it = &s_pickerItems[i];
      Rectangle cr = it->cardRect;
      cr.y = s_pickerViewport.y + cr.y - s_pickerScrollY;
      if (cr.y + cr.height < s_pickerViewport.y - 4.0f ||
          cr.y > s_pickerViewport.y + s_pickerViewport.height + 4.0f) {
        continue;
      }

      bool isSelected = (state->activeSkillIndex == it->skillIdx);
      bool isHover = (s_hoverSkillIdx == it->skillIdx);
      Color elemCol = Picker_ElementColor(it->meta.element);

      Color bg = isSelected ? ColorAlpha(elemCol, 0.26f)
                            : (isHover ? (Color){ 32, 42, 56, 242 } : (Color){ 21, 27, 37, 228 });
      Color border = isSelected ? elemCol
                                : (isHover ? ColorAlpha(elemCol, 0.72f) : (Color){ 52, 64, 82, 185 });

      DrawRectangleRounded(cr, 0.16f, 4, bg);
      DrawRectangleRoundedLines(cr, 0.16f, 4, border);

      // Left vertical element accent bar
      float barW = isSelected ? 4.0f : 3.0f;
      DrawRectangle((int)(cr.x + 1.0f), (int)(cr.y + 4.0f), (int)barW, (int)(cr.height - 8.0f),
                    isSelected ? elemCol : ColorAlpha(elemCol, 0.78f));

      // Right-side role badge ("Đả" / "Trợ" / "Cơ bản")
      const char *badge = it->meta.roleLabel;
      float badgeFs = 11.0f;
      float badgeW = UITextWidth(badge, badgeFs) + 12.0f;
      Rectangle badgeR = { cr.x + cr.width - badgeW - 7.0f, cr.y + (cr.height - 18.0f) * 0.5f, badgeW, 18.0f };
      Color badgeBg, badgeFg;
      if (!it->meta.isVoHoc) {
        badgeBg = (Color){ 46, 56, 70, 185 };
        badgeFg = (Color){ 176, 188, 204, 235 };
      } else if (it->meta.isSupport) {
        badgeBg = (Color){ 28, 96, 86, 195 };
        badgeFg = (Color){ 126, 236, 210, 255 };
      } else {
        badgeBg = (Color){ 116, 40, 44, 195 };
        badgeFg = (Color){ 255, 174, 162, 255 };
      }
      DrawRectangleRounded(badgeR, 0.35f, 4, badgeBg);
      UIText(badge, badgeR.x + 6.0f, badgeR.y + (badgeR.height - badgeFs) * 0.5f, badgeFs, badgeFg);

      // Vietnamese skill display name (never overflows)
      float nameX = cr.x + 11.0f;
      float nameMaxW = fmaxf(40.0f, badgeR.x - nameX - 7.0f);
      Color nameCol = isSelected ? WHITE : (isHover ? (Color){ 252, 248, 238, 255 } : kTextPrimary);
      UITextClipped(it->meta.displayName, nameX, cr.y + (cr.height - 13.5f) * 0.5f, 13.5f, nameMaxW, nameCol);
    }

    rlDrawRenderBatchActive();
    EndScissorMode();

    // Sleek vertical scrollbar when content overflows
    float maxS = Picker_MaxScroll();
    if (maxS > 0.0f) {
      DrawRectangleRounded(s_pickerScrollTrack, 0.5f, 2, (Color){ 32, 40, 52, 180 });
      float thumbH = fmaxf(28.0f, s_pickerScrollTrack.height * (s_pickerViewport.height / s_pickerContentH));
      float thumbY = s_pickerScrollTrack.y +
                     (s_pickerScrollTrack.height - thumbH) * (s_pickerScrollY / maxS);
      Rectangle thumbR = { s_pickerScrollTrack.x, thumbY, s_pickerScrollTrack.width, thumbH };
      Color thumbCol = s_isDraggingPickerScroll ? kGold : (Color){ 112, 132, 156, 220 };
      DrawRectangleRounded(thumbR, 0.5f, 2, thumbCol);
    }

    // Bottom Selected Skill VFX Inspector (lists all VFX used by active skill)
    {
      Rectangle footerBg = { s_pickerFooter.x + 1.0f, s_pickerFooter.y,
                             s_pickerFooter.width - 2.0f, s_pickerFooter.height - 1.0f };
      DrawRectangleRec(footerBg, (Color){ 17, 23, 33, 244 });
      DrawLine((int)(s_pickerFooter.x + 8.0f), (int)s_pickerFooter.y,
               (int)(s_pickerFooter.x + s_pickerFooter.width - 8.0f), (int)s_pickerFooter.y,
               ColorAlpha(kGold, 0.45f));

      int selIdx = state->activeSkillIndex;
      SkillDisplayMeta selMeta;
      Picker_ResolveSkillMeta(selIdx, &selMeta);
      Color selElemCol = Picker_ElementColor(selMeta.element);

      // Row 1: Selected skill name + set/stats
      float row1Y = s_pickerFooter.y + 7.0f;
      DrawCircle((int)(s_pickerFooter.x + 16.0f), (int)(row1Y + 6.5f), 3.5f, selElemCol);
      const char *statsTxt = selMeta.isVoHoc
                                 ? TextFormat("%s  •  Nội lực %.0f  •  Hồi %.1fs",
                                              selMeta.setName, selMeta.mana, selMeta.cooldown)
                                 : TextFormat("Hệ %s  •  %s",
                                              Picker_ElementName(selMeta.element), selMeta.setName);
      float statsW = UITextWidth(statsTxt, 11.5f);
      float nameMaxW = fmaxf(80.0f, s_pickerFooter.width - statsW - 40.0f);
      UITextClipped(selMeta.displayName, s_pickerFooter.x + 26.0f, row1Y, 13.0f, nameMaxW, WHITE);
      UIText(statsTxt, s_pickerFooter.x + s_pickerFooter.width - statsW - 12.0f, row1Y + 1.0f, 11.5f, kTextMuted);

      // Row 2: VFX heading + count
      const char *regName = GetRegisteredSkillName(selIdx);
      const SkillVfxManifestEntry *vfx = SkillVfxManifest_Find(regName);
      int vfxCount = vfx ? vfx->count : 0;
      float row2Y = row1Y + 18.0f;
      UIText(TextFormat("VFX sử dụng (%d):", vfxCount),
             s_pickerFooter.x + 12.0f, row2Y, 11.5f, kGold);

      // Rows 3+: Color-coded flow-wrapped VFX pills
      float pillsStartX = s_pickerFooter.x + 12.0f;
      float pillsMaxX = s_pickerFooter.x + s_pickerFooter.width - 12.0f;
      float curX = pillsStartX;
      float curY = row2Y + 17.0f;
      const float pillH = 20.0f;
      const float gapX = 5.0f;
      const float gapY = 4.0f;

      if (vfxCount == 0) {
        UIText("Chưa có dữ liệu VFX cho chiêu này", pillsStartX, curY + 2.0f, 11.5f, kTextMuted);
      } else {
        for (int i = 0; i < vfxCount; i++) {
          const char *lbl = vfx->tags[i].label;
          Color catCol = Picker_VfxCatColor(vfx->tags[i].category);
          float pillW = UITextWidth(lbl, 11.5f) + 20.0f;
          if (curX > pillsStartX && curX + pillW > pillsMaxX) {
            curX = pillsStartX;
            curY += pillH + gapY;
          }
          if (curY + pillH > s_pickerFooter.y + s_pickerFooter.height - 2.0f) {
            break;
          }
          Rectangle pr = { curX, curY, pillW, pillH };
          DrawRectangleRounded(pr, 0.35f, 4, ColorAlpha(catCol, 0.16f));
          DrawRectangleRoundedLines(pr, 0.35f, 4, ColorAlpha(catCol, 0.62f));
          DrawCircle((int)(pr.x + 7.5f), (int)(pr.y + pr.height * 0.5f), 2.5f, catCol);
          UIText(lbl, pr.x + 13.0f, pr.y + (pr.height - 11.5f) * 0.5f, 11.5f, (Color){ 242, 240, 234, 255 });
          curX += pillW + gapX;
        }
      }
    }
  }

  // Single background card behind the whole right-side control column
  // (Quantity/Size/Anchor/Path/Portals/GPU status AND the Tuning panel
  // below it) so they read as one unified panel instead of two
  // disconnected floating groups of widgets.
  {
    float panelBottom = (currentTunableCount > 0)
                             ? TUNABLE_PANEL_TOP + TunableViewportH() + 10.0f
                             : rectPortalToggle.y + 96.0f;
    float panelX = UIPanel_RightColX();
    float panelRight = TUNABLE_PANEL_X + TunableSliderWidth() + 34.0f;
    Rectangle bg = {panelX, UIPanel_TopY() + 76.0f, panelRight - panelX, panelBottom - (UIPanel_TopY() + 76.0f)};
    DrawRectangleRounded(bg, 0.03f, 6, (Color){15, 20, 27, 232});
    DrawRectangleRoundedLines(bg, 0.03f, 6, (Color){55, 68, 85, 220});
  }

  // Quantity
  UIText("Qty:", UIPanel_RightColX() + 14.0f, rectQty[0].y + 5, 13, LIGHTGRAY);
  for (int i = 0; i < 5; i++) {
    bool isSelected = (state->currentParams.quantity == (i + 1));
    bool isHover = CheckCollisionPointRec(mousePos, rectQty[i]);
    Color btnCol = isSelected ? PURPLE : (isHover ? DARKPURPLE : DARKGRAY);
    DrawRectangleRounded(rectQty[i], 0.2f, 10, btnCol);
    DrawRectangleRoundedLines(rectQty[i], 0.2f, 10, WHITE);
    UIText(TextFormat("%d", i + 1), rectQty[i].x + 18, rectQty[i].y + 5, 14, WHITE);
  }

  // Size
  UIText("Size:", UIPanel_RightColX() + 14.0f, rectSize[0].y + 5, 13, LIGHTGRAY);
  for (int i = 0; i < 3; i++) {
    bool isSelected = (state->currentParams.sizeScale == sizes[i]);
    bool isHover = CheckCollisionPointRec(mousePos, rectSize[i]);
    Color btnCol = isSelected ? ORANGE : (isHover ? GOLD : DARKGRAY);
    DrawRectangleRounded(rectSize[i], 0.2f, 10, btnCol);
    DrawRectangleRoundedLines(rectSize[i], 0.2f, 10, WHITE);

    const char *sizeText = (i == 0) ? "1.0x" : (i == 1) ? "1.5x" : "2.0x";
    UIText(sizeText, rectSize[i].x + 20, rectSize[i].y + 5, 14, WHITE);
  }

  // Anchor
  UIText("Anchor:", UIPanel_RightColX() + 14.0f, rectAnchor[0].y + 5, 13, LIGHTGRAY);
  const char *anchorNames[] = {"CASTER (SELF)", "TARGET (ENEMY)"};
  for (int i = 0; i < 2; i++) {
    bool isSelected = (state->currentParams.anchorType == (CastAnchorType)i);
    bool isHover = CheckCollisionPointRec(mousePos, rectAnchor[i]);
    Color btnCol = isSelected ? BLUE : (isHover ? DARKBLUE : DARKGRAY);
    DrawRectangleRounded(rectAnchor[i], 0.2f, 10, btnCol);
    DrawRectangleRoundedLines(rectAnchor[i], 0.2f, 10, WHITE);
    float textW = UITextWidth(anchorNames[i], 12);
    UIText(anchorNames[i], rectAnchor[i].x + (rectAnchor[i].width - textW) / 2,
           rectAnchor[i].y + 8, 12, WHITE);
  }

  // Path
  UIText("Path:", UIPanel_RightColX() + 14.0f, rectPath[0].y + 5, 13, LIGHTGRAY);
  const char *pathNames[] = {"PROJECTILE", "FALLING", "RISING"};
  for (int i = 0; i < 3; i++) {
    bool isSelected = (state->currentParams.pathType == (CastPathType)i);
    bool isHover = CheckCollisionPointRec(mousePos, rectPath[i]);
    Color btnCol = isSelected ? MAROON : (isHover ? RED : DARKGRAY);
    DrawRectangleRounded(rectPath[i], 0.2f, 10, btnCol);
    DrawRectangleRoundedLines(rectPath[i], 0.2f, 10, WHITE);
    float textW = UITextWidth(pathNames[i], 12);
    UIText(pathNames[i], rectPath[i].x + (rectPath[i].width - textW) / 2,
           rectPath[i].y + 8, 12, WHITE);
  }

  // Portals
  bool ptHover = CheckCollisionPointRec(mousePos, rectPortalToggle);
  Color ptCol =
      state->currentParams.showPortal ? DARKGREEN : (ptHover ? LIME : DARKGRAY);
  DrawRectangleRounded(rectPortalToggle, 0.2f, 10, ptCol);
  DrawRectangleRoundedLines(rectPortalToggle, 0.2f, 10, WHITE);
  UIText(state->currentParams.showPortal ? "PORTALS: ON" : "PORTALS: OFF",
         rectPortalToggle.x + 34, rectPortalToggle.y + 6, 14, WHITE);

  // GPU Particle status
  {
    float bx = rectPortalToggle.x + 158.0f;
    float by = rectPortalToggle.y;
    bool compute = GpuParticleSystem_IsComputeActive();
    int  active  = GpuParticleSystem_ActiveCount();

    Color modeColor = compute ? (Color){80, 220, 80, 255} : (Color){220, 180, 60, 255};
    const char *modeText = compute ? "GPU: COMPUTE" : "GPU: CPU/VBO";
    DrawRectangleRounded((Rectangle){bx, by, 140, 26}, 0.2f, 4, (Color){20, 26, 35, 220});
    DrawRectangleRoundedLines((Rectangle){bx, by, 140, 26}, 0.2f, 4, modeColor);
    UIText(modeText, bx + 8, by + 6, 11, modeColor);
    UIText(TextFormat("particles: %d/%d", active, MAX_GPU_PARTICLES), rectPortalToggle.x, by + 32, 11, LIGHTGRAY);
  }

  // Sandbox live-tuning sliders — only drawn for skills that called
  // RegisterSkillTunables (core/skill_manager.h). Empty for every other skill.
  // Single column, grouped by phase (see RefreshTunableLayout), scrolled
  // with the mouse wheel and clipped to the viewport so a skill with many
  // parameters (fire_ball: 25) stays fully reachable regardless of window
  // size instead of running off the bottom/side.
  if (currentTunableCount > 0) {
    UIText("Tuning (drag to adjust, scroll for more):", TUNABLE_PANEL_X, TUNABLE_TAB_ROW_TOP - 40.0f, 18, LIGHTGRAY);

    // Tab bar — one button per phase (core/skill_manager.h's SkillTunableEntry.phase).
    for (int t = 0; t < tunableTabCount; t++) {
      const char *label = tunableTabNames[t] != NULL ? tunableTabNames[t] : "GENERAL";
      Rectangle r = tunableTabRects[t];
      bool active = (t == activeTunableTab);
      DrawRectangleRounded(r, 0.3f, 8, active ? ORANGE : ColorAlpha(DARKGRAY, 0.7f));
      DrawRectangleRoundedLines(r, 0.3f, 8, WHITE);
      float tw = UITextWidth(label, 14);
      UIText(label, r.x + (r.width - tw) / 2.0f, r.y + 7, 14, active ? BLACK : WHITE);
    }

    float viewportH = TunableViewportH();
    BeginScissorMode((int)(TUNABLE_PANEL_X - 10.0f), (int)TUNABLE_PANEL_TOP,
                      (int)(TunableSliderWidth() + 20.0f), (int)viewportH);

    for (int s = 0; s < tunableSlotCount; s++) {
      if (tunableSlots[s].keyIndex > 0) continue; // label drawn once per entry, not per curve key
      int entryIdx = tunableSlots[s].entryIndex;
      Rectangle r = TunableScrolled((Rectangle){TUNABLE_PANEL_X, entryRowY[entryIdx], 0, 0});
      UIText(currentTunables[entryIdx].label, r.x, r.y - 2, 14, LIGHTGRAY);
    }

    for (int s = 0; s < tunableSlotCount; s++) {
      const TunableSliderSlot *slot = &tunableSlots[s];
      const SkillTunableEntry *e = &currentTunables[slot->entryIndex];
      Rectangle r = TunableScrolled(slot->rect);

      float value = (slot->keyIndex < 0) ? *e->value : e->curve->stops[slot->keyIndex].value;
      float t = (e->max > e->min) ? (value - e->min) / (e->max - e->min) : 0.0f;
      if (t < 0.0f) t = 0.0f;
      if (t > 1.0f) t = 1.0f;

      DrawRectangleRounded(r, 0.3f, 6, ColorAlpha(DARKGRAY, 0.6f));
      Rectangle fillRect = {r.x, r.y, r.width * t, r.height};
      DrawRectangleRounded(fillRect, 0.3f, 6, (draggedTunableSlot == s) ? YELLOW : SKYBLUE);
      DrawRectangleRoundedLines(r, 0.3f, 6, WHITE);
      if (slot->keyIndex < 0) {
        UIText(TextFormat("%.3f", value), r.x + 6, r.y + 5, 13, WHITE);
      } else {
        UIText(TextFormat("%d%%", slot->keyIndex * 100 / (SKILL_CURVE_KEYS - 1)), r.x + 4, r.y + 6, 11, WHITE);
      }
    }

    EndScissorMode();

    // Scrollbar indicator (only when content overflows the viewport).
    float maxScroll = TunableMaxScroll();
    if (maxScroll > 0.0f) {
      float trackX = TUNABLE_PANEL_X + TunableSliderWidth() + 14.0f;
      DrawRectangle((int)trackX, (int)TUNABLE_PANEL_TOP, 6, (int)viewportH, ColorAlpha(DARKGRAY, 0.5f));
      float thumbH = viewportH * (viewportH / tunableContentH);
      float thumbY = TUNABLE_PANEL_TOP + (viewportH - thumbH) * (tunableScrollY / maxScroll);
      DrawRectangle((int)trackX, (int)thumbY, 6, (int)thumbH, SKYBLUE);
    }

    bool saveHover = CheckCollisionPointRec(GetMousePosition(), rectTunableSave);
    DrawRectangleRounded(rectTunableSave, 0.2f, 10, saveHover ? LIME : DARKGREEN);
    DrawRectangleRoundedLines(rectTunableSave, 0.2f, 10, WHITE);
    UIText("SAVE", rectTunableSave.x + 40, rectTunableSave.y + 8, 16, WHITE);
  }

  EndBlendMode();
}

int GetSkillAtOrderIndex(int orderIndex) {
  int skillCount = GetRegisteredSkillCount();
  if (orderIndex < 0 || orderIndex >= skillCount || orderIndex >= PICKER_MAX_ITEMS) {
    return -1;
  }
  return skillOrder[orderIndex];
}
