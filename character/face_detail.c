// character/face_detail.c
#include "character/face_detail.h"
#include <stdio.h>
#include <string.h>

#define FACE_DETAIL_CACHE_CAP 16
#define HAIR_NEUTRAL_CACHE_CAP 32

typedef struct {
    bool      used;
    char      bodyId[48];
    int       detailId;
    Texture2D texture;
} FaceDetailCacheEntry;

typedef struct {
    bool         used;
    unsigned int srcTexId;
    Texture2D    texture;
} NeutralHairCacheEntry;

static FaceDetailCacheEntry  s_cache[FACE_DETAIL_CACHE_CAP];
static NeutralHairCacheEntry s_hairCache[HAIR_NEUTRAL_CACHE_CAP];

static const char *const kDetailSlug[FACE_DETAIL_COUNT] = {
    "", "elder", "scar", "weathered", "blush", "gaunt"
};

static const char *const kDetailLabelVN[FACE_DETAIL_COUNT] = {
    "Trẻ trung", "Nếp nhăn (Lớn tuổi)", "Sẹo kiếm", "Rám nắng (Phong trần)",
    "Hồng hào (Thanh tú)", "Gầy hốc (Khắc khổ)"
};

const char *FaceDetail_GetLabelVN(int detailId) {
    if (detailId < 0 || detailId >= FACE_DETAIL_COUNT) return kDetailLabelVN[0];
    return kDetailLabelVN[detailId];
}

