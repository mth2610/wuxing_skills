#include "core/resource_manager.h"
#include "core/shading/shader_preprocessor.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CACHED_TEXTURES 64
/* Raised from 32 when the output permutation landed (M1/M3, 20/08/2026): a
 * permutation turns one .vs/.fs pair into several cache entries by design, so
 * the old ceiling was one that a few more variants would quietly cross. Going
 * over it is not fatal — the loader warns and returns an uncached program —
 * but that recompiles on every request. */
#define MAX_CACHED_SHADERS 64
#define MAX_CACHED_SOUNDS 32
#define MAX_CACHED_FONTS 8
#define MAX_CACHED_MODELS 64

typedef struct {
  char path[128];
  Texture2D texture;
  bool variant;
  bool generateMipmaps;
  int filter;
  int wrap;
  bool active;
} CachedTexture;

typedef struct {
  char vsPath[128];
  char fsPath[128];
  /* Permutation key. Two variants of one .vs/.fs pair are DIFFERENT programs,
   * so the cache key is the triple — keying on paths alone would hand the
   * instanced caller the non-instanced program and vice versa. */
  char defines[128];
  Shader shader;
  bool active;
} CachedShader;

typedef struct {
  char path[128];
  Sound sound;
  bool active;
} CachedSound;

typedef struct {
  char path[128];
  int baseSize;
  Font font;
  bool active;
} CachedFont;

typedef struct {
  char path[128];
  Model model;
  ModelAnimation *animations;
  int animCount;
  bool active;
} CachedModel;

static CachedTexture s_textures[MAX_CACHED_TEXTURES];
static CachedShader s_shaders[MAX_CACHED_SHADERS];
static CachedSound s_sounds[MAX_CACHED_SOUNDS];
static CachedFont s_fonts[MAX_CACHED_FONTS];
static CachedModel s_models[MAX_CACHED_MODELS];

// Nạp shader có xử lý #include. Dùng thay cho LoadShader() ở mọi nơi trong file
// này.
static Shader LoadShaderProcessed(const char *vsFilePath,
                                  const char *fsFilePath,
                                  const char *defines) {
  char *vsCode = (vsFilePath && vsFilePath[0])
                     ? ShaderPreprocessor_LoadWithDefines(vsFilePath, defines)
                     : NULL;
  char *fsCode = (fsFilePath && fsFilePath[0])
                     ? ShaderPreprocessor_LoadWithDefines(fsFilePath, defines)
                     : NULL;

#ifdef __ANDROID__
  // If fragment shader is loaded and has been rewritten to #version 300 es,
  // but vertex shader is NULL, we must supply a default #version 300 es vertex shader
  // to avoid "Link error: L0001 Shader languages do not match".
  if (fsCode && strstr(fsCode, "#version 300 es") && vsCode == NULL) {
    const char *defaultVs = 
        "#version 300 es\n"
        "precision highp float;\n"
        "in vec3 vertexPosition;\n"
        "in vec2 vertexTexCoord;\n"
        "in vec4 vertexColor;\n"
        "out vec2 fragTexCoord;\n"
        "out vec4 fragColor;\n"
        "uniform mat4 mvp;\n"
        "void main() {\n"
        "    fragTexCoord = vertexTexCoord;\n"
        "    fragColor = vertexColor;\n"
        "    gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
        "}\n";
    vsCode = RL_MALLOC(strlen(defaultVs) + 1);
    strcpy(vsCode, defaultVs);
  }
#endif

  Shader shader = LoadShaderFromMemory(vsCode, fsCode);
  if (vsCode)
    RL_FREE(vsCode);
  if (fsCode)
    RL_FREE(fsCode);
  return shader;
}

void ResourceManager_Init(void) {
  for (int i = 0; i < MAX_CACHED_TEXTURES; i++) {
    s_textures[i].active = false;
    s_textures[i].path[0] = '\0';
  }
  for (int i = 0; i < MAX_CACHED_SHADERS; i++) {
    s_shaders[i].active = false;
    s_shaders[i].vsPath[0] = '\0';
    s_shaders[i].fsPath[0] = '\0';
    s_shaders[i].defines[0] = '\0';
  }
  for (int i = 0; i < MAX_CACHED_SOUNDS; i++) {
    s_sounds[i].active = false;
    s_sounds[i].path[0] = '\0';
  }
  for (int i = 0; i < MAX_CACHED_FONTS; i++) {
    s_fonts[i].active = false;
    s_fonts[i].path[0] = '\0';
  }
  for (int i = 0; i < MAX_CACHED_MODELS; i++) {
    s_models[i].active = false;
    s_models[i].path[0] = '\0';
    s_models[i].animations = NULL;
    s_models[i].animCount = 0;
  }
}

