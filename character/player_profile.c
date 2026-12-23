// character/player_profile.c
#include "character/player_profile.h"
#include "skills/skill_manager.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "skills/taiji/ngu_hanh_quyen/ngu_hanh_quyen.h"
#include "raylib.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
// Avoid including windows.h alongside raylib (conflicting API names).
#if defined(_MSC_VER)
__declspec(dllimport) int __stdcall MoveFileExA(const char *, const char *, unsigned long);
#else
__attribute__((dllimport)) int __stdcall MoveFileExA(const char *, const char *, unsigned long);
#endif
#elif defined(__unix__) || defined(__APPLE__)
#include <sys/stat.h>
#include <sys/types.h>
#endif

/* Default to authentic Nameless Story progression; pass --unlock-all for dev testing. */
#define PROFILE_TEST_UNLOCK_ALL_SKILLS 0

static PlayerProfile s_profile = {0};
static char s_savePath[256] = PLAYER_PROFILE_DEFAULT_SAVE_PATH;
static bool s_initialized = false;
static bool s_globalPersistenceEnabled = true;
static bool s_devUnlockAll = (PROFILE_TEST_UNLOCK_ALL_SKILLS != 0);
static bool s_dirty = false;
static float s_dirtyFlushTimer = 0.0f;

static inline void CopyStrBounded(char *dst, size_t dstCap, const char *src) {
    if (!dst || dstCap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t i = 0;
    for (; i + 1 < dstCap && src[i] != '\0'; ++i)
        dst[i] = src[i];
    dst[i] = '\0';
}

static uint32_t ComputeProfileHash(const PlayerProfile *p) {
    uint32_t h = 2166136261u;
    const unsigned char *bytes = (const unsigned char *)p;
    size_t len = offsetof(PlayerProfile, integrityHash);
    for (size_t i = 0; i < len; i++) {
        h ^= bytes[i];
        h *= 16777619u;
    }
    return h;
}

static void InitDefaultProfile(PlayerProfile *p) {
    memset(p, 0, sizeof(*p));
    p->profileVersion = PLAYER_PROFILE_VERSION;
    p->storyModeActive = true;
    p->setupCompleted = false;
    CopyStrBounded(p->playerName, sizeof(p->playerName), PLAYER_DEFAULT_NAME);
    p->playerGender = (uint8_t)PLAYER_GENDER_MALE;
    p->facePreset = 0u;
    p->gold = 30;
    p->daTauPoints = 0;
    p->daTauTokens = 0;
    p->herbs = 0;
    p->potions[POTION_HEAL_HP] = 1;
    p->potions[POTION_RESTORE_MANA] = 0;
    p->potions[POTION_EARTH_MIGHT] = 0;
    p->potions[POTION_SKILL_XP_BOOST] = 0;
    p->potions[POTION_QI_ELIXIR] = 0;
    p->daTauStreak = 0;
    p->daTauTotalCompleted = 0;

    p->cultivationRealm = (uint8_t)CULT_PHAM_NHAN;
    p->cultivationQi = 0u;
    p->activeTamPhapMain = -1;
    p->activeTamPhapSub = -1;
    p->unlockedTamPhapMask = 0u;
    p->currentStoryQuestId = 0;
    p->storyObjectiveProgress = 0;
    p->unlockedLoreMask = 0u;
    p->lastRealmId = 1; // Thanh Mộc Cốc (Sông Quao — Bạch Khê Thôn)
    p->lastPosX = 0.0f;
    p->lastPosZ = 0.0f;

    for (int i = 0; i < MAX_PROFILE_SKILLS; i++) {
        p->skillLevel[i] = 1;
        p->skillXp[i] = 0;
        p->skillUnlocked[i] = s_devUnlockAll;
    }

    for (int s = 0; s < PROFILE_SKILL_SLOTS; s++) {
        p->equippedSkillNames[s][0] = '\0';
    }
    p->integrityHash = ComputeProfileHash(p);
}

// -----------------------------------------------------------------------------
// Bounded Single-Pass JSON Parser (O(N), handles escapes, unsigned 32-bit, nulls)
// -----------------------------------------------------------------------------

static inline const char *JsonWs(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
    return p;
}

static inline int JsonHex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool JsonCodeUnit(const char **p, unsigned *u) {
    *u = 0;
    for (int i = 0; i < 4; ++i) {
        int h = JsonHex(**p);
        if (h < 0) return false;
        *u = (*u << 4) | (unsigned)h;
        ++*p;
    }
    return true;
}

static const char *JsonReadStringToken(const char *p, char *out, size_t cap, bool *outOk) {
    if (outOk) *outOk = false;
    if (!p || *p++ != '"') return NULL;
    size_t n = 0;
    bool fits = true;
    while (*p && *p != '"') {
        unsigned char bytes[4];
        size_t count = 1;
        unsigned c = (unsigned char)*p++;
        if (c < 32u) return NULL;
        if (c == '\\') {
            c = (unsigned char)*p;
            if (!c) return NULL;
            ++p;
            switch (c) {
            case '"': case '\\': case '/': break;
            case 'b': c = 8; break;
            case 'f': c = 12; break;
            case 'n': c = 10; break;
            case 'r': c = 13; break;
            case 't': c = 9; break;
            case 'u': {
                if (!JsonCodeUnit(&p, &c)) return NULL;
                if (c >= 0xd800u && c <= 0xdbffu) {
                    if (*p != '\\' || p[1] != 'u') return NULL;
                    p += 2;
                    unsigned low;
                    if (!JsonCodeUnit(&p, &low) || low < 0xdc00u || low > 0xdfffu) return NULL;
                    c = 0x10000u + ((c - 0xd800u) << 10) + (low - 0xdc00u);
                } else if (c >= 0xdc00u && c <= 0xdfffu) {
                    return NULL;
                }
                if (c == 0u && out) fits = false;
                if (c >= 0x10000u) {
                    bytes[0] = (unsigned char)(0xf0u | (c >> 18));
                    bytes[1] = (unsigned char)(0x80u | ((c >> 12) & 63u));
                    bytes[2] = (unsigned char)(0x80u | ((c >> 6) & 63u));
                    bytes[3] = (unsigned char)(0x80u | (c & 63u));
                    count = 4;
                } else if (c >= 0x800u) {
                    bytes[0] = (unsigned char)(0xe0u | (c >> 12));
                    bytes[1] = (unsigned char)(0x80u | ((c >> 6) & 63u));
                    bytes[2] = (unsigned char)(0x80u | (c & 63u));
                    count = 3;
                } else if (c >= 0x80u) {
                    bytes[0] = (unsigned char)(0xc0u | (c >> 6));
                    bytes[1] = (unsigned char)(0x80u | (c & 63u));
                    count = 2;
                }
                break;
            }
            default: return NULL;
            }
        }
        if (count == 1) bytes[0] = (unsigned char)c;
        if (out && fits) {
            if (n >= cap || count >= cap - n) fits = false;
            else { memcpy(out + n, bytes, count); n += count; }
        }
    }
    if (*p != '"') return NULL;
    if (out) {
        if (fits && n < cap) {
            out[n] = '\0';
            if (outOk) *outOk = true;
        } else {
            out[0] = '\0';
        }
    } else if (outOk) {
        *outOk = true;
    }
    return p + 1;
}

static const char *JsonSkipValue(const char *p, unsigned depth) {
    if (!p || depth > 32u) return NULL;
    p = JsonWs(p);
    if (*p == '"') return JsonReadStringToken(p, NULL, 0, NULL);
    if (*p == '{' || *p == '[') {
        bool isObj = (*p == '{');
        char close = isObj ? '}' : ']';
        p = JsonWs(p + 1);
        if (*p == close) return p + 1;
        for (;;) {
            if (isObj) {
                p = JsonReadStringToken(p, NULL, 0, NULL);
                if (!p) return NULL;
                p = JsonWs(p);
                if (*p != ':') return NULL;
                ++p;
            }
            p = JsonSkipValue(p, depth + 1u);
            if (!p) return NULL;
            p = JsonWs(p);
            if (*p == close) return p + 1;
            if (*p != ',') return NULL;
            p = JsonWs(p + 1);
        }
    }
    if (strncmp(p, "true", 4) == 0 || strncmp(p, "null", 4) == 0) return p + 4;
    if (strncmp(p, "false", 5) == 0) return p + 5;
    if (*p == '-' || (*p >= '0' && *p <= '9')) {
        if (*p == '-') ++p;
        if (*p < '0' || *p > '9') return NULL;
        while (*p >= '0' && *p <= '9') ++p;
        if (*p == '.') {
            ++p;
            if (*p < '0' || *p > '9') return NULL;
            while (*p >= '0' && *p <= '9') ++p;
        }
        if (*p == 'e' || *p == 'E') {
            ++p;
            if (*p == '+' || *p == '-') ++p;
            if (*p < '0' || *p > '9') return NULL;
            while (*p >= '0' && *p <= '9') ++p;
        }
        return p;
    }
    return NULL;
}

static bool ParseNonNegIntToken(const char *begin, const char *end, int *outVal) {
    if (!begin || begin >= end) return false;
    if (*begin != '-' && (*begin < '0' || *begin > '9')) return false;
    errno = 0;
    char *pEnd = NULL;
    long long v = strtoll(begin, &pEnd, 10);
    if (pEnd != end || errno == ERANGE) return false;
    if (v < 0) v = 0;
    if (v > INT_MAX) v = INT_MAX;
    *outVal = (int)v;
    return true;
}

static bool ParseUint32Token(const char *begin, const char *end, uint32_t *outVal) {
    if (!begin || begin >= end) return false;
    if (*begin < '0' || *begin > '9') return false;
    errno = 0;
    char *pEnd = NULL;
    unsigned long long v = strtoull(begin, &pEnd, 10);
    if (pEnd != end || errno == ERANGE) return false;
    if (v > UINT32_MAX) v = UINT32_MAX;
    *outVal = (uint32_t)v;
    return true;
}

static bool ParseSignedIntToken(const char *begin, const char *end, int *outVal) {
    if (!begin || begin >= end) return false;
    if (*begin != '-' && (*begin < '0' || *begin > '9')) return false;
    errno = 0;
    char *pEnd = NULL;
    long long v = strtoll(begin, &pEnd, 10);
    if (pEnd != end || errno == ERANGE) return false;
    if (v < INT_MIN) v = INT_MIN;
    if (v > INT_MAX) v = INT_MAX;
    *outVal = (int)v;
    return true;
}

static bool ParseFloatToken(const char *begin, const char *end, float *outVal) {
    if (!begin || begin >= end) return false;
    char buf[48];
    size_t len = (size_t)(end - begin);
    if (len == 0 || len >= sizeof(buf)) return false;
    memcpy(buf, begin, len);
    buf[len] = '\0';
    errno = 0;
    char *pEnd = NULL;
    float v = strtof(buf, &pEnd);
    if (pEnd != buf + len || errno == ERANGE || !isfinite(v)) return false;
    *outVal = v;
    return true;
}

static bool ParseSuffixIndex(const char *s, int maxCount, int *outIdx) {
    if (!s || *s < '0' || *s > '9') return false;
    int val = 0;
    while (*s) {
        if (*s < '0' || *s > '9') return false;
        int d = *s++ - '0';
        if (val > (INT_MAX - d) / 10) return false;
        val = val * 10 + d;
    }
    if (val < 0 || val >= maxCount) return false;
    *outIdx = val;
    return true;
}

bool PlayerProfile_LoadFromFile(PlayerProfile *out, const char *filePath) {
    if (!out || !filePath || !filePath[0] || !FileExists(filePath)) return false;
    char *text = LoadFileText(filePath);
    if (!text) return false;

    const char *p = text;
    if ((unsigned char)p[0] == 0xEFu && (unsigned char)p[1] == 0xBBu && (unsigned char)p[2] == 0xBFu)
        p += 3;
    p = JsonWs(p);
    if (*p != '{') {
        UnloadFileText(text);
        return false;
    }

    PlayerProfile parsed;
    InitDefaultProfile(&parsed);

    bool ok = true;
    p = JsonWs(p + 1);
    while (*p && *p != '}') {
        char key[96];
        bool keyOk = false;
        const char *afterKey = JsonReadStringToken(p, key, sizeof(key), &keyOk);
        if (!afterKey) { ok = false; break; }
        p = JsonWs(afterKey);
        if (*p != ':') { ok = false; break; }
        p = JsonWs(p + 1);

        const char *valBegin = p;
        const char *valEnd = JsonSkipValue(p, 0);
        if (!valEnd) { ok = false; break; }

        if (keyOk) {
            int iv = 0;
            uint32_t uv = 0;
            int idx = 0;

            if (strcmp(key, "profileVersion") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.profileVersion = iv;
            } else if (strcmp(key, "setupCompleted") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.setupCompleted = (iv != 0);
            } else if (strcmp(key, "playerName") == 0 && *valBegin == '"') {
                char buf[PLAYER_NAME_MAX_LEN];
                bool strOk = false;
                if (JsonReadStringToken(valBegin, buf, sizeof(buf), &strOk) == valEnd && strOk && buf[0] != '\0') {
                    CopyStrBounded(parsed.playerName, sizeof(parsed.playerName), buf);
                }
            } else if (strcmp(key, "playerGender") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) {
                    parsed.playerGender = (uint8_t)(iv == PLAYER_GENDER_FEMALE ? PLAYER_GENDER_FEMALE : PLAYER_GENDER_MALE);
                }
            } else if (strcmp(key, "facePreset") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) {
                    if (iv > 255) iv = 255;
                    parsed.facePreset = (uint8_t)iv;
                }
            } else if (strcmp(key, "skinTone") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.skinToneIdx = (uint8_t)(iv < 5 ? iv : 0);
            } else if (strcmp(key, "hairColor") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.hairColorIdx = (uint8_t)(iv < 6 ? iv : 0);
            } else if (strcmp(key, "faceDetail") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.faceDetailId = (uint8_t)(iv < 6 ? iv : 0);
            } else if (strncmp(key, "fm_", 3) == 0) {
                if (ParseSuffixIndex(key + 3, 11, &idx)) {
                    float fv = 0.0f;
                    if (ParseFloatToken(valBegin, valEnd, &fv)) {
                        if (fv < -1.0f) fv = -1.0f;
                        if (fv >  1.0f) fv =  1.0f;
                        parsed.faceMorphs[idx] = fv;
                    }
                }
            } else if (strcmp(key, "storyModeActive") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.storyModeActive = (iv != 0);
            } else if (strcmp(key, "gold") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.gold = iv;
            } else if (strcmp(key, "daTauPoints") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.daTauPoints = iv;
            } else if (strcmp(key, "daTauTokens") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.daTauTokens = iv;
            } else if (strcmp(key, "herbs") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.herbs = iv;
            } else if (strcmp(key, "daTauStreak") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.daTauStreak = iv;
            } else if (strcmp(key, "daTauTotalCompleted") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.daTauTotalCompleted = iv;
            } else if (strcmp(key, "cultivationRealm") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) {
                    if (iv >= CULT_REALM_COUNT) iv = CULT_REALM_COUNT - 1;
                    parsed.cultivationRealm = (uint8_t)iv;
                }
            } else if (strcmp(key, "cultivationQi") == 0) {
                if (ParseUint32Token(valBegin, valEnd, &uv)) parsed.cultivationQi = uv;
            } else if (strcmp(key, "activeTamPhapMain") == 0) {
                if (ParseSignedIntToken(valBegin, valEnd, &iv)) {
                    if (iv < -1 || iv >= PROFILE_MAX_TAM_PHAP) iv = -1;
                    parsed.activeTamPhapMain = (int8_t)iv;
                }
            } else if (strcmp(key, "activeTamPhapSub") == 0) {
                if (ParseSignedIntToken(valBegin, valEnd, &iv)) {
                    if (iv < -1 || iv >= PROFILE_MAX_TAM_PHAP) iv = -1;
                    parsed.activeTamPhapSub = (int8_t)iv;
                }
            } else if (strcmp(key, "unlockedTamPhapMask") == 0) {
                if (ParseUint32Token(valBegin, valEnd, &uv)) parsed.unlockedTamPhapMask = uv;
            } else if (strcmp(key, "currentStoryQuestId") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.currentStoryQuestId = iv;
            } else if (strcmp(key, "storyObjectiveProgress") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.storyObjectiveProgress = iv;
            } else if (strcmp(key, "unlockedLoreMask") == 0) {
                if (ParseUint32Token(valBegin, valEnd, &uv)) parsed.unlockedLoreMask = uv;
            } else if (strcmp(key, "lastRealmId") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.lastRealmId = (iv >= 0 && iv < 5) ? iv : 1;
            } else if (strcmp(key, "lastPosX") == 0) {
                float fv = 0.0f;
                if (ParseFloatToken(valBegin, valEnd, &fv)) parsed.lastPosX = fv;
            } else if (strcmp(key, "lastPosZ") == 0) {
                float fv = 0.0f;
                if (ParseFloatToken(valBegin, valEnd, &fv)) parsed.lastPosZ = fv;
            } else if (strncmp(key, "storyFlag_", 10) == 0) {
                if (ParseSuffixIndex(key + 10, PROFILE_STORY_FLAG_WORDS, &idx) &&
                    ParseUint32Token(valBegin, valEnd, &uv)) {
                    parsed.storyFlags[idx] = uv;
                }
            } else if (strncmp(key, "poiFlag_", 8) == 0) {
                if (ParseSuffixIndex(key + 8, PROFILE_POI_FLAG_WORDS, &idx) &&
                    ParseUint32Token(valBegin, valEnd, &uv)) {
                    parsed.discoveredPois[idx] = uv;
                }
            } else if (strcmp(key, "pvpMatchesToday") == 0) {
                if (ParseNonNegIntToken(valBegin, valEnd, &iv)) parsed.pvpMatchesToday = iv;
            } else if (strcmp(key, "pvpDayStamp") == 0) {
                if (ParseUint32Token(valBegin, valEnd, &uv)) parsed.pvpDayStamp = uv;
            } else if (strncmp(key, "potion_", 7) == 0) {
                if (ParseSuffixIndex(key + 7, POTION_TYPE_COUNT, &idx) &&
                    ParseNonNegIntToken(valBegin, valEnd, &iv)) {
                    parsed.potions[idx] = iv;
                }
            } else if (strncmp(key, "stone_", 6) == 0) {
                if (ParseSuffixIndex(key + 6, 5, &idx) &&
                    ParseNonNegIntToken(valBegin, valEnd, &iv)) {
                    parsed.elementalStones[idx] = iv;
                }
            } else if (strncmp(key, "scroll_", 7) == 0) {
                if (ParseSuffixIndex(key + 7, PROFILE_MAX_SETS, &idx) &&
                    ParseNonNegIntToken(valBegin, valEnd, &iv)) {
                    parsed.setScrolls[idx] = iv;
                }
            } else if (strncmp(key, "slot_", 5) == 0) {
                if (ParseSuffixIndex(key + 5, PROFILE_SKILL_SLOTS, &idx) && *valBegin == '"') {
                    char buf[PROFILE_SKILL_NAME_LEN];
                    bool strOk = false;
                    if (JsonReadStringToken(valBegin, buf, sizeof(buf), &strOk) == valEnd && strOk && buf[0] != '\0') {
                        CopyStrBounded(parsed.equippedSkillNames[idx], PROFILE_SKILL_NAME_LEN, buf);
                    }
                }
            } else if (strncmp(key, "sk_unl_", 7) == 0) {
                int sIdx = Skill_GetIndexByName(key + 7);
                if (sIdx >= 0 && sIdx < MAX_PROFILE_SKILLS && ParseNonNegIntToken(valBegin, valEnd, &iv)) {
                    parsed.skillUnlocked[sIdx] = (iv != 0);
                }
            } else if (strncmp(key, "sk_lvl_", 7) == 0) {
                int sIdx = Skill_GetIndexByName(key + 7);
                if (sIdx >= 0 && sIdx < MAX_PROFILE_SKILLS && ParseNonNegIntToken(valBegin, valEnd, &iv)) {
                    if (iv < 1) iv = 1;
                    if (iv > 10) iv = 10;
                    parsed.skillLevel[sIdx] = (uint8_t)iv;
                }
            } else if (strncmp(key, "sk_xp_", 6) == 0) {
                int sIdx = Skill_GetIndexByName(key + 6);
                if (sIdx >= 0 && sIdx < MAX_PROFILE_SKILLS && ParseUint32Token(valBegin, valEnd, &uv)) {
                    parsed.skillXp[sIdx] = uv;
                }
            }
        }

        p = JsonWs(valEnd);
        if (*p == ',') {
            p = JsonWs(p + 1);
            if (*p == '}') { ok = false; break; }
        } else if (*p == '}') {
            break;
        } else {
            ok = false;
            break;
        }
    }

    if (ok && *p == '}') {
        p = JsonWs(p + 1);
        if (*p != '\0') ok = false;
    } else {
        ok = false;
    }

    UnloadFileText(text);
    if (!ok) {
        TraceLog(LOG_WARNING, "PLAYER_PROFILE: Corrupt JSON in '%s'; ignoring save", filePath);
        return false;
    }

    if (s_devUnlockAll) {
        int count = GetRegisteredSkillCount();
        if (count > MAX_PROFILE_SKILLS) count = MAX_PROFILE_SKILLS;
        for (int i = 0; i < count; i++) {
            parsed.skillUnlocked[i] = true;
        }
    }

    if (parsed.profileVersion < PLAYER_PROFILE_VERSION) {
        parsed.profileVersion = PLAYER_PROFILE_VERSION;
        parsed.storyModeActive = true;
        if (parsed.lastRealmId < 0 || parsed.lastRealmId >= 5) parsed.lastRealmId = 1;
    }

    parsed.integrityHash = ComputeProfileHash(&parsed);
    *out = parsed;
    return true;
}

