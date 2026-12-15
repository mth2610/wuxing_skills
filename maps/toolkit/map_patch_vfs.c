#include "maps/toolkit/map_patch_vfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(MAP_PATCH_VFS_STANDALONE)
#if defined(_WIN32)
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif
#else
#include "raylib.h"
#endif

static bool PathIsRegularFile(const char *path)
{
    if (!path || !path[0]) return false;
#if defined(MAP_PATCH_VFS_STANDALONE)
#if defined(_WIN32)
    DWORD attr = GetFileAttributesA(path);
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
#endif
#else
    return FileExists(path);
#endif
}

static bool PathIsDirectory(const char *path)
{
    if (!path || !path[0]) return false;
#if defined(MAP_PATCH_VFS_STANDALONE)
#if defined(_WIN32)
    DWORD attr = GetFileAttributesA(path);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
#else
    return DirectoryExists(path);
#endif
}

static bool JoinPath(char *out, size_t cap, const char *a, const char *b)
{
    if (!out || cap == 0 || !a || !b) return false;
    size_t la = strlen(a);
    while (la > 0 && (a[la - 1] == '/' || a[la - 1] == '\\')) la--;
    while (*b == '/' || *b == '\\') b++;
    int n = snprintf(out, cap, "%.*s/%s", (int)la, a, b);
    return n > 0 && (size_t)n < cap;
}

static int ComparePathStr(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

static void AppendSortedPatchSubdirs(MapPatchVFS *vfs, const char *rootDir)
{
    if (!vfs || !rootDir || !rootDir[0] || !PathIsDirectory(rootDir)) return;

    char names[MAP_PATCH_VFS_MAX_LAYERS][MAP_PATCH_VFS_PATH_CAP];
    int count = 0;

#if defined(MAP_PATCH_VFS_STANDALONE)
#if defined(_WIN32)
    char pattern[MAP_PATCH_VFS_PATH_CAP];
    if (!JoinPath(pattern, sizeof(pattern), rootDir, "*")) return;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.cFileName[0] == '.') continue;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (count < MAP_PATCH_VFS_MAX_LAYERS) {
            snprintf(names[count], sizeof(names[count]), "%s", fd.cFileName);
            count++;
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    DIR *dir = opendir(rootDir);
    if (!dir) return;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char full[MAP_PATCH_VFS_PATH_CAP];
        if (!JoinPath(full, sizeof(full), rootDir, ent->d_name)) continue;
        if (!PathIsDirectory(full)) continue;
        if (count < MAP_PATCH_VFS_MAX_LAYERS) {
            snprintf(names[count], sizeof(names[count]), "%s", ent->d_name);
            count++;
        }
    }
    closedir(dir);
#endif
#else
    FilePathList list = LoadDirectoryFiles(rootDir);
    for (unsigned int i = 0; i < list.count; ++i) {
        const char *entry = list.paths[i];
        if (!entry || !PathIsDirectory(entry)) continue;
        const char *base = GetFileName(entry);
        if (!base || base[0] == '.') continue;
        if (count < MAP_PATCH_VFS_MAX_LAYERS) {
            snprintf(names[count], sizeof(names[count]), "%s", base);
            count++;
        }
    }
    UnloadDirectoryFiles(list);
#endif

    if (count > 1) {
        qsort(names, (size_t)count, sizeof(names[0]), ComparePathStr);
    }

    for (int i = 0; i < count && vfs->layerCount < MAP_PATCH_VFS_MAX_LAYERS; ++i) {
        if (JoinPath(vfs->layers[vfs->layerCount], MAP_PATCH_VFS_PATH_CAP, rootDir, names[i])) {
            vfs->layerCount++;
        }
    }
}

void MapPatchVFS_Init(MapPatchVFS *vfs, const char *baseDir,
                      const char *patchRootDir, const char *envPatchDirVar)
{
    if (!vfs) return;
    memset(vfs, 0, sizeof(*vfs));

    if (baseDir && baseDir[0]) {
        snprintf(vfs->layers[vfs->layerCount], MAP_PATCH_VFS_PATH_CAP, "%s", baseDir);
        vfs->layerCount++;
    }

    const char *effectivePatchRoot = patchRootDir;
    if (envPatchDirVar && envPatchDirVar[0]) {
        const char *envVal = getenv(envPatchDirVar);
        if (envVal && envVal[0]) effectivePatchRoot = envVal;
    }

    if (effectivePatchRoot && effectivePatchRoot[0]) {
        AppendSortedPatchSubdirs(vfs, effectivePatchRoot);
    }
}

int MapPatchVFS_GetLayerCount(const MapPatchVFS *vfs)
{
    return vfs ? vfs->layerCount : 0;
}

const char *MapPatchVFS_GetLayerDir(const MapPatchVFS *vfs, int index)
{
    if (!vfs || index < 0 || index >= vfs->layerCount) return NULL;
    return vfs->layers[index];
}

bool MapPatchVFS_ResolveFile(const MapPatchVFS *vfs, const char *relPath,
                             char *outPath, size_t outCap)
{
    if (!vfs || !relPath || !relPath[0] || !outPath || outCap == 0) return false;
    for (int i = vfs->layerCount - 1; i >= 0; --i) {
        char candidate[MAP_PATCH_VFS_PATH_CAP];
        if (!JoinPath(candidate, sizeof(candidate), vfs->layers[i], relPath)) continue;
        if (PathIsRegularFile(candidate)) {
            snprintf(outPath, outCap, "%s", candidate);
            return true;
        }
    }
    return false;
}

int MapPatchVFS_CollectLayerFiles(const MapPatchVFS *vfs, const char *relPath,
                                  char outPaths[][MAP_PATCH_VFS_PATH_CAP], int maxOut)
{
    if (!vfs || !relPath || !relPath[0] || !outPaths || maxOut <= 0) return 0;
    int found = 0;
    for (int i = 0; i < vfs->layerCount && found < maxOut; ++i) {
        char candidate[MAP_PATCH_VFS_PATH_CAP];
        if (!JoinPath(candidate, sizeof(candidate), vfs->layers[i], relPath)) continue;
        if (PathIsRegularFile(candidate)) {
            snprintf(outPaths[found], MAP_PATCH_VFS_PATH_CAP, "%s", candidate);
            found++;
        }
    }
    return found;
}

char *MapPatchVFS_ReadTextFile(const char *path, size_t *outSize)
{
    if (outSize) *outSize = 0;
    if (!path || !path[0]) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long len = ftell(f);
    if (len < 0 || len > 16L * 1024L * 1024L) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    char *buf = (char *)malloc((size_t)len + 1u);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t got = (len > 0) ? fread(buf, 1u, (size_t)len, f) : 0u;
    fclose(f);
    buf[got] = '\0';
    if (outSize) *outSize = got;
    return buf;
}
