// ui/ui_hub.c — "Where Winds Meet" Character Drawer, Categorized Mode Hub & Global Modal.
#include "ui/ui_hub.h"
#include "ui/ui.h"
#include "ui/ui_theme.h"
#include "ui/ui_wardrobe.h"
#include "character/player_profile.h"
#include "character/wardrobe_system.h"
#include "game/bai_dau_episode.h"
#include "game/quest_datau.h"
#include "open_world/ow_autonav.h"
#include "open_world/ow_cultivation.h"
#include "open_world/ow_story.h"
#include "skills/skill_manager.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "story/story_novel.h"
#include "story/story_loc.h"
#include "audio/voice_system.h"
#include "net/net_transport.h"
#include "raylib.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static bool  s_modalOpen = false;
static int   s_modalTab = 0;      // 0=Võ Học, 1=Nội Công, 2=Ký Sự, 3=Tiệm & Đan
static int   s_selectedSlot = 0;  // 0..6
static int   s_setFilter = -1;    // -1 = Tất cả, 0 = Cơ Bản, 1..VH_SET_COUNT-1 = Bộ Võ Học
static float s_skillScrollY = 0.0f;
static int   s_shopSkillPage = 0;
static int   s_loreScrollIdx = 0;
static int   s_novelSubTab = 0;       // 0=Tiểu Thuyết, 1=Nhân Vật, 2=Địa Danh, 3=Bí Ẩn & Ký Ức
static int   s_novelEpIdx = 0;
static int   s_novelSecNum = 0;
static int   s_novelSecScroll = 0;
static int   s_novelPageIdx = 0;
static int   s_novelCodexPage = 0;
static char  s_novelProseBuf[16384];
static int   s_novelLoadedEp = -1;
static int   s_novelLoadedSec = -1;
static bool  s_confirmNewJourney = false;
static bool  s_joinBoxOpen = false;

static const char *kRealmNames[] = {
    "Hàn Đàm Mẫu Sơn (Thủy · Tiên Thiên)",
    "Thanh Mộc Cốc — Bạch Khê Thôn (Mộc · Khởi Đầu)",
    "Xích Hỏa Sơn — Lý Sơn (Hỏa · Tiên Thiên)",
    "Hoàng Thổ Đại Mạc — Ninh Thuận (Thổ · Hậu Thiên)",
    "Kim Tuyệt Cốc — Phú Quốc (Kim · Tông Sư)",
    [UI_HUB_LOCATION_LAM_KINH] = "Lam Kinh — Làng Bãi Dâu",
    [UI_HUB_LOCATION_LAM_KINH_CITADEL] = "Thành Lam Kinh — Chính Điện & Lăng Tẩm",
    [UI_HUB_LOCATION_NUI_MAT_RONG] = "Hang Mắt Rồng — Động Long Quang",
    [UI_HUB_LOCATION_CO_LOA] = "Thành Cổ Loa — Kim Thành Cựu Mộng",
    [UI_HUB_LOCATION_DO_BAN] = "Thành Đồ Bàn — Hỏa Tháp Trường Minh",
    [UI_HUB_LOCATION_GIA_DINH] = "Thành Gia Định — Giang Hải Phù Sinh",
    [UI_HUB_LOCATION_HO_CITADEL] = "Thành nhà Hồ — Sơn Hà Vô Danh"
};

static const char *kRealmShortNames[] = {
    "Mẫu Sơn", "Sông Quao", "Lý Sơn", "Ninh Thuận", "Phú Quốc",
    [UI_HUB_LOCATION_LAM_KINH] = "Lam Kinh · Bãi Dâu",
    [UI_HUB_LOCATION_LAM_KINH_CITADEL] = "Thành Lam Kinh",
    [UI_HUB_LOCATION_NUI_MAT_RONG] = "Hang Mắt Rồng",
    [UI_HUB_LOCATION_CO_LOA] = "Thành Cổ Loa",
    [UI_HUB_LOCATION_DO_BAN] = "Thành Đồ Bàn",
    [UI_HUB_LOCATION_GIA_DINH] = "Thành Gia Định",
    [UI_HUB_LOCATION_HO_CITADEL] = "Thành nhà Hồ"
};

static const char *kRealmSubtitles[] = {
    "Chương III · Tuyết sơn hàn đàm & Thủy Triều Quyền Pháp",
    "Chương I · Thôn nhỏ vô danh, Linh Mạch gốc đào & Mộc Linh",
    "Chương IV · Miệng núi lửa, Cổng Tò Vò & Hỏa Cước / Giáng Long",
    "Chương II · Ốc đảo Hoàng Sa, Thạch Lâm & Bàn Thạch Bát Cực",
    "Chương V · Kiếm Đình cổ phế & Hắc Diện Tôn Giả",
    [UI_HUB_LOCATION_LAM_KINH] = "Làng bên sông Chu · Người không có tên",
    [UI_HUB_LOCATION_LAM_KINH_CITADEL] = "Chính Điện chữ Công, Cầu Bạch, Thái Miếu & Vĩnh Lăng",
    [UI_HUB_LOCATION_NUI_MAT_RONG] = "Núi Hàm Rồng · Sông Mã · Hai cửa hang & Bia Ma Nhai",
    [UI_HUB_LOCATION_CO_LOA] = "Ba vòng thành đất, Giếng Ngọc, Đầm Cả, Mạch Tràng & Lò đúc đồng",
    [UI_HUB_LOCATION_DO_BAN] = "Tháp Cánh Tiên, Đôi voi đá, Gò Sành & DEM thực tế Bình Định",
    [UI_HUB_LOCATION_GIA_DINH] = "Thành Bát Quái, Chợ Bến Nghé, Ba Son, Hát Bội & DEM Sài Gòn",
    [UI_HUB_LOCATION_HO_CITADEL] = "Cửa Nam ba vòm, Đôi rồng đá, An Tôn, Bình Khương & Nam Giao"
};

static const Color kRealmColors[] = {
    { 74, 168, 232, 255 },
    { 82, 204, 132, 255 },
    { 226, 92, 72, 255 },
    { 226, 178, 92, 255 },
    { 195, 210, 228, 255 },
    [UI_HUB_LOCATION_LAM_KINH] = { 117, 180, 150, 255 },
    [UI_HUB_LOCATION_LAM_KINH_CITADEL] = { 214, 174, 88, 255 },
    [UI_HUB_LOCATION_NUI_MAT_RONG] = { 78, 172, 138, 255 },
    [UI_HUB_LOCATION_CO_LOA] = { 196, 146, 92, 255 },
    [UI_HUB_LOCATION_DO_BAN] = { 214, 96, 56, 255 },
    [UI_HUB_LOCATION_GIA_DINH] = { 68, 158, 184, 255 },
    [UI_HUB_LOCATION_HO_CITADEL] = { 166, 162, 128, 255 }
};

static bool IsSkillSelectable(int skillIdx) {
    const char *n = GetRegisteredSkillName(skillIdx);
    if (!n || n[0] == '\0') return false;
    if (strncmp(n, "TAIJI_", 6) == 0) return false;
    if (strcmp(n, "CORE_TEST") == 0) return false;
    return true;
}

static const char *SkillDisplayNameVN(int skillIdx) {
    if (skillIdx < 0) return "(Trống)";
    const char *raw = GetRegisteredSkillName(skillIdx);
    const VoHocSkillDef *def = VoHoc_FindByName(raw);
    if (def && def->displayName && def->displayName[0]) return def->displayName;
    return raw;
}

static const char *VoHocFilterShortLabel(int filterId) {
    switch (filterId) {
        case -1: return "Tất cả";
        case VH_SET_BAN_THACH_BAT_CUC_QUYEN: return "Thổ";
        case VH_SET_GIANG_LONG_THAP_BAT_CHUONG: return "Giáng Long";
        case VH_SET_NGU_DOC_THAN_CHUONG: return "Ngũ Độc";
        case VH_SET_XICH_DUONG_LUU_TINH_CHUONG: return "Xích Dương";
        case VH_SET_TUYET_VUC_KIEM_PHAP: return "Tuyết Vực";
        case VH_SET_TRIEU_VU_QUYEN: return "Triều Vũ";
        case VH_SET_THO_THIEN_CONG_PHU: return "Thô Thiển";
        case VH_SET_LANG_PHONG_KIEM_PHAP: return "Lăng Phong";
        case VH_SET_NONE: return "Cơ Bản";
        case VH_SET_NGU_HANH_QUYEN: return "Ngũ Hành";
        default: return VoHoc_GetSetName((VoHocSetId)filterId);
    }
}

static Color VoHocFilterColor(int filterId) {
    switch (filterId) {
        case VH_SET_NGU_HANH_QUYEN: return ELEMENT_COLOR_TAIJI;
        case VH_SET_BAN_THACH_BAT_CUC_QUYEN: return ELEMENT_COLOR_EARTH;
        case VH_SET_GIANG_LONG_THAP_BAT_CHUONG: return WUXIA_GOLD;
        case VH_SET_NGU_DOC_THAN_CHUONG: return ELEMENT_COLOR_WOOD;
        case VH_SET_XICH_DUONG_LUU_TINH_CHUONG: return ELEMENT_COLOR_FIRE;
        case VH_SET_TUYET_VUC_KIEM_PHAP:
        case VH_SET_TRIEU_VU_QUYEN: return ELEMENT_COLOR_WATER;
        case VH_SET_THO_THIEN_CONG_PHU: return ELEMENT_COLOR_EARTH;
        case VH_SET_LANG_PHONG_KIEM_PHAP: return ELEMENT_COLOR_METAL;
        case VH_SET_NONE: return WUXIA_TEXT_MUTED;
        default: return WUXIA_GOLD;
    }
}

static float DrawVoHocSetFilters(float x, float y, float width) {
    const int count = VH_SET_COUNT + 1;
    const float gap = 5.0f;
    const float height = 30.0f;
    int columns = (int)((width + gap) / 73.0f);
    if (columns < 1) columns = 1;
    if (columns > count) columns = count;
    float buttonW = (width - gap * (columns - 1)) / columns;
    for (int f = 0; f < count; f++) {
        int setId = (f == 0) ? -1 : ((f < VH_SET_COUNT) ? f : VH_SET_NONE);
        Rectangle rect = { x + (f % columns) * (buttonW + gap),
                           y + (f / columns) * (height + gap), buttonW, height };
        if (WuxiaUI_DrawButton(rect, VoHocFilterShortLabel(setId), VoHocFilterColor(setId),
                               s_setFilter == setId, 12.0f)) {
            s_setFilter = setId;
            s_skillScrollY = 0.0f;
            s_shopSkillPage = 0;
        }
    }
    return y + ((count + columns - 1) / columns) * (height + gap);
}

static void EquipFullVoHocSet(VoHocSetId setId) {
    if (setId <= VH_SET_NONE || setId >= VH_SET_COUNT) return;
    int strikeSlot = 0;
    int supportSlot = PROFILE_STRIKE_SLOTS;
    int defCount = 0;
    const VoHocSkillDef *defs = VoHoc_GetAllSkills(&defCount);
    for (int i = 0; i < defCount; i++) {
        if (defs[i].setId != setId) continue;
        int idx = Skill_GetIndexByName(defs[i].skillName);
        if (idx < 0 || !PlayerProfile_IsSkillUnlocked(idx)) continue;
        if (defs[i].role == VH_ROLE_STRIKE && strikeSlot < PROFILE_STRIKE_SLOTS) {
            if (PlayerProfile_IsSlotUnlocked(strikeSlot, false))
                PlayerProfile_EquipSkillSlot(strikeSlot, idx);
            strikeSlot++;
        } else if (defs[i].role == VH_ROLE_SUPPORT && supportSlot < PROFILE_SKILL_SLOTS) {
            if (PlayerProfile_IsSlotUnlocked(supportSlot, false))
                PlayerProfile_EquipSkillSlot(supportSlot, idx);
            supportSlot++;
        }
    }
    PlayerProfile_SaveGlobal();
}

void UI_Hub_Init(void) {
    WuxiaUI_Init();
    s_modalOpen = false;
    s_modalTab = 0;
    s_selectedSlot = 0;
    s_setFilter = -1;
    s_skillScrollY = 0.0f;
    s_shopSkillPage = 0;
    s_joinBoxOpen = false;
}

void UI_Hub_OpenModal(int initialTab) {
    s_modalOpen = true;
    s_modalTab = (initialTab >= 0 && initialTab <= 3) ? initialTab : 0;
}

