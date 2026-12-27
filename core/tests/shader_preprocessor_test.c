// Exercise the production recursive loader without a graphics context.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RL_MALLOC malloc
#define RL_FREE free
#define UnloadFileText free
#define TraceLog(level, ...) fprintf(stderr, __VA_ARGS__)

static char *LoadFileText(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    rewind(file);
    char *text = size >= 0 ? malloc((size_t)size + 1) : NULL;
    if (text) text[fread(text, 1, (size_t)size, file)] = '\0';
    fclose(file);
    return text;
}

#include "core/shading/shader_preprocessor.c"

int main(void)
{
    const char *defines = "#define TEST_GROUND_SPLAT 1\n";
    char *fs = ShaderPreprocessor_LoadWithDefines("maps/toolkit/shaders/ground_splat.fs", defines);
    int ok = fs && strstr(fs, defines) && !strstr(fs, "#include") &&
             strstr(fs, "u_vfxLightCount") && strstr(fs, "void main");
    printf("%s ground splat expansion with defines (%zu bytes)\n",
           ok ? "PASS" : "FAIL", fs ? strlen(fs) : 0);
    RL_FREE(fs);
    return ok ? 0 : 1;
}
