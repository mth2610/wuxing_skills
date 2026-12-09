# STORY MODULE API SPECIFICATION

> Module: `story/` (`story_novel.h`, `story_novel.c`). Owner: **Story Agent** (`story/CLAUDE.md`).
> Pure C99 serialized-novel & narrative-state module. Zero rendering or Raylib dependencies.

## 1. Quick Ref

```c
// Lifecycle
bool                  StoryNovel_Init(const char *manifestPath); // NULL -> STORY_DEFAULT_MANIFEST_PATH
void                  StoryNovel_Shutdown(void);
bool                  StoryNovel_IsLoaded(void);
const StoryNovelMeta *StoryNovel_GetMeta(void);

// Hierarchy (Book -> Chapter -> Episode)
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

// On-Demand Prose Reader (single resident buffer)
bool                     StoryNovel_LoadEpisodeText(int episodeIndex);
void                     StoryNovel_UnloadEpisodeText(void);
const StoryEpisodeText  *StoryNovel_GetLoadedEpisodeText(void);
const StorySectionSlice *StoryNovel_FindSection(int sectionNum);
size_t                   StoryNovel_CopySectionText(int sectionNum, char *outBuf, size_t outCap);

// World Codex & Memory Anomalies
const StoryCharacter   *StoryNovel_FindCharacter(const char *id);
const StoryLocation    *StoryNovel_FindLocation(const char *id);
const StoryMystery     *StoryNovel_FindMystery(const char *id);
const StoryMemoryEntry *StoryNovel_FindMemory(const char *id);

// Narrative <-> Gameplay Beats
int              StoryNovel_GetBeatCount(void);
const StoryBeat *StoryNovel_GetBeat(int index);
const StoryBeat *StoryNovel_FindBeatById(const char *beatId);
int              StoryNovel_CollectEpisodeBeats(int book, int ch, int ep, const StoryBeat **out, int maxOut);
int              StoryNovel_CollectMapBeats(const char *mapId, const StoryBeat **out, int maxOut);

// Progression, Memory States & Persistence
void                      StoryNovel_ResetProgress(void);
StoryProgressState       *StoryNovel_GetProgress(void);
const StoryProgressState *StoryNovel_GetProgressConst(void);
bool                      StoryNovel_CompleteBeat(int beatIndex);
const StoryBeat          *StoryNovel_GetActiveBeat(void);
StoryMemoryState          StoryNovel_GetMemoryState(const char *memoryId);
bool                      StoryNovel_SetMemoryState(const char *memoryId, StoryMemoryState state);
bool                      StoryNovel_SaveProgress(const char *savePath);
bool                      StoryNovel_LoadProgress(const char *savePath);
bool                      StoryNovel_Validate(StoryValidationReport *outReport);
```

## 2. Data Layout (`assets/story/`)

- Root manifest: `assets/story/novel_manifest.story`.
- Modular per-book manifests are included via `include = book01/book01.story` (resolved relative to the including manifest's directory; max depth 4).
- Block types: `[NOVEL]`, `[BOOK]`, `[CHAPTER]`, `[EPISODE]`, `[CHARACTER]`, `[LOCATION]`, `[MYSTERY]`, `[MEMORY]`, `[BEAT]`.
- Episode prose files are UTF-8 plain text divided by section headers:
  ```text
  === SECTION <num> | <title> | <time> | <location_id> ===
  ```
  `time` accepts `any|dawn|morning|noon|afternoon|dusk|night|midnight`.

## 3. Contracts & Invariants

- **Index vs Prose separation:** `StoryNovel_Init` parses only metadata, codex, and beat indices into fixed static pools (`STORY_MAX_*`). Episode text is read lazily by `StoryNovel_LoadEpisodeText` and released by `StoryNovel_UnloadEpisodeText` or `StoryNovel_Shutdown`.
- **UTF-8 safe truncation:** `StoryNovel_CopySectionText` never cuts mid-codepoint when `outCap` is smaller than `bodyLength`; it always writes a null-terminated string and returns the full source byte length.
- **Beat completion side-effects:** `StoryNovel_CompleteBeat(idx)` validates `requireFlagBit`, marks the beat completed, applies `setFlagBit`, unlocks/updates `unlockMysteryId`, applies `memoryTargetState` when `changesMemoryState` is true, advances `activeBeatIndex`, and auto-unlocks the next episode.
- **Validation:** `StoryNovel_Validate(&rep)` verifies every episode's `textPath` exists on disk and every beat's episode/location/memory/mystery references resolve.

## Patch Log

| Date | Editor | Section edited | Based on which source | Tier |
|---|---|---|---|---|
| 2026-12-09 | Antigravity | Initial API spec for `story/` module | `story/story_novel.h`, `story/story_novel.c` | Ground-truth |
