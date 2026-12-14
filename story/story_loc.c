// story/story_loc.c
// Data-driven, post-release hot-patchable localization table (UTF-8 TSV).

#include "story/story_loc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char key[STORY_LOC_KEY_LEN];
    char speaker[STORY_LOC_SPEAKER_LEN];
    char text[STORY_LOC_TEXT_LEN];
} StoryLocEntry;

static StoryLocEntry s_entries[STORY_LOC_MAX_ENTRIES];
static int s_count = 0;
static char s_lang[16] = "vi";
static bool s_initialized = false;

static int FindKeyIndex(const char *key)
{
    if (!key || !key[0]) return -1;
    for (int i = 0; i < s_count; ++i) {
        if (strcmp(s_entries[i].key, key) == 0) return i;
    }
    return -1;
}

static void TrimTrailingNewline(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r')) {
        s[--n] = '\0';
    }
}

int StoryLoc_LoadTsvFile(const char *path)
{
    if (!path || !path[0]) return 0;
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;

    char line[STORY_LOC_KEY_LEN + STORY_LOC_SPEAKER_LEN + STORY_LOC_TEXT_LEN + 32];
    int loaded = 0;
    while (fgets(line, sizeof(line), fp)) {
        TrimTrailingNewline(line);
        // Skip UTF-8 BOM on first line if present
        char *p = line;
        if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) {
            p += 3;
        }
        if (p[0] == '\0' || p[0] == '#') continue;

        char *tab1 = strchr(p, '\t');
        if (!tab1) continue;
        *tab1 = '\0';
        const char *key = p;
        if (!key[0]) continue;

        const char *speaker = "";
        const char *text = tab1 + 1;
        char *tab2 = strchr(tab1 + 1, '\t');
        if (tab2) {
            *tab2 = '\0';
            speaker = tab1 + 1;
            text = tab2 + 1;
        }

        int idx = FindKeyIndex(key);
        if (idx < 0) {
            if (s_count >= STORY_LOC_MAX_ENTRIES) continue;
            idx = s_count++;
            snprintf(s_entries[idx].key, sizeof(s_entries[idx].key), "%s", key);
        }
        snprintf(s_entries[idx].speaker, sizeof(s_entries[idx].speaker), "%s", speaker);
        snprintf(s_entries[idx].text, sizeof(s_entries[idx].text), "%s", text);
        loaded++;
    }
    fclose(fp);
    return loaded;
}

bool StoryLoc_Reload(void)
{
    s_count = 0;
    static const char *const kTables[] = {
        "book01_dialogue.tsv",
        "book01_ui.tsv",
        "book02_dialogue.tsv",
        "book02_ui.tsv",
    };
    char path[256];
    // 1. Base language pack under assets/story/loc/<lang>/
    for (size_t i = 0; i < sizeof(kTables) / sizeof(kTables[0]); ++i) {
        snprintf(path, sizeof(path), "assets/story/loc/%s/%s", s_lang, kTables[i]);
        StoryLoc_LoadTsvFile(path);
    }
    // 2. Post-release hot-patch overlay under assets/story/patches/<lang>/
    for (size_t i = 0; i < sizeof(kTables) / sizeof(kTables[0]); ++i) {
        snprintf(path, sizeof(path), "assets/story/patches/%s/%s", s_lang, kTables[i]);
        StoryLoc_LoadTsvFile(path);
    }
    snprintf(path, sizeof(path), "assets/story/patches/%s/hotfix.tsv", s_lang);
    StoryLoc_LoadTsvFile(path);
    return true;
}

bool StoryLoc_Init(const char *langCode)
{
    const char *chosen = langCode;
    if (!chosen || !chosen[0]) {
        const char *env = getenv("WUXING_LANG");
        chosen = (env && env[0]) ? env : "vi";
    }
    snprintf(s_lang, sizeof(s_lang), "%s", chosen);
    s_initialized = true;
    return StoryLoc_Reload();
}

void StoryLoc_Shutdown(void)
{
    s_count = 0;
    s_initialized = false;
}

bool StoryLoc_SetLanguage(const char *langCode)
{
    if (!langCode || !langCode[0]) return false;
    snprintf(s_lang, sizeof(s_lang), "%s", langCode);
    s_initialized = true;
    return StoryLoc_Reload();
}

const char *StoryLoc_GetLanguage(void)
{
    return s_lang;
}

const char *StoryLoc_GetLine(const char *key,
                             const char **outSpeaker,
                             const char *fallbackSpeaker,
                             const char *fallbackText)
{
    if (!s_initialized) StoryLoc_Init(NULL);
    const int idx = FindKeyIndex(key);
    if (idx >= 0) {
        if (outSpeaker) {
            *outSpeaker = s_entries[idx].speaker[0] ? s_entries[idx].speaker : fallbackSpeaker;
        }
        return s_entries[idx].text[0] ? s_entries[idx].text : (fallbackText ? fallbackText : "");
    }
    if (outSpeaker) *outSpeaker = fallbackSpeaker;
    return fallbackText ? fallbackText : "";
}

const char *StoryLoc_GetString(const char *key, const char *fallback)
{
    return StoryLoc_GetLine(key, NULL, NULL, fallback);
}

int StoryLoc_GetEntryCount(void)
{
    return s_count;
}
