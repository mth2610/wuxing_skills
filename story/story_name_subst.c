// story/story_name_subst.c
#include "story/story_name_subst.h"
#include <stdbool.h>
#include <string.h>

static int IsBoundaryByte(unsigned char c, bool isAfter) {
    (void)isAfter;
    if (c == '\0' || c == ' ' || c == '\t' || c == '\n' || c == '\r') return 1;
    if (c == ',' || c == '.' || c == '!' || c == '?' || c == ';' || c == ':') return 1;
    if (c == '"' || c == '\'' || c == '(' || c == ')' || c == '[' || c == ']') return 1;
    if (c == '-' || c == '/') return 1;
    // Em-dash / ellipsis / curly quotes start with UTF-8 lead bytes 0xE2
    if (c == 0xE2u) return 1;
    return 0;
}

static int IsAsciiWordByte(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

const char *StoryName_SubstSpeaker(const char *speaker, const char *playerName) {
    if (!speaker) return NULL;
    if (!playerName || playerName[0] == '\0' || strcmp(playerName, "A Bá") == 0)
        return speaker;
    if (strcmp(speaker, "A Bá") == 0)
        return playerName;
    return speaker;
}

const char *StoryName_Subst(const char *text, const char *playerName, char *outBuf, size_t outCap) {
    if (!text) return "";
    if (!outBuf || outCap == 0) return text;
    if (!playerName || playerName[0] == '\0' || strcmp(playerName, "A Bá") == 0)
        return text;

    static const char kDefault[] = "A Bá"; // UTF-8: 'A' ' ' 'B' 0xC3 0xA1 (5 bytes)
    const size_t kDefLen = sizeof(kDefault) - 1;
    const size_t nameLen = strlen(playerName);

    const char *found = strstr(text, kDefault);
    if (!found) return text;

    size_t outPos = 0;
    const char *p = text;
    while (*p && outPos + 1 < outCap) {
        if (strncmp(p, kDefault, kDefLen) == 0) {
            bool prevOk = (p == text) || IsBoundaryByte((unsigned char)p[-1], false) ||
                          !IsAsciiWordByte((unsigned char)p[-1]);
            unsigned char afterByte = (unsigned char)p[kDefLen];
            bool nextOk = (afterByte == '\0') || IsBoundaryByte(afterByte, true) ||
                          (afterByte < 0x80u && !IsAsciiWordByte(afterByte));
            if (prevOk && nextOk) {
                if (outPos + nameLen + 1 > outCap) break;
                memcpy(outBuf + outPos, playerName, nameLen);
                outPos += nameLen;
                p += kDefLen;
                continue;
            }
        }
        unsigned char c = (unsigned char)*p;
        size_t seq = 1;
        if ((c & 0x80u) == 0u) seq = 1;
        else if ((c & 0xE0u) == 0xC0u) seq = 2;
        else if ((c & 0xF0u) == 0xE0u) seq = 3;
        else if ((c & 0xF8u) == 0xF0u) seq = 4;
        for (size_t k = 1; k < seq; ++k) {
            if (p[k] == '\0') { seq = k; break; }
        }
        if (outPos + seq + 1 > outCap) break;
        memcpy(outBuf + outPos, p, seq);
        outPos += seq;
        p += seq;
    }
    outBuf[outPos] = '\0';
    return outBuf;
}
