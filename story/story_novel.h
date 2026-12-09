// story/story_novel.h
// Serialized Long-Form Novel & Narrative Management Module ("Sơn Hà Dị Truyện").
// Pure C99 logic/data module (zero rendering or Raylib dependencies).
//
// Hierarchy: Novel -> Book (Quyển) -> Chapter (Chương) -> Episode (Hồi) -> Section (Tiết)
// Supports:
//   - Modular per-book manifests via `include = <relpath>` under assets/story/
//   - On-demand episode prose loading (index stays compact; only active episode text in RAM)
//   - Narrative-to-gameplay Beat links (questId, mapId, locationId, timeOfDay, flags)
//   - World Codex (Characters, Locations, Mysteries/Lore)
//   - Memory-Anomaly state tracking (INTACT / FADING / ERASED — core supernatural rule)
//   - Persistent save/load of narrative progress and memory states
#ifndef STORY_NOVEL_H
#define STORY_NOVEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define STORY_DEFAULT_MANIFEST_PATH "assets/story/novel_manifest.story"
#define STORY_DEFAULT_SAVE_PATH     "assets/saves/story_progress.txt"

#define STORY_MAX_BOOKS             16
#define STORY_MAX_CHAPTERS          128
#define STORY_MAX_EPISODES          512
#define STORY_MAX_SECTIONS_PER_EP   32
#define STORY_MAX_CHARACTERS        256
#define STORY_MAX_LOCATIONS         128
#define STORY_MAX_MYSTERIES         256
#define STORY_MAX_MEMORIES          128
#define STORY_MAX_BEATS             512
#define STORY_FLAG_WORDS            8   // 256 story bitflags
#define STORY_EPISODE_WORDS         16  // 512 episode unlock/read bits
#define STORY_BEAT_WORDS            16  // 512 beat completion bits
#define STORY_MYSTERY_WORDS         8   // 256 mystery unlock bits

#define STORY_ID_LEN                64
#define STORY_TITLE_LEN             128
#define STORY_SHORT_LEN             96
#define STORY_PATH_LEN              192
#define STORY_DESC_LEN              384

typedef enum {
    STORY_EP_DRAFT = 0,
    STORY_EP_TEASER,
    STORY_EP_PUBLISHED
} StoryEpisodeStatus;

typedef enum {
    STORY_TIME_ANY = 0,
    STORY_TIME_DAWN,
    STORY_TIME_MORNING,
    STORY_TIME_NOON,
    STORY_TIME_AFTERNOON,
    STORY_TIME_DUSK,
    STORY_TIME_NIGHT,
    STORY_TIME_MIDNIGHT
} StoryTimeOfDay;

typedef enum {
    STORY_BEAT_TALK = 0,
    STORY_BEAT_TRAIN,
    STORY_BEAT_GATHER,
    STORY_BEAT_EXPLORE,
    STORY_BEAT_INVESTIGATE,
    STORY_BEAT_COMBAT,
    STORY_BEAT_CUTSCENE,
    STORY_BEAT_RITUAL
} StoryBeatKind;

typedef enum {
    STORY_CHAR_ALIVE = 0,
    STORY_CHAR_SPIRIT,
    STORY_CHAR_MISSING,
    STORY_CHAR_FORGOTTEN,
    STORY_CHAR_DECEASED,
    STORY_CHAR_UNKNOWN
} StoryCharacterStatus;

typedef enum {
    STORY_MEM_INTACT = 0,     // Remembered normally by everyone
    STORY_MEM_FADING,         // Details/name slipping away from villagers
    STORY_MEM_ERASED          // Erased from collective memory (protagonist/spirit may still remember)
} StoryMemoryState;

typedef enum {
    STORY_MYSTERY_OPEN = 0,
    STORY_MYSTERY_CLUE_FOUND,
    STORY_MYSTERY_SOLVED
} StoryMysteryStatus;

typedef struct {
    char title[STORY_TITLE_LEN];
    char subtitle[STORY_TITLE_LEN];
    char genre[STORY_SHORT_LEN];
    char version[32];
} StoryNovelMeta;

typedef struct {
    int  bookNum;                      // 1-based (Quyển I = 1)
    char id[STORY_ID_LEN];
    char title[STORY_TITLE_LEN];
    char theme[STORY_SHORT_LEN];       // e.g. "Mộc Linh Khởi Sinh"
    char summary[STORY_DESC_LEN];
} StoryBook;

typedef struct {
    int  bookNum;
    int  chapterNum;                   // 1-based within book (Chương I = 1)
    char id[STORY_ID_LEN];
    char title[STORY_TITLE_LEN];
    char primaryMapId[STORY_ID_LEN];   // e.g. "bai_dau"
    char summary[STORY_DESC_LEN];
} StoryChapter;

typedef struct {
    int                index;          // 0-based dense index in catalog
    int                bookNum;
    int                chapterNum;
    int                episodeNum;     // 1-based within chapter (Hồi 1 = 1)
    StoryEpisodeStatus status;
    char               id[STORY_ID_LEN];
    char               title[STORY_TITLE_LEN];
    char               mapId[STORY_ID_LEN];
    char               textPath[STORY_PATH_LEN]; // Relative to story root dir
    char               synopsis[STORY_DESC_LEN];
    int                sectionCount;   // Populated from manifest or lazily on load
} StoryEpisode;

