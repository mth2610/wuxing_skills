// audio/voice_system.h
// Dialogue Voice-Over & Auto-Dubbing System.
// Priority 1: External drop-in voice packs at `assets/audio/voice/<lang>/<lineId>.{ogg,wav,mp3}`
//             (post-release patchable / DLC without recompiling).
// Priority 2: Built-in Auto-TTS dubbing (macOS native `say` with per-speaker casting;
//             disable via Voice_SetAutoTts(false) or env WUXING_AUTO_VOICE=0).
#ifndef VOICE_SYSTEM_H
#define VOICE_SYSTEM_H

#include <stdbool.h>

void Voice_Init(void);
void Voice_Shutdown(void);

// Enable/disable automatic TTS fallback when no pre-recorded voice file exists.
void Voice_SetAutoTts(bool enabled);
bool Voice_IsAutoTtsEnabled(void);
void Voice_SetVolume(float volume01);

// Speak a dialogue line. Stops any currently playing voice line first.
// lineId: stable key (e.g. "scene_cake_0") used to look up assets/audio/voice/<lang>/<lineId>.ogg/wav/mp3.
// speaker: speaker display name or ID (used for per-character TTS voice/rate casting).
// text: localized UTF-8 dialogue text.
// lang: active language code ("vi", "en", ...).
void Voice_Speak(const char *lineId, const char *speaker, const char *text, const char *lang);

// Immediately stop any active voice clip or TTS process.
void Voice_Stop(void);

// Returns true if a voice clip or TTS process is currently playing.
bool Voice_IsSpeaking(void);

// Returns true if the OS has a native TTS voice installed for the given language ("vi", "en").
bool Voice_HasNativeVoice(const char *lang);

#endif // VOICE_SYSTEM_H
