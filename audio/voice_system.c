// audio/voice_system.c
// External voice-pack player + async OS auto-TTS dubbing fallback.

#include "audio/voice_system.h"
#include "raylib.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

static bool  s_initialized = false;
static bool  s_autoTts = true;
static float s_volume = 0.92f;
static Sound s_activeSound = {0};
static bool  s_hasActiveSound = false;

#if defined(__APPLE__)
static pid_t s_ttsPid = -1;
static char  s_viVoiceName[64] = {0};
static bool  s_hasViVoice = false;
static bool  s_warnedMissingViVoice = false;

static void ProbeMacVoices(void)
{
    s_hasViVoice = false;
    s_viVoiceName[0] = '\0';
    FILE *fp = popen("/usr/bin/say -v '?' 2>/dev/null", "r");
    if (!fp) return;
    char line[256];
    while (fgets(line, sizeof(line), fp)) {
        if (strstr(line, "vi_VN") || strstr(line, "vi-VN")) {
            // Voice name is the first token before two spaces / locale column
            size_t len = 0;
            while (line[len] && line[len] != '\n' && line[len] != '\r') {
                if (line[len] == ' ' && line[len + 1] == ' ') break;
                len++;
            }
            while (len > 0 && line[len - 1] == ' ') len--;
            if (len > 0 && len < sizeof(s_viVoiceName)) {
                memcpy(s_viVoiceName, line, len);
                s_viVoiceName[len] = '\0';
                s_hasViVoice = true;
                break;
            }
        }
    }
    pclose(fp);
}
#endif

static void StopTtsProcess(void)
{
#if defined(__APPLE__)
    if (s_ttsPid > 0) {
        kill(s_ttsPid, SIGTERM);
        waitpid(s_ttsPid, NULL, WNOHANG);
        s_ttsPid = -1;
    }
#endif
}

void Voice_Stop(void)
{
    StopTtsProcess();
    if (s_hasActiveSound) {
        if (IsAudioDeviceReady()) {
            StopSound(s_activeSound);
            UnloadSound(s_activeSound);
        }
        s_activeSound = (Sound){0};
        s_hasActiveSound = false;
    }
}

void Voice_Init(void)
{
    if (s_initialized) return;
    const char *env = getenv("WUXING_AUTO_VOICE");
    if (env && (strcmp(env, "0") == 0 || strcmp(env, "false") == 0 || strcmp(env, "off") == 0)) {
        s_autoTts = false;
    } else {
        s_autoTts = true;
    }
#if defined(__APPLE__)
    ProbeMacVoices();
#endif
    s_initialized = true;
}

void Voice_Shutdown(void)
{
    Voice_Stop();
    s_initialized = false;
}

void Voice_SetAutoTts(bool enabled)
{
    s_autoTts = enabled;
    if (!enabled) StopTtsProcess();
}

bool Voice_IsAutoTtsEnabled(void)
{
    return s_autoTts;
}

void Voice_SetVolume(float volume01)
{
    if (volume01 < 0.0f) volume01 = 0.0f;
    if (volume01 > 1.0f) volume01 = 1.0f;
    s_volume = volume01;
    if (s_hasActiveSound && IsAudioDeviceReady()) {
        SetSoundVolume(s_activeSound, s_volume);
    }
}

static bool TryPlayVoicePackFile(const char *lineId, const char *lang)
{
    if (!lineId || !lineId[0] || !IsAudioDeviceReady()) return false;
    const char *code = (lang && lang[0]) ? lang : "vi";
    static const char *const kExts[] = { "ogg", "wav", "mp3" };
    char path[256];
    for (size_t i = 0; i < sizeof(kExts) / sizeof(kExts[0]); ++i) {
        snprintf(path, sizeof(path), "assets/audio/voice/%s/%s.%s", code, lineId, kExts[i]);
        if (FileExists(path)) {
            Sound snd = LoadSound(path);
            if (snd.frameCount > 0) {
                s_activeSound = snd;
                s_hasActiveSound = true;
                SetSoundVolume(s_activeSound, s_volume);
                PlaySound(s_activeSound);
                return true;
            }
        }
    }
    return false;
}