void UI_Hub_CloseModal(void) { s_modalOpen = false; }
bool UI_Hub_IsModalOpen(void) { return s_modalOpen || UI_Wardrobe_IsOpen(); }

static const char *NovelMemoryLabelVN(StoryMemoryState st) {
    switch (st) {
        case STORY_MEM_FADING: return "PHAI NHẠT";
        case STORY_MEM_ERASED: return "ĐÃ BỊ XÓA";
        default:               return "NGUYÊN VẸN";
    }
}

static Color NovelMemoryColor(StoryMemoryState st) {
    switch (st) {
        case STORY_MEM_FADING: return WUXIA_GOLD;
        case STORY_MEM_ERASED: return WUXIA_CRIMSON;
        default:               return WUXIA_JADE;
    }
}

static void EnsureNovelSectionLoaded(int epIdx, int secNum) {
    if (s_novelLoadedEp == epIdx && s_novelLoadedSec == secNum) return;
    s_novelProseBuf[0] = '\0';
    s_novelLoadedEp = epIdx;
    s_novelLoadedSec = secNum;
    s_novelPageIdx = 0;
    if (StoryNovel_LoadEpisodeText(epIdx)) {
        StoryNovel_CopySectionText(secNum, s_novelProseBuf, sizeof(s_novelProseBuf));
        StoryNovel_MarkEpisodeRead(epIdx);
    }
}

// Compute UTF-8 safe page slice [start, end) of s_novelProseBuf (~760 bytes per page, breaking on newline/space).
static int ComputeNovelPageBounds(const char *text, int pageIdx, int *outStart, int *outEnd) {
    const int kTargetBytes = 760;
    int len = text ? (int)strlen(text) : 0;
    if (len <= 0) {
        if (outStart) *outStart = 0;
        if (outEnd) *outEnd = 0;
        return 1;
    }
    int page = 0;
    int pos = 0;
    int foundStart = 0, foundEnd = len;
    while (pos < len) {
        int end = pos + kTargetBytes;
        if (end >= len) {
            end = len;
        } else {
            while (end > pos && ((unsigned char)text[end] & 0xC0u) == 0x80u) end--;
            int back = end;
            while (back > pos + kTargetBytes / 2 && text[back] != '\n' && text[back] != ' ') back--;
            if (text[back] == '\n' || text[back] == ' ') end = back;
        }
        if (page == pageIdx) {
            foundStart = pos;
            foundEnd = end;
        }
        pos = end;
        while (pos < len && (text[pos] == ' ' || text[pos] == '\n' || text[pos] == '\r')) pos++;
        page++;
    }
    if (pageIdx >= page) {
        foundStart = 0;
        foundEnd = (len < kTargetBytes) ? len : kTargetBytes;
    }
    if (outStart) *outStart = foundStart;
    if (outEnd) *outEnd = foundEnd;
    return (page > 0) ? page : 1;
}