void ResourceManager_Unload(void) {
  // Unload all textures
  for (int i = 0; i < MAX_CACHED_TEXTURES; i++) {
    if (s_textures[i].active) {
      UnloadTexture(s_textures[i].texture);
      s_textures[i].active = false;
      s_textures[i].path[0] = '\0';
    }
  }
  // Unload all shaders
  for (int i = 0; i < MAX_CACHED_SHADERS; i++) {
    if (s_shaders[i].active) {
      UnloadShader(s_shaders[i].shader);
      s_shaders[i].active = false;
      s_shaders[i].defines[0] = '\0';
      s_shaders[i].vsPath[0] = '\0';
      s_shaders[i].fsPath[0] = '\0';
    }
  }
  // Unload all sounds (stop first so CoreAudio/miniaudio IOThread never reads freed PCM)
  for (int i = 0; i < MAX_CACHED_SOUNDS; i++) {
    if (s_sounds[i].active) {
      if (IsAudioDeviceReady()) {
        StopSound(s_sounds[i].sound);
        UnloadSound(s_sounds[i].sound);
      }
      s_sounds[i].active = false;
      s_sounds[i].path[0] = '\0';
    }
  }
  // Unload all fonts (default font is never cached here, so this never
  // touches GetFontDefault()'s own texture)
  for (int i = 0; i < MAX_CACHED_FONTS; i++) {
    if (s_fonts[i].active) {
      UnloadFont(s_fonts[i].font);
      s_fonts[i].active = false;
      s_fonts[i].path[0] = '\0';
    }
  }
  // Unload all models + their animations
  for (int i = 0; i < MAX_CACHED_MODELS; i++) {
    if (s_models[i].active) {
      if (s_models[i].animations != NULL) {
        UnloadModelAnimations(s_models[i].animations, s_models[i].animCount);
      }
      UnloadModel(s_models[i].model);
      s_models[i].active = false;
      s_models[i].path[0] = '\0';
      s_models[i].animations = NULL;
      s_models[i].animCount = 0;
    }
  }
}

Texture2D ResourceManager_LoadTexture(const char *filePath) {
  if (filePath == NULL || filePath[0] == '\0') {
    return (Texture2D){0};
  }

  // 1. Search in cache
  for (int i = 0; i < MAX_CACHED_TEXTURES; i++) {
    if (s_textures[i].active && !s_textures[i].variant && strcmp(s_textures[i].path, filePath) == 0) {
      return s_textures[i].texture;
    }
  }

  // 2. Load and add to cache
  for (int i = 0; i < MAX_CACHED_TEXTURES; i++) {
    if (!s_textures[i].active) {
      s_textures[i].texture = LoadTexture(filePath);
      s_textures[i].variant = false;
      snprintf(s_textures[i].path, sizeof(s_textures[i].path), "%s", filePath);
      s_textures[i].active = true;
      return s_textures[i].texture;
    }
  }

  // Fallback if cache is full: load and return un-cached (VRAM warning)
  printf("WARNING: Resource Manager texture cache is full! Loading un-cached: "
         "%s\n",
         filePath);
  return LoadTexture(filePath);
}