// -----------------------------------------------------------------------------
// Atomic Persistence (Creates parent directories, writes .tmp, atomic rename)
// -----------------------------------------------------------------------------

static void EnsureParentDirectories(const char *filePath) {
    if (!filePath || !*filePath) return;
    size_t len = strlen(filePath);
    if (len == 0 || len >= 512) return;

    char dirBuf[512];
    memcpy(dirBuf, filePath, len + 1);
    for (size_t i = 1; i < len; ++i) {
        if (dirBuf[i] == '/' || dirBuf[i] == '\\') {
#if defined(_WIN32)
            if (i == 2 && dirBuf[1] == ':') continue;
#endif
            char saved = dirBuf[i];
            dirBuf[i] = '\0';
            if (dirBuf[0] != '\0' && !DirectoryExists(dirBuf)) {
#if defined(_WIN32)
                (void)_mkdir(dirBuf);
#elif defined(__unix__) || defined(__APPLE__)
                (void)mkdir(dirBuf, 0755);
#endif
            }
            dirBuf[i] = saved;
        }
    }
}

static void JsonWriteEscaped(FILE *f, const char *s, size_t cap) {
    fputc('"', f);
    for (size_t i = 0; i < cap && s[i]; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') { fputc('\\', f); fputc(c, f); }
        else if (c < 32u) fprintf(f, "\\u%04x", (unsigned)c);
        else fputc(c, f);
    }
    fputc('"', f);
}