static bool DrawStoryNovelTab(Rectangle p) {
    const StoryNovelMeta *meta = StoryNovel_GetMeta();
    const bool devAll = PlayerProfile_IsDevUnlockAll();
    const float x0 = p.x + 20.0f;
    const float fullW = p.width - 40.0f;
    const float subY = p.y + 98.0f;
    const char *subLabels[4] = {
        "Tiểu Thuyết", "Nhân Vật", "Địa Danh", "Bí Ẩn & Ký Ức"
    };
    float subW = (fullW - 24.0f) * 0.25f;
    for (int i = 0; i < 4; ++i) {
        Rectangle sb = { x0 + (float)i * (subW + 8.0f), subY, subW, 28.0f };
        if (WuxiaUI_DrawButton(sb, subLabels[i], WUXIA_GOLD, s_novelSubTab == i, 12.0f)) {
            s_novelSubTab = i;
            s_novelCodexPage = 0;
        }
    }

    float bodyY = subY + 36.0f;
    float bodyH = (p.y + p.height - 16.0f) - bodyY;

    if (s_novelSubTab == 0) {
        // Sub-tab 0: Novel Reader + Active Beat + Episode/Section Navigator
        float leftW = 315.0f;
        float rightX = x0 + leftW + 16.0f;
        float rightW = fullW - leftW - 16.0f;

        // Active beat box (top-left)
        const StoryBeat *ab = StoryNovel_GetActiveBeat();
        Rectangle qBox = { x0, bodyY, leftW, 118.0f };
        DrawRectangleRec(qBox, (Color){ 16, 20, 28, 232 });
        DrawRectangleLinesEx(qBox, 1.2f, WUXIA_GOLD);
        WuxiaUI_DrawText(meta && meta->title[0] ? meta->title : "SƠN HÀ DỊ TRUYỆN",
                         qBox.x + 10.0f, qBox.y + 8.0f, 11.0f, WUXIA_GOLD);
        if (ab) {
            WuxiaUI_DrawTextTitle(ab->title, qBox.x + 10.0f, qBox.y + 23.0f, 15.0f, WUXIA_GOLD_BRIGHT);
            WuxiaUI_DrawTextWrapped(ab->objective,
                                    (Rectangle){ qBox.x + 10.0f, qBox.y + 46.0f, qBox.width - 20.0f, 44.0f },
                                    11.0f, WUXIA_TEXT_PRIMARY, 2.0f);
            if (WuxiaUI_DrawButton((Rectangle){ qBox.x + qBox.width - 114.0f, qBox.y + qBox.height - 30.0f, 104.0f, 24.0f },
                                   "Tự Đi Tới >", WUXIA_GOLD, true, 11.0f)) {
                OWAutoNav_RequestStart(AUTONAV_SOURCE_STORY);
                s_modalOpen = false;
                return true;
            }
        } else {
            WuxiaUI_DrawTextTitle("Hết Hồi 1 · Chờ Hồi 2", qBox.x + 10.0f, qBox.y + 24.0f, 15.5f, WUXIA_JADE);
            WuxiaUI_DrawTextWrapped("Ngươi đã đi qua Đêm Không Trăng tại Làng Bãi Dâu. Tự do khám phá và đọc lại toàn bộ Hồi 1.",
                                    (Rectangle){ qBox.x + 10.0f, qBox.y + 48.0f, qBox.width - 20.0f, 56.0f },
                                    11.0f, WUXIA_TEXT_MUTED, 2.0f);
        }

        // Episode selector
        int epCount = StoryNovel_GetEpisodeCount();
        if (s_novelEpIdx >= epCount) s_novelEpIdx = 0;
        float epY = bodyY + 126.0f;
        WuxiaUI_DrawSectionHeader(x0, epY, leftW, "MỤC LỤC HỒI & TIẾT");
        float curY = epY + 26.0f;
        for (int e = 0; e < epCount && e < 3; ++e) {
            const StoryEpisode *ep = StoryNovel_GetEpisode(e);
            if (!ep) continue;
            bool unlocked = devAll || StoryNovel_IsEpisodeUnlocked(e) || (e == 0);
            Rectangle eb = { x0, curY, leftW, 28.0f };
            const char *lbl = unlocked ? ep->title : TextFormat("Hồi %d: ??? (Chưa Mở)", ep->episodeNum);
            if (WuxiaUI_DrawButton(eb, lbl, unlocked ? WUXIA_AZURE : WUXIA_TEXT_MUTED,
                                   s_novelEpIdx == e, 11.5f) && unlocked) {
                s_novelEpIdx = e;
                s_novelSecNum = 0;
                s_novelSecScroll = 0;
                s_novelLoadedEp = -1;
            }
            curY += 32.0f;
        }

        // Section list for selected episode
        EnsureNovelSectionLoaded(s_novelEpIdx, s_novelSecNum);
        const StoryEpisodeText *epTxt = StoryNovel_GetLoadedEpisodeText();
        int secCount = epTxt ? epTxt->sectionCount : 0;
        const StoryProgressState *prog = StoryNovel_GetProgressConst();
        const StoryEpisode *curEp = StoryNovel_GetEpisode(s_novelEpIdx);
        int maxSecVisible = 6;
        int maxSecStart = (secCount > maxSecVisible) ? (secCount - maxSecVisible) : 0;
        if (s_novelSecScroll > maxSecStart) s_novelSecScroll = maxSecStart;

        if (maxSecStart > 0) {
            if (s_novelSecScroll > 0 &&
                WuxiaUI_DrawButton((Rectangle){ x0 + leftW - 64.0f, curY - 2.0f, 28.0f, 20.0f }, "<", WUXIA_GOLD, false, 11.0f))
                s_novelSecScroll--;
            if (s_novelSecScroll < maxSecStart &&
                WuxiaUI_DrawButton((Rectangle){ x0 + leftW - 32.0f, curY - 2.0f, 28.0f, 20.0f }, ">", WUXIA_GOLD, false, 11.0f))
                s_novelSecScroll++;
            curY += 22.0f;
        }

        for (int k = 0; k < maxSecVisible && s_novelSecScroll + k < secCount; ++k) {
            const StorySectionSlice *sl = &epTxt->sections[s_novelSecScroll + k];
            bool secUnlocked = devAll || !curEp || !prog ||
                               (curEp->episodeNum < prog->currentEpisode) ||
                               (curEp->episodeNum == prog->currentEpisode && sl->sectionNum <= prog->currentSection + 1) ||
                               StoryNovel_IsEpisodeRead(s_novelEpIdx);
            Rectangle sb = { x0, curY, leftW, 26.0f };
            const char *sLbl = secUnlocked ? sl->title : TextFormat("Tiết %d: ???", sl->sectionNum);
            if (WuxiaUI_DrawButton(sb, sLbl, secUnlocked ? WUXIA_GOLD : WUXIA_TEXT_MUTED,
                                   s_novelSecNum == sl->sectionNum, 10.8f) && secUnlocked) {
                s_novelSecNum = sl->sectionNum;
                EnsureNovelSectionLoaded(s_novelEpIdx, s_novelSecNum);
            }
            curY += 29.0f;
        }

        // Right column: Prose Reader Box
        Rectangle rBox = { rightX, bodyY, rightW, bodyH };
        DrawRectangleRec(rBox, (Color){ 14, 17, 24, 238 });
        DrawRectangleLinesEx(rBox, 1.2f, ColorAlpha(WUXIA_GOLD, 0.70f));

        const StorySectionSlice *activeSec = StoryNovel_FindSection(s_novelSecNum);
        const char *secTitle = activeSec ? activeSec->title : (curEp ? curEp->title : "Sơn Hà Dị Truyện");
        WuxiaUI_DrawTextTitle(secTitle, rBox.x + 14.0f, rBox.y + 10.0f, 16.5f, WUXIA_GOLD_BRIGHT);
        if (activeSec && activeSec->locationId[0]) {
            const StoryLocation *loc = StoryNovel_FindLocation(activeSec->locationId);
            WuxiaUI_DrawText(TextFormat("Địa điểm: %s  ·  Thời điểm: %s",
                                        loc ? loc->name : activeSec->locationId,
                                        StoryNovel_TimeOfDayName(activeSec->timeOfDay)),
                             rBox.x + 14.0f, rBox.y + 32.0f, 11.0f, WUXIA_JADE);
        }
        WuxiaUI_DrawSpecularRule(rBox.x + 12.0f, rBox.y + 50.0f, rBox.width - 24.0f, WUXIA_GOLD, true);

        int pStart = 0, pEnd = 0;
        int totalPages = ComputeNovelPageBounds(s_novelProseBuf, s_novelPageIdx, &pStart, &pEnd);
        if (s_novelPageIdx >= totalPages) s_novelPageIdx = totalPages - 1;
        if (s_novelPageIdx < 0) s_novelPageIdx = 0;
        ComputeNovelPageBounds(s_novelProseBuf, s_novelPageIdx, &pStart, &pEnd);

        char pageSlice[1200];
        int sliceLen = pEnd - pStart;
        if (sliceLen < 0) sliceLen = 0;
        if (sliceLen >= (int)sizeof(pageSlice)) sliceLen = (int)sizeof(pageSlice) - 1;
        memcpy(pageSlice, s_novelProseBuf + pStart, (size_t)sliceLen);
        pageSlice[sliceLen] = '\0';

        WuxiaUI_DrawTextWrapped(pageSlice,
                                (Rectangle){ rBox.x + 14.0f, rBox.y + 58.0f, rBox.width - 28.0f, rBox.height - 102.0f },
                                12.2f, WUXIA_TEXT_PRIMARY, 4.0f);

        float navY = rBox.y + rBox.height - 34.0f;
        WuxiaUI_DrawText(TextFormat("Trang %d / %d", s_novelPageIdx + 1, totalPages),
                         rBox.x + 14.0f, navY + 6.0f, 11.5f, WUXIA_TEXT_MUTED);

        // Auto-voice & Language controls right in the Story Reader footer
        const bool speaking = Voice_IsSpeaking();
        const bool autoVoice = Voice_IsAutoTtsEnabled();
        const char *curLang = StoryLoc_GetLanguage();
        const bool isEn = (curLang && strncmp(curLang, "en", 2) == 0);
        float ctrlX = rBox.x + 112.0f;
        if (WuxiaUI_DrawButton((Rectangle){ ctrlX, navY, 92.0f, 26.0f },
                               speaking ? "Dừng Đọc" : "Đọc Trang",
                               speaking ? WUXIA_CRIMSON : WUXIA_JADE, speaking, 11.0f)) {
            if (speaking) {
                Voice_Stop();
            } else {
                char pageKey[64];
                snprintf(pageKey, sizeof(pageKey), "novel_ep%d_sec%d_p%d",
                         curEp ? curEp->episodeNum : 1, s_novelSecNum, s_novelPageIdx);
                Voice_Speak(pageKey, NULL, pageSlice, curLang);
            }
        }
        ctrlX += 98.0f;
        if (WuxiaUI_DrawButton((Rectangle){ ctrlX, navY, 108.0f, 26.0f },
                               autoVoice ? "Tự Đọc: BẬT" : "Tự Đọc: TẮT",
                               autoVoice ? WUXIA_GOLD : WUXIA_TEXT_MUTED, autoVoice, 10.5f)) {
            Voice_SetAutoTts(!autoVoice);
        }
        ctrlX += 114.0f;
        if (WuxiaUI_DrawButton((Rectangle){ ctrlX, navY, 54.0f, 26.0f },
                               isEn ? "EN" : "VI", WUXIA_AZURE, isEn, 11.0f)) {
            StoryLoc_SetLanguage(isEn ? "vi" : "en");
        }

        if (s_novelPageIdx > 0 &&
            WuxiaUI_DrawButton((Rectangle){ rBox.x + rBox.width - 210.0f, navY, 96.0f, 26.0f },
                               "< Trang Trước", WUXIA_GOLD, false, 11.0f)) {
            Voice_Stop();
            s_novelPageIdx--;
        }
        if (s_novelPageIdx + 1 < totalPages &&
            WuxiaUI_DrawButton((Rectangle){ rBox.x + rBox.width - 106.0f, navY, 94.0f, 26.0f },
                               "Trang Sau >", WUXIA_GOLD, true, 11.0f)) {
            Voice_Stop();
            s_novelPageIdx++;
        }
    } else if (s_novelSubTab == 1) {
        // Sub-tab 1: Characters Codex (with Memory-Anomaly redaction!)
        int total = StoryNovel_GetCharacterCount();
        int perPage = 6;
        int totalPages = (total + perPage - 1) / perPage;
        if (totalPages < 1) totalPages = 1;
        if (s_novelCodexPage >= totalPages) s_novelCodexPage = totalPages - 1;

        WuxiaUI_DrawSectionHeader(x0, bodyY, fullW,
                                  TextFormat("NHÂN VẬT CHÍ · LÀNG BÃI DÂU (%d)  —  Trang %d/%d",
                                             total, s_novelCodexPage + 1, totalPages));
        if (s_novelCodexPage > 0 &&
            WuxiaUI_DrawButton((Rectangle){ x0 + fullW - 76.0f, bodyY - 4.0f, 34.0f, 22.0f }, "<", WUXIA_GOLD, false, 12.0f))
            s_novelCodexPage--;
        if (s_novelCodexPage + 1 < totalPages &&
            WuxiaUI_DrawButton((Rectangle){ x0 + fullW - 38.0f, bodyY - 4.0f, 34.0f, 22.0f }, ">", WUXIA_GOLD, false, 12.0f))
            s_novelCodexPage++;

        float colW = (fullW - 14.0f) * 0.5f;
        float cardH = 122.0f;
        int start = s_novelCodexPage * perPage;
        for (int k = 0; k < perPage && start + k < total; ++k) {
            const StoryCharacter *c = StoryNovel_GetCharacter(start + k);
            if (!c) continue;
            int col = k % 2, row = k / 2;
            Rectangle cr = { x0 + (float)col * (colW + 14.0f), bodyY + 30.0f + (float)row * (cardH + 10.0f), colW, cardH };
            StoryMemoryState mst = c->memoryId[0] ? StoryNovel_GetMemoryState(c->memoryId) : STORY_MEM_INTACT;
            bool erased = (mst == STORY_MEM_ERASED);

            DrawRectangleRec(cr, erased ? (Color){ 24, 14, 18, 228 } : (Color){ 16, 20, 28, 228 });
            DrawRectangleLinesEx(cr, 1.1f, erased ? ColorAlpha(WUXIA_CRIMSON, 0.7f) : ColorAlpha(WUXIA_GOLD, 0.50f));

            Color nameCol = erased ? WUXIA_TEXT_MUTED : WUXIA_GOLD_BRIGHT;
            WuxiaUI_DrawTextTitle(c->name, cr.x + 12.0f, cr.y + 8.0f, 15.0f, nameCol);
            if (erased) {
                float nw = WuxiaUI_MeasureText(c->name, 15.0f);
                DrawLineEx((Vector2){ cr.x + 12.0f, cr.y + 18.0f },
                           (Vector2){ cr.x + 12.0f + nw, cr.y + 18.0f }, 1.6f, WUXIA_CRIMSON);
            }
            if (c->memoryId[0]) {
                const char *badge = TextFormat("[%s]", NovelMemoryLabelVN(mst));
                float bw = WuxiaUI_MeasureText(badge, 10.5f);
                WuxiaUI_DrawText(badge, cr.x + cr.width - bw - 10.0f, cr.y + 11.0f, 10.5f, NovelMemoryColor(mst));
            }
            WuxiaUI_DrawText(TextFormat("%s  ·  %s", c->role, c->faction),
                             cr.x + 12.0f, cr.y + 30.0f, 11.0f, WUXIA_JADE);
            WuxiaUI_DrawTextWrapped(c->summary,
                                    (Rectangle){ cr.x + 12.0f, cr.y + 48.0f, cr.width - 24.0f, 66.0f },
                                    11.0f, WUXIA_TEXT_PRIMARY, 2.0f);
        }
    } else if (s_novelSubTab == 2) {
        // Sub-tab 2: Locations Codex
        int total = StoryNovel_GetLocationCount();
        int perPage = 6;
        int totalPages = (total + perPage - 1) / perPage;
        if (totalPages < 1) totalPages = 1;
        if (s_novelCodexPage >= totalPages) s_novelCodexPage = totalPages - 1;

        WuxiaUI_DrawSectionHeader(x0, bodyY, fullW,
                                  TextFormat("ĐỊA CHÍ · SÔNG CHU & LÀNG BÃI DÂU (%d)  —  Trang %d/%d",
                                             total, s_novelCodexPage + 1, totalPages));
        if (s_novelCodexPage > 0 &&
            WuxiaUI_DrawButton((Rectangle){ x0 + fullW - 76.0f, bodyY - 4.0f, 34.0f, 22.0f }, "<", WUXIA_GOLD, false, 12.0f))
            s_novelCodexPage--;
        if (s_novelCodexPage + 1 < totalPages &&
            WuxiaUI_DrawButton((Rectangle){ x0 + fullW - 38.0f, bodyY - 4.0f, 34.0f, 22.0f }, ">", WUXIA_GOLD, false, 12.0f))
            s_novelCodexPage++;

        float colW = (fullW - 14.0f) * 0.5f;
        float cardH = 122.0f;
        int start = s_novelCodexPage * perPage;
        for (int k = 0; k < perPage && start + k < total; ++k) {
            const StoryLocation *loc = StoryNovel_GetLocation(start + k);
            if (!loc) continue;
            int col = k % 2, row = k / 2;
            Rectangle lr = { x0 + (float)col * (colW + 14.0f), bodyY + 30.0f + (float)row * (cardH + 10.0f), colW, cardH };
            DrawRectangleRec(lr, (Color){ 15, 21, 26, 228 });
            DrawRectangleLinesEx(lr, 1.1f, ColorAlpha(WUXIA_JADE, 0.50f));
            WuxiaUI_DrawTextTitle(loc->name, lr.x + 12.0f, lr.y + 8.0f, 15.0f, WUXIA_GOLD_BRIGHT);
            WuxiaUI_DrawText(TextFormat("%s  ·  %s", loc->region, loc->compassHint),
                             lr.x + 12.0f, lr.y + 30.0f, 11.0f, WUXIA_AZURE);
            WuxiaUI_DrawTextWrapped(loc->summary,
                                    (Rectangle){ lr.x + 12.0f, lr.y + 48.0f, lr.width - 24.0f, 66.0f },
                                    11.0f, WUXIA_TEXT_PRIMARY, 2.0f);
        }
    } else {
        // Sub-tab 3: Memory Anomalies (left) + Mysteries Codex (right)
        float leftW = 360.0f;
        float rightX = x0 + leftW + 16.0f;
        float rightW = fullW - leftW - 16.0f;

        int memCount = StoryNovel_GetMemoryCount();
        WuxiaUI_DrawSectionHeader(x0, bodyY, leftW, TextFormat("DỊ THƯỜNG KÝ ỨC (%d)", memCount));
        for (int i = 0; i < memCount && i < 4; ++i) {
            const StoryMemoryEntry *m = StoryNovel_GetMemory(i);
            if (!m) continue;
            StoryMemoryState st = StoryNovel_GetMemoryState(m->id);
            Color sc = NovelMemoryColor(st);
            Rectangle mr = { x0, bodyY + 28.0f + (float)i * 102.0f, leftW, 94.0f };
            DrawRectangleRec(mr, (Color){ 18, 17, 24, 232 });
            DrawRectangleLinesEx(mr, 1.2f, ColorAlpha(sc, 0.72f));
            WuxiaUI_DrawText(m->subject, mr.x + 10.0f, mr.y + 8.0f, 12.5f, WUXIA_GOLD_BRIGHT);
            WuxiaUI_DrawText(TextFormat("Trạng thái: %s%s",
                                        NovelMemoryLabelVN(st),
                                        m->protagonistRetains ? "  (A Bá còn nhớ)" : ""),
                             mr.x + 10.0f, mr.y + 26.0f, 11.0f, sc);
            WuxiaUI_DrawTextWrapped(m->note,
                                    (Rectangle){ mr.x + 10.0f, mr.y + 44.0f, mr.width - 20.0f, 44.0f },
                                    10.8f, WUXIA_TEXT_PRIMARY, 2.0f);
        }

        int mysCount = StoryNovel_GetMysteryCount();
        int unlockedMys = 0;
        for (int i = 0; i < mysCount; ++i) {
            if (devAll || StoryNovel_IsMysteryUnlocked(i)) unlockedMys++;
        }
        WuxiaUI_DrawSectionHeader(rightX, bodyY, rightW,
                                  TextFormat("BÍ ẨN & KÝ SỰ BÃI DÂU (%d/%d)", unlockedMys, mysCount));
        int perPage = 4;
        int maxStart = (mysCount > perPage) ? (mysCount - perPage) : 0;
        if (s_novelCodexPage > maxStart) s_novelCodexPage = maxStart;
        if (maxStart > 0) {
            if (s_novelCodexPage > 0 &&
                WuxiaUI_DrawButton((Rectangle){ rightX + rightW - 72.0f, bodyY - 4.0f, 32.0f, 22.0f }, "<", WUXIA_GOLD, false, 11.5f))
                s_novelCodexPage--;
            if (s_novelCodexPage < maxStart &&
                WuxiaUI_DrawButton((Rectangle){ rightX + rightW - 36.0f, bodyY - 4.0f, 32.0f, 22.0f }, ">", WUXIA_GOLD, false, 11.5f))
                s_novelCodexPage++;
        }
        for (int k = 0; k < perPage && s_novelCodexPage + k < mysCount; ++k) {
            const StoryMystery *my = StoryNovel_GetMystery(s_novelCodexPage + k);
            if (!my) continue;
            bool known = devAll || StoryNovel_IsMysteryUnlocked(my->index);
            Rectangle mr = { rightX, bodyY + 28.0f + (float)k * 96.0f, rightW, 88.0f };
            DrawRectangleRec(mr, known ? (Color){ 18, 22, 30, 228 } : (Color){ 12, 14, 20, 180 });
            DrawRectangleLinesEx(mr, 1.0f, known ? ColorAlpha(WUXIA_GOLD, 0.55f) : WUXIA_BORDER_SUBTLE);
            WuxiaUI_DrawText(known ? TextFormat("[%s] %s", my->tag, my->title)
                                   : TextFormat("[%s] ??? (Chưa Khám Phá)", my->tag),
                             mr.x + 10.0f, mr.y + 7.0f, 12.2f, known ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_MUTED);
            WuxiaUI_DrawTextWrapped(known ? my->body : "Tiếp tục hành trình tại Làng Bãi Dâu để mở khóa ký sự này.",
                                    (Rectangle){ mr.x + 10.0f, mr.y + 27.0f, mr.width - 20.0f, 54.0f },
                                    11.0f, known ? WUXIA_TEXT_PRIMARY : WUXIA_TEXT_MUTED, 2.0f);
        }
    }
    return false;
}

