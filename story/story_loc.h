// story/story_loc.h
// General, extensible, post-release hot-patchable localization table for story & dialogue.
// Pure C99 (zero Raylib/rendering dependencies).
//
// File layout (UTF-8 TSV: `key<TAB>speaker<TAB>text`, lines starting with `#` are comments):
//   assets/story/loc/<lang>/*.tsv        — base language tables ("vi", "en", ...)
//   assets/story/patches/<lang>/*.tsv    — optional post-release hot-patch overrides
//
// Any missing key falls back gracefully to the built-in default so the game never shows
// empty strings or crashes during partial translations.
#ifndef STORY_LOC_H
#define STORY_LOC_H

#include <stdbool.h>

#define STORY_LOC_MAX_ENTRIES 4096
#define STORY_LOC_KEY_LEN     64
#define STORY_LOC_SPEAKER_LEN 64
#define STORY_LOC_TEXT_LEN    384

// Initialize localization for langCode ("vi", "en", ...). If NULL, checks WUXING_LANG env or defaults to "vi".
bool StoryLoc_Init(const char *langCode);
void StoryLoc_Shutdown(void);

// Switch language at runtime (clears table and reloads base + patches for langCode).
bool StoryLoc_SetLanguage(const char *langCode);
const char *StoryLoc_GetLanguage(void);

// Reload active language tables & post-release patches from disk (supports live editing).
bool StoryLoc_Reload(void);

// Load an extra TSV file (later entries override earlier ones with the same key).
int StoryLoc_LoadTsvFile(const char *path);

// Look up a dialogue line (key -> localized speaker & text). Never returns NULL for text.
const char *StoryLoc_GetLine(const char *key,
                             const char **outSpeaker,
                             const char *fallbackSpeaker,
                             const char *fallbackText);

// Look up a single UI/prompt/title string. Never returns NULL if fallback != NULL.
const char *StoryLoc_GetString(const char *key, const char *fallback);

int StoryLoc_GetEntryCount(void);

#endif // STORY_LOC_H