static void JsonWritePrefixedKey(FILE *f, const char *prefix, const char *suffix, size_t suffixCap) {
    fputc('"', f);
    fputs(prefix, f);
    for (size_t i = 0; i < suffixCap && suffix[i]; ++i) {
        unsigned char c = (unsigned char)suffix[i];
        if (c == '"' || c == '\\') { fputc('\\', f); fputc(c, f); }
        else if (c < 32u) fprintf(f, "\\u%04x", (unsigned)c);
        else fputc(c, f);
    }
    fputc('"', f);
}

bool PlayerProfile_SaveToFile(const PlayerProfile *p, const char *filePath) {
    if (!p || !filePath || !filePath[0]) return false;

    size_t pathLen = strlen(filePath);
    if (pathLen > SIZE_MAX - 5) return false;
    char *tempPath = (char *)malloc(pathLen + 5);
    if (!tempPath) return false;
    memcpy(tempPath, filePath, pathLen);
    memcpy(tempPath + pathLen, ".tmp", 5);

    EnsureParentDirectories(filePath);
    FILE *f = fopen(tempPath, "wb");
    if (!f) {
        free(tempPath);
        return false;
    }

    uint32_t hash = ComputeProfileHash(p);
    fprintf(f, "{\n");
    fprintf(f, "  \"profileVersion\": %d,\n", p->profileVersion > 0 ? p->profileVersion : PLAYER_PROFILE_VERSION);
    fprintf(f, "  \"setupCompleted\": %d,\n", p->setupCompleted ? 1 : 0);
    fprintf(f, "  \"playerName\": ");
    JsonWriteEscaped(f, p->playerName[0] ? p->playerName : PLAYER_DEFAULT_NAME, sizeof(p->playerName));
    fputs(",\n", f);
    fprintf(f, "  \"playerGender\": %u,\n", (unsigned int)p->playerGender);
    fprintf(f, "  \"facePreset\": %u,\n", (unsigned int)p->facePreset);
    fprintf(f, "  \"skinTone\": %u,\n", (unsigned int)p->skinToneIdx);
    fprintf(f, "  \"hairColor\": %u,\n", (unsigned int)p->hairColorIdx);
    fprintf(f, "  \"faceDetail\": %u,\n", (unsigned int)p->faceDetailId);
    for (int i = 0; i < 11; ++i) {
        if (fabsf(p->faceMorphs[i]) > 1e-4f) {
            fprintf(f, "  \"fm_%d\": %.3f,\n", i, p->faceMorphs[i]);
        }
    }
    fprintf(f, "  \"storyModeActive\": %d,\n", p->storyModeActive ? 1 : 0);
    fprintf(f, "  \"gold\": %d,\n", p->gold);
    fprintf(f, "  \"daTauPoints\": %d,\n", p->daTauPoints);
    fprintf(f, "  \"daTauTokens\": %d,\n", p->daTauTokens);
    fprintf(f, "  \"herbs\": %d,\n", p->herbs);
    fprintf(f, "  \"daTauStreak\": %d,\n", p->daTauStreak);
    fprintf(f, "  \"daTauTotalCompleted\": %d,\n", p->daTauTotalCompleted);
    fprintf(f, "  \"cultivationRealm\": %u,\n", (unsigned int)p->cultivationRealm);
    fprintf(f, "  \"cultivationQi\": %u,\n", (unsigned int)p->cultivationQi);
    fprintf(f, "  \"activeTamPhapMain\": %d,\n", (int)p->activeTamPhapMain);
    fprintf(f, "  \"activeTamPhapSub\": %d,\n", (int)p->activeTamPhapSub);
    fprintf(f, "  \"unlockedTamPhapMask\": %u,\n", (unsigned int)p->unlockedTamPhapMask);
    fprintf(f, "  \"currentStoryQuestId\": %d,\n", p->currentStoryQuestId);
    fprintf(f, "  \"storyObjectiveProgress\": %d,\n", p->storyObjectiveProgress);
    fprintf(f, "  \"unlockedLoreMask\": %u,\n", (unsigned int)p->unlockedLoreMask);
    fprintf(f, "  \"lastRealmId\": %d,\n", p->lastRealmId);
    fprintf(f, "  \"lastPosX\": %.2f,\n", p->lastPosX);
    fprintf(f, "  \"lastPosZ\": %.2f,\n", p->lastPosZ);
    for (int w = 0; w < PROFILE_STORY_FLAG_WORDS; w++) {
        if (p->storyFlags[w] != 0u) {
            fprintf(f, "  \"storyFlag_%d\": %u,\n", w, (unsigned int)p->storyFlags[w]);
        }
    }
    for (int w = 0; w < PROFILE_POI_FLAG_WORDS; w++) {
        if (p->discoveredPois[w] != 0u) {
            fprintf(f, "  \"poiFlag_%d\": %u,\n", w, (unsigned int)p->discoveredPois[w]);
        }
    }
    for (int pt = 0; pt < POTION_TYPE_COUNT; pt++) {
        fprintf(f, "  \"potion_%d\": %d,\n", pt, p->potions[pt]);
    }
    for (int e = 0; e < 5; e++) {
        fprintf(f, "  \"stone_%d\": %d,\n", e, p->elementalStones[e]);
    }
    for (int st = 0; st < PROFILE_MAX_SETS; st++) {
        if (p->setScrolls[st] > 0) {
            fprintf(f, "  \"scroll_%d\": %d,\n", st, p->setScrolls[st]);
        }
    }
    fprintf(f, "  \"pvpMatchesToday\": %d,\n", p->pvpMatchesToday);
    fprintf(f, "  \"pvpDayStamp\": %u,\n", (unsigned int)p->pvpDayStamp);
    for (int s = 0; s < PROFILE_SKILL_SLOTS; s++) {
        fprintf(f, "  \"slot_%d\": ", s);
        JsonWriteEscaped(f, p->equippedSkillNames[s], PROFILE_SKILL_NAME_LEN);
        fputs(",\n", f);
    }

    int count = GetRegisteredSkillCount();
    if (count > MAX_PROFILE_SKILLS) count = MAX_PROFILE_SKILLS;
    for (int i = 0; i < count; i++) {
        const char *name = GetRegisteredSkillName(i);
        if (!name || name[0] == '\0') continue;
        if (!p->skillUnlocked[i] && p->skillLevel[i] <= 1 && p->skillXp[i] == 0) continue;
        fputs("  ", f);
        JsonWritePrefixedKey(f, "sk_unl_", name, PROFILE_SKILL_NAME_LEN);
        fprintf(f, ": %d,\n", p->skillUnlocked[i] ? 1 : 0);
        fputs("  ", f);
        JsonWritePrefixedKey(f, "sk_lvl_", name, PROFILE_SKILL_NAME_LEN);
        fprintf(f, ": %d,\n", (int)p->skillLevel[i]);
        fputs("  ", f);
        JsonWritePrefixedKey(f, "sk_xp_", name, PROFILE_SKILL_NAME_LEN);
        fprintf(f, ": %u,\n", (unsigned int)p->skillXp[i]);
    }
    fprintf(f, "  \"integrityHash\": %u\n", (unsigned int)hash);
    fprintf(f, "}\n");

    bool ok = !ferror(f);
    if (fflush(f) != 0) ok = false;
    if (fclose(f) != 0) ok = false;

    if (ok) {
#if defined(_WIN32)
        ok = MoveFileExA(tempPath, filePath, 1ul /* REPLACE_EXISTING */ | 8ul /* WRITE_THROUGH */) != 0;
#else
        ok = (rename(tempPath, filePath) == 0);
#endif
    }
    if (!ok) {
        remove(tempPath);
        TraceLog(LOG_WARNING, "PLAYER_PROFILE: Failed to save '%s'", filePath);
    }
    free(tempPath);
    return ok;
}

