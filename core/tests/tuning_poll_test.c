// Run the real tuning watcher against a controllable clock and filesystem.
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>

static double now;
static int polls, reads;
static long modified;
static char *contents;

static double GetTime(void) { return now; }
static bool FileExists(const char *path) { (void)path; ++polls; return contents != NULL; }
static long GetFileModTime(const char *path) { (void)path; return modified; }
static char *LoadFileText(const char *path) { (void)path; ++reads; return contents; }
static void UnloadFileText(char *text) { (void)text; }
static bool SaveFileText(const char *path, char *value) { (void)path; (void)value; return false; }

#include "core/tuning.c"

int main(void)
{
    float value;
    Tuning_Init("first.cfg");
    assert(Tuning_RegisterFloat("size", &value, 1.0f));
    assert(value == 1.0f);
    polls = reads = 0;
    for (int i = 0; i < 250; ++i) {
        now = i / 1000.0;
        Tuning_Update();
    }
    assert(polls == 1 && reads == 0);
    modified = 1;
    contents = "size = 2";
    now = 0.25;
    Tuning_Update();
    assert(value == 2.0f && polls == 2 && reads == 1);
    now = 0.5;
    Tuning_Update();
    assert(polls == 3 && reads == 1);
    contents = "size = 3";
    Tuning_Reload();
    assert(value == 3.0f && reads == 2);
    Tuning_Init("next.cfg");
    modified++;
    contents = "size = 4";
    Tuning_Update();
    assert(value == 4.0f && reads == 3);
    now = 0.0;
    modified++;
    contents = "size = 5";
    Tuning_Update();
    assert(value == 5.0f);
    Tuning_Init(NULL);
    polls = 0;
    now = 10.0;
    Tuning_Update();
    assert(polls == 0);
    puts("Tuning poll rate, first update, reload, clock reset and missing files passed");
    return 0;
}
