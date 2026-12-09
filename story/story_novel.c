// story/story_novel.c
// Serialized Long-Form Novel & Narrative Management Module ("Sơn Hà Dị Truyện").
// Strict C99, zero external dependencies, pure logic/data layer.
#include "story/story_novel.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STORY_MAX_INCLUDE_DEPTH 4
#define STORY_LINE_BUF_CAP      2048

typedef enum {
    BLK_NONE = 0,
    BLK_NOVEL,
    BLK_BOOK,
    BLK_CHAPTER,
    BLK_EPISODE,
    BLK_CHARACTER,
    BLK_LOCATION,
    BLK_MYSTERY,
    BLK_MEMORY,
    BLK_BEAT
} ManifestBlockType;

static bool               s_loaded = false;
static char               s_rootDir[STORY_PATH_LEN] = { 0 };
static StoryNovelMeta     s_meta = { 0 };

static StoryBook          s_books[STORY_MAX_BOOKS];
static int                s_bookCount = 0;

static StoryChapter       s_chapters[STORY_MAX_CHAPTERS];
static int                s_chapterCount = 0;

static StoryEpisode       s_episodes[STORY_MAX_EPISODES];
static int                s_episodeCount = 0;

static StoryCharacter     s_characters[STORY_MAX_CHARACTERS];
static int                s_characterCount = 0;

static StoryLocation      s_locations[STORY_MAX_LOCATIONS];
static int                s_locationCount = 0;

static StoryMystery       s_mysteries[STORY_MAX_MYSTERIES];
static int                s_mysteryCount = 0;

static StoryMemoryEntry   s_memories[STORY_MAX_MEMORIES];
static int                s_memoryCount = 0;

static StoryBeat          s_beats[STORY_MAX_BEATS];
static int                s_beatCount = 0;

static StoryEpisodeText   s_epText = { .episodeIndex = -1 };
static StoryProgressState s_progress = { 0 };

// -----------------------------------------------------------------------------
// Bounded String & Bitset Utilities
// -----------------------------------------------------------------------------

static void CopyStr(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t i = 0;
    for (; i + 1 < cap && src[i] != '\0'; ++i) {
        dst[i] = src[i];
    }
    dst[i] = '\0';
}