// -----------------------------------------------------------------------------
// Global Profile & Progression API
// -----------------------------------------------------------------------------

void PlayerProfile_InitGlobal(const char *savePath) {
    if (savePath && savePath != s_savePath && savePath[0] != '\0') {
        if (strlen(savePath) < sizeof(s_savePath)) {
            CopyStrBounded(s_savePath, sizeof(s_savePath), savePath);
        } else {
            TraceLog(LOG_WARNING, "PLAYER_PROFILE: Save path too long; keeping '%s'", s_savePath);
        }
    }
    if (!PlayerProfile_LoadFromFile(&s_profile, s_savePath)) {
        InitDefaultProfile(&s_profile);
    }
    s_dirty = false;
    s_dirtyFlushTimer = 0.0f;
    s_initialized = true;
}

PlayerProfile *PlayerProfile_GetGlobal(void) {
    if (!s_initialized) {
        PlayerProfile_InitGlobal(s_savePath);
    }
    return &s_profile;
}

void PlayerProfile_SetGlobalPersistenceEnabled(bool enabled) {
    s_globalPersistenceEnabled = enabled;
    if (!enabled) {
        s_dirty = false;
        s_dirtyFlushTimer = 0.0f;
    }
}

void PlayerProfile_SetDevUnlockAll(bool enabled) {
    s_devUnlockAll = enabled;
    if (enabled && s_initialized) {
        int count = GetRegisteredSkillCount();
        if (count > MAX_PROFILE_SKILLS) count = MAX_PROFILE_SKILLS;
        for (int i = 0; i < count; i++) {
            s_profile.skillUnlocked[i] = true;
        }
        s_profile.integrityHash = ComputeProfileHash(&s_profile);
    }
}