void UI_Hub_UpdateDrawModal(void) {
    if (UI_Wardrobe_IsOpen()) {
        // Wardrobe is drawn once per frame as the topmost overlay by main.c
        // (Sandbox_DrawWardrobeUI). Drawing it here too ran its input logic twice
        // per frame (double click handling) and caused flicker.
        return;
    }
    if (!s_modalOpen) return;

    WuxiaUI_BeginFrame(UI_IsTouchControlsEnabled());
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float sw = ctx->screenW;
    float sh = ctx->screenH;

    DrawRectangle(0, 0, (int)sw, (int)sh, (Color){ 6, 8, 14, 215 });

    float pw = fminf(980.0f, sw - 32.0f);
    float ph = fminf(610.0f, sh - 36.0f);
    Rectangle p = { sw * 0.5f - pw * 0.5f, sh * 0.5f - ph * 0.5f, pw, ph };
    WuxiaUI_DrawPanel(p, WUXIA_GOLD, true);

    PlayerProfile *prof = PlayerProfile_GetGlobal();

    // Header + Currencies
    WuxiaUI_DrawDiamond((Vector2){ p.x + 24.0f, p.y + 27.0f }, 6.0f, WUXIA_GOLD, WUXIA_GOLD_BRIGHT);
    WuxiaUI_DrawTextTitle("HÀNH TRANG & TÀNG KINH CÁC", p.x + 40.0f, p.y + 13.0f, 22.0f, WUXIA_GOLD_BRIGHT);

    const char *cur = TextFormat("Vàng: %d   ·   Điểm Dã Tẩu: %d   ·   Lệnh Bài: %d",
                                 prof->gold, prof->daTauPoints, prof->daTauTokens);
    WuxiaUI_DrawTextRight(cur, p.x + p.width - 64.0f, p.y + 19.0f, 13.5f, WUXIA_JADE);

    if (WuxiaUI_DrawIconPill((Rectangle){ p.x + p.width - 48.0f, p.y + 12.0f, 34.0f, 32.0f },
                             WUXIA_ICON_CLOSE, NULL, NULL, WUXIA_CRIMSON, false)) {
        s_modalOpen = false;
        return;
    }
    WuxiaUI_DrawSpecularRule(p.x + 18.0f, p.y + 50.0f, p.width - 36.0f, WUXIA_GOLD, true);

    // 4 Character Tabs + Wardrobe 3D shortcut
    float tabW = (p.width - 40.0f - 4.0f * 8.0f) / 5.0f;
    float tabX = p.x + 20.0f;
    if (WuxiaUI_DrawIconPill((Rectangle){ tabX, p.y + 58.0f, tabW, 36.0f },
                             WUXIA_ICON_SCROLL, "1. Võ Học", NULL, WUXIA_GOLD, s_modalTab == 0)) {
        s_modalTab = 0;
    }
    if (WuxiaUI_DrawIconPill((Rectangle){ tabX + (tabW + 8.0f) * 1.0f, p.y + 58.0f, tabW, 36.0f },
                             WUXIA_ICON_SPARK_EVENT, "2. Nội Công", NULL, WUXIA_JADE, s_modalTab == 1)) {
        s_modalTab = 1;
    }
    if (WuxiaUI_DrawIconPill((Rectangle){ tabX + (tabW + 8.0f) * 2.0f, p.y + 58.0f, tabW, 36.0f },
                             WUXIA_ICON_COMPASS, "3. Ký Sự", NULL, WUXIA_AZURE, s_modalTab == 2)) {
        s_modalTab = 2;
    }
    if (WuxiaUI_DrawIconPill((Rectangle){ tabX + (tabW + 8.0f) * 3.0f, p.y + 58.0f, tabW, 36.0f },
                             WUXIA_ICON_SHOP, "4. Đan & Tiệm", NULL, WUXIA_GOLD, s_modalTab == 3)) {
        s_modalTab = 3;
    }
    if (WuxiaUI_DrawIconPill((Rectangle){ tabX + (tabW + 8.0f) * 4.0f, p.y + 58.0f, tabW, 36.0f },
                             WUXIA_ICON_BAG, "Tủ Đồ 3D", NULL, WUXIA_AZURE, false)) {
        s_modalOpen = false;
        UI_Wardrobe_Open(Wardrobe_GetGlobalPlayer(), Wardrobe_GetGlobalModularInstance());
        return;
    }

    if (s_modalTab == 0) {
        // Left: 7 Equipped Slots (5 Strike [1..5] + 2 Buff/Support [6..7])
        float leftX = p.x + 20.0f;
        float leftW = 268.0f;
        WuxiaUI_DrawSectionHeader(leftX, p.y + 104.0f, leftW, "7 Ô CHIÊU THỨC (5 ĐẢ + 2 TRỢ)");

        int eqIds[PROFILE_SKILL_SLOTS];
        float slotTop = p.y + 128.0f;
        float slotH = 54.0f;
        float slotGap = 7.0f;
        for (int s = 0; s < PROFILE_SKILL_SLOTS; s++) {
            float extraGap = (s >= PROFILE_STRIKE_SLOTS) ? 8.0f : 0.0f;
            Rectangle sr = { leftX, slotTop + s * (slotH + slotGap) + extraGap, leftW, slotH };
            bool sel = (s == s_selectedSlot);
            bool hov = CheckCollisionPointRec(ctx->pointerPos, sr);
            bool isBuffSlot = (s >= PROFILE_STRIKE_SLOTS);
            bool slotOpen = PlayerProfile_IsSlotUnlocked(s, false);
            int idx = slotOpen ? Skill_GetIndexByName(prof->equippedSkillNames[s]) : -1;
            if (idx >= 0 && !PlayerProfile_IsSkillUnlocked(idx)) idx = -1;
            eqIds[s] = idx;
            const char *rawName = (idx >= 0) ? GetRegisteredSkillName(idx) : NULL;
            const VoHocSkillDef *sdef = rawName ? VoHoc_FindByName(rawName) : NULL;
            const char *sname = slotOpen ? SkillDisplayNameVN(idx) : "(Khóa Cảnh Giới)";
            int lvl = (idx >= 0) ? prof->skillLevel[idx] : 1;
            Color sc = (idx >= 0) ? GetRegisteredSkillColor(idx) : WUXIA_TEXT_MUTED;

            DrawRectangleRec(sr, sel ? (Color){ 46, 42, 26, 248 }
                                     : (hov ? WUXIA_BG_CARD_HOV : (isBuffSlot ? (Color){ 18, 30, 40, 235 } : WUXIA_BG_CARD)));
            DrawRectangleLinesEx(sr, sel ? 1.8f : 1.0f,
                                 sel ? WUXIA_GOLD_BRIGHT : (isBuffSlot ? ColorAlpha(WUXIA_JADE, 0.55f) : WUXIA_BORDER_SUBTLE));
            DrawRectangle((int)sr.x, (int)sr.y, 4, (int)sr.height, isBuffSlot ? WUXIA_JADE : WUXIA_GOLD);

            const char *setShort = sdef ? VoHocFilterShortLabel((int)sdef->setId) : "Cơ Bản";
            WuxiaUI_DrawText(TextFormat("%s [%d] · %s · Lv.%d", isBuffSlot ? "TRỢ" : "ĐẢ", s + 1, setShort, lvl),
                             sr.x + 12.0f, sr.y + 6.0f, 11.0f, isBuffSlot ? WUXIA_JADE : WUXIA_TEXT_MUTED);
            WuxiaUI_DrawText(sname, sr.x + 12.0f, sr.y + 24.0f, 14.0f, sc);
            if (hov && ctx->pointerReleased) {
                if (s_selectedSlot != s) {
                    s_selectedSlot = s;
                    s_skillScrollY = 0.0f;
                }
            }
        }

        // Right column: Loadout Summary + Set Filter Bar + Scrollable Skill Grid
        float rightX = leftX + leftW + 20.0f;
        float rightW = p.x + p.width - 20.0f - rightX;

        VoHocLoadoutSummary sum = VoHoc_EvalLoadout(eqIds, PROFILE_SKILL_SLOTS);
        const char *tierTxt = (sum.setTier >= VO_HOC_TIER_MAJOR_COUNT) ? "Đại Thành (7/7)"
                            : ((sum.setTier >= VO_HOC_TIER_MINOR_COUNT) ? "Tiểu Thành (4/7)" : "Trộn Bộ");
        const char *domSet = (sum.dominantSetId > VH_SET_NONE) ? VoHoc_GetSetName((VoHocSetId)sum.dominantSetId) : "Tự Do";
        WuxiaUI_DrawText(TextFormat("%s · %s  |  Q=%.2f  ·  Công:%d  Thủ:%d  Khống:%d  Trợ:%d",
                                    domSet, tierTxt, sum.avgQ, sum.radar[0], sum.radar[1], sum.radar[2], sum.radar[3]),
                         rightX, p.y + 104.0f, 12.0f, WUXIA_JADE);

        // Optional 1-click "Trang bị đủ 7 chiêu" banner when a specific Võ Học set is filtered
        float listHeaderY = DrawVoHocSetFilters(rightX, p.y + 126.0f, rightW) + 3.0f;
        if (s_setFilter > VH_SET_NONE && s_setFilter < VH_SET_COUNT) {
            Rectangle eqAllBtn = { rightX, listHeaderY, rightW, 32.0f };
            const char *setFullName = VoHoc_GetSetName((VoHocSetId)s_setFilter);
            if (WuxiaUI_DrawButton(eqAllBtn,
                                   TextFormat("Trang bị trọn bộ 7 chiêu: %s", setFullName),
                                   VoHocFilterColor(s_setFilter), false, 12.5f)) {
                EquipFullVoHocSet((VoHocSetId)s_setFilter);
            }
            listHeaderY += 38.0f;
        }

        // Collect all compatible skills sorted by Võ Học set order (1..VH_SET_COUNT-1, then 0/legacy)
        int filtered[MAX_PROFILE_SKILLS];
        int filteredCount = 0;
        int total = GetRegisteredSkillCount();
        if (total > MAX_PROFILE_SKILLS) total = MAX_PROFILE_SKILLS;

        for (int pass = 1; pass <= VH_SET_COUNT; pass++) {
            int targetSet = (pass < VH_SET_COUNT) ? pass : VH_SET_NONE;
            if (s_setFilter >= 0 && s_setFilter != targetSet) continue;
            for (int i = 0; i < total; i++) {
                if (!IsSkillSelectable(i)) continue;
                const char *name = GetRegisteredSkillName(i);
                if (!VoHoc_IsSkillRoleCompatibleWithSlot(name, s_selectedSlot)) continue;
                const VoHocSkillDef *def = VoHoc_FindByName(name);
                int skillSet = def ? (int)def->setId : VH_SET_NONE;
                if (skillSet != targetSet) continue;
                if (filteredCount < MAX_PROFILE_SKILLS) {
                    filtered[filteredCount++] = i;
                }
            }
        }

        bool needBuff = (s_selectedSlot >= PROFILE_STRIKE_SLOTS);
        WuxiaUI_DrawSectionHeader(rightX, listHeaderY, rightW,
                                  TextFormat("%s (%d chiêu)",
                                             needBuff ? "CHIÊU TRỢ / BUFF (Ô 6–7)" : "CHIÊU ĐẢ (Ô 1–5)",
                                             filteredCount));

        // Scrollable 2-column grid viewport
        float gridTop = listHeaderY + 24.0f;
        float gridH   = (p.y + p.height - 18.0f) - gridTop;
        Rectangle viewRect = { rightX, gridTop, rightW, gridH };
        DrawRectangleRec(viewRect, (Color){ 10, 13, 20, 175 });
        DrawRectangleLinesEx(viewRect, 1.0f, WUXIA_BORDER_SUBTLE);

        float cardH   = 50.0f;
        float rowGap  = 8.0f;
        float pad     = 8.0f;
        float sbW     = 6.0f;
        float colW    = (rightW - pad * 2.0f - 10.0f - sbW - 4.0f) * 0.5f;
        int totalRows = (filteredCount + 1) / 2;
        float contentH = (totalRows > 0) ? (pad * 2.0f + totalRows * cardH + (totalRows - 1) * rowGap) : 0.0f;
        float maxScroll = fmaxf(0.0f, contentH - gridH);

        if (CheckCollisionPointRec(ctx->pointerPos, viewRect)) {
            float wheel = GetMouseWheelMove();
            if (fabsf(wheel) > 0.01f) {
                s_skillScrollY -= wheel * 42.0f;
            }
        }
        if (s_skillScrollY < 0.0f) s_skillScrollY = 0.0f;
        if (s_skillScrollY > maxScroll) s_skillScrollY = maxScroll;

        BeginScissorMode((int)viewRect.x + 1, (int)viewRect.y + 1,
                         (int)viewRect.width - 2, (int)viewRect.height - 2);
        for (int k = 0; k < filteredCount; k++) {
            int i = filtered[k];
            int col = k % 2;
            int row = k / 2;
            Rectangle kr = {
                viewRect.x + pad + col * (colW + 10.0f),
                viewRect.y + pad + row * (cardH + rowGap) - s_skillScrollY,
                colW,
                cardH
            };
            if (kr.y + kr.height < viewRect.y || kr.y > viewRect.y + viewRect.height) continue;

            const char *name = GetRegisteredSkillName(i);
            const VoHocSkillDef *def = VoHoc_FindByName(name);
            bool unl = PlayerProfile_IsSkillUnlocked(i);
            Color elemCol = unl ? GetRegisteredSkillColor(i) : WUXIA_TEXT_MUTED;
            const char *disp = SkillDisplayNameVN(i);

            int equippedInSlot = -1;
            for (int s = 0; s < PROFILE_SKILL_SLOTS; s++) {
                if (eqIds[s] == i) { equippedInSlot = s; break; }
            }

            bool hov = CheckCollisionPointRec(ctx->pointerPos, viewRect) &&
                       CheckCollisionPointRec(ctx->pointerPos, kr);
            DrawRectangleRec(kr, (equippedInSlot == s_selectedSlot) ? (Color){ 44, 40, 24, 245 }
                               : (hov ? WUXIA_BG_CARD_HOV : WUXIA_BG_CARD));
            DrawRectangleLinesEx(kr, (equippedInSlot >= 0) ? 1.5f : 1.0f,
                                 (equippedInSlot == s_selectedSlot) ? WUXIA_GOLD_BRIGHT
                               : ((equippedInSlot >= 0) ? ColorAlpha(elemCol, 0.85f)
                                                        : (hov ? WUXIA_GOLD_DIM : WUXIA_BORDER_SUBTLE)));
            DrawRectangle((int)kr.x, (int)kr.y, 4, (int)kr.height, elemCol);

            WuxiaUI_DrawText(disp, kr.x + 11.0f, kr.y + 7.0f, 13.5f, unl ? elemCol : WUXIA_TEXT_MUTED);
            const char *subTxt = !unl
                ? OWStoryData_GetSkillSourceHint(name)
                : (def ? TextFormat("%s · %.0f MP · %.1fs CD", VoHocFilterShortLabel((int)def->setId), def->mana, def->cooldown)
                       : TextFormat("Cơ Bản · Lv.%d", prof->skillLevel[i]));
            WuxiaUI_DrawText(subTxt, kr.x + 11.0f, kr.y + 27.0f, 10.0f, WUXIA_TEXT_MUTED);

            if (equippedInSlot >= 0) {
                WuxiaUI_DrawTextRight(TextFormat("Ô %d", equippedInSlot + 1),
                                      kr.x + kr.width - 8.0f, kr.y + 8.0f, 10.5f, WUXIA_GOLD_BRIGHT);
            } else if (!unl) {
                WuxiaUI_DrawTextRight("Chưa Ngộ", kr.x + kr.width - 8.0f, kr.y + 8.0f, 10.0f, WUXIA_CRIMSON);
            }

            if (hov && ctx->pointerReleased && unl && PlayerProfile_IsSlotUnlocked(s_selectedSlot, false)) {
                PlayerProfile_EquipSkillSlot(s_selectedSlot, i);
                PlayerProfile_SaveGlobal();
            }
        }
        EndScissorMode();

        // Slim vertical scrollbar when content exceeds viewport
        if (maxScroll > 1.0f) {
            float trackH = gridH - 12.0f;
            float thumbH = fmaxf(28.0f, trackH * (gridH / contentH));
            float thumbY = viewRect.y + 6.0f + (s_skillScrollY / maxScroll) * (trackH - thumbH);
            Rectangle track = { viewRect.x + viewRect.width - sbW - 4.0f, viewRect.y + 6.0f, sbW, trackH };
            Rectangle thumb = { track.x, thumbY, sbW, thumbH };
            DrawRectangleRec(track, (Color){ 26, 30, 42, 180 });
            DrawRectangleRec(thumb, WUXIA_GOLD_DIM);
        }
    } else if (s_modalTab == 1) {
        // Tab 2: Nội Công, Cảnh Giới & Tâm Pháp
        float leftX = p.x + 20.0f;
        float leftW = 310.0f;
        float rightX = leftX + leftW + 18.0f;
        float rightW = p.x + p.width - 20.0f - rightX;

        const CultivationRealmDef *rd = OWCultivation_GetRealmDef((CultivationRealm)prof->cultivationRealm);
        WuxiaUI_DrawSectionHeader(leftX, p.y + 104.0f, leftW, "CẢNH GIỚI NỘI CÔNG (PvE)");
        Rectangle rBox = { leftX, p.y + 130.0f, leftW, 210.0f };
        DrawRectangleRec(rBox, (Color){ 14, 22, 26, 228 });
        DrawRectangleLinesEx(rBox, 1.4f, WUXIA_JADE);

        WuxiaUI_DrawTextTitle(rd->nameVN, rBox.x + 14.0f, rBox.y + 12.0f, 22.0f, WUXIA_GOLD_BRIGHT);
        WuxiaUI_DrawTextWrapped(rd->subtitleVN, (Rectangle){ rBox.x + 14.0f, rBox.y + 42.0f, rBox.width - 28.0f, 38.0f },
                                12.0f, WUXIA_TEXT_MUTED, 3.0f);

        uint32_t reqQi = rd->qiRequiredToBreak;
        float qFrac = (reqQi > 0u) ? fminf(1.0f, (float)prof->cultivationQi / (float)reqQi) : 1.0f;
        WuxiaUI_DrawText(reqQi > 0u
                             ? TextFormat("Chân Khí: %u / %u", prof->cultivationQi, reqQi)
                             : "Cảnh Giới Viên Mãn (Thái Cực Cảnh)",
                         rBox.x + 14.0f, rBox.y + 88.0f, 13.0f, WUXIA_JADE);
        Rectangle qBar = { rBox.x + 14.0f, rBox.y + 108.0f, rBox.width - 28.0f, 12.0f };
        DrawRectangleRec(qBar, (Color){ 16, 24, 30, 240 });
        DrawRectangleRec((Rectangle){ qBar.x, qBar.y, qBar.width * qFrac, qBar.height },
                         OWCultivation_CanBreakthrough() ? WUXIA_GOLD_BRIGHT : WUXIA_JADE);

        AgentPvEBonuses tot = { .moveSpeedMult = 1.0f, .damageOutMult = 1.0f, .damageTakenMult = 1.0f, .manaRegenMult = 1.0f };
        OWCultivation_AccumulatePvEBonuses(&tot);
        WuxiaUI_DrawText(TextFormat("Sinh Lực: +%.0f HP   ·   Nội Lực: +%.0f MP", tot.bonusMaxHealth, tot.bonusMaxMana),
                         rBox.x + 14.0f, rBox.y + 130.0f, 12.0f, WUXIA_TEXT_PRIMARY);
        WuxiaUI_DrawText(TextFormat("Công PvE: +%.0f%%   ·   Giảm Sát Thương: -%.0f%%",
                                    (tot.damageOutMult - 1.0f) * 100.0f, (1.0f - tot.damageTakenMult) * 100.0f),
                         rBox.x + 14.0f, rBox.y + 150.0f, 12.0f, WUXIA_TEXT_PRIMARY);
        WuxiaUI_DrawText(TextFormat("Hồi Mana: +%.0f%%   ·   Ô Chiêu Mở: %d/7",
                                    (tot.manaRegenMult - 1.0f) * 100.0f,
                                    PlayerProfile_GetUnlockedSkillSlotCount(false)),
                         rBox.x + 14.0f, rBox.y + 170.0f, 12.0f, WUXIA_AZURE);
        WuxiaUI_DrawText("PvP Công Bằng: chỉ số Nội Công tự động tắt.",
                         rBox.x + 14.0f, rBox.y + 190.0f, 10.5f, WUXIA_TEXT_MUTED);

        // Cultivation guidance & Tụ Khí Đan shortcut
        Rectangle guideBox = { leftX, p.y + 354.0f, leftW, 130.0f };
        DrawRectangleRec(guideBox, (Color){ 16, 18, 26, 215 });
        DrawRectangleLinesEx(guideBox, 1.0f, WUXIA_BORDER_SUBTLE);
        WuxiaUI_DrawText("CÁCH LUYỆN NỘI CÔNG", guideBox.x + 12.0f, guideBox.y + 10.0f, 12.5f, WUXIA_GOLD);
        WuxiaUI_DrawTextWrapped(
            "• Đứng tại Linh Mạch nhấn [F] hoặc [Z] Tọa Thiền (x4 Chân Khí).\n"
            "• Diệt quái, thắng Đấu Pháp & hoàn thành Chính Truyện.\n"
            "• Đủ Chân Khí tới Linh Mạch [F] đánh bại Tâm Ma để Đột Phá!",
            (Rectangle){ guideBox.x + 12.0f, guideBox.y + 32.0f, guideBox.width - 24.0f, 92.0f },
            11.5f, WUXIA_TEXT_PRIMARY, 4.0f);

        if (prof->potions[POTION_QI_ELIXIR] > 0) {
            if (WuxiaUI_DrawButton((Rectangle){ leftX, p.y + 498.0f, leftW, 40.0f },
                                   TextFormat("Dùng Tụ Khí Đan (+65 Khí) [%d]", prof->potions[POTION_QI_ELIXIR]),
                                   WUXIA_JADE, true, 13.0f)) {
                if (PlayerProfile_ConsumePotion(POTION_QI_ELIXIR)) {
                    OWCultivation_AddQi(65u, (Vector3){ 0 }, false);
                    PlayerProfile_SaveGlobal();
                }
            }
        }

        // Right column: 8 Discoverable Nội Công Tâm Pháp
        WuxiaUI_DrawSectionHeader(rightX, p.y + 104.0f, rightW,
                                  prof->cultivationRealm >= CULT_TIEN_THIEN
                                      ? "TÂM PHÁP NỘI CÔNG (CHÍNH 100% · PHỤ 50%)"
                                      : "TÂM PHÁP NỘI CÔNG (Ô PHỤ MỞ TẠI TIÊN THIÊN CẢNH)");
        int tpCount = OWCultivation_GetTamPhapCount();
        float tpCardW = (rightW - 10.0f) * 0.5f;
        float tpCardH = 104.0f;
        for (int t = 0; t < tpCount; t++) {
            const TamPhapDef *tp = OWCultivation_GetTamPhapDef(t);
            if (!tp) continue;
            int col = t % 2;
            int row = t / 2;
            Rectangle tr = { rightX + col * (tpCardW + 10.0f), p.y + 130.0f + row * (tpCardH + 8.0f), tpCardW, tpCardH };
            bool has = PlayerProfile_HasTamPhap(t);
            bool isMain = (prof->activeTamPhapMain == t);
            bool isSub  = (prof->activeTamPhapSub == t);

            DrawRectangleRec(tr, isMain ? (Color){ 36, 38, 22, 240 } : (isSub ? (Color){ 20, 34, 40, 235 } : WUXIA_BG_CARD));
            DrawRectangleLinesEx(tr, (isMain || isSub) ? 1.6f : 1.0f,
                                 isMain ? WUXIA_GOLD_BRIGHT : (isSub ? WUXIA_AZURE : WUXIA_BORDER_SUBTLE));

            WuxiaUI_DrawText(TextFormat("%s [%s]", tp->nameVN, tp->elementLabelVN),
                             tr.x + 10.0f, tr.y + 7.0f, 12.5f, has ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_MUTED);
            WuxiaUI_DrawTextWrapped(has ? tp->descVN : tp->sourceHintVN,
                                    (Rectangle){ tr.x + 10.0f, tr.y + 26.0f, tr.width - 20.0f, 44.0f },
                                    10.5f, has ? WUXIA_TEXT_PRIMARY : WUXIA_TEXT_MUTED, 2.0f);

            if (has) {
                Rectangle bMain = { tr.x + 10.0f, tr.y + tr.height - 28.0f, (tr.width - 26.0f) * 0.5f, 22.0f };
                if (WuxiaUI_DrawButton(bMain, isMain ? "Đang Dùng (Chính)" : "Lắp Chính",
                                       WUXIA_GOLD, isMain, 10.5f)) {
                    OWCultivation_EquipTamPhap(isMain ? -1 : t, false);
                }
                if (prof->cultivationRealm >= CULT_TIEN_THIEN) {
                    Rectangle bSub = { tr.x + 16.0f + (tr.width - 26.0f) * 0.5f, tr.y + tr.height - 28.0f,
                                       (tr.width - 26.0f) * 0.5f, 22.0f };
                    if (WuxiaUI_DrawButton(bSub, isSub ? "Đang Dùng (Phụ)" : "Lắp Phụ",
                                           WUXIA_AZURE, isSub, 10.5f)) {
                        OWCultivation_EquipTamPhap(isSub ? -1 : t, true);
                    }
                }
            } else {
                WuxiaUI_DrawText("Chưa Lĩnh Ngộ", tr.x + 10.0f, tr.y + tr.height - 22.0f, 10.5f, WUXIA_CRIMSON);
            }
        }
    } else if (s_modalTab == 2) {
        if (BaiDauEpisode_IsActive() || StoryNovel_IsLoaded()) {
            if (DrawStoryNovelTab(p)) return;
        } else {
        // Tab 3: Giang Hồ Ký Sự (Story Journal, Lore Codex & 5-Realm Fast Travel)
        float leftX = p.x + 20.0f;
        float leftW = 415.0f;
        float rightX = leftX + leftW + 18.0f;
        float rightW = p.x + p.width - 20.0f - rightX;

        WuxiaUI_DrawSectionHeader(leftX, p.y + 104.0f, leftW, "CHÍNH TRUYỆN · NGŨ HÀNH MẬT ẤN");
        const StoryQuestDef *sq = OWStory_GetActiveQuest();
        Rectangle qBox = { leftX, p.y + 130.0f, leftW, 152.0f };
        DrawRectangleRec(qBox, (Color){ 16, 20, 28, 232 });
        DrawRectangleLinesEx(qBox, 1.3f, WUXIA_GOLD);
        if (sq) {
            WuxiaUI_DrawText(sq->actTitleVN, qBox.x + 12.0f, qBox.y + 10.0f, 11.5f, WUXIA_GOLD);
            WuxiaUI_DrawTextTitle(sq->titleVN, qBox.x + 12.0f, qBox.y + 27.0f, 17.5f, WUXIA_GOLD_BRIGHT);
            WuxiaUI_DrawTextWrapped(sq->summaryVN,
                                    (Rectangle){ qBox.x + 12.0f, qBox.y + 54.0f, qBox.width - 24.0f, 52.0f },
                                    12.0f, WUXIA_TEXT_MUTED, 3.0f);
            WuxiaUI_DrawText(TextFormat("Mục tiêu: %s", sq->objectiveTextVN),
                             qBox.x + 12.0f, qBox.y + 112.0f, 11.5f, WUXIA_JADE);
            if (WuxiaUI_DrawButton((Rectangle){ qBox.x + qBox.width - 146.0f, qBox.y + 10.0f, 134.0f, 28.0f },
                                   "Tự Đi Tới >", WUXIA_GOLD, true, 12.0f)) {
                OWAutoNav_RequestStart(AUTONAV_SOURCE_STORY);
                s_modalOpen = false;
                return;
            }
        } else {
            WuxiaUI_DrawTextTitle("Ngũ Hành Quy Nhất", qBox.x + 12.0f, qBox.y + 24.0f, 18.0f, WUXIA_GOLD_BRIGHT);
            WuxiaUI_DrawText("Bạn đã hoàn thành chính truyện! Tự do ngao du, săn Boss và tỉ thí giang hồ.",
                             qBox.x + 12.0f, qBox.y + 58.0f, 12.5f, WUXIA_JADE);
        }

        // Optional Dã Tẩu Commission status
        WuxiaUI_DrawSectionHeader(leftX, p.y + 296.0f, leftW, "ỦY THÁC GIANG HỒ (DÃ TẨU)");
        const DaTauQuest *dq = DaTau_GetCurrent();
        Rectangle dBox = { leftX, p.y + 322.0f, leftW, 66.0f };
        DrawRectangleRec(dBox, (Color){ 14, 22, 22, 215 });
        DrawRectangleLinesEx(dBox, 1.0f, WUXIA_BORDER_SUBTLE);
        if (PlayerProfile_HasStoryFlag(SFLAG_DATAU_UNLOCKED) || PlayerProfile_IsDevUnlockAll()) {
            WuxiaUI_DrawText(dq && dq->active ? dq->title : "Chưa nhận ủy thác Dã Tẩu",
                             dBox.x + 12.0f, dBox.y + 10.0f, 13.0f, WUXIA_TEXT_PRIMARY);
            WuxiaUI_DrawText(dq && dq->active ? dq->desc : "Gặp Sứ Giả Dã Tẩu tại các thôn trấn để nhận việc.",
                             dBox.x + 12.0f, dBox.y + 32.0f, 11.5f, WUXIA_TEXT_MUTED);
            if (dq && dq->active &&
                WuxiaUI_DrawButton((Rectangle){ dBox.x + dBox.width - 116.0f, dBox.y + 16.0f, 104.0f, 32.0f },
                                   "Tự Đi >", WUXIA_JADE, false, 12.0f)) {
                OWAutoNav_RequestStart(AUTONAV_SOURCE_DATAU);
                s_modalOpen = false;
                return;
            }
        } else {
            WuxiaUI_DrawText("Chưa mở khóa — Hoàn thành biến cố Bạch Khê Thôn (Chương I).",
                             dBox.x + 12.0f, dBox.y + 22.0f, 12.0f, WUXIA_TEXT_MUTED);
        }

        // Fast Travel overview
        WuxiaUI_DrawSectionHeader(leftX, p.y + 402.0f, leftW, "DỊCH TRẠM NGŨ HÀNH (DU NGOẠN NHANH)");
        bool ftOpen = PlayerProfile_HasStoryFlag(SFLAG_FAST_TRAVEL_OPEN) || PlayerProfile_IsDevUnlockAll();
        if (ftOpen) {
            const int order[5] = { 1, 3, 0, 2, 4 };
            const char *shortR[5] = { "Sông Quao (Mộc)", "Ninh Thuận (Thổ)", "Mẫu Sơn (Thủy)", "Lý Sơn (Hỏa)", "Phú Quốc (Kim)" };
            for (int i = 0; i < 5; i++) {
                int col = i % 2, row = i / 2;
                float bw = (leftW - 8.0f) * 0.5f;
                Rectangle rb = { leftX + col * (bw + 8.0f), p.y + 428.0f + row * 38.0f, bw, 32.0f };
                if (WuxiaUI_DrawButton(rb, shortR[i], kRealmColors[order[i]], false, 11.5f)) {
                    OWStory_RequestTravelToRealm(order[i]);
                    s_modalOpen = false;
                    return;
                }
            }
        } else {
            WuxiaUI_DrawText("Dịch Trạm mở sau khi vượt qua biến cố đêm thôn tại Bạch Khê Thôn.",
                             leftX, p.y + 434.0f, 12.0f, WUXIA_TEXT_MUTED);
        }

        // Right column: Mật Thư / Lore Codex
        int loreCount = OWStoryData_GetLoreCount();
        int unlockedLore = 0;
        for (int i = 0; i < loreCount; i++) if (PlayerProfile_HasLore(i)) unlockedLore++;
        WuxiaUI_DrawSectionHeader(rightX, p.y + 104.0f, rightW,
                                  TextFormat("MẬT THƯ & GIANG HỒ KÝ SỰ (%d/%d)", unlockedLore, loreCount));

        int perPage = 5;
        int maxStart = (loreCount > perPage) ? (loreCount - perPage) : 0;
        if (s_loreScrollIdx > maxStart) s_loreScrollIdx = maxStart;
        if (maxStart > 0) {
            if (s_loreScrollIdx > 0 &&
                WuxiaUI_DrawButton((Rectangle){ rightX + rightW - 70.0f, p.y + 98.0f, 30.0f, 22.0f }, "<", WUXIA_GOLD, false, 12.0f))
                s_loreScrollIdx--;
            if (s_loreScrollIdx < maxStart &&
                WuxiaUI_DrawButton((Rectangle){ rightX + rightW - 34.0f, p.y + 98.0f, 30.0f, 22.0f }, ">", WUXIA_GOLD, false, 12.0f))
                s_loreScrollIdx++;
        }

        for (int k = 0; k < perPage && s_loreScrollIdx + k < loreCount; k++) {
            const StoryLoreEntry *le = OWStoryData_GetLore(s_loreScrollIdx + k);
            if (!le) continue;
            bool known = PlayerProfile_HasLore(le->loreId);
            Rectangle lr = { rightX, p.y + 130.0f + k * 84.0f, rightW, 76.0f };
            DrawRectangleRec(lr, known ? (Color){ 18, 22, 30, 228 } : (Color){ 12, 14, 20, 180 });
            DrawRectangleLinesEx(lr, 1.0f, known ? ColorAlpha(WUXIA_GOLD, 0.55f) : WUXIA_BORDER_SUBTLE);
            WuxiaUI_DrawText(known ? TextFormat("[%s] %s", le->actTagVN, le->titleVN)
                                   : TextFormat("[%s] ??? (Chưa Khám Phá)", le->actTagVN),
                             lr.x + 10.0f, lr.y + 7.0f, 12.5f, known ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_MUTED);
            WuxiaUI_DrawTextWrapped(known ? le->bodyVN : "Tiếp tục hành trình và đọc Cổ Bi để giải mã mật thư này.",
                                    (Rectangle){ lr.x + 10.0f, lr.y + 27.0f, lr.width - 20.0f, 44.0f },
                                    11.0f, known ? WUXIA_TEXT_PRIMARY : WUXIA_TEXT_MUTED, 2.0f);
        }
        }
    } else {
        // Tab 4: Dã Tẩu Shop, Tàn Quyển & Alchemy
        WuxiaUI_DrawSectionHeader(p.x + 20.0f, p.y + 104.0f, p.width - 40.0f, "MỞ KHÓA VÕ HỌC & ĐỔI VẬT PHẨM DÃ TẨU");
        int scrollCount = 0;
        for (int set = 1; set < VH_SET_COUNT && set < PROFILE_MAX_SETS; ++set)
            if (s_setFilter < 0 || s_setFilter == set) scrollCount += prof->setScrolls[set];
        WuxiaUI_DrawText(TextFormat("Linh Thạch: Thủy [%d]  ·  Mộc [%d]  ·  Hỏa [%d]  ·  Thổ [%d]  ·  Kim [%d]   |   Tàn Quyển (%s): %d",
                                    prof->elementalStones[0], prof->elementalStones[1], prof->elementalStones[2],
                                    prof->elementalStones[3], prof->elementalStones[4],
                                    VoHocFilterShortLabel(s_setFilter), scrollCount),
                         p.x + 20.0f, p.y + 126.0f, 12.5f, WUXIA_AZURE);

        float cardTop = DrawVoHocSetFilters(p.x + 20.0f, p.y + 148.0f, p.width - 40.0f) + 2.0f;
        int total = GetRegisteredSkillCount();
        if (total > MAX_PROFILE_SKILLS) total = MAX_PROFILE_SKILLS;
        int locked[MAX_PROFILE_SKILLS];
        int lockedCount = 0;
        for (int i = 0; i < total; i++) {
            if (!IsSkillSelectable(i) || prof->skillUnlocked[i]) continue;
            const VoHocSkillDef *def = VoHoc_FindByName(GetRegisteredSkillName(i));
            int setId = def ? (int)def->setId : VH_SET_NONE;
            if (s_setFilter >= 0 && s_setFilter != setId) continue;
            locked[lockedCount++] = i;
        }

        const float rowHeight = 54.0f;
        int rows = (int)((p.y + 320.0f - cardTop) / rowHeight);
        if (rows < 1) rows = 1;
        int pageSize = rows * 2;
        int lastPage = lockedCount > 0 ? (lockedCount - 1) / pageSize : 0;
        if (s_shopSkillPage > lastPage) s_shopSkillPage = lastPage;
        if (lastPage > 0) {
            float buttonX = p.x + p.width - 115.0f;
            float buttonY = p.y + 99.0f;
            if (s_shopSkillPage > 0 &&
                WuxiaUI_DrawButton((Rectangle){ buttonX, buttonY, 24.0f, 22.0f },
                                   "<", WUXIA_GOLD, false, 12.0f)) s_shopSkillPage--;
            if (s_shopSkillPage < lastPage &&
                WuxiaUI_DrawButton((Rectangle){ buttonX + 70.0f, buttonY, 24.0f, 22.0f },
                                   ">", WUXIA_GOLD, false, 12.0f)) s_shopSkillPage++;
            WuxiaUI_DrawText(TextFormat("%d/%d", s_shopSkillPage + 1, lastPage + 1),
                             buttonX + 29.0f, buttonY + 4.0f, 11.0f, WUXIA_TEXT_MUTED);
        }

        float cardW = (p.width - 52.0f) * 0.5f;
        int pageStart = s_shopSkillPage * pageSize;
        for (int vis = 0; vis < pageSize && pageStart + vis < lockedCount; vis++) {
            int i = locked[pageStart + vis];
            int col = vis % 2;
            int row = vis / 2;
            Rectangle kr = { p.x + 20.0f + col * (cardW + 12.0f), cardTop + row * rowHeight, cardW, 46.0f };
            int costGold = 300, elem = 0, costStones = 6;
            VoHocSetId setId = VH_SET_NONE;
            const char *skName = GetRegisteredSkillName(i);
            VoHoc_GetSkillUnlockCost(skName, prof->skillUnlocked, total, &costGold, &elem, &costStones, &setId);
            bool hasScroll = (setId > VH_SET_NONE && setId < PROFILE_MAX_SETS && prof->setScrolls[setId] > 0);
            const char *disp = SkillDisplayNameVN(i);
            const char *lbl = hasScroll
                ? TextFormat("Học: %s (1 Tàn Quyển)", disp)
                : TextFormat("Học: %s (%d Vàng + %d Thạch)", disp, costGold, costStones);
            if (WuxiaUI_DrawButton(kr, lbl, WUXIA_GOLD, false, 12.5f)) {
                if (hasScroll) {
                    prof->setScrolls[setId]--;
                    PlayerProfile_UnlockSkill(i);
                    PlayerProfile_SaveGlobal();
                } else if (prof->gold >= costGold && prof->elementalStones[elem] >= costStones) {
                    prof->gold -= costGold;
                    prof->elementalStones[elem] -= costStones;
                    PlayerProfile_UnlockSkill(i);
                    PlayerProfile_SaveGlobal();
                }
            }
        }
        if (lockedCount == 0) {
            WuxiaUI_DrawText("Đã mở khóa toàn bộ Võ Học trong mục này!", p.x + 24.0f, cardTop + 10.0f, 15.5f, WUXIA_JADE);
        }

        // Alchemy / Potion Counter
        WuxiaUI_DrawSectionHeader(p.x + 20.0f, p.y + 320.0f, p.width - 40.0f,
                                  TextFormat("LUYỆN ĐAN DƯỢC (Linh Thảo: %d  ·  Hoàng Thổ Khoáng: %d)",
                                             prof->herbs, prof->elementalStones[3]));
        struct { const char *lbl; PotionType type; int gold; int herbs; int stone; Color col; } pots[5] = {
            { "Hồi Sinh (40V/2Thảo)", POTION_HEAL_HP, 40, 2, 0, WUXIA_CRIMSON },
            { "Tụ Khí Dịch (40V/2Thảo)", POTION_RESTORE_MANA, 40, 2, 0, WUXIA_AZURE },
            { "Hộ Thể (100V+1K)", POTION_EARTH_MIGHT, 100, 0, 1, WUXIA_GOLD },
            { "Ngộ Đạo x2 (120V+1K)", POTION_SKILL_XP_BOOST, 120, 0, 1, WUXIA_JADE },
            { "Tụ Khí Đan (80V/2Thảo)", POTION_QI_ELIXIR, 80, 2, 0, (Color){ 115, 245, 205, 255 } },
        };
        float potW = (p.width - 80.0f) / 5.0f;
        for (int k = 0; k < 5; k++) {
            Rectangle pr = { p.x + 20.0f + k * (potW + 10.0f), p.y + 344.0f, potW, 48.0f };
            const char *btnLbl = TextFormat("%s [%d]", pots[k].lbl, prof->potions[pots[k].type]);
            if (WuxiaUI_DrawButton(pr, btnLbl, pots[k].col, false, 10.5f)) {
                if (pots[k].herbs > 0 && prof->herbs >= pots[k].herbs) {
                    prof->herbs -= pots[k].herbs;
                    PlayerProfile_AddPotion(pots[k].type, 1);
                    PlayerProfile_SaveGlobal();
                } else if (prof->gold >= pots[k].gold && prof->elementalStones[3] >= pots[k].stone) {
                    prof->gold -= pots[k].gold;
                    prof->elementalStones[3] -= pots[k].stone;
                    PlayerProfile_AddPotion(pots[k].type, 1);
                    PlayerProfile_SaveGlobal();
                }
            }
        }

        int totalStones = 0;
        for (int e = 0; e < 5; e++) totalStones += prof->elementalStones[e];
        if (WuxiaUI_DrawButton((Rectangle){ p.x + 20.0f, p.y + 408.0f, p.width - 40.0f, 44.0f },
                               TextFormat("Luyện 2 Linh Thạch → +1 Lệnh Bài & +80 Điểm Dã Tẩu (Đang có: %d)", totalStones),
                               WUXIA_AZURE, false, 13.0f)) {
            if (totalStones >= 2) {
                int need = 2;
                for (int e = 0; e < 5 && need > 0; e++) {
                    while (prof->elementalStones[e] > 0 && need > 0) {
                        prof->elementalStones[e]--;
                        need--;
                    }
                }
                prof->daTauTokens += 1;
                prof->daTauPoints += 80;
                PlayerProfile_SaveGlobal();
            }
        }

        PlayerWardrobe *pwrd = Wardrobe_GetGlobalPlayer();
        int lockedIdx = -1;
        for (int w = 0; w < Wardrobe_GetCatalogCount(); w++) {
            const WardrobeCatalogItem *it = Wardrobe_GetCatalogItemByIndex(w);
            if (it && !PlayerWardrobe_HasItem(pwrd, it->id)) { lockedIdx = w; break; }
        }
        if (lockedIdx >= 0) {
            const WardrobeCatalogItem *it = Wardrobe_GetCatalogItemByIndex(lockedIdx);
            Rectangle wr = { p.x + 20.0f, p.y + 464.0f, p.width - 40.0f, 50.0f };
            const char *wlbl = TextFormat("Đổi Trang Bị Mới: %s (150 Vàng + 30 Điểm)", it->name);
            if (WuxiaUI_DrawButton(wr, wlbl, WUXIA_GOLD, false, 14.0f)) {
                if (prof->gold >= 150 && prof->daTauPoints >= 30) {
                    prof->gold -= 150;
                    prof->daTauPoints -= 30;
                    PlayerWardrobe_UnlockItem(pwrd, it->id);
                    Wardrobe_SaveGlobal();
                    PlayerProfile_SaveGlobal();
                }
            }
        }
    }
}