static char *TrimInPlace(char *s) {
    if (!s) return s;
    // Strip UTF-8 BOM if present at start
    if ((unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) {
        s += 3;
    }
    while (*s && (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')) s++;
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
    return s;
}

static bool StrEqIgnoreCase(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static void ExtractDirName(const char *path, char *outDir, size_t cap) {
    if (!path || !outDir || cap == 0) return;
    const char *slash = strrchr(path, '/');
    const char *bslash = strrchr(path, '\\');
    if (bslash && (!slash || bslash > slash)) slash = bslash;
    if (!slash) {
        CopyStr(outDir, cap, ".");
        return;
    }
    size_t n = (size_t)(slash - path);
    if (n >= cap) n = cap - 1;
    memcpy(outDir, path, n);
    outDir[n] = '\0';
}

static void JoinPath(const char *baseDir, const char *rel, char *out, size_t cap) {
    if (!out || cap == 0) return;
    if (!rel || rel[0] == '\0') {
        out[0] = '\0';
        return;
    }
    if (rel[0] == '/' || !baseDir || baseDir[0] == '\0' || strcmp(baseDir, ".") == 0) {
        CopyStr(out, cap, rel);
        return;
    }
    snprintf(out, cap, "%s/%s", baseDir, rel);
}

static bool BitTest(const uint32_t *words, int wordCount, int bit) {
    if (!words || bit < 0) return false;
    int w = bit / 32;
    if (w >= wordCount) return false;
    return (words[w] & (1u << (bit & 31))) != 0u;
}

static void BitSet(uint32_t *words, int wordCount, int bit) {
    if (!words || bit < 0) return;
    int w = bit / 32;
    if (w >= wordCount) return;
    words[w] |= (1u << (bit & 31));
}

static void BitClear(uint32_t *words, int wordCount, int bit) {
    if (!words || bit < 0) return;
    int w = bit / 32;
    if (w >= wordCount) return;
    words[w] &= ~(1u << (bit & 31));
}

static bool ParseBool(const char *v) {
    return StrEqIgnoreCase(v, "true") || StrEqIgnoreCase(v, "1") || StrEqIgnoreCase(v, "yes");
}

static StoryEpisodeStatus ParseEpisodeStatus(const char *v) {
    if (StrEqIgnoreCase(v, "published")) return STORY_EP_PUBLISHED;
    if (StrEqIgnoreCase(v, "teaser")) return STORY_EP_TEASER;
    return STORY_EP_DRAFT;
}

static StoryTimeOfDay ParseTimeOfDay(const char *v) {
    if (StrEqIgnoreCase(v, "dawn")) return STORY_TIME_DAWN;
    if (StrEqIgnoreCase(v, "morning")) return STORY_TIME_MORNING;
    if (StrEqIgnoreCase(v, "noon")) return STORY_TIME_NOON;
    if (StrEqIgnoreCase(v, "afternoon")) return STORY_TIME_AFTERNOON;
    if (StrEqIgnoreCase(v, "dusk")) return STORY_TIME_DUSK;
    if (StrEqIgnoreCase(v, "night")) return STORY_TIME_NIGHT;
    if (StrEqIgnoreCase(v, "midnight")) return STORY_TIME_MIDNIGHT;
    return STORY_TIME_ANY;
}

static StoryBeatKind ParseBeatKind(const char *v) {
    if (StrEqIgnoreCase(v, "talk")) return STORY_BEAT_TALK;
    if (StrEqIgnoreCase(v, "train")) return STORY_BEAT_TRAIN;
    if (StrEqIgnoreCase(v, "gather")) return STORY_BEAT_GATHER;
    if (StrEqIgnoreCase(v, "explore")) return STORY_BEAT_EXPLORE;
    if (StrEqIgnoreCase(v, "investigate")) return STORY_BEAT_INVESTIGATE;
    if (StrEqIgnoreCase(v, "combat")) return STORY_BEAT_COMBAT;
    if (StrEqIgnoreCase(v, "cutscene")) return STORY_BEAT_CUTSCENE;
    if (StrEqIgnoreCase(v, "ritual")) return STORY_BEAT_RITUAL;
    return STORY_BEAT_TALK;
}

static StoryCharacterStatus ParseCharStatus(const char *v) {
    if (StrEqIgnoreCase(v, "spirit")) return STORY_CHAR_SPIRIT;
    if (StrEqIgnoreCase(v, "missing")) return STORY_CHAR_MISSING;
    if (StrEqIgnoreCase(v, "forgotten")) return STORY_CHAR_FORGOTTEN;
    if (StrEqIgnoreCase(v, "deceased")) return STORY_CHAR_DECEASED;
    if (StrEqIgnoreCase(v, "unknown")) return STORY_CHAR_UNKNOWN;
    return STORY_CHAR_ALIVE;
}

static StoryMemoryState ParseMemoryState(const char *v) {
    if (StrEqIgnoreCase(v, "fading")) return STORY_MEM_FADING;
    if (StrEqIgnoreCase(v, "erased")) return STORY_MEM_ERASED;
    return STORY_MEM_INTACT;
}

static StoryMysteryStatus ParseMysteryStatus(const char *v) {
    if (StrEqIgnoreCase(v, "clue_found") || StrEqIgnoreCase(v, "clue")) return STORY_MYSTERY_CLUE_FOUND;
    if (StrEqIgnoreCase(v, "solved")) return STORY_MYSTERY_SOLVED;
    return STORY_MYSTERY_OPEN;
}

// -----------------------------------------------------------------------------
// Manifest Parser (supports recursive `include = <relpath>`)
// -----------------------------------------------------------------------------

static bool ParseManifestFile(const char *filePath, int depth) {
    if (!filePath || depth > STORY_MAX_INCLUDE_DEPTH) return false;
    FILE *fp = fopen(filePath, "rb");
    if (!fp) return false;

    char fileDir[STORY_PATH_LEN];
    ExtractDirName(filePath, fileDir, sizeof(fileDir));

    ManifestBlockType blk = BLK_NONE;
    int curIdx = -1;
    char lineBuf[STORY_LINE_BUF_CAP];

    while (fgets(lineBuf, (int)sizeof(lineBuf), fp) != NULL) {
        char *line = TrimInPlace(lineBuf);
        if (line[0] == '\0' || line[0] == '#' || line[0] == ';') continue;

        // Section header: [BOOK], [CHAPTER], [EPISODE], [CHARACTER], ...
        if (line[0] == '[') {
            char *end = strchr(line, ']');
            if (!end) continue;
            *end = '\0';
            char *tag = TrimInPlace(line + 1);
            curIdx = -1;

            if (StrEqIgnoreCase(tag, "NOVEL")) {
                blk = BLK_NOVEL;
            } else if (StrEqIgnoreCase(tag, "BOOK")) {
                blk = BLK_BOOK;
                if (s_bookCount < STORY_MAX_BOOKS) {
                    curIdx = s_bookCount++;
                    memset(&s_books[curIdx], 0, sizeof(s_books[curIdx]));
                }
            } else if (StrEqIgnoreCase(tag, "CHAPTER")) {
                blk = BLK_CHAPTER;
                if (s_chapterCount < STORY_MAX_CHAPTERS) {
                    curIdx = s_chapterCount++;
                    memset(&s_chapters[curIdx], 0, sizeof(s_chapters[curIdx]));
                }
            } else if (StrEqIgnoreCase(tag, "EPISODE")) {
                blk = BLK_EPISODE;
                if (s_episodeCount < STORY_MAX_EPISODES) {
                    curIdx = s_episodeCount++;
                    memset(&s_episodes[curIdx], 0, sizeof(s_episodes[curIdx]));
                    s_episodes[curIdx].index = curIdx;
                    s_episodes[curIdx].status = STORY_EP_DRAFT;
                }
            } else if (StrEqIgnoreCase(tag, "CHARACTER")) {
                blk = BLK_CHARACTER;
                if (s_characterCount < STORY_MAX_CHARACTERS) {
                    curIdx = s_characterCount++;
                    memset(&s_characters[curIdx], 0, sizeof(s_characters[curIdx]));
                }
            } else if (StrEqIgnoreCase(tag, "LOCATION")) {
                blk = BLK_LOCATION;
                if (s_locationCount < STORY_MAX_LOCATIONS) {
                    curIdx = s_locationCount++;
                    memset(&s_locations[curIdx], 0, sizeof(s_locations[curIdx]));
                }
            } else if (StrEqIgnoreCase(tag, "MYSTERY")) {
                blk = BLK_MYSTERY;
                if (s_mysteryCount < STORY_MAX_MYSTERIES) {
                    curIdx = s_mysteryCount++;
                    memset(&s_mysteries[curIdx], 0, sizeof(s_mysteries[curIdx]));
                    s_mysteries[curIdx].index = curIdx;
                }
            } else if (StrEqIgnoreCase(tag, "MEMORY")) {
                blk = BLK_MEMORY;
                if (s_memoryCount < STORY_MAX_MEMORIES) {
                    curIdx = s_memoryCount++;
                    memset(&s_memories[curIdx], 0, sizeof(s_memories[curIdx]));
                    s_memories[curIdx].index = curIdx;
                }
            } else if (StrEqIgnoreCase(tag, "BEAT")) {
                blk = BLK_BEAT;
                if (s_beatCount < STORY_MAX_BEATS) {
                    curIdx = s_beatCount++;
                    memset(&s_beats[curIdx], 0, sizeof(s_beats[curIdx]));
                    s_beats[curIdx].index = curIdx;
                    s_beats[curIdx].setFlagBit = -1;
                    s_beats[curIdx].requireFlagBit = -1;
                    s_beats[curIdx].legacyQuestId = -1;
                }
            } else {
                blk = BLK_NONE;
            }
            continue;
        }

        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = TrimInPlace(line);
        char *val = TrimInPlace(eq + 1);

        // Top-level include directive: allows splitting novel into book01/book01.story, etc.
        if (StrEqIgnoreCase(key, "include")) {
            char incPath[STORY_PATH_LEN];
            JoinPath(fileDir, val, incPath, sizeof(incPath));
            if (!ParseManifestFile(incPath, depth + 1)) {
                fclose(fp);
                return false;
            }
            continue;
        }

        switch (blk) {
            case BLK_NOVEL:
                if (StrEqIgnoreCase(key, "title")) CopyStr(s_meta.title, sizeof(s_meta.title), val);
                else if (StrEqIgnoreCase(key, "subtitle")) CopyStr(s_meta.subtitle, sizeof(s_meta.subtitle), val);
                else if (StrEqIgnoreCase(key, "genre")) CopyStr(s_meta.genre, sizeof(s_meta.genre), val);
                else if (StrEqIgnoreCase(key, "version")) CopyStr(s_meta.version, sizeof(s_meta.version), val);
                break;

            case BLK_BOOK:
                if (curIdx < 0) break;
                if (StrEqIgnoreCase(key, "book")) s_books[curIdx].bookNum = atoi(val);
                else if (StrEqIgnoreCase(key, "id")) CopyStr(s_books[curIdx].id, sizeof(s_books[curIdx].id), val);
                else if (StrEqIgnoreCase(key, "title")) CopyStr(s_books[curIdx].title, sizeof(s_books[curIdx].title), val);
                else if (StrEqIgnoreCase(key, "theme")) CopyStr(s_books[curIdx].theme, sizeof(s_books[curIdx].theme), val);
                else if (StrEqIgnoreCase(key, "summary")) CopyStr(s_books[curIdx].summary, sizeof(s_books[curIdx].summary), val);
                break;

            case BLK_CHAPTER:
                if (curIdx < 0) break;
                if (StrEqIgnoreCase(key, "book")) s_chapters[curIdx].bookNum = atoi(val);
                else if (StrEqIgnoreCase(key, "chapter")) s_chapters[curIdx].chapterNum = atoi(val);
                else if (StrEqIgnoreCase(key, "id")) CopyStr(s_chapters[curIdx].id, sizeof(s_chapters[curIdx].id), val);
                else if (StrEqIgnoreCase(key, "title")) CopyStr(s_chapters[curIdx].title, sizeof(s_chapters[curIdx].title), val);
                else if (StrEqIgnoreCase(key, "map")) CopyStr(s_chapters[curIdx].primaryMapId, sizeof(s_chapters[curIdx].primaryMapId), val);
                else if (StrEqIgnoreCase(key, "summary")) CopyStr(s_chapters[curIdx].summary, sizeof(s_chapters[curIdx].summary), val);
                break;

            case BLK_EPISODE:
                if (curIdx < 0) break;
                if (StrEqIgnoreCase(key, "book")) s_episodes[curIdx].bookNum = atoi(val);
                else if (StrEqIgnoreCase(key, "chapter")) s_episodes[curIdx].chapterNum = atoi(val);
                else if (StrEqIgnoreCase(key, "episode")) s_episodes[curIdx].episodeNum = atoi(val);
                else if (StrEqIgnoreCase(key, "status")) s_episodes[curIdx].status = ParseEpisodeStatus(val);
                else if (StrEqIgnoreCase(key, "id")) CopyStr(s_episodes[curIdx].id, sizeof(s_episodes[curIdx].id), val);
                else if (StrEqIgnoreCase(key, "title")) CopyStr(s_episodes[curIdx].title, sizeof(s_episodes[curIdx].title), val);
                else if (StrEqIgnoreCase(key, "map")) CopyStr(s_episodes[curIdx].mapId, sizeof(s_episodes[curIdx].mapId), val);
                else if (StrEqIgnoreCase(key, "file")) CopyStr(s_episodes[curIdx].textPath, sizeof(s_episodes[curIdx].textPath), val);
                else if (StrEqIgnoreCase(key, "synopsis")) CopyStr(s_episodes[curIdx].synopsis, sizeof(s_episodes[curIdx].synopsis), val);
                else if (StrEqIgnoreCase(key, "sections")) s_episodes[curIdx].sectionCount = atoi(val);
                break;

            case BLK_CHARACTER:
                if (curIdx < 0) break;
                if (StrEqIgnoreCase(key, "id")) CopyStr(s_characters[curIdx].id, sizeof(s_characters[curIdx].id), val);
                else if (StrEqIgnoreCase(key, "name")) CopyStr(s_characters[curIdx].name, sizeof(s_characters[curIdx].name), val);
                else if (StrEqIgnoreCase(key, "role")) CopyStr(s_characters[curIdx].role, sizeof(s_characters[curIdx].role), val);
                else if (StrEqIgnoreCase(key, "faction")) CopyStr(s_characters[curIdx].faction, sizeof(s_characters[curIdx].faction), val);
                else if (StrEqIgnoreCase(key, "first_book")) s_characters[curIdx].firstBook = atoi(val);
                else if (StrEqIgnoreCase(key, "first_chapter")) s_characters[curIdx].firstChapter = atoi(val);
                else if (StrEqIgnoreCase(key, "first_episode")) s_characters[curIdx].firstEpisode = atoi(val);
                else if (StrEqIgnoreCase(key, "status")) s_characters[curIdx].defaultStatus = ParseCharStatus(val);
                else if (StrEqIgnoreCase(key, "memory_id")) CopyStr(s_characters[curIdx].memoryId, sizeof(s_characters[curIdx].memoryId), val);
                else if (StrEqIgnoreCase(key, "summary")) CopyStr(s_characters[curIdx].summary, sizeof(s_characters[curIdx].summary), val);
                break;

            case BLK_LOCATION:
                if (curIdx < 0) break;
                if (StrEqIgnoreCase(key, "id")) CopyStr(s_locations[curIdx].id, sizeof(s_locations[curIdx].id), val);
                else if (StrEqIgnoreCase(key, "name")) CopyStr(s_locations[curIdx].name, sizeof(s_locations[curIdx].name), val);
                else if (StrEqIgnoreCase(key, "region")) CopyStr(s_locations[curIdx].region, sizeof(s_locations[curIdx].region), val);
                else if (StrEqIgnoreCase(key, "map")) CopyStr(s_locations[curIdx].mapId, sizeof(s_locations[curIdx].mapId), val);
                else if (StrEqIgnoreCase(key, "compass")) CopyStr(s_locations[curIdx].compassHint, sizeof(s_locations[curIdx].compassHint), val);
                else if (StrEqIgnoreCase(key, "first_book")) s_locations[curIdx].firstBook = atoi(val);
                else if (StrEqIgnoreCase(key, "first_chapter")) s_locations[curIdx].firstChapter = atoi(val);
                else if (StrEqIgnoreCase(key, "first_episode")) s_locations[curIdx].firstEpisode = atoi(val);
                else if (StrEqIgnoreCase(key, "summary")) CopyStr(s_locations[curIdx].summary, sizeof(s_locations[curIdx].summary), val);
                break;

            case BLK_MYSTERY:
                if (curIdx < 0) break;
                if (StrEqIgnoreCase(key, "id")) CopyStr(s_mysteries[curIdx].id, sizeof(s_mysteries[curIdx].id), val);
                else if (StrEqIgnoreCase(key, "title")) CopyStr(s_mysteries[curIdx].title, sizeof(s_mysteries[curIdx].title), val);
                else if (StrEqIgnoreCase(key, "tag")) CopyStr(s_mysteries[curIdx].tag, sizeof(s_mysteries[curIdx].tag), val);
                else if (StrEqIgnoreCase(key, "first_book")) s_mysteries[curIdx].firstBook = atoi(val);
                else if (StrEqIgnoreCase(key, "first_chapter")) s_mysteries[curIdx].firstChapter = atoi(val);
                else if (StrEqIgnoreCase(key, "first_episode")) s_mysteries[curIdx].firstEpisode = atoi(val);
                else if (StrEqIgnoreCase(key, "status")) s_mysteries[curIdx].defaultStatus = ParseMysteryStatus(val);
                else if (StrEqIgnoreCase(key, "body")) CopyStr(s_mysteries[curIdx].body, sizeof(s_mysteries[curIdx].body), val);
                break;

            case BLK_MEMORY:
                if (curIdx < 0) break;
                if (StrEqIgnoreCase(key, "id")) CopyStr(s_memories[curIdx].id, sizeof(s_memories[curIdx].id), val);
                else if (StrEqIgnoreCase(key, "subject")) CopyStr(s_memories[curIdx].subject, sizeof(s_memories[curIdx].subject), val);
                else if (StrEqIgnoreCase(key, "default_state")) s_memories[curIdx].defaultState = ParseMemoryState(val);
                else if (StrEqIgnoreCase(key, "protagonist_retains")) s_memories[curIdx].protagonistRetains = ParseBool(val);
                else if (StrEqIgnoreCase(key, "note")) CopyStr(s_memories[curIdx].note, sizeof(s_memories[curIdx].note), val);
                break;

            case BLK_BEAT:
                if (curIdx < 0) break;
                if (StrEqIgnoreCase(key, "id")) CopyStr(s_beats[curIdx].id, sizeof(s_beats[curIdx].id), val);
                else if (StrEqIgnoreCase(key, "order")) s_beats[curIdx].order = atoi(val);
                else if (StrEqIgnoreCase(key, "book")) s_beats[curIdx].bookNum = atoi(val);
                else if (StrEqIgnoreCase(key, "chapter")) s_beats[curIdx].chapterNum = atoi(val);
                else if (StrEqIgnoreCase(key, "episode")) s_beats[curIdx].episodeNum = atoi(val);
                else if (StrEqIgnoreCase(key, "section")) s_beats[curIdx].sectionNum = atoi(val);
                else if (StrEqIgnoreCase(key, "kind")) s_beats[curIdx].kind = ParseBeatKind(val);
                else if (StrEqIgnoreCase(key, "time")) s_beats[curIdx].timeOfDay = ParseTimeOfDay(val);
                else if (StrEqIgnoreCase(key, "title")) CopyStr(s_beats[curIdx].title, sizeof(s_beats[curIdx].title), val);
                else if (StrEqIgnoreCase(key, "objective")) CopyStr(s_beats[curIdx].objective, sizeof(s_beats[curIdx].objective), val);
                else if (StrEqIgnoreCase(key, "map")) CopyStr(s_beats[curIdx].mapId, sizeof(s_beats[curIdx].mapId), val);
                else if (StrEqIgnoreCase(key, "location")) CopyStr(s_beats[curIdx].locationId, sizeof(s_beats[curIdx].locationId), val);
                else if (StrEqIgnoreCase(key, "npc")) CopyStr(s_beats[curIdx].npcId, sizeof(s_beats[curIdx].npcId), val);
                else if (StrEqIgnoreCase(key, "companion")) CopyStr(s_beats[curIdx].companionId, sizeof(s_beats[curIdx].companionId), val);
                else if (StrEqIgnoreCase(key, "grant_skill")) CopyStr(s_beats[curIdx].grantSkill, sizeof(s_beats[curIdx].grantSkill), val);
                else if (StrEqIgnoreCase(key, "unlock_mystery")) CopyStr(s_beats[curIdx].unlockMysteryId, sizeof(s_beats[curIdx].unlockMysteryId), val);
                else if (StrEqIgnoreCase(key, "memory_id")) CopyStr(s_beats[curIdx].memoryId, sizeof(s_beats[curIdx].memoryId), val);
                else if (StrEqIgnoreCase(key, "memory_state")) {
                    s_beats[curIdx].memoryTargetState = ParseMemoryState(val);
                    s_beats[curIdx].changesMemoryState = true;
                }
                else if (StrEqIgnoreCase(key, "set_flag")) s_beats[curIdx].setFlagBit = atoi(val);
                else if (StrEqIgnoreCase(key, "require_flag")) s_beats[curIdx].requireFlagBit = atoi(val);
                else if (StrEqIgnoreCase(key, "legacy_quest_id")) s_beats[curIdx].legacyQuestId = atoi(val);
                break;

            default:
                break;
        }
    }

    fclose(fp);
    return true;
}

// -----------------------------------------------------------------------------
// Lifecycle
// -----------------------------------------------------------------------------

bool StoryNovel_Init(const char *manifestPath) {
    StoryNovel_Shutdown();

    const char *path = (manifestPath && manifestPath[0]) ? manifestPath : STORY_DEFAULT_MANIFEST_PATH;
    ExtractDirName(path, s_rootDir, sizeof(s_rootDir));

    if (!ParseManifestFile(path, 0)) {
        StoryNovel_Shutdown();
        return false;
    }

    s_loaded = true;
    StoryNovel_ResetProgress();
    return true;
}

void StoryNovel_Shutdown(void) {
    StoryNovel_UnloadEpisodeText();
    s_loaded = false;
    s_rootDir[0] = '\0';
    memset(&s_meta, 0, sizeof(s_meta));
    s_bookCount = 0;
    s_chapterCount = 0;
    s_episodeCount = 0;
    s_characterCount = 0;
    s_locationCount = 0;
    s_mysteryCount = 0;
    s_memoryCount = 0;
    s_beatCount = 0;
    memset(&s_progress, 0, sizeof(s_progress));
    s_progress.activeBeatIndex = -1;
}

bool StoryNovel_IsLoaded(void) { return s_loaded; }
const StoryNovelMeta *StoryNovel_GetMeta(void) { return &s_meta; }

// -----------------------------------------------------------------------------
// Hierarchy Queries
// -----------------------------------------------------------------------------

int StoryNovel_GetBookCount(void) { return s_bookCount; }

const StoryBook *StoryNovel_GetBook(int index) {
    if (index < 0 || index >= s_bookCount) return NULL;
    return &s_books[index];
}

const StoryBook *StoryNovel_FindBook(int bookNum) {
    for (int i = 0; i < s_bookCount; ++i) {
        if (s_books[i].bookNum == bookNum) return &s_books[i];
    }
    return NULL;
}

int StoryNovel_GetChapterCount(void) { return s_chapterCount; }

const StoryChapter *StoryNovel_GetChapter(int index) {
    if (index < 0 || index >= s_chapterCount) return NULL;
    return &s_chapters[index];
}

const StoryChapter *StoryNovel_FindChapter(int bookNum, int chapterNum) {
    for (int i = 0; i < s_chapterCount; ++i) {
        if (s_chapters[i].bookNum == bookNum && s_chapters[i].chapterNum == chapterNum) {
            return &s_chapters[i];
        }
    }
    return NULL;
}

int StoryNovel_GetEpisodeCount(void) { return s_episodeCount; }

const StoryEpisode *StoryNovel_GetEpisode(int index) {
    if (index < 0 || index >= s_episodeCount) return NULL;
    return &s_episodes[index];
}

const StoryEpisode *StoryNovel_FindEpisode(int bookNum, int chapterNum, int episodeNum) {
    for (int i = 0; i < s_episodeCount; ++i) {
        if (s_episodes[i].bookNum == bookNum &&
            s_episodes[i].chapterNum == chapterNum &&
            s_episodes[i].episodeNum == episodeNum) {
            return &s_episodes[i];
        }
    }
    return NULL;
}

const StoryEpisode *StoryNovel_FindEpisodeById(const char *episodeId) {
    if (!episodeId || episodeId[0] == '\0') return NULL;
    for (int i = 0; i < s_episodeCount; ++i) {
        if (strcmp(s_episodes[i].id, episodeId) == 0) return &s_episodes[i];
    }
    return NULL;
}

const StoryEpisode *StoryNovel_FindNextEpisode(int episodeIndex) {
    if (episodeIndex < 0 || episodeIndex + 1 >= s_episodeCount) return NULL;
    return &s_episodes[episodeIndex + 1];
}

const StoryEpisode *StoryNovel_FindPrevEpisode(int episodeIndex) {
    if (episodeIndex <= 0 || episodeIndex >= s_episodeCount) return NULL;
    return &s_episodes[episodeIndex - 1];
}

// -----------------------------------------------------------------------------
// On-Demand Episode Prose Reader
// Format:
//   === SECTION <num> | <title> | <time> | <location_id> ===
//   <UTF-8 Vietnamese paragraphs...>
// -----------------------------------------------------------------------------

static void ParseSectionHeaderLine(const char *lineStart, size_t lineLen, StorySectionSlice *outSlice) {
    char header[512];
    size_t n = (lineLen < sizeof(header) - 1) ? lineLen : (sizeof(header) - 1);
    memcpy(header, lineStart, n);
    header[n] = '\0';

    // Strip leading "=== SECTION" and trailing "==="
    char *p = header;
    while (*p == '=' || *p == ' ' || *p == '\t') p++;
    if (strncmp(p, "SECTION", 7) == 0 || strncmp(p, "section", 7) == 0) p += 7;
    char *trail = strstr(p, "===");
    if (trail) *trail = '\0';

    // Split by '|' into up to 4 fields: num | title | time | location_id
    char *fields[4] = { NULL, NULL, NULL, NULL };
    int fCount = 0;
    char *tok = p;
    while (tok && fCount < 4) {
        char *bar = strchr(tok, '|');
        if (bar) {
            *bar = '\0';
            fields[fCount++] = TrimInPlace(tok);
            tok = bar + 1;
        } else {
            fields[fCount++] = TrimInPlace(tok);
            break;
        }
    }

    outSlice->sectionNum = (fCount >= 1 && fields[0]) ? atoi(fields[0]) : 0;
    CopyStr(outSlice->title, sizeof(outSlice->title), (fCount >= 2 && fields[1]) ? fields[1] : "");
    outSlice->timeOfDay = (fCount >= 3 && fields[2]) ? ParseTimeOfDay(fields[2]) : STORY_TIME_ANY;
    CopyStr(outSlice->locationId, sizeof(outSlice->locationId), (fCount >= 4 && fields[3]) ? fields[3] : "");
}

bool StoryNovel_LoadEpisodeText(int episodeIndex) {
    if (episodeIndex < 0 || episodeIndex >= s_episodeCount) return false;
    if (s_epText.episodeIndex == episodeIndex && s_epText.rawBuffer != NULL) return true;

    StoryNovel_UnloadEpisodeText();

    char fullPath[STORY_PATH_LEN];
    JoinPath(s_rootDir, s_episodes[episodeIndex].textPath, fullPath, sizeof(fullPath));

    FILE *fp = fopen(fullPath, "rb");
    if (!fp) return false;

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return false;
    }
    long fileSize = ftell(fp);
    if (fileSize < 0) {
        fclose(fp);
        return false;
    }
    rewind(fp);

    char *buf = (char *)malloc((size_t)fileSize + 1u);
    if (!buf) {
        fclose(fp);
        return false;
    }
    size_t readBytes = fread(buf, 1, (size_t)fileSize, fp);
    fclose(fp);
    buf[readBytes] = '\0';

    s_epText.episodeIndex = episodeIndex;
    s_epText.rawBuffer = buf;
    s_epText.rawLength = readBytes;
    s_epText.sectionCount = 0;

    // Scan lines to index `=== SECTION ... ===` markers
    size_t pos = 0;
    if (readBytes >= 3 &&
        (unsigned char)buf[0] == 0xEF &&
        (unsigned char)buf[1] == 0xBB &&
        (unsigned char)buf[2] == 0xBF) {
        pos = 3;
    }

    int curSec = -1;
    while (pos < readBytes) {
        size_t lineStart = pos;
        while (pos < readBytes && buf[pos] != '\n') pos++;
        size_t lineEnd = pos;
        if (pos < readBytes && buf[pos] == '\n') pos++;

        size_t trimmedEnd = lineEnd;
        while (trimmedEnd > lineStart && (buf[trimmedEnd - 1] == '\r' || buf[trimmedEnd - 1] == ' ')) {
            trimmedEnd--;
        }

        size_t lineLen = trimmedEnd - lineStart;
        if (lineLen >= 11 && strncmp(buf + lineStart, "=== SECTION", 11) == 0) {
            if (curSec >= 0) {
                size_t prevEnd = lineStart;
                while (prevEnd > s_epText.sections[curSec].bodyOffset &&
                       (buf[prevEnd - 1] == '\n' || buf[prevEnd - 1] == '\r' || buf[prevEnd - 1] == ' ')) {
                    prevEnd--;
                }
                s_epText.sections[curSec].bodyLength = prevEnd - s_epText.sections[curSec].bodyOffset;
            }
            if (s_epText.sectionCount < STORY_MAX_SECTIONS_PER_EP) {
                curSec = s_epText.sectionCount++;
                memset(&s_epText.sections[curSec], 0, sizeof(s_epText.sections[curSec]));
                ParseSectionHeaderLine(buf + lineStart, lineLen, &s_epText.sections[curSec]);
                // Skip blank newlines immediately after header
                size_t bodyStart = pos;
                while (bodyStart < readBytes && (buf[bodyStart] == '\r' || buf[bodyStart] == '\n')) {
                    bodyStart++;
                }
                s_epText.sections[curSec].bodyOffset = bodyStart;
                s_epText.sections[curSec].bodyLength = 0;
            } else {
                curSec = -1;
            }
        }
    }

    if (curSec >= 0) {
        size_t prevEnd = readBytes;
        while (prevEnd > s_epText.sections[curSec].bodyOffset &&
               (buf[prevEnd - 1] == '\n' || buf[prevEnd - 1] == '\r' || buf[prevEnd - 1] == ' ')) {
            prevEnd--;
        }
        s_epText.sections[curSec].bodyLength = prevEnd - s_epText.sections[curSec].bodyOffset;
    } else if (s_epText.sectionCount == 0 && readBytes > 0) {
        // Fallback: whole file is Section 0 if no section headers exist
        s_epText.sectionCount = 1;
        memset(&s_epText.sections[0], 0, sizeof(s_epText.sections[0]));
        s_epText.sections[0].sectionNum = 0;
        CopyStr(s_epText.sections[0].title, sizeof(s_epText.sections[0].title), s_episodes[episodeIndex].title);
        s_epText.sections[0].bodyOffset = 0;
        s_epText.sections[0].bodyLength = readBytes;
    }

    s_episodes[episodeIndex].sectionCount = s_epText.sectionCount;
    return true;
}

void StoryNovel_UnloadEpisodeText(void) {
    if (s_epText.rawBuffer) {
        free(s_epText.rawBuffer);
        s_epText.rawBuffer = NULL;
    }
    s_epText.episodeIndex = -1;
    s_epText.rawLength = 0;
    s_epText.sectionCount = 0;
}

const StoryEpisodeText *StoryNovel_GetLoadedEpisodeText(void) {
    if (s_epText.episodeIndex < 0 || !s_epText.rawBuffer) return NULL;
    return &s_epText;
}

const StorySectionSlice *StoryNovel_FindSection(int sectionNum) {
    if (s_epText.episodeIndex < 0 || !s_epText.rawBuffer) return NULL;
    for (int i = 0; i < s_epText.sectionCount; ++i) {
        if (s_epText.sections[i].sectionNum == sectionNum) {
            return &s_epText.sections[i];
        }
    }
    return NULL;
}

size_t StoryNovel_CopySectionText(int sectionNum, char *outBuf, size_t outCap) {
    const StorySectionSlice *sec = StoryNovel_FindSection(sectionNum);
    if (!sec || !s_epText.rawBuffer) {
        if (outBuf && outCap > 0) outBuf[0] = '\0';
        return 0;
    }
    if (outBuf && outCap > 0) {
        size_t copyLen = sec->bodyLength;
        if (copyLen >= outCap) {
            copyLen = outCap - 1;
            // Avoid splitting a multi-byte UTF-8 sequence
            while (copyLen > 0 && ((unsigned char)s_epText.rawBuffer[sec->bodyOffset + copyLen] & 0xC0u) == 0x80u) {
                copyLen--;
            }
        }
        memcpy(outBuf, s_epText.rawBuffer + sec->bodyOffset, copyLen);
        outBuf[copyLen] = '\0';
    }
    return sec->bodyLength;
}

// -----------------------------------------------------------------------------
// Codex Queries
// -----------------------------------------------------------------------------

int StoryNovel_GetCharacterCount(void) { return s_characterCount; }

const StoryCharacter *StoryNovel_GetCharacter(int index) {
    if (index < 0 || index >= s_characterCount) return NULL;
    return &s_characters[index];
}

const StoryCharacter *StoryNovel_FindCharacter(const char *id) {
    if (!id || id[0] == '\0') return NULL;
    for (int i = 0; i < s_characterCount; ++i) {
        if (strcmp(s_characters[i].id, id) == 0) return &s_characters[i];
    }
    return NULL;
}

int StoryNovel_GetLocationCount(void) { return s_locationCount; }

const StoryLocation *StoryNovel_GetLocation(int index) {
    if (index < 0 || index >= s_locationCount) return NULL;
    return &s_locations[index];
}

const StoryLocation *StoryNovel_FindLocation(const char *id) {
    if (!id || id[0] == '\0') return NULL;
    for (int i = 0; i < s_locationCount; ++i) {
        if (strcmp(s_locations[i].id, id) == 0) return &s_locations[i];
    }
    return NULL;
}

int StoryNovel_GetMysteryCount(void) { return s_mysteryCount; }

const StoryMystery *StoryNovel_GetMystery(int index) {
    if (index < 0 || index >= s_mysteryCount) return NULL;
    return &s_mysteries[index];
}

const StoryMystery *StoryNovel_FindMystery(const char *id) {
    if (!id || id[0] == '\0') return NULL;
    for (int i = 0; i < s_mysteryCount; ++i) {
        if (strcmp(s_mysteries[i].id, id) == 0) return &s_mysteries[i];
    }
    return NULL;
}

int StoryNovel_GetMemoryCount(void) { return s_memoryCount; }

const StoryMemoryEntry *StoryNovel_GetMemory(int index) {
    if (index < 0 || index >= s_memoryCount) return NULL;
    return &s_memories[index];
}

const StoryMemoryEntry *StoryNovel_FindMemory(const char *id) {
    if (!id || id[0] == '\0') return NULL;
    for (int i = 0; i < s_memoryCount; ++i) {
        if (strcmp(s_memories[i].id, id) == 0) return &s_memories[i];
    }
    return NULL;
}

// -----------------------------------------------------------------------------
// Beat Queries
// -----------------------------------------------------------------------------

int StoryNovel_GetBeatCount(void) { return s_beatCount; }

const StoryBeat *StoryNovel_GetBeat(int index) {
    if (index < 0 || index >= s_beatCount) return NULL;
    return &s_beats[index];
}

const StoryBeat *StoryNovel_FindBeatById(const char *beatId) {
    if (!beatId || beatId[0] == '\0') return NULL;
    for (int i = 0; i < s_beatCount; ++i) {
        if (strcmp(s_beats[i].id, beatId) == 0) return &s_beats[i];
    }
    return NULL;
}

int StoryNovel_CollectEpisodeBeats(int bookNum, int chapterNum, int episodeNum,
                                   const StoryBeat **outList, int maxOut) {
    if (!outList || maxOut <= 0) return 0;
    int n = 0;
    for (int i = 0; i < s_beatCount && n < maxOut; ++i) {
        if (s_beats[i].bookNum == bookNum &&
            s_beats[i].chapterNum == chapterNum &&
            s_beats[i].episodeNum == episodeNum) {
            outList[n++] = &s_beats[i];
        }
    }
    return n;
}

int StoryNovel_CollectMapBeats(const char *mapId, const StoryBeat **outList, int maxOut) {
    if (!mapId || mapId[0] == '\0' || !outList || maxOut <= 0) return 0;
    int n = 0;
    for (int i = 0; i < s_beatCount && n < maxOut; ++i) {
        if (strcmp(s_beats[i].mapId, mapId) == 0) {
            outList[n++] = &s_beats[i];
        }
    }
    return n;
}

// -----------------------------------------------------------------------------
// Runtime Progression & Memory-Anomaly State
// -----------------------------------------------------------------------------

void StoryNovel_ResetProgress(void) {
    memset(&s_progress, 0, sizeof(s_progress));
    s_progress.currentBook = (s_bookCount > 0) ? s_books[0].bookNum : 1;
    s_progress.currentChapter = (s_chapterCount > 0) ? s_chapters[0].chapterNum : 1;
    s_progress.currentEpisode = (s_episodeCount > 0) ? s_episodes[0].episodeNum : 1;
    s_progress.currentSection = 0;
    s_progress.activeBeatIndex = (s_beatCount > 0) ? 0 : -1;

    if (s_episodeCount > 0) {
        BitSet(s_progress.unlockedEpisodes, STORY_EPISODE_WORDS, 0);
    }
    for (int i = 0; i < s_memoryCount; ++i) {
        s_progress.memoryStates[i] = (uint8_t)s_memories[i].defaultState;
    }
    for (int i = 0; i < s_mysteryCount; ++i) {
        s_progress.mysteryStatuses[i] = (uint8_t)s_mysteries[i].defaultStatus;
    }
}

StoryProgressState *StoryNovel_GetProgress(void) { return &s_progress; }
const StoryProgressState *StoryNovel_GetProgressConst(void) { return &s_progress; }

bool StoryNovel_HasFlag(int bit) { return BitTest(s_progress.storyFlags, STORY_FLAG_WORDS, bit); }
void StoryNovel_SetFlag(int bit) { BitSet(s_progress.storyFlags, STORY_FLAG_WORDS, bit); }
void StoryNovel_ClearFlag(int bit) { BitClear(s_progress.storyFlags, STORY_FLAG_WORDS, bit); }

bool StoryNovel_IsEpisodeUnlocked(int episodeIndex) {
    return BitTest(s_progress.unlockedEpisodes, STORY_EPISODE_WORDS, episodeIndex);
}

void StoryNovel_UnlockEpisode(int episodeIndex) {
    if (episodeIndex >= 0 && episodeIndex < s_episodeCount) {
        BitSet(s_progress.unlockedEpisodes, STORY_EPISODE_WORDS, episodeIndex);
    }
}

bool StoryNovel_IsEpisodeRead(int episodeIndex) {
    return BitTest(s_progress.readEpisodes, STORY_EPISODE_WORDS, episodeIndex);
}

void StoryNovel_MarkEpisodeRead(int episodeIndex) {
    if (episodeIndex >= 0 && episodeIndex < s_episodeCount) {
        BitSet(s_progress.readEpisodes, STORY_EPISODE_WORDS, episodeIndex);
    }
}

bool StoryNovel_IsBeatCompleted(int beatIndex) {
    return BitTest(s_progress.completedBeats, STORY_BEAT_WORDS, beatIndex);
}

bool StoryNovel_CompleteBeat(int beatIndex) {
    if (beatIndex < 0 || beatIndex >= s_beatCount) return false;
    const StoryBeat *b = &s_beats[beatIndex];
    if (b->requireFlagBit >= 0 && !StoryNovel_HasFlag(b->requireFlagBit)) return false;

    BitSet(s_progress.completedBeats, STORY_BEAT_WORDS, beatIndex);

    if (b->setFlagBit >= 0) {
        StoryNovel_SetFlag(b->setFlagBit);
    }
    if (b->unlockMysteryId[0] != '\0') {
        const StoryMystery *m = StoryNovel_FindMystery(b->unlockMysteryId);
        if (m) {
            StoryNovel_UnlockMystery(m->index);
            if (StoryNovel_GetMysteryStatus(m->index) == STORY_MYSTERY_OPEN) {
                StoryNovel_SetMysteryStatus(m->index, STORY_MYSTERY_CLUE_FOUND);
            }
        }
    }
    if (b->changesMemoryState && b->memoryId[0] != '\0') {
        StoryNovel_SetMemoryState(b->memoryId, b->memoryTargetState);
    }

    s_progress.currentBook = b->bookNum;
    s_progress.currentChapter = b->chapterNum;
    s_progress.currentEpisode = b->episodeNum;
    s_progress.currentSection = b->sectionNum;

    // Advance activeBeatIndex to next uncompleted beat
    int nextActive = -1;
    for (int i = beatIndex + 1; i < s_beatCount; ++i) {
        if (!StoryNovel_IsBeatCompleted(i)) {
            nextActive = i;
            break;
        }
    }
    s_progress.activeBeatIndex = nextActive;

    // Auto-unlock episode of the next beat (or next episode after episode's final beat)
    if (nextActive >= 0) {
        const StoryEpisode *nextEp = StoryNovel_FindEpisode(
            s_beats[nextActive].bookNum,
            s_beats[nextActive].chapterNum,
            s_beats[nextActive].episodeNum);
        if (nextEp) StoryNovel_UnlockEpisode(nextEp->index);
    } else {
        const StoryEpisode *curEp = StoryNovel_FindEpisode(b->bookNum, b->chapterNum, b->episodeNum);
        if (curEp) {
            const StoryEpisode *nxt = StoryNovel_FindNextEpisode(curEp->index);
            if (nxt) StoryNovel_UnlockEpisode(nxt->index);
        }
    }
    return true;
}

const StoryBeat *StoryNovel_GetActiveBeat(void) {
    if (s_progress.activeBeatIndex < 0 || s_progress.activeBeatIndex >= s_beatCount) return NULL;
    return &s_beats[s_progress.activeBeatIndex];
}

bool StoryNovel_IsMysteryUnlocked(int mysteryIndex) {
    return BitTest(s_progress.unlockedMysteries, STORY_MYSTERY_WORDS, mysteryIndex);
}

void StoryNovel_UnlockMystery(int mysteryIndex) {
    if (mysteryIndex >= 0 && mysteryIndex < s_mysteryCount) {
        BitSet(s_progress.unlockedMysteries, STORY_MYSTERY_WORDS, mysteryIndex);
    }
}

StoryMysteryStatus StoryNovel_GetMysteryStatus(int mysteryIndex) {
    if (mysteryIndex < 0 || mysteryIndex >= s_mysteryCount) return STORY_MYSTERY_OPEN;
    return (StoryMysteryStatus)s_progress.mysteryStatuses[mysteryIndex];
}

void StoryNovel_SetMysteryStatus(int mysteryIndex, StoryMysteryStatus status) {
    if (mysteryIndex >= 0 && mysteryIndex < s_mysteryCount) {
        s_progress.mysteryStatuses[mysteryIndex] = (uint8_t)status;
    }
}

StoryMemoryState StoryNovel_GetMemoryState(const char *memoryId) {
    const StoryMemoryEntry *m = StoryNovel_FindMemory(memoryId);
    if (!m) return STORY_MEM_INTACT;
    return (StoryMemoryState)s_progress.memoryStates[m->index];
}

bool StoryNovel_SetMemoryState(const char *memoryId, StoryMemoryState state) {
    const StoryMemoryEntry *m = StoryNovel_FindMemory(memoryId);
    if (!m) return false;
    s_progress.memoryStates[m->index] = (uint8_t)state;
    return true;
}

// -----------------------------------------------------------------------------
// Persistence (key=value save format)
// -----------------------------------------------------------------------------

static void WriteHexWords(FILE *fp, const char *key, const uint32_t *words, int count) {
    fprintf(fp, "%s =", key);
    for (int i = 0; i < count; ++i) {
        fprintf(fp, " %08X", words[i]);
    }
    fprintf(fp, "\n");
}

static void ParseHexWords(const char *val, uint32_t *words, int count) {
    const char *p = val;
    for (int i = 0; i < count && p && *p; ++i) {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;
        char *end = NULL;
        words[i] = (uint32_t)strtoul(p, &end, 16);
        if (end == p) break;
        p = end;
    }
}

bool StoryNovel_SaveProgress(const char *savePath) {
    const char *path = (savePath && savePath[0]) ? savePath : STORY_DEFAULT_SAVE_PATH;
    FILE *fp = fopen(path, "wb");
    if (!fp) return false;

    fprintf(fp, "version = 1\n");
    fprintf(fp, "book = %d\n", s_progress.currentBook);
    fprintf(fp, "chapter = %d\n", s_progress.currentChapter);
    fprintf(fp, "episode = %d\n", s_progress.currentEpisode);
    fprintf(fp, "section = %d\n", s_progress.currentSection);
    fprintf(fp, "active_beat = %d\n", s_progress.activeBeatIndex);
    WriteHexWords(fp, "flags", s_progress.storyFlags, STORY_FLAG_WORDS);
    WriteHexWords(fp, "unlocked_episodes", s_progress.unlockedEpisodes, STORY_EPISODE_WORDS);
    WriteHexWords(fp, "read_episodes", s_progress.readEpisodes, STORY_EPISODE_WORDS);
    WriteHexWords(fp, "completed_beats", s_progress.completedBeats, STORY_BEAT_WORDS);
    WriteHexWords(fp, "unlocked_mysteries", s_progress.unlockedMysteries, STORY_MYSTERY_WORDS);

    for (int i = 0; i < s_memoryCount; ++i) {
        fprintf(fp, "memory.%s = %s\n",
                s_memories[i].id,
                StoryNovel_MemoryStateName((StoryMemoryState)s_progress.memoryStates[i]));
    }
    for (int i = 0; i < s_mysteryCount; ++i) {
        fprintf(fp, "mystery.%s = %d\n", s_mysteries[i].id, (int)s_progress.mysteryStatuses[i]);
    }

    fclose(fp);
    return true;
}

bool StoryNovel_LoadProgress(const char *savePath) {
    const char *path = (savePath && savePath[0]) ? savePath : STORY_DEFAULT_SAVE_PATH;
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;

    StoryNovel_ResetProgress();

    char lineBuf[512];
    while (fgets(lineBuf, (int)sizeof(lineBuf), fp) != NULL) {
        char *line = TrimInPlace(lineBuf);
        if (line[0] == '\0' || line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = TrimInPlace(line);
        char *val = TrimInPlace(eq + 1);

        if (strcmp(key, "book") == 0) s_progress.currentBook = atoi(val);
        else if (strcmp(key, "chapter") == 0) s_progress.currentChapter = atoi(val);
        else if (strcmp(key, "episode") == 0) s_progress.currentEpisode = atoi(val);
        else if (strcmp(key, "section") == 0) s_progress.currentSection = atoi(val);
        else if (strcmp(key, "active_beat") == 0) s_progress.activeBeatIndex = atoi(val);
        else if (strcmp(key, "flags") == 0) ParseHexWords(val, s_progress.storyFlags, STORY_FLAG_WORDS);
        else if (strcmp(key, "unlocked_episodes") == 0) ParseHexWords(val, s_progress.unlockedEpisodes, STORY_EPISODE_WORDS);
        else if (strcmp(key, "read_episodes") == 0) ParseHexWords(val, s_progress.readEpisodes, STORY_EPISODE_WORDS);
        else if (strcmp(key, "completed_beats") == 0) ParseHexWords(val, s_progress.completedBeats, STORY_BEAT_WORDS);
        else if (strcmp(key, "unlocked_mysteries") == 0) ParseHexWords(val, s_progress.unlockedMysteries, STORY_MYSTERY_WORDS);
        else if (strncmp(key, "memory.", 7) == 0) {
            StoryNovel_SetMemoryState(key + 7, ParseMemoryState(val));
        } else if (strncmp(key, "mystery.", 8) == 0) {
            const StoryMystery *m = StoryNovel_FindMystery(key + 8);
            if (m) StoryNovel_SetMysteryStatus(m->index, (StoryMysteryStatus)atoi(val));
        }
    }

    fclose(fp);
    return true;
}

// -----------------------------------------------------------------------------
// Validation & String Helpers
// -----------------------------------------------------------------------------

bool StoryNovel_Validate(StoryValidationReport *outReport) {
    StoryValidationReport rep = { 0 };
    if (!s_loaded) {
        rep.totalWarnings = 1;
        if (outReport) *outReport = rep;
        return false;
    }

    for (int i = 0; i < s_episodeCount; ++i) {
        if (s_episodes[i].textPath[0] == '\0') {
            rep.missingEpisodeFiles++;
            continue;
        }
        char fullPath[STORY_PATH_LEN];
        JoinPath(s_rootDir, s_episodes[i].textPath, fullPath, sizeof(fullPath));
        FILE *fp = fopen(fullPath, "rb");
        if (!fp) {
            rep.missingEpisodeFiles++;
        } else {
            fclose(fp);
        }
    }

    for (int i = 0; i < s_beatCount; ++i) {
        const StoryBeat *b = &s_beats[i];
        if (!StoryNovel_FindEpisode(b->bookNum, b->chapterNum, b->episodeNum)) {
            rep.orphanBeats++;
        }
        if (b->locationId[0] != '\0' && !StoryNovel_FindLocation(b->locationId)) {
            rep.missingLocations++;
        }
        if (b->memoryId[0] != '\0' && !StoryNovel_FindMemory(b->memoryId)) {
            rep.missingMemories++;
        }
        if (b->unlockMysteryId[0] != '\0' && !StoryNovel_FindMystery(b->unlockMysteryId)) {
            rep.missingMysteries++;
        }
    }

    rep.totalWarnings = rep.missingEpisodeFiles + rep.orphanBeats +
                        rep.missingLocations + rep.missingMemories + rep.missingMysteries;
    if (outReport) *outReport = rep;
    return rep.totalWarnings == 0;
}

const char *StoryNovel_TimeOfDayName(StoryTimeOfDay t) {
    switch (t) {
        case STORY_TIME_DAWN:      return "dawn";
        case STORY_TIME_MORNING:   return "morning";
        case STORY_TIME_NOON:      return "noon";
        case STORY_TIME_AFTERNOON: return "afternoon";
        case STORY_TIME_DUSK:      return "dusk";
        case STORY_TIME_NIGHT:     return "night";
        case STORY_TIME_MIDNIGHT:  return "midnight";
        default:                   return "any";
    }
}

const char *StoryNovel_BeatKindName(StoryBeatKind k) {
    switch (k) {
        case STORY_BEAT_TALK:        return "talk";
        case STORY_BEAT_TRAIN:       return "train";
        case STORY_BEAT_GATHER:      return "gather";
        case STORY_BEAT_EXPLORE:     return "explore";
        case STORY_BEAT_INVESTIGATE: return "investigate";
        case STORY_BEAT_COMBAT:      return "combat";
        case STORY_BEAT_CUTSCENE:    return "cutscene";
        case STORY_BEAT_RITUAL:      return "ritual";
        default:                     return "talk";
    }
}

const char *StoryNovel_MemoryStateName(StoryMemoryState m) {
    switch (m) {
        case STORY_MEM_FADING: return "fading";
        case STORY_MEM_ERASED: return "erased";
        default:               return "intact";
    }
}