Texture2D ResourceManager_LoadTextureVariant(const char *filePath,
                                            bool generateMipmaps,
                                            int filter, int wrap) {
  if (filePath == NULL || filePath[0] == '\0' ||
      strlen(filePath) >= sizeof(s_textures[0].path) ||
      filter < TEXTURE_FILTER_POINT || filter > TEXTURE_FILTER_ANISOTROPIC_16X ||
      wrap < TEXTURE_WRAP_REPEAT || wrap > TEXTURE_WRAP_MIRROR_CLAMP ||
      (filter >= TEXTURE_FILTER_TRILINEAR && !generateMipmaps))
    return (Texture2D){0};

  int available = -1;
  for (int i = 0; i < MAX_CACHED_TEXTURES; ++i) {
    CachedTexture *entry = &s_textures[i];
    if (!entry->active) {
      if (available < 0) available = i;
    } else if (entry->variant && entry->generateMipmaps == generateMipmaps &&
               entry->filter == filter && entry->wrap == wrap &&
               strcmp(entry->path, filePath) == 0) {
      return entry->texture;
    }
  }
  if (available < 0) {
    TraceLog(LOG_WARNING, "TEXTURE: variant cache full: %s", filePath);
    return (Texture2D){0};
  }

  Texture2D texture = {0};
  if (generateMipmaps) {
    Image image = LoadImage(filePath);
    if (image.data == NULL) return (Texture2D){0};
    if (image.width <= 0 || image.height <= 0) {
      UnloadImage(image);
      return (Texture2D){0};
    }
    // rlvk's generator supports RGBA8, and its initial upload creates only
    // one physical level. Normalize/upload the base before generating mips.
    image.mipmaps = 1;
    ImageFormat(&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    if (image.data == NULL || image.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 ||
        image.width <= 0 || image.height <= 0) {
      UnloadImage(image);
      return (Texture2D){0};
    }
    texture = LoadTextureFromImage(image);
    UnloadImage(image);
  } else {
    texture = LoadTexture(filePath);
  }
  if (texture.id == 0) return (Texture2D){0};
  if (texture.width <= 0 || texture.height <= 0 ||
      (generateMipmaps && texture.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8)) {
    UnloadTexture(texture);
    return (Texture2D){0};
  }
  if (generateMipmaps) {
    int size = texture.width > texture.height ? texture.width : texture.height;
    int expectedMipmaps = 1;
    while (size > 1) { size /= 2; ++expectedMipmaps; }
    GenTextureMipmaps(&texture);
    if (texture.mipmaps != expectedMipmaps) {
      TraceLog(LOG_WARNING, "TEXTURE: variant mipmap generation failed: %s", filePath);
      UnloadTexture(texture);
      return (Texture2D){0};
    }
  }
  // Anisotropy may be an optional/no-op backend parameter. Establish mip
  // selection first so unsupported anisotropy retains trilinear filtering.
  if (filter >= TEXTURE_FILTER_ANISOTROPIC_4X)
    SetTextureFilter(texture, TEXTURE_FILTER_TRILINEAR);
  SetTextureFilter(texture, filter);
  SetTextureWrap(texture, wrap);
  CachedTexture *entry = &s_textures[available];
  snprintf(entry->path, sizeof(entry->path), "%s", filePath);
  entry->texture = texture;
  entry->variant = true;
  entry->generateMipmaps = generateMipmaps;
  entry->filter = filter;
  entry->wrap = wrap;
  entry->active = true;
  return entry->texture;
}

Shader ResourceManager_LoadShaderVariant(const char *vsFilePath,
                                         const char *fsFilePath,
                                         const char *defines) {
  const char *vs = (vsFilePath == NULL) ? "" : vsFilePath;
  const char *fs = (fsFilePath == NULL) ? "" : fsFilePath;
  const char *df = (defines == NULL) ? "" : defines;

  // 1. Search in cache
  for (int i = 0; i < MAX_CACHED_SHADERS; i++) {
    if (s_shaders[i].active && strcmp(s_shaders[i].vsPath, vs) == 0 &&
        strcmp(s_shaders[i].fsPath, fs) == 0 &&
        strcmp(s_shaders[i].defines, df) == 0) {
      return s_shaders[i].shader;
    }
  }

  // 2. Load and add to cache
  for (int i = 0; i < MAX_CACHED_SHADERS; i++) {
    if (!s_shaders[i].active) {
      s_shaders[i].shader = LoadShaderProcessed(vsFilePath, fsFilePath, df);
      // raylib 5.5 returns {id=0, locs=NULL} on compile failure — do NOT cache
      // an invalid shader; callers guard via SkillManager_BeginShader.
      if (s_shaders[i].shader.id == 0 || s_shaders[i].shader.locs == NULL) {
        TraceLog(LOG_WARNING, "SHADER: compile failed, not caching (vs=%s fs=%s defines=%s)", vs, fs, df);
        return s_shaders[i].shader;
      }
      snprintf(s_shaders[i].vsPath, sizeof(s_shaders[i].vsPath), "%s", vs);
      snprintf(s_shaders[i].fsPath, sizeof(s_shaders[i].fsPath), "%s", fs);
      snprintf(s_shaders[i].defines, sizeof(s_shaders[i].defines), "%s", df);
      s_shaders[i].active = true;
      return s_shaders[i].shader;
    }
  }

  // Fallback if cache is full
  TraceLog(LOG_WARNING, "SHADER: cache full, loading un-cached: vs=%s fs=%s defines=%s", vs, fs, df);
  return LoadShaderProcessed(vsFilePath, fsFilePath, df);
}

Shader ResourceManager_LoadShader(const char *vsFilePath,
                                  const char *fsFilePath) {
  return ResourceManager_LoadShaderVariant(vsFilePath, fsFilePath, NULL);
}

Sound ResourceManager_LoadSound(const char *filePath) {
  if (filePath == NULL || filePath[0] == '\0') {
    return (Sound){0};
  }

  // 1. Search in cache
  for (int i = 0; i < MAX_CACHED_SOUNDS; i++) {
    if (s_sounds[i].active && strcmp(s_sounds[i].path, filePath) == 0) {
      return s_sounds[i].sound;
    }
  }

  // 2. Load and add to cache
  for (int i = 0; i < MAX_CACHED_SOUNDS; i++) {
    if (!s_sounds[i].active) {
      s_sounds[i].sound = LoadSound(filePath);
      snprintf(s_sounds[i].path, sizeof(s_sounds[i].path), "%s", filePath);
      s_sounds[i].active = true;
      return s_sounds[i].sound;
    }
  }

  // Fallback if cache is full: load and return un-cached
  TraceLog(LOG_WARNING, "SOUND: cache full, loading un-cached: %s", filePath);
  return LoadSound(filePath);
}

static int s_unicodeCodepoints[1024];
static int s_unicodeCodepointCount = 0;

static void EnsureUnicodeCodepoints(void) {
  if (s_unicodeCodepointCount > 0) return;
  int count = 0;
  // Basic Latin + Latin-1 Supplement (32..255)
  for (int c = 32; c <= 255; c++) s_unicodeCodepoints[count++] = c;
  // Latin Extended-A & B (256..591)
  for (int c = 256; c <= 591; c++) s_unicodeCodepoints[count++] = c;
  // Latin Extended Additional (Vietnamese vowels: 0x1EA0..0x1EF9)
  for (int c = 0x1EA0; c <= 0x1EF9; c++) s_unicodeCodepoints[count++] = c;
  // Symbols & Punctuation: –, —, ', ', ", ", •, …, ₫, ←, →, ◀, ▶, ◆, ○, ⚔, ☯
  int symbols[] = { 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x20AB, 0x2190, 0x2192, 0x25C0, 0x25B6, 0x25C6, 0x25CB, 0x2694, 0x262F };
  for (int i = 0; i < (int)(sizeof(symbols)/sizeof(symbols[0])); i++) {
    s_unicodeCodepoints[count++] = symbols[i];
  }
  s_unicodeCodepointCount = count;
}

Font ResourceManager_LoadFont(const char *filePath, int baseSize) {
  if (filePath == NULL || filePath[0] == '\0')
    return GetFontDefault();

  // 1. Search in cache (path + baseSize both must match — a different
  // baseSize needs its own atlas, same as raw LoadFontEx)
  for (int i = 0; i < MAX_CACHED_FONTS; i++) {
    if (s_fonts[i].active && s_fonts[i].baseSize == baseSize &&
        strcmp(s_fonts[i].path, filePath) == 0) {
      return s_fonts[i].font;
    }
  }

  // NOTE: On Android, FileExists() returns false for assets inside the APK because it uses access().
  // We rely on LoadFontEx returning a default font if it fails to load.
  // if (!FileExists(filePath)) {
  //   TraceLog(LOG_WARNING, "FONT: %s not found, falling back to default font", filePath);
  //   return GetFontDefault();
  // }

  EnsureUnicodeCodepoints();
  Font font = LoadFontEx(filePath, baseSize, s_unicodeCodepoints, s_unicodeCodepointCount);
  SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);

  // 2. Add to cache
  for (int i = 0; i < MAX_CACHED_FONTS; i++) {
    if (!s_fonts[i].active) {
      s_fonts[i].font = font;
      s_fonts[i].baseSize = baseSize;
      snprintf(s_fonts[i].path, sizeof(s_fonts[i].path), "%s", filePath);
      s_fonts[i].active = true;
      return font;
    }
  }

  // Fallback if cache is full: return un-cached (caller must not Unload it)
  TraceLog(LOG_WARNING, "FONT: cache full, returning un-cached: %s", filePath);
  return font;
}