bool PlayerProfile_IsDevUnlockAll(void) {
    return s_devUnlockAll;
}

void PlayerProfile_ResetNewJourney(void) {
    InitDefaultProfile(&s_profile);
    s_initialized = true;
    PlayerProfile_SaveGlobal();
}

bool PlayerProfile_SaveGlobal(void) {
    if (!s_initialized) return false;
    s_profile.integrityHash = ComputeProfileHash(&s_profile);
    if (!s_globalPersistenceEnabled) {
        s_dirty = false;
        s_dirtyFlushTimer = 0.0f;
        return true;
    }
    bool ok = PlayerProfile_SaveToFile(&s_profile, s_savePath);
    s_dirtyFlushTimer = 0.0f;
    if (ok) {
        s_dirty = false;
    }
    return ok;
}

void PlayerProfile_MarkDirty(void) {
    if (!s_initialized) PlayerProfile_InitGlobal(s_savePath);
    s_dirty = s_globalPersistenceEnabled;
}

void PlayerProfile_FlushIfDirty(float dt, bool forceNow) {
    if (!s_initialized || !s_dirty) return;
    if (isfinite(dt) && dt > 0.0f) {
        s_dirtyFlushTimer += dt;
    }
    if (forceNow || s_dirtyFlushTimer >= 12.0f) {
        PlayerProfile_SaveGlobal();
    }
}

