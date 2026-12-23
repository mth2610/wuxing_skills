// story/story_name_subst.h
// Pure C99 UTF-8 safe runtime substitution of the default protagonist name ("A Bá")
// with the player's chosen name. Never modifies assets/story/book01/*.txt on disk.
#ifndef STORY_NAME_SUBST_H
#define STORY_NAME_SUBST_H

#include <stddef.h>

// Replaces occurrences of "A Bá" (on word/punctuation boundaries) with playerName.
// Fast path: returns `text` unchanged when playerName is NULL, empty, or equals "A Bá".
// Never cuts mid-UTF-8 codepoint when truncating to outCap.
const char *StoryName_Subst(const char *text, const char *playerName, char *outBuf, size_t outCap);

// Exact-match speaker substitution (returns playerName if speaker equals "A Bá").
const char *StoryName_SubstSpeaker(const char *speaker, const char *playerName);

#endif // STORY_NAME_SUBST_H