Texture2D FaceDetail_GetCompositeTexture(const char *bodyId, Model baseModel, int detailId) {
    if (!bodyId || !bodyId[0] || detailId <= 0 || detailId >= FACE_DETAIL_COUNT)
        return (Texture2D){0};
    if (baseModel.materialCount <= 0 || !baseModel.materials)
        return (Texture2D){0};

    for (int i = 0; i < FACE_DETAIL_CACHE_CAP; ++i) {
        if (s_cache[i].used && s_cache[i].detailId == detailId &&
            strcmp(s_cache[i].bodyId, bodyId) == 0) {
            return s_cache[i].texture;
        }
    }

    int slot = -1;
    for (int i = 0; i < FACE_DETAIL_CACHE_CAP; ++i) {
        if (!s_cache[i].used) { slot = i; break; }
    }
    if (slot < 0) return (Texture2D){0};

    char path[160];
    snprintf(path, sizeof(path), "assets/characters/face_details/%s_%s.png", bodyId, kDetailSlug[detailId]);
    if (!FileExists(path)) {
        // Only fall back to male/female body overlays for the base bodies themselves;
        // custom modular heads have distinct UVs and must not receive body overlays.
        if (strcmp(bodyId, "male_body") == 0 || strcmp(bodyId, "female_body") == 0) {
            const char *prefix = (strcmp(bodyId, "female_body") == 0) ? "female" : "male";
            snprintf(path, sizeof(path), "assets/characters/face_details/%s_%s.png", prefix, kDetailSlug[detailId]);
        }
        if (!FileExists(path)) return (Texture2D){0};
    }

    int matIdx = (baseModel.meshCount > 0 && baseModel.meshMaterial) ? baseModel.meshMaterial[0] : 0;
    if (matIdx < 0 || matIdx >= baseModel.materialCount) matIdx = 0;
    Texture2D baseTex = baseModel.materials[matIdx].maps[MATERIAL_MAP_DIFFUSE].texture;
    if (baseTex.id == 0) return (Texture2D){0};

    Image baseImg = LoadImageFromTexture(baseTex);
    if (!IsImageValid(baseImg)) return (Texture2D){0};
    ImageFormat(&baseImg, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);

    Image overlay = LoadImage(path);
    if (!IsImageValid(overlay)) {
        UnloadImage(baseImg);
        return (Texture2D){0};
    }
    ImageFormat(&overlay, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    if (overlay.width != baseImg.width || overlay.height != baseImg.height) {
        ImageResize(&overlay, baseImg.width, baseImg.height);
    }

    // Alpha-blend overlay over base diffuse texture in RGBA8
    unsigned char *dst = (unsigned char *)baseImg.data;
    const unsigned char *src = (const unsigned char *)overlay.data;
    size_t pxCount = (size_t)baseImg.width * (size_t)baseImg.height;
    for (size_t p = 0; p < pxCount; ++p) {
        unsigned int sa = src[p * 4 + 3];
        if (sa == 0u) continue;
        unsigned int inv = 255u - sa;
        dst[p * 4 + 0] = (unsigned char)((src[p * 4 + 0] * sa + dst[p * 4 + 0] * inv + 127u) / 255u);
        dst[p * 4 + 1] = (unsigned char)((src[p * 4 + 1] * sa + dst[p * 4 + 1] * inv + 127u) / 255u);
        dst[p * 4 + 2] = (unsigned char)((src[p * 4 + 2] * sa + dst[p * 4 + 2] * inv + 127u) / 255u);
    }

    Texture2D comp = LoadTextureFromImage(baseImg);
    UnloadImage(overlay);
    UnloadImage(baseImg);
    if (comp.id == 0) return (Texture2D){0};

    s_cache[slot].used = true;
    strncpy(s_cache[slot].bodyId, bodyId, sizeof(s_cache[slot].bodyId) - 1);
    s_cache[slot].detailId = detailId;
    s_cache[slot].texture = comp;
    TraceLog(LOG_INFO, "FACE_DETAIL: Cached composite '%s' (detail %d, mat=%d, %dx%d)",
             bodyId, detailId, matIdx, baseImg.width, baseImg.height);
    return comp;
}

Texture2D FaceDetail_GetNeutralHairTexture(Model hairModel) {
    if (hairModel.materialCount <= 0 || !hairModel.materials) return (Texture2D){0};
    int matIdx = (hairModel.meshCount > 0 && hairModel.meshMaterial) ? hairModel.meshMaterial[0] : 0;
    if (matIdx < 0 || matIdx >= hairModel.materialCount) matIdx = 0;
    Texture2D baseTex = hairModel.materials[matIdx].maps[MATERIAL_MAP_DIFFUSE].texture;
    if (baseTex.id == 0) return (Texture2D){0};

    for (int i = 0; i < HAIR_NEUTRAL_CACHE_CAP; ++i) {
        if (s_hairCache[i].used && s_hairCache[i].srcTexId == baseTex.id)
            return s_hairCache[i].texture;
    }

    int slot = -1;
    for (int i = 0; i < HAIR_NEUTRAL_CACHE_CAP; ++i) {
        if (!s_hairCache[i].used) { slot = i; break; }
    }
    if (slot < 0) return (Texture2D){0};

    Image img = LoadImageFromTexture(baseTex);
    if (!IsImageValid(img)) return (Texture2D){0};
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);

    unsigned char *px = (unsigned char *)img.data;
    size_t pxCount = (size_t)img.width * (size_t)img.height;
    float minLum = 1.0f, maxLum = 0.0f;
    size_t opaqueCount = 0;
    for (size_t p = 0; p < pxCount; ++p) {
        if (px[p*4+3] < 32u) continue; // ignore transparent background on alpha hair-cards
        float lum = (0.299f * px[p*4+0] + 0.587f * px[p*4+1] + 0.114f * px[p*4+2]) / 255.0f;
        if (lum < minLum) minLum = lum;
        if (lum > maxLum) maxLum = lum;
        opaqueCount++;
    }
    if (opaqueCount == 0) { minLum = 0.0f; maxLum = 1.0f; }

    Texture2D out = {0};
    if (maxLum < 0.65f) {
        float span = (maxLum - minLum > 1e-3f) ? (maxLum - minLum) : 1.0f;
        for (size_t p = 0; p < pxCount; ++p) {
            if (px[p*4+3] == 0u) continue;
            float lum = (0.299f * px[p*4+0] + 0.587f * px[p*4+1] + 0.114f * px[p*4+2]) / 255.0f;
            float t = (lum - minLum) / span;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            unsigned char v = (unsigned char)((0.46f + 0.52f * t) * 255.0f + 0.5f);
            px[p*4+0] = v;
            px[p*4+1] = v;
            px[p*4+2] = v;
        }
        out = LoadTextureFromImage(img);
        if (out.id != 0) {
            TraceLog(LOG_INFO, "FACE_DETAIL: Cached neutral hair base (srcTex=%u, mat=%d, %dx%d, lum=[%.2f..%.2f])",
                     baseTex.id, matIdx, img.width, img.height, minLum, maxLum);
        }
    }
    UnloadImage(img);

    // Cache even {0} so bright source textures are not read back every frame.
    s_hairCache[slot].used = true;
    s_hairCache[slot].srcTexId = baseTex.id;
    s_hairCache[slot].texture = out;
    return out;
}

void FaceDetail_Shutdown(void) {
    for (int i = 0; i < FACE_DETAIL_CACHE_CAP; ++i) {
        if (s_cache[i].used && s_cache[i].texture.id != 0)
            UnloadTexture(s_cache[i].texture);
        memset(&s_cache[i], 0, sizeof(s_cache[i]));
    }
    for (int i = 0; i < HAIR_NEUTRAL_CACHE_CAP; ++i) {
        if (s_hairCache[i].used && s_hairCache[i].texture.id != 0)
            UnloadTexture(s_hairCache[i].texture);
        memset(&s_hairCache[i], 0, sizeof(s_hairCache[i]));
    }
}