bool PlayerProfile_UnlockSkill(int skillIndex) {
    PlayerProfile *p = PlayerProfile_GetGlobal();
    if (skillIndex < 0 || skillIndex >= MAX_PROFILE_SKILLS) return false;
    if (p->skillUnlocked[skillIndex]) return false;
    p->skillUnlocked[skillIndex] = true;
    if (p->skillLevel[skillIndex] < 1) p->skillLevel[skillIndex] = 1;
    p->integrityHash = ComputeProfileHash(p);
    return true;
}

bool PlayerProfile_UnlockSkillByName(const char *skillName, bool autoEquip) {
    if (!skillName || skillName[0] == '\0') return false;
    int idx = Skill_GetIndexByName(skillName);
    if (idx < 0 || idx >= MAX_PROFILE_SKILLS) return false;
    bool newlyUnlocked = PlayerProfile_UnlockSkill(idx);
    if (autoEquip) {
        PlayerProfile *p = PlayerProfile_GetGlobal();
        bool alreadyEquipped = false;
        for (int s = 0; s < PROFILE_SKILL_SLOTS; s++) {
            if (strcmp(p->equippedSkillNames[s], skillName) == 0) {
                alreadyEquipped = true;
                break;
            }
        }
        if (!alreadyEquipped) {
            VoHocRole role = VoHoc_GetSkillRoleByName(skillName);
            int startSlot = (role == VH_ROLE_SUPPORT) ? PROFILE_STRIKE_SLOTS : 0;
            int endSlot   = (role == VH_ROLE_SUPPORT) ? PROFILE_SKILL_SLOTS : PROFILE_STRIKE_SLOTS;
            for (int s = startSlot; s < endSlot; s++) {
                if (PlayerProfile_IsSlotUnlocked(s, false) && p->equippedSkillNames[s][0] == '\0') {
                    PlayerProfile_EquipSkillSlot(s, idx);
                    break;
                }
            }
        }
    }
    return newlyUnlocked;
}

bool PlayerProfile_IsSkillUnlocked(int skillIndex) {
    if (s_devUnlockAll) return true;
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    if (skillIndex < 0 || skillIndex >= MAX_PROFILE_SKILLS) return false;
    return p->skillUnlocked[skillIndex];
}

int PlayerProfile_CountUnlockedSkills(void) {
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    int total = GetRegisteredSkillCount();
    if (total > MAX_PROFILE_SKILLS) total = MAX_PROFILE_SKILLS;
    int cnt = 0;
    for (int i = 0; i < total; i++) {
        if (s_devUnlockAll || p->skillUnlocked[i]) cnt++;
    }
    return cnt;
}

int PlayerProfile_GetUnlockedSkillSlotCount(bool isPvP) {
    if (isPvP || s_devUnlockAll || PlayerProfile_HasStoryFlag(NHQ_STORY_FLAG_MASTERED))
        return PROFILE_SKILL_SLOTS;
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    switch ((CultivationRealm)p->cultivationRealm) {
        case CULT_PHAM_NHAN:  return 2; // 2 Strike slots (basic opening moves)
        case CULT_LUYEN_KHI:  return 4; // 3 Strike + 1 Support (slot 5)
        case CULT_HAU_THIEN:  return 6; // 4 Strike + 2 Support
        default:              return PROFILE_SKILL_SLOTS; // Full 5 Strike + 2 Support
    }
}

bool PlayerProfile_IsSlotUnlocked(int slot, bool isPvP) {
    if (slot < 0 || slot >= PROFILE_SKILL_SLOTS) return false;
    if (isPvP || s_devUnlockAll || PlayerProfile_HasStoryFlag(NHQ_STORY_FLAG_MASTERED))
        return true;
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    switch ((CultivationRealm)p->cultivationRealm) {
        case CULT_PHAM_NHAN:
            return (slot == 0 || slot == 1);
        case CULT_LUYEN_KHI:
            return (slot == 0 || slot == 1 || slot == 2 || slot == 5);
        case CULT_HAU_THIEN:
            return (slot <= 3 || slot == 5 || slot == 6);
        default:
            return true;
    }
}

