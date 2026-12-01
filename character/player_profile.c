// character/player_profile.c
#include "character/player_profile.h"
#include "skills/skill_manager.h"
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

/* Testing mode: unlock all registered martial arts skills even on existing saves. */
#define PROFILE_TEST_UNLOCK_ALL_SKILLS 1

static PlayerProfile s_profile = {0};
static char s_savePath[256] = PLAYER_PROFILE_DEFAULT_SAVE_PATH;
static bool s_initialized = false;
static bool s_globalPersistenceEnabled = true;
static bool s_dirty = false;
static float s_dirtyFlushTimer = 0.0f;

static const char *const kDefaultStarterSkills[PROFILE_SKILL_SLOTS] = {
    "TTQP_PHA_LANG_QUYEN",
    "TTQP_NGHICH_LUU_CAM_NA",
    "TTQP_BANG_TRIEU_DAO_HAI",
    "TTQP_HAN_UYEN_QUYEN_TOAN",
    "TTQP_NO_HAI_LONG_QUYEN",
    "TTQP_THUY_KINH_QUYEN_THUAN",
    "TTQP_TRIEU_TICH_LINH_TUYEN"
};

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
    p->gold = 500;
    p->daTauPoints = 0;
    p->daTauTokens = 2;
    p->herbs = 0;
    p->potions[POTION_HEAL_HP] = 2;
    p->potions[POTION_RESTORE_MANA] = 1;
    p->potions[POTION_EARTH_MIGHT] = 0;
    p->potions[POTION_SKILL_XP_BOOST] = 0;
    p->daTauStreak = 0;
    p->daTauTotalCompleted = 0;

    for (int i = 0; i < MAX_PROFILE_SKILLS; i++) {
        p->skillLevel[i] = 1;
        p->skillXp[i] = 0;
        p->skillUnlocked[i] = true;
    }

    for (int s = 0; s < PROFILE_SKILL_SLOTS; s++) {
        CopyStrBounded(p->equippedSkillNames[s], PROFILE_SKILL_NAME_LEN, kDefaultStarterSkills[s]);
        int idx = Skill_GetIndexByName(kDefaultStarterSkills[s]);
        if (idx >= 0 && idx < MAX_PROFILE_SKILLS) {
            p->skillUnlocked[idx] = true;
        }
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

            if (strcmp(key, "gold") == 0) {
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

#if PROFILE_TEST_UNLOCK_ALL_SKILLS
    int count = GetRegisteredSkillCount();
    if (count > MAX_PROFILE_SKILLS) count = MAX_PROFILE_SKILLS;
    for (int i = 0; i < count; i++) {
        parsed.skillUnlocked[i] = true;
    }
#endif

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
    fprintf(f, "  \"gold\": %d,\n", p->gold);
    fprintf(f, "  \"daTauPoints\": %d,\n", p->daTauPoints);
    fprintf(f, "  \"daTauTokens\": %d,\n", p->daTauTokens);
    fprintf(f, "  \"herbs\": %d,\n", p->herbs);
    fprintf(f, "  \"daTauStreak\": %d,\n", p->daTauStreak);
    fprintf(f, "  \"daTauTotalCompleted\": %d,\n", p->daTauTotalCompleted);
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

bool PlayerProfile_IsSkillUnlocked(int skillIndex) {
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    if (skillIndex < 0 || skillIndex >= MAX_PROFILE_SKILLS) return false;
    return p->skillUnlocked[skillIndex];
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