Model ResourceManager_LoadModel(const char *filePath) {
  if (filePath == NULL || filePath[0] == '\0')
    return (Model){0};

  for (int i = 0; i < MAX_CACHED_MODELS; i++) {
    if (s_models[i].active && strcmp(s_models[i].path, filePath) == 0) {
      return s_models[i].model;
    }
  }

  // NOTE: On Android, FileExists() returns false for APK assets.
  // if (!FileExists(filePath)) {
  //   TraceLog(LOG_WARNING, "MODEL: %s not found, returning empty model", filePath);
  //   return (Model){0};
  // }

  Model model = LoadModel(filePath);

  // Generate mipmaps + trilinear/anisotropic filtering on embedded GLB/model textures
  // (clothing brocade, hems, trims, normal maps) to prevent minification shimmer.
  if (model.materialCount > 0 && model.materials != NULL) {
    static const int kMapSlots[] = {
        MATERIAL_MAP_ALBEDO, MATERIAL_MAP_METALNESS, MATERIAL_MAP_NORMAL,
        MATERIAL_MAP_ROUGHNESS, MATERIAL_MAP_OCCLUSION, MATERIAL_MAP_EMISSION
    };
    unsigned int seenTexIds[64];
    int seenCount = 0;
    for (int m = 0; m < model.materialCount; m++) {
      if (model.materials[m].maps == NULL) continue;
      for (int s = 0; s < (int)(sizeof(kMapSlots) / sizeof(kMapSlots[0])); s++) {
        Texture2D *tex = &model.materials[m].maps[kMapSlots[s]].texture;
        if (tex->id <= 1 || tex->width < 4 || tex->height < 4) continue;
        bool alreadySeen = false;
        for (int k = 0; k < seenCount; k++) {
          if (seenTexIds[k] == tex->id) { alreadySeen = true; break; }
        }
        if (alreadySeen) continue;
        if (seenCount < 64) seenTexIds[seenCount++] = tex->id;
        if (tex->mipmaps <= 1) {
          GenTextureMipmaps(tex);
        }
        if (tex->mipmaps > 1) {
          SetTextureFilter(*tex, TEXTURE_FILTER_TRILINEAR);
          SetTextureFilter(*tex, TEXTURE_FILTER_ANISOTROPIC_4X);
        } else {
          SetTextureFilter(*tex, TEXTURE_FILTER_BILINEAR);
        }
      }
    }
  }

  for (int i = 0; i < MAX_CACHED_MODELS; i++) {
    if (!s_models[i].active) {
      s_models[i].model = model;
      s_models[i].animations = NULL;
      s_models[i].animCount = 0;
      snprintf(s_models[i].path, sizeof(s_models[i].path), "%s", filePath);
      s_models[i].active = true;
      return model;
    }
  }

  TraceLog(LOG_WARNING, "MODEL: cache full, returning un-cached: %s", filePath);
  return model;
}