#if defined(__APPLE__)
static void SelectMacVoiceAndRate(const char *speaker, const char *lang,
                                  const char **outVoice, const char **outRate)
{
    const bool isEn = (lang && strncmp(lang, "en", 2) == 0);
    if (isEn) {
        *outVoice = "Samantha";
        *outRate = "178";
        if (!speaker) return;
        if (strstr(speaker, "Từ") || strstr(speaker, "Tu") || strstr(speaker, "Phác") ||
            strstr(speaker, "Phac") || strstr(speaker, "Sầm") || strstr(speaker, "Ninh")) {
            *outVoice = "Daniel";
            *outRate = "162";
        } else if (strstr(speaker, "Bá") || strstr(speaker, "Ba") || strstr(speaker, "Đực") || strstr(speaker, "Còi")) {
            *outVoice = "Alex";
            *outRate = "182";
        } else if (strstr(speaker, "Linh") || strstr(speaker, "Tí")) {
            *outVoice = "Samantha";
            *outRate = "198";
        }
        return;
    }
    // Vietnamese native macOS voice (e.g. "Linh") if installed, otherwise NULL = system default
    *outVoice = s_hasViVoice ? s_viVoiceName : NULL;
    *outRate = "178";
    if (!speaker) return;
    if (strstr(speaker, "Từ") || strstr(speaker, "Phác") || strstr(speaker, "Sầm") ||
        strstr(speaker, "Lựu") || strstr(speaker, "Sương") || strstr(speaker, "Ninh")) {
        *outRate = "156"; // Measured elder cadence
    } else if (strstr(speaker, "Tiểu Linh") || strstr(speaker, "Tí")) {
        *outRate = "198"; // Lively spirit / child cadence
    } else if (strstr(speaker, "A Mây") || strstr(speaker, "Hạnh") || strstr(speaker, "Liên")) {
        *outRate = "182";
    }
}
#endif

bool Voice_IsSpeaking(void)
{
    if (s_hasActiveSound && IsAudioDeviceReady() && IsSoundPlaying(s_activeSound)) {
        return true;
    }
#if defined(__APPLE__)
    if (s_ttsPid > 0) {
        int status = 0;
        pid_t r = waitpid(s_ttsPid, &status, WNOHANG);
        if (r == 0) return true;
        s_ttsPid = -1;
    }
#endif
    return false;
}

bool Voice_HasNativeVoice(const char *lang)
{
    if (!s_initialized) Voice_Init();
    if (lang && strncmp(lang, "en", 2) == 0) return true;
#if defined(__APPLE__)
    return s_hasViVoice;
#else
    return false;
#endif
}

void Voice_Speak(const char *lineId, const char *speaker, const char *text, const char *lang)
{
    if (!s_initialized) Voice_Init();
    Voice_Stop();
    if (!text || !text[0]) return;

    // 1. Pre-recorded external voice pack takes top priority (zero recompile post-release!)
    if (TryPlayVoicePackFile(lineId, lang)) return;

    // 2. Auto-TTS fallback (only when enabled and audio device is active — stays silent in headless captures)
    if (!s_autoTts || !IsAudioDeviceReady()) return;

#if defined(__APPLE__)
    // Reap any previously finished child process
    waitpid(-1, NULL, WNOHANG);
    const char *voice = NULL;
    const char *rate = "178";
    SelectMacVoiceAndRate(speaker, lang, &voice, &rate);
    if (!voice || !voice[0]) {
        // Never feed Vietnamese text to an English macOS voice — skip auto-TTS until
        // a voice pack (assets/audio/voice/vi/*.mp3) or native vi_VN voice is present.
        if (!s_warnedMissingViVoice) {
            s_warnedMissingViVoice = true;
            TraceLog(LOG_WARNING,
                     "[Voice] No native macOS voice for lang='%s' — skipping OS TTS (run "
                     "`pip3 install edge-tts && python3 scripts/generate_voice_pack.py --lang vi` "
                     "to generate neural Vietnamese voice pack).",
                     lang ? lang : "vi");
        }
        return;
    }
    pid_t pid = fork();
    if (pid == 0) {
        // Child process: invoke /usr/bin/say directly with argv (no shell escaping issues)
        execl("/usr/bin/say", "say", "-v", voice, "-r", rate, text, (char *)NULL);
        _exit(127);
    } else if (pid > 0) {
        s_ttsPid = pid;
    }
#else
    (void)speaker;
#endif
}