UIHubAction UI_Hub_UpdateDrawMain(int *outParam, char *joinCodeBuf, int joinCodeMax, const char *statusMsg) {
    if (outParam) *outParam = 0;
    WuxiaUI_BeginFrame(UI_IsTouchControlsEnabled());
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float sw = ctx->screenW;
    float sh = ctx->screenH;
    PlayerProfile *prof = PlayerProfile_GetGlobal();

    if (UI_Hub_IsModalOpen()) {
        ClearBackground((Color){ 10, 12, 18, 255 });
        if (UI_Wardrobe_IsOpen())   // main-menu path never reaches main.c's topmost overlay draw
            UI_Wardrobe_UpdateDraw(Wardrobe_GetGlobalPlayer(), Wardrobe_GetGlobalModularInstance(), GetFrameTime());
        else
            UI_Hub_UpdateDrawModal();
        return UI_HUB_ACT_NONE;
    }

    if (IsKeyPressed(KEY_B)) {
        UI_Wardrobe_Open(Wardrobe_GetGlobalPlayer(), Wardrobe_GetGlobalModularInstance());
        return UI_HUB_ACT_NONE;
    }

    ClearBackground((Color){ 9, 11, 16, 255 });

    // Subtle atmospheric ink-wash backdrop gradient
    DrawRectangleGradientV(0, 0, (int)sw, (int)sh, (Color){ 16, 20, 30, 255 }, (Color){ 8, 10, 15, 255 });

    // --- LEFT STAGE: Journey & Open World destinations ---
    float drawerW = fminf(470.0f, sw * 0.44f);
    float leftW   = sw - drawerW - 56.0f;
    float leftX   = 28.0f;

    WuxiaUI_DrawDiamond((Vector2){ leftX + 12.0f, 34.0f }, 8.0f, WUXIA_GOLD, WUXIA_GOLD_BRIGHT);
    WuxiaUI_DrawTextTitle("NGŨ HÀNH TỶ VÕ", leftX + 30.0f, 16.0f, 32.0f, WUXIA_GOLD_BRIGHT);
    WuxiaUI_DrawText("Giang Hồ Kiếm Hiệp · Ngũ Hành Tương Sinh Tương Khắc",
                     leftX + 32.0f, 52.0f, 13.5f, WUXIA_TEXT_MUTED);
    WuxiaUI_DrawSpecularRule(leftX, 76.0f, leftW, WUXIA_GOLD, true);

    const bool compact = leftW < 410.0f || sh < 610.0f;
    const float journeyHeaderY = fmaxf(92.0f, ctx->safeRect.y);
    WuxiaUI_DrawSectionHeader(leftX, journeyHeaderY, leftW, "NHẬP GIANG HỒ");
    const StoryQuestDef *activeQ = OWStory_GetActiveQuest();
    bool isFresh = (prof->currentStoryQuestId == 0 && prof->cultivationRealm == CULT_PHAM_NHAN &&
                    prof->cultivationQi == 0u);
    const char *heroTitle = isFresh
        ? "NHẬP GIANG HỒ — KHỞI ĐẦU VÔ DANH (BẠCH KHÊ THÔN)"
        : TextFormat("TIẾP TỤC HÀNH TRÌNH · %s", activeQ ? activeQ->titleVN : "Tự Do Ngao Du");
    const char *heroSub = isFresh
        ? "Bắt đầu từ một kẻ vô danh tại thôn nhỏ Sông Quao · Luyện nội công, học võ học, giải mã Ngũ Hành Mật Ấn"
        : TextFormat("Cảnh Giới: %s · Võ Học: %d chiêu · %s",
                     OWCultivation_GetRealmName((int)prof->cultivationRealm),
                     PlayerProfile_CountUnlockedSkills(),
                     activeQ ? activeQ->objectiveTextVN : "Đã hoàn thành chính truyện");

    const float resetW = fminf(138.0f, leftW * 0.40f);
    Rectangle journeyBtn = { leftX, journeyHeaderY + 26.0f, leftW - resetW - 8.0f, compact ? 46.0f : 76.0f };
    bool playJourney = compact
        ? WuxiaUI_DrawButton(journeyBtn, isFresh ? "Khởi đầu" : "Tiếp tục", WUXIA_GOLD_BRIGHT, true, 12.0f)
        : WuxiaUI_DrawFeatureTile(journeyBtn, WUXIA_ICON_COMPASS, heroTitle, heroSub,
                                  "ENTER", WUXIA_GOLD_BRIGHT, true, false);
    if (playJourney) {
        int startRealm = (prof->lastRealmId >= 0 && prof->lastRealmId < 5) ? prof->lastRealmId : 1;
        if (isFresh) startRealm = 1; // Bạch Khê Thôn (Sông Quao)
        if (outParam) *outParam = startRealm;
        return UI_HUB_ACT_EXPLORE_REALM;
    }

    Rectangle resetBtn = { leftX + leftW - resetW, journeyBtn.y, resetW, journeyBtn.height };
    const char *resetLabel = s_confirmNewJourney ? "Xác nhận?" : (compact ? "Tạo mới" : "Hành Trình\nMới (Vô Danh)");
    if (WuxiaUI_DrawButton(resetBtn, resetLabel,
                           s_confirmNewJourney ? WUXIA_CRIMSON : WUXIA_TEXT_MUTED,
                           s_confirmNewJourney, 12.0f)) {
        if (s_confirmNewJourney) {
            PlayerProfile_ResetNewJourney();
            s_confirmNewJourney = false;
            if (outParam) *outParam = 1;
            return UI_HUB_ACT_EXPLORE_REALM;
        } else {
            s_confirmNewJourney = true;
        }
    }

    const float realmHeaderY = journeyBtn.y + journeyBtn.height + 14.0f;
    WuxiaUI_DrawSectionHeader(leftX, realmHeaderY, leftW, "DU NGOẠN TỰ DO");
    const int realmOrder[] = { UI_HUB_LOCATION_LAM_KINH, UI_HUB_LOCATION_LAM_KINH_CITADEL, UI_HUB_LOCATION_NUI_MAT_RONG, UI_HUB_LOCATION_CO_LOA, UI_HUB_LOCATION_DO_BAN, UI_HUB_LOCATION_GIA_DINH, UI_HUB_LOCATION_HO_CITADEL, 1, 3, 0, 2, 4 };
    const int realmCount = (int)(sizeof(realmOrder) / sizeof(realmOrder[0]));
    const float realmY = realmHeaderY + 26.0f;
    const float realmGap = compact ? 5.0f : 8.0f;
    const float realmAvailableH = sh - realmY - 64.0f;
    const int realmColumns = leftW >= 225.0f && realmAvailableH < realmCount * 27.0f ? 2 : 1;
    const int realmRows = (realmCount + realmColumns - 1) / realmColumns;
    const float realmH = fminf(68.0f, (realmAvailableH - (realmRows - 1) * realmGap) / realmRows);
    const float realmW = (leftW - (realmColumns - 1) * realmGap) / realmColumns;
    for (int idx = 0; idx < realmCount; idx++) {
        if (realmH < 18.0f) break;
        int r = realmOrder[idx];
        Rectangle btn = { leftX + (idx % realmColumns) * (realmW + realmGap),
                          realmY + (idx / realmColumns) * (realmH + realmGap), realmW, realmH };
        bool playRealm = compact || realmColumns > 1 || realmH < 44.0f
            ? WuxiaUI_DrawButton(btn, kRealmShortNames[r], kRealmColors[r], r == prof->lastRealmId, 13.0f)
            : WuxiaUI_DrawFeatureTile(btn, WUXIA_ICON_COMPASS, kRealmNames[r], kRealmSubtitles[r],
                                      NULL, kRealmColors[r], r == prof->lastRealmId, false);
        if (playRealm) {
            s_confirmNewJourney = false;
            if (outParam) *outParam = r;
            return UI_HUB_ACT_EXPLORE_REALM;
        }
    }

    // Bottom-left Dev Tools
    if (WuxiaUI_DrawIconPill((Rectangle){ leftX, sh - 52.0f, 180.0f, 34.0f },
                             WUXIA_ICON_GEAR, "Skill Sandbox", NULL, WUXIA_TEXT_MUTED, false)) {
        return UI_HUB_ACT_SANDBOX;
    }
    if (WuxiaUI_DrawIconPill((Rectangle){ leftX + 192.0f, sh - 52.0f, 170.0f, 34.0f },
                             WUXIA_ICON_SPARK_EVENT, "VFX Tester", NULL, WUXIA_TEXT_MUTED, false)) {
        return UI_HUB_ACT_VFX_TESTER;
    }

    // --- RIGHT DRAWER ("Where Winds Meet" Character & Mode Drawer) ---
    Rectangle drawer = { sw - drawerW - 18.0f, 16.0f, drawerW, sh - 32.0f };
    WuxiaUI_DrawPanel(drawer, WUXIA_GOLD, true);

    float dx = drawer.x + 20.0f;
    float dw = drawer.width - 40.0f;
    float dy = drawer.y + 18.0f;

    // Profile Header Card (like Image 1 top block)
    Rectangle avatarBox = { dx, dy, 62.0f, 62.0f };
    DrawRectangleRec(avatarBox, (Color){ 24, 28, 40, 240 });
    DrawRectangleLinesEx(avatarBox, 1.5f, WUXIA_GOLD);
    const PlayerWardrobe *pwrd = Wardrobe_GetGlobalPlayer();
    bool hasSword = pwrd && PlayerWardrobe_GetCombatStance(pwrd) == COMBAT_STANCE_SWORD;
    WuxiaUI_DrawIcon(hasSword ? WUXIA_ICON_SWORD : WUXIA_ICON_FIST,
                     (Vector2){ avatarBox.x + 31.0f, avatarBox.y + 31.0f }, 19.0f, WUXIA_GOLD_BRIGHT);

    WuxiaUI_DrawTextTitle(TextFormat("Hiệp Khách · %s", OWCultivation_GetRealmName((int)prof->cultivationRealm)),
                          dx + 76.0f, dy + 2.0f, 18.5f, WUXIA_TEXT_PRIMARY);
    WuxiaUI_DrawText(TextFormat("%s  ·  Võ Học: %d chiêu",
                                hasSword ? "Thế Võ: Kiếm Pháp" : "Thế Võ: Quyền Cước",
                                PlayerProfile_CountUnlockedSkills()),
                     dx + 76.0f, dy + 26.0f, 12.0f, WUXIA_JADE);
    WuxiaUI_DrawText(TextFormat("Vàng: %d  ·  Chân Khí: %u  ·  Dã Tẩu: %d",
                                prof->gold, prof->cultivationQi, prof->daTauStreak),
                     dx + 76.0f, dy + 44.0f, 12.0f, WUXIA_GOLD_BRIGHT);

    dy += 74.0f;
    WuxiaUI_DrawSpecularRule(dx, dy, dw, WUXIA_GOLD, true);
    dy += 14.0f;

    // Section: Nhân Vật & Võ Học
    WuxiaUI_DrawSectionHeader(dx, dy, dw, "Nhân Vật & Chuẩn Bị");
    dy += 24.0f;
    float tileW3 = (dw - 16.0f) / 3.0f;
    if (WuxiaUI_DrawFeatureTile((Rectangle){ dx, dy, tileW3, 74.0f },
                                WUXIA_ICON_SCROLL, "Võ Học", NULL, "TAB", WUXIA_GOLD, true, false)) {
        UI_Hub_OpenModal(0);
        return UI_HUB_ACT_NONE;
    }
    if (WuxiaUI_DrawFeatureTile((Rectangle){ dx + tileW3 + 8.0f, dy, tileW3, 74.0f },
                                WUXIA_ICON_BAG, "Tủ Đồ 3D", NULL, "B", WUXIA_AZURE, false, false)) {
        UI_Wardrobe_Open(Wardrobe_GetGlobalPlayer(), Wardrobe_GetGlobalModularInstance());
        return UI_HUB_ACT_NONE;
    }
    if (WuxiaUI_DrawFeatureTile((Rectangle){ dx + (tileW3 + 8.0f) * 2.0f, dy, tileW3, 74.0f },
                                WUXIA_ICON_SPARK_EVENT, "Nội Công", NULL, "C", WUXIA_JADE, false, false)) {
        UI_Hub_OpenModal(1);
        return UI_HUB_ACT_NONE;
    }
    dy += 90.0f;

    // Section: Đấu Trường Công Bằng (PvP)
    WuxiaUI_DrawSectionHeader(dx, dy, dw, "Đấu Trường Hộ Pháp (PvP Công Bằng)");
    dy += 24.0f;
    float tileW2 = (dw - 10.0f) * 0.5f;
    if (WuxiaUI_DrawFeatureTile((Rectangle){ dx, dy, tileW2, 82.0f },
                                WUXIA_ICON_CROSSED_SWORDS, "Đấu 1 vs 1", "Song Linh Hộ Pháp",
                                NULL, WUXIA_GOLD, true, false)) {
        return UI_HUB_ACT_PVP_1V1;
    }
    if (WuxiaUI_DrawFeatureTile((Rectangle){ dx + tileW2 + 10.0f, dy, tileW2, 82.0f },
                                WUXIA_ICON_CROSSED_SWORDS, "Đấu 2 vs 2", "Tổ Đội Tranh Trụ",
                                NULL, WUXIA_CRIMSON, false, false)) {
        return UI_HUB_ACT_PVP_2V2;
    }
    dy += 98.0f;

    // Section: Chơi Online (EOS P2P)
    WuxiaUI_DrawSectionHeader(dx, dy, dw, "Đồng Đạo Giang Hồ (Online EOS P2P)");
    dy += 24.0f;
    bool onlineUp = Net_OnlineAvailable();
    if (WuxiaUI_DrawFeatureTile((Rectangle){ dx, dy, tileW2, 68.0f },
                                WUXIA_ICON_SPARK_EVENT, "Tạo Phòng", "Mời bạn qua mã",
                                NULL, WUXIA_AZURE, false, !onlineUp)) {
        return UI_HUB_ACT_HOST_ONLINE;
    }
    if (WuxiaUI_DrawFeatureTile((Rectangle){ dx + tileW2 + 10.0f, dy, tileW2, 68.0f },
                                WUXIA_ICON_CHAT, "Vào Phòng", "Nhập mã phòng",
                                NULL, WUXIA_JADE, false, !onlineUp)) {
        s_joinBoxOpen = !s_joinBoxOpen;
    }
    dy += 80.0f;

    if (s_joinBoxOpen && joinCodeBuf != NULL) {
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
        Rectangle jb = { dx, dy, dw - 86.0f, 42.0f };
        DrawRectangleRec(jb, (Color){ 16, 18, 28, 255 });
        DrawRectangleLinesEx(jb, 1.5f, WUXIA_GOLD);
        WuxiaUI_DrawText(TextFormat("Mã phòng: %s_", joinCodeBuf), jb.x + 12.0f, jb.y + 12.0f, 15.0f, WUXIA_GOLD_BRIGHT);
        if (WuxiaUI_DrawButton((Rectangle){ dx + dw - 78.0f, dy, 78.0f, 42.0f }, "VÀO", WUXIA_JADE, len >= 3, 14.0f)) {
            if (len >= 3) return UI_HUB_ACT_JOIN_ONLINE;
        }
        if (IsKeyPressed(KEY_ENTER) && len >= 3) return UI_HUB_ACT_JOIN_ONLINE;
        dy += 52.0f;
    }

    if (statusMsg && statusMsg[0] != '\0') {
        WuxiaUI_DrawTextWrapped(statusMsg, (Rectangle){ dx, dy, dw, 48.0f }, 13.0f, WUXIA_CRIMSON, 4.0f);
    }

    // Bottom of right-hand drawer: Exit Game button
    Rectangle exitBtn = { dx, drawer.y + drawer.height - 52.0f, dw, 36.0f };
    if (WuxiaUI_DrawIconPill(exitBtn, WUXIA_ICON_CLOSE, "Thoát Game",
                             ctx->isTouchMode ? NULL : "ESC", WUXIA_CRIMSON, false)) {
        return UI_HUB_ACT_EXIT;
    }

    return UI_HUB_ACT_NONE;
}