static void SanitizePlayerName(const char *src, char *dst, size_t dstCap) {
    if (!dst || dstCap == 0) return;
    if (!src) {
        CopyStrBounded(dst, dstCap, PLAYER_DEFAULT_NAME);
        return;
    }
    while (*src == ' ' || *src == '\t' || *src == '\n' || *src == '\r') src++;
    size_t n = 0;
    const unsigned char *p = (const unsigned char *)src;
    while (*p) {
        unsigned char c = *p;
        if (c < 0x20u || c == 0x7Fu) { p++; continue; }
        size_t seq = 1;
        if ((c & 0x80u) == 0u) seq = 1;
        else if ((c & 0xE0u) == 0xC0u) seq = 2;
        else if ((c & 0xF0u) == 0xE0u) seq = 3;
        else if ((c & 0xF8u) == 0xF0u) seq = 4;
        else { p++; continue; }
        bool valid = true;
        for (size_t k = 1; k < seq; ++k) {
            if ((p[k] & 0xC0u) != 0x80u) { valid = false; break; }
        }
        if (!valid) { p++; continue; }
        if (n + seq + 1 > dstCap) break;
        memcpy(dst + n, p, seq);
        n += seq;
        p += seq;
    }
    while (n > 0 && (dst[n - 1] == ' ' || dst[n - 1] == '\t')) n--;
    dst[n] = '\0';
    if (n == 0) CopyStrBounded(dst, dstCap, PLAYER_DEFAULT_NAME);
}

const char *PlayerProfile_GetDisplayName(void) {
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    return (p && p->playerName[0] != '\0') ? p->playerName : PLAYER_DEFAULT_NAME;
}

bool PlayerProfile_IsSetupCompleted(void) {
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    return p && p->setupCompleted;
}

bool PlayerProfile_IsChapter1Completed(void) {
    return PlayerProfile_HasStoryFlag(PLAYER_STORY_FLAG_CH1_COMPLETED);
}

bool PlayerProfile_IsMobaUnlocked(void) {
    return s_devUnlockAll || PlayerProfile_IsChapter1Completed();
}

void PlayerProfile_ApplyIdentity(const char *nameUtf8, PlayerGender gender, uint8_t facePreset) {
    PlayerProfile *p = PlayerProfile_GetGlobal();
    SanitizePlayerName(nameUtf8, p->playerName, sizeof(p->playerName));
    p->playerGender = (uint8_t)(gender == PLAYER_GENDER_FEMALE ? PLAYER_GENDER_FEMALE : PLAYER_GENDER_MALE);
    p->facePreset = facePreset;
    p->setupCompleted = true;
    p->integrityHash = ComputeProfileHash(p);
    PlayerProfile_MarkDirty();
    PlayerProfile_SaveGlobal();
}

void PlayerProfile_ApplyAppearance(uint8_t skinToneIdx, uint8_t hairColorIdx,
                                   uint8_t faceDetailId, const float *morphs, int morphCount) {
    PlayerProfile *p = PlayerProfile_GetGlobal();
    p->skinToneIdx = (skinToneIdx < 5) ? skinToneIdx : 0;
    p->hairColorIdx = (hairColorIdx < 6) ? hairColorIdx : 0;
    p->faceDetailId = (faceDetailId < 6) ? faceDetailId : 0;
    for (int i = 0; i < 11; ++i) {
        float v = (morphs && i < morphCount && isfinite(morphs[i])) ? morphs[i] : 0.0f;
        if (v < -1.0f) v = -1.0f;
        if (v >  1.0f) v =  1.0f;
        p->faceMorphs[i] = v;
    }
    p->integrityHash = ComputeProfileHash(p);
    PlayerProfile_MarkDirty();
    PlayerProfile_SaveGlobal();
}

bool PlayerProfile_HasStoryFlag(int bit) {
    if (bit < 0 || bit >= PROFILE_STORY_FLAG_WORDS * 32) return false;
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    return (p->storyFlags[bit / 32] & (UINT32_C(1) << (bit % 32))) != 0u;
}

void PlayerProfile_SetStoryFlag(int bit) {
    if (bit < 0 || bit >= PROFILE_STORY_FLAG_WORDS * 32) return;
    PlayerProfile *p = PlayerProfile_GetGlobal();
    p->storyFlags[bit / 32] |= (UINT32_C(1) << (bit % 32));
    p->integrityHash = ComputeProfileHash(p);
    PlayerProfile_MarkDirty();
}

void PlayerProfile_ClearStoryFlag(int bit) {
    if (bit < 0 || bit >= PROFILE_STORY_FLAG_WORDS * 32) return;
    PlayerProfile *p = PlayerProfile_GetGlobal();
    p->storyFlags[bit / 32] &= ~(UINT32_C(1) << (bit % 32));
    p->integrityHash = ComputeProfileHash(p);
    PlayerProfile_MarkDirty();
}

bool PlayerProfile_HasDiscoveredPoi(int bit) {
    if (bit < 0 || bit >= PROFILE_POI_FLAG_WORDS * 32) return false;
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    return (p->discoveredPois[bit / 32] & (UINT32_C(1) << (bit % 32))) != 0u;
}

void PlayerProfile_MarkDiscoveredPoi(int bit) {
    if (bit < 0 || bit >= PROFILE_POI_FLAG_WORDS * 32) return;
    PlayerProfile *p = PlayerProfile_GetGlobal();
    p->discoveredPois[bit / 32] |= (UINT32_C(1) << (bit % 32));
    p->integrityHash = ComputeProfileHash(p);
    PlayerProfile_MarkDirty();
}

bool PlayerProfile_HasLore(int bit) {
    if (bit < 0 || bit >= 32) return false;
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    return (p->unlockedLoreMask & (UINT32_C(1) << bit)) != 0u;
}

void PlayerProfile_UnlockLore(int bit) {
    if (bit < 0 || bit >= 32) return;
    PlayerProfile *p = PlayerProfile_GetGlobal();
    p->unlockedLoreMask |= (UINT32_C(1) << bit);
    p->integrityHash = ComputeProfileHash(p);
    PlayerProfile_MarkDirty();
}