typedef struct {
    int            sectionNum;         // 0 = Prologue/Opening, 1..N = numbered sections
    char           title[STORY_TITLE_LEN];
    StoryTimeOfDay timeOfDay;
    char           locationId[STORY_ID_LEN];
    size_t         bodyOffset;         // Byte offset into StoryEpisodeText.rawBuffer
    size_t         bodyLength;         // Byte length (UTF-8)
} StorySectionSlice;

typedef struct {
    int               episodeIndex;    // -1 if unloaded
    char             *rawBuffer;       // Owned UTF-8 text buffer (null-terminated)
    size_t            rawLength;
    int               sectionCount;
    StorySectionSlice sections[STORY_MAX_SECTIONS_PER_EP];
} StoryEpisodeText;

typedef struct {
    char                 id[STORY_ID_LEN];
    char                 name[STORY_SHORT_LEN];
    char                 role[STORY_SHORT_LEN];
    char                 faction[STORY_SHORT_LEN];
    int                  firstBook;
    int                  firstChapter;
    int                  firstEpisode;
    StoryCharacterStatus defaultStatus;
    char                 memoryId[STORY_ID_LEN]; // Optional linked StoryMemoryEntry.id
    char                 summary[STORY_DESC_LEN];
} StoryCharacter;

typedef struct {
    char id[STORY_ID_LEN];
    char name[STORY_SHORT_LEN];
    char region[STORY_SHORT_LEN];
    char mapId[STORY_ID_LEN];
    char compassHint[STORY_SHORT_LEN]; // e.g. "Bờ Tây - Khúc quanh Sông Chu"
    int  firstBook;
    int  firstChapter;
    int  firstEpisode;
    char summary[STORY_DESC_LEN];
} StoryLocation;

typedef struct {
    int                index;          // 0-based dense index
    char               id[STORY_ID_LEN];
    char               title[STORY_TITLE_LEN];
    char               tag[STORY_SHORT_LEN];
    int                firstBook;
    int                firstChapter;
    int                firstEpisode;
    StoryMysteryStatus defaultStatus;
    char               body[STORY_DESC_LEN];
} StoryMystery;

typedef struct {
    int              index;            // 0-based dense index
    char             id[STORY_ID_LEN];
    char             subject[STORY_SHORT_LEN];
    StoryMemoryState defaultState;
    bool             protagonistRetains; // True if A Bá / Tiểu Linh still remember when ERASED
    char             note[STORY_DESC_LEN];
} StoryMemoryEntry;

typedef struct {
    int            index;              // 0-based dense index
    int            order;              // Sequential order inside episode (1..N)
    int            bookNum;
    int            chapterNum;
    int            episodeNum;
    int            sectionNum;         // Bound prose section inside episode
    StoryBeatKind  kind;
    StoryTimeOfDay timeOfDay;
    char           id[STORY_ID_LEN];   // Stable quest/beat ID, e.g. "b1c1e1_q01_banh_gai"
    char           title[STORY_TITLE_LEN];
    char           objective[STORY_DESC_LEN];
    char           mapId[STORY_ID_LEN];
    char           locationId[STORY_ID_LEN];
    char           npcId[STORY_ID_LEN];
    char           companionId[STORY_ID_LEN];
    char           grantSkill[STORY_ID_LEN];
    char           unlockMysteryId[STORY_ID_LEN];
    char           memoryId[STORY_ID_LEN];
    StoryMemoryState memoryTargetState;
    bool           changesMemoryState;
    int            setFlagBit;         // -1 if none
    int            requireFlagBit;     // -1 if none
    int            legacyQuestId;      // Optional bridge to open_world/ow_story.h (-1 if none)
} StoryBeat;

typedef struct {
    int      currentBook;
    int      currentChapter;
    int      currentEpisode;
    int      currentSection;
    int      activeBeatIndex;          // -1 if none
    uint32_t storyFlags[STORY_FLAG_WORDS];
    uint32_t unlockedEpisodes[STORY_EPISODE_WORDS];
    uint32_t readEpisodes[STORY_EPISODE_WORDS];
    uint32_t completedBeats[STORY_BEAT_WORDS];
    uint32_t unlockedMysteries[STORY_MYSTERY_WORDS];
    uint8_t  memoryStates[STORY_MAX_MEMORIES];     // StoryMemoryState
    uint8_t  mysteryStatuses[STORY_MAX_MYSTERIES]; // StoryMysteryStatus
} StoryProgressState;

typedef struct {
    int missingEpisodeFiles;
    int orphanBeats;
    int missingLocations;
    int missingMemories;
    int missingMysteries;
    int totalWarnings;
} StoryValidationReport;

// --- Lifecycle ---
bool StoryNovel_Init(const char *manifestPath); // NULL uses STORY_DEFAULT_MANIFEST_PATH
void StoryNovel_Shutdown(void);
bool StoryNovel_IsLoaded(void);
const StoryNovelMeta *StoryNovel_GetMeta(void);

