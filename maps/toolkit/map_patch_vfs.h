#ifndef MAP_PATCH_VFS_H
#define MAP_PATCH_VFS_H

#include <stdbool.h>
#include <stddef.h>

#define MAP_PATCH_VFS_MAX_LAYERS 32
#define MAP_PATCH_VFS_PATH_CAP   512

typedef struct {
    char layers[MAP_PATCH_VFS_MAX_LAYERS][MAP_PATCH_VFS_PATH_CAP];
    int  layerCount;
} MapPatchVFS;

// Initializes a layered VFS:
//   Layer 0: baseDir (e.g. "assets/worlds/lam_kinh")
//   Layer 1..N: lexicographically sorted subdirectories under patchRootDir
//               (e.g. "patches/lam_kinh/patch_001", "patch_002", ...).
// If envPatchDirVar is non-NULL and set in environment, its value overrides patchRootDir.
void MapPatchVFS_Init(MapPatchVFS *vfs, const char *baseDir,
                      const char *patchRootDir, const char *envPatchDirVar);

int         MapPatchVFS_GetLayerCount(const MapPatchVFS *vfs);
const char *MapPatchVFS_GetLayerDir(const MapPatchVFS *vfs, int index);

// Highest-priority file lookup (latest patch -> base). Returns true if found.
bool MapPatchVFS_ResolveFile(const MapPatchVFS *vfs, const char *relPath,
                             char *outPath, size_t outCap);

// Collects every existing file matching relPath from base -> latest patch (ascending order).
int  MapPatchVFS_CollectLayerFiles(const MapPatchVFS *vfs, const char *relPath,
                                   char outPaths[][MAP_PATCH_VFS_PATH_CAP], int maxOut);

// Reads an entire file as a NUL-terminated heap string (caller frees with free()).
char *MapPatchVFS_ReadTextFile(const char *path, size_t *outSize);

#endif // MAP_PATCH_VFS_H