bool PlayerProfile_HasTamPhap(int tamPhapId) {
    if (tamPhapId < 0 || tamPhapId >= PROFILE_MAX_TAM_PHAP) return false;
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    return (p->unlockedTamPhapMask & (UINT32_C(1) << tamPhapId)) != 0u;
}

bool PlayerProfile_UnlockTamPhap(int tamPhapId) {
    if (tamPhapId < 0 || tamPhapId >= PROFILE_MAX_TAM_PHAP) return false;
    PlayerProfile *p = PlayerProfile_GetGlobal();
    uint32_t mask = UINT32_C(1) << tamPhapId;
    if (p->unlockedTamPhapMask & mask) return false;
    p->unlockedTamPhapMask |= mask;
    if (p->activeTamPhapMain < 0) p->activeTamPhapMain = (int8_t)tamPhapId;
    p->integrityHash = ComputeProfileHash(p);
    PlayerProfile_MarkDirty();
    return true;
}

uint32_t PlayerProfile_XpForNextLevel(int currentLevel) {
    if (currentLevel < 1) currentLevel = 1;
    if (currentLevel >= 10) return 0;
    return (uint32_t)(currentLevel * 100);
}

bool PlayerProfile_AddSkillXp(int skillIndex, uint32_t xpAmount) {
    PlayerProfile *p = PlayerProfile_GetGlobal();
    if (skillIndex < 0 || skillIndex >= MAX_PROFILE_SKILLS) return false;

    bool modified = false;
    if (!p->skillUnlocked[skillIndex]) {
        p->skillUnlocked[skillIndex] = true;
        modified = true;
    }
    if (p->skillLevel[skillIndex] < 1) {
        p->skillLevel[skillIndex] = 1;
        modified = true;
    }
    if (p->skillLevel[skillIndex] >= 10) {
        if (p->skillXp[skillIndex] != 0) {
            p->skillXp[skillIndex] = 0;
            modified = true;
        }
        if (modified) p->integrityHash = ComputeProfileHash(p);
        return false;
    }
    if (xpAmount == 0u) {
        if (modified) p->integrityHash = ComputeProfileHash(p);
        return false;
    }

    // Saturating add prevents uint32_t wraparound on huge XP grants.
    if (xpAmount > UINT32_MAX - p->skillXp[skillIndex])
        p->skillXp[skillIndex] = UINT32_MAX;
    else
        p->skillXp[skillIndex] += xpAmount;

    bool leveledUp = false;
    while (p->skillLevel[skillIndex] < 10) {
        uint32_t req = PlayerProfile_XpForNextLevel((int)p->skillLevel[skillIndex]);
        if (req == 0u || p->skillXp[skillIndex] < req) break;
        p->skillXp[skillIndex] -= req;
        p->skillLevel[skillIndex]++;
        leveledUp = true;
    }
    if (p->skillLevel[skillIndex] >= 10) {
        p->skillXp[skillIndex] = 0;
    }
    p->integrityHash = ComputeProfileHash(p);
    return leveledUp;
}

void PlayerProfile_EquipSkillSlot(int slot, int skillIndex) {
    PlayerProfile *p = PlayerProfile_GetGlobal();
    if (slot < 0 || slot >= PROFILE_SKILL_SLOTS) return;
    if (skillIndex < 0) {
        if (p->equippedSkillNames[slot][0] != '\0') {
            p->equippedSkillNames[slot][0] = '\0';
            p->integrityHash = ComputeProfileHash(p);
        }
        return;
    }
    const char *name = GetRegisteredSkillName(skillIndex);
    if (name && name[0] != '\0') {
        CopyStrBounded(p->equippedSkillNames[slot], PROFILE_SKILL_NAME_LEN, name);
        p->integrityHash = ComputeProfileHash(p);
    }
}

int PlayerProfile_GetEffectiveSkillLevel(int skillIndex, bool isPvP) {
    if (isPvP) return 1; // 100% Fair-play normalization in PvP
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    if (skillIndex < 0 || skillIndex >= MAX_PROFILE_SKILLS) return 1;
    int lvl = (int)p->skillLevel[skillIndex];
    if (lvl < 1) lvl = 1;
    if (lvl > 10) lvl = 10;
    return lvl;
}

void PlayerProfile_GetSkillScaling(int skillIndex, bool isPvP,
                                   int *outLevel, int *outMilestone,
                                   int *outQuantity, float *outSizeScale,
                                   float *outDamageMult, float *outCooldownMult) {
    int lvl = PlayerProfile_GetEffectiveSkillLevel(skillIndex, isPvP);
    int milestone = 0;
    int qty = 1;
    float size = 1.0f;
    float dmgMult = 1.0f;
    float cdMult = 1.0f;

    if (!isPvP && lvl > 1) {
        dmgMult = 1.0f + 0.18f * (float)(lvl - 1);
        if (lvl >= 10) {
            milestone = 3; qty = 4; size = 1.50f; cdMult = 0.70f;
        } else if (lvl >= 7) {
            milestone = 2; qty = 3; size = 1.35f; cdMult = 0.80f;
        } else if (lvl >= 4) {
            milestone = 1; qty = 2; size = 1.20f; cdMult = 0.90f;
        }
    }

    if (outLevel)        *outLevel = lvl;
    if (outMilestone)    *outMilestone = milestone;
    if (outQuantity)     *outQuantity = qty;
    if (outSizeScale)    *outSizeScale = size;
    if (outDamageMult)   *outDamageMult = dmgMult;
    if (outCooldownMult) *outCooldownMult = cdMult;
}

void PlayerProfile_AddPotion(PotionType type, int count) {
    if (type < 0 || type >= POTION_TYPE_COUNT || count <= 0) return;
    PlayerProfile *p = PlayerProfile_GetGlobal();
    if (p->potions[type] < 0) p->potions[type] = 0;
    if (count > INT_MAX - p->potions[type])
        p->potions[type] = INT_MAX;
    else
        p->potions[type] += count;
    p->integrityHash = ComputeProfileHash(p);
}

bool PlayerProfile_ConsumePotion(PotionType type) {
    if (type < 0 || type >= POTION_TYPE_COUNT) return false;
    PlayerProfile *p = PlayerProfile_GetGlobal();
    if (p->potions[type] <= 0) return false;
    p->potions[type]--;
    p->integrityHash = ComputeProfileHash(p);
    return true;
}