// --- Hierarchy Queries ---
int                 StoryNovel_GetBookCount(void);
const StoryBook    *StoryNovel_GetBook(int index);
const StoryBook    *StoryNovel_FindBook(int bookNum);

int                 StoryNovel_GetChapterCount(void);
const StoryChapter *StoryNovel_GetChapter(int index);
const StoryChapter *StoryNovel_FindChapter(int bookNum, int chapterNum);

int                 StoryNovel_GetEpisodeCount(void);
const StoryEpisode *StoryNovel_GetEpisode(int index);
const StoryEpisode *StoryNovel_FindEpisode(int bookNum, int chapterNum, int episodeNum);
const StoryEpisode *StoryNovel_FindEpisodeById(const char *episodeId);
const StoryEpisode *StoryNovel_FindNextEpisode(int episodeIndex);
const StoryEpisode *StoryNovel_FindPrevEpisode(int episodeIndex);

// --- On-Demand Prose Reader (1 active episode buffered at a time) ---
bool                    StoryNovel_LoadEpisodeText(int episodeIndex);
void                    StoryNovel_UnloadEpisodeText(void);
const StoryEpisodeText *StoryNovel_GetLoadedEpisodeText(void);
const StorySectionSlice *StoryNovel_FindSection(int sectionNum);
// Copies section body (UTF-8, null-terminated) into outBuf; returns full byte length (0 if missing).
size_t StoryNovel_CopySectionText(int sectionNum, char *outBuf, size_t outCap);

// --- Codex Queries (Characters, Locations, Mysteries, Memory Anomalies) ---
int                     StoryNovel_GetCharacterCount(void);
const StoryCharacter   *StoryNovel_GetCharacter(int index);
const StoryCharacter   *StoryNovel_FindCharacter(const char *id);

int                     StoryNovel_GetLocationCount(void);
const StoryLocation    *StoryNovel_GetLocation(int index);
const StoryLocation    *StoryNovel_FindLocation(const char *id);

int                     StoryNovel_GetMysteryCount(void);
const StoryMystery     *StoryNovel_GetMystery(int index);
const StoryMystery     *StoryNovel_FindMystery(const char *id);

int                     StoryNovel_GetMemoryCount(void);
const StoryMemoryEntry *StoryNovel_GetMemory(int index);
const StoryMemoryEntry *StoryNovel_FindMemory(const char *id);

// --- Narrative-to-Gameplay Beats ---
int              StoryNovel_GetBeatCount(void);
const StoryBeat *StoryNovel_GetBeat(int index);
const StoryBeat *StoryNovel_FindBeatById(const char *beatId);
int              StoryNovel_CollectEpisodeBeats(int bookNum, int chapterNum, int episodeNum,
                                                const StoryBeat **outList, int maxOut);
int              StoryNovel_CollectMapBeats(const char *mapId,
                                            const StoryBeat **outList, int maxOut);

// --- Runtime Progression & Memory-Anomaly State ---
void                      StoryNovel_ResetProgress(void);
StoryProgressState       *StoryNovel_GetProgress(void);
const StoryProgressState *StoryNovel_GetProgressConst(void);

bool StoryNovel_HasFlag(int bit);
void StoryNovel_SetFlag(int bit);
void StoryNovel_ClearFlag(int bit);

bool StoryNovel_IsEpisodeUnlocked(int episodeIndex);
void StoryNovel_UnlockEpisode(int episodeIndex);
bool StoryNovel_IsEpisodeRead(int episodeIndex);
void StoryNovel_MarkEpisodeRead(int episodeIndex);

bool StoryNovel_IsBeatCompleted(int beatIndex);
// Marks beat completed, applies its flag/mystery/memory side-effects, and advances activeBeatIndex.
bool StoryNovel_CompleteBeat(int beatIndex);
const StoryBeat *StoryNovel_GetActiveBeat(void);

bool               StoryNovel_IsMysteryUnlocked(int mysteryIndex);
void               StoryNovel_UnlockMystery(int mysteryIndex);
StoryMysteryStatus StoryNovel_GetMysteryStatus(int mysteryIndex);
void               StoryNovel_SetMysteryStatus(int mysteryIndex, StoryMysteryStatus status);

StoryMemoryState StoryNovel_GetMemoryState(const char *memoryId);
bool             StoryNovel_SetMemoryState(const char *memoryId, StoryMemoryState state);

// --- Persistence & Validation ---
bool StoryNovel_SaveProgress(const char *savePath); // NULL uses STORY_DEFAULT_SAVE_PATH
bool StoryNovel_LoadProgress(const char *savePath); // NULL uses STORY_DEFAULT_SAVE_PATH
bool StoryNovel_Validate(StoryValidationReport *outReport);

// --- Enum String Helpers ---
const char *StoryNovel_TimeOfDayName(StoryTimeOfDay t);
const char *StoryNovel_BeatKindName(StoryBeatKind k);
const char *StoryNovel_MemoryStateName(StoryMemoryState m);

#endif // STORY_NOVEL_H
