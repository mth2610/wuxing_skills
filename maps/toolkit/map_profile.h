#ifndef MAP_PROFILE_H
#define MAP_PROFILE_H

#include <stdbool.h>
#include <stdlib.h>

// Like main.c, keep GL builds independent of the Vulkan backend.
extern void rlvkPassMark(const char *label) __attribute__((weak));

static inline bool MapProfile_Enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *mode = getenv("WUXING_PROFILE_MAP");
        enabled = mode && mode[0] == '1' && rlvkPassMark && getenv("RLVK_PASS_MARK");
    }
    return enabled != 0;
}

static inline void MapProfile_Mark(const char *label)
{
    if (MapProfile_Enabled()) rlvkPassMark(label);
}

#endif