ModelAnimation *ResourceManager_LoadModelAnimations(const char *filePath, int *outCount) {
  if (outCount) *outCount = 0;
  if (filePath == NULL || filePath[0] == '\0')
    return NULL;

  for (int i = 0; i < MAX_CACHED_MODELS; i++) {
    if (s_models[i].active && strcmp(s_models[i].path, filePath) == 0 && s_models[i].animations != NULL) {
      if (outCount) *outCount = s_models[i].animCount;
      return s_models[i].animations;
    }
  }

  // NOTE: On Android, FileExists() returns false for APK assets.
  // if (!FileExists(filePath)) {
  //   TraceLog(LOG_WARNING, "MODEL ANIM: %s not found, no animations loaded", filePath);
  //   return NULL;
  // }

  int animCount = 0;
  ModelAnimation *anims = LoadModelAnimations(filePath, &animCount);
  if (anims == NULL || animCount == 0) {
    TraceLog(LOG_WARNING, "MODEL ANIM: %s has no animations", filePath);
    return NULL;
  }

  // Attach to the cache slot for this path if ResourceManager_LoadModel
  // already created one; otherwise take a fresh slot (model-less, animation
  // data only — unusual but harmless).
  for (int i = 0; i < MAX_CACHED_MODELS; i++) {
    if (s_models[i].active && strcmp(s_models[i].path, filePath) == 0) {
      s_models[i].animations = anims;
      s_models[i].animCount = animCount;
      if (outCount) *outCount = animCount;
      return anims;
    }
  }
  for (int i = 0; i < MAX_CACHED_MODELS; i++) {
    if (!s_models[i].active) {
      s_models[i].model = (Model){0};
      s_models[i].animations = anims;
      s_models[i].animCount = animCount;
      snprintf(s_models[i].path, sizeof(s_models[i].path), "%s", filePath);
      s_models[i].active = true;
      if (outCount) *outCount = animCount;
      return anims;
    }
  }

  TraceLog(LOG_WARNING, "MODEL ANIM: cache full, returning un-cached: %s", filePath);
  if (outCount) *outCount = animCount;
  return anims;
}
