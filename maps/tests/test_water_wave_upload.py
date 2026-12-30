#!/usr/bin/env python3
"""Execute production wake-upload initialization, synchronization and cleanup."""
import argparse
import pathlib
import re
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]


def function(source, name):
    match = re.search(r"^(?:static|void)[^\n]*\b" + name + r"\(", source, re.M)
    if not match:
        raise ValueError("Production function missing: " + name)
    start = source.index("{", match.start())
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[match.start():end]


STUBS = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#define WATER_FIELD_SIZE 128
#define MAX_WATER_OBSTACLES 12
#define PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 7
#define TEXTURE_FILTER_BILINEAR 1
#define TEXTURE_WRAP_CLAMP 1
#define WAVE_BYTES (WATER_FIELD_SIZE * WATER_FIELD_SIZE * 4u)
typedef struct {unsigned int id;} Texture2D;
typedef struct {int meshCount, materialCount;} Model;
typedef struct {void *data;int width,height,mipmaps,format;} Image;
typedef struct {unsigned char r,g,b,a;} Color;
typedef struct {float x, y;} Vector2;
typedef struct {float x, y, z;} Vector3;
typedef struct {float x, y, z, w;} Vector4;
typedef enum {WATER_SHAPE_RADIAL = 0, WATER_SHAPE_RECT = 1, WATER_SHAPE_STRIP = 2, WATER_SHAPE_TERRAIN = 3} MapWaterShape;
typedef struct {
    MapWaterShape shape;
    float maxDepth;
    Vector2 flowVelocity;
    float radiusX, radiusZ;
    Vector3 center;
} MapWaterConfig;
typedef struct {
    Model waterModel,bankModel,bedModel;
    MapWaterConfig config;
    float *waveHeightField,*waveNextField,*waveVelocityField;
    float *bedHeight,*waterDepth,*smoothEta,*fluxL,*fluxR,*fluxT,*fluxB,*velU,*velV;
    float *eqDepth;
    unsigned char *flowPixels;
    Texture2D flowFieldTex;
    Texture2D reflectionField;
    bool flowDirty, hydrologyReady;
    float waveGridRadius;
    Vector3 waveGridCenter;
    Vector4 obstacles[MAX_WATER_OBSTACLES];
    int obstacleCount;
    unsigned char *wavePixels;
    Texture2D waveFieldTex;
    float waveStepRemainder;
    float waveWakeTimer;
    float waveFootstepTimer;
    float waveLastImpulseTime;
    bool ready;
    unsigned char *waveUploadedPixels;
    unsigned int waveUploadedTextureId;
} MapWaterSurface;
static unsigned char gpuPixels[WAVE_BYTES];
static int uploads,liveCaches;
static bool failCache,failTexture;
static void *MemAlloc(unsigned int bytes) {
    assert(bytes==WAVE_BYTES);
    if(failCache) return NULL;
    void *p=malloc(bytes);if(p)liveCaches++;return p;
}
static void MemFree(void *p) {if(p){assert(liveCaches>0);liveCaches--;free(p);}}
static Texture2D LoadTextureFromImage(Image image) {
    assert(image.width==WATER_FIELD_SIZE && image.height==WATER_FIELD_SIZE);
    assert(image.mipmaps==1 && image.format==PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    if(failTexture) return (Texture2D){0};
    memcpy(gpuPixels,image.data,WAVE_BYTES);return (Texture2D){7};
}
static void SetTextureFilter(Texture2D texture,int filter) {assert(texture.id && filter==TEXTURE_FILTER_BILINEAR);}
static void SetTextureWrap(Texture2D texture,int wrap) {assert(texture.id && wrap==TEXTURE_WRAP_CLAMP);}
static void UpdateTexture(Texture2D texture,const void *data) {
    assert(texture.id && data);uploads++;memcpy(gpuPixels,data,WAVE_BYTES);
}
static void UnloadTexture(Texture2D texture) {assert(texture.id);}
static void UnloadModel(Model model) {(void)model;}
"""

MAIN = r"""
static void TestWaterGridScroll(void)
{
    enum { n = 7 };
    float field[n*n];
    for (int dz = 1-n; dz < n; dz++)
    {
        for (int dx = 1-n; dx < n; dx++)
        {
            for (int i = 0; i < n*n; i++)
                field[i] = (float)i;
            Water_ShiftField(field, n, dx, dz, -0.85f);
            for (int z = 0; z < n; z++)
            {
                for (int x = 0; x < n; x++)
                {
                    int sx = x + dx, sz = z + dz;
                    float expected = sx >= 0 && sx < n && sz >= 0 && sz < n
                                         ? (float)(sz*n + sx) : -0.85f;
                    assert(field[z*n + x] == expected);
                }
            }
        }
    }
}

static void TestBlockedMask(void)
{
    MapWaterSurface water = CreateWake();
    Vector4 obstacles[MAX_WATER_OBSTACLES];
    water.config.center = (Vector3){18.51f, 1.0f, -4.245f};
    water.config.radiusX = 25.0f;
    water.config.radiusZ = 13.0f;
    water.waveGridCenter = (Vector3){10.21f, 1.0f, 6.241f};
    water.waveGridRadius = 40.1f;
    for (int i = 0; i < MAX_WATER_OBSTACLES; ++i)
        obstacles[i] = (Vector4){i * 5.1f - 18.0f, i * 2.45f - 14.0f, 0.2f + i * 0.28f, 0.70f};
    for (int shape = WATER_SHAPE_RADIAL; shape <= WATER_SHAPE_TERRAIN; ++shape)
    {
        water.config.shape = (MapWaterShape)shape;
        water.waveGridCenter.x += 0.432f;
        for (int count = MAX_WATER_OBSTACLES; count >= 0; --count)
        {
            MapProp_SetWaterObstacles(&water, obstacles, count);
            assert(water.obstacleCount == count && water.waveNextField[0] < 0.0f);
            Water_RebuildBlockedMask(&water);
            assert(water.waveNextField[0] == 1.0f);
            MapProp_SetWaterObstacles(&water, obstacles, count);
            assert(water.waveNextField[0] == 1.0f);

            const bool terrain = shape == WATER_SHAPE_TERRAIN;
            const Vector3 center = terrain ? water.waveGridCenter : water.config.center;
            const float rx = terrain ? water.waveGridRadius : water.config.radiusX;
            const float rz = terrain ? water.waveGridRadius : water.config.radiusZ;
            const int n = WATER_FIELD_SIZE;
            const float invNMinus1 = 2.0f / (float)(n - 1);
            for (int z = 0; z < n; ++z)
            {
                const float nz = (float)z * invNMinus1 - 1.0f;
                const float wz = center.z + nz * rz;
                for (int x = 0; x < n; ++x)
                {
                    const float nx = (float)x * invNMinus1 - 1.0f;
                    const float wx = center.x + nx * rx;
                    bool blocked = (shape == WATER_SHAPE_RADIAL
                        ? nx * nx + nz * nz : fmaxf(fabsf(nx), fabsf(nz))) >= 0.94f;
                    for (int k = 0; !blocked && k < count; ++k)
                    {
                        const float ox = wx - obstacles[k].x;
                        const float oz = wz - obstacles[k].y;
                        blocked = ox * ox + oz * oz < obstacles[k].z * obstacles[k].z;
                    }
                    assert(water.waveNextField[z*n + x] == (blocked ? 1.0f : 0.0f));
                }
            }
        }
    }
    MapProp_SetWaterObstacles(&water, obstacles, 2);
    Water_RebuildBlockedMask(&water);
    Vector4 swap = obstacles[0];
    obstacles[0] = obstacles[1];
    obstacles[1] = swap;
    MapProp_SetWaterObstacles(&water, obstacles, 2);
    assert(water.waveNextField[0] < 0.0f);
    assert(memcmp(water.obstacles, obstacles, 2*sizeof(*obstacles)) == 0);
    MapProp_UnloadWaterSurface(&water);
}

static void TestWaterTexturePreparation(void)
{
    MapWaterSurface water = CreateWake();
    water.waterModel.meshCount = 1;
    water.wavePixels[0] = 126;
    water.waveUploadedTextureId = 0;
    MapProp_PrepareWaterSurface(&water);
    Water_UploadWaveField(&water);
    assert(uploads == 1 && gpuPixels[0] == 126);

    water.flowPixels = calloc(WAVE_BYTES, 1);
    assert(water.flowPixels);
    water.flowFieldTex.id = 10;
    water.hydrologyReady = true;
    water.flowDirty = true;
    MapProp_PrepareWaterSurface(&water);
    Water_UploadFlowField(&water);
    assert(!water.flowDirty && uploads == 2 && gpuPixels[0] == 0);
    MapProp_UnloadWaterSurface(&water);
    assert(liveCaches == 0);
    uploads = 0;
}

int main(void) {
    TestWaterGridScroll();
    TestBlockedMask();
    TestWaterTexturePreparation();
    MapWaterSurface water=CreateWake();
    assert(water.ready && water.waveUploadedPixels && liveCaches==1);
    assert(water.waveUploadedTextureId==water.waveFieldTex.id);
    Water_UploadWaveField(&water);assert(uploads==0);
    Water_UploadWaveField(&water);assert(uploads==0);
    water.wavePixels[WAVE_BYTES-1]=127;water.waveUploadedTextureId=0;
    Water_UploadWaveField(&water);assert(uploads==1);
    assert(memcmp(gpuPixels,water.wavePixels,WAVE_BYTES)==0);
    Water_UploadWaveField(&water);assert(uploads==1);
    /* Every change during settling is retained, including return to prior bytes. */
    memset(water.wavePixels,127,WAVE_BYTES);water.waveUploadedTextureId=0;
    Water_UploadWaveField(&water);assert(uploads==2);
    memset(water.wavePixels,128,WAVE_BYTES);water.waveUploadedTextureId=0;
    Water_UploadWaveField(&water);assert(uploads==3);
    Water_UploadWaveField(&water);assert(uploads==3);
    water.waveFieldTex.id=9;
    Water_UploadWaveField(&water);assert(uploads==4);
    assert(water.waveUploadedTextureId==9);
    water.waveFieldTex.id=0;
    Water_UploadWaveField(&water);assert(uploads==4);
    water.waveFieldTex.id=9;
    unsigned char *pixels=water.wavePixels;water.wavePixels=NULL;
    Water_UploadWaveField(&water);assert(uploads==4);water.wavePixels=pixels;
    MapProp_UnloadWaterSurface(&water);
    assert(!water.ready && !water.waveUploadedPixels && !water.waveUploadedTextureId && liveCaches==0);
    MapProp_UnloadWaterSurface(&water);assert(liveCaches==0);
    water=CreateWake();Water_UploadWaveField(&water);assert(uploads==4);
    water.wavePixels[0]=126;water.waveUploadedTextureId=0;Water_UploadWaveField(&water);assert(uploads==5);
    assert(gpuPixels[0]==126);MapProp_UnloadWaterSurface(&water);
    /* Allocation failure preserves the previous always-upload behavior. */
    failCache=true;water=CreateWake();assert(!water.waveUploadedPixels);
    Water_UploadWaveField(&water);Water_UploadWaveField(&water);assert(uploads==7);
    MapProp_UnloadWaterSurface(&water);failCache=false;assert(liveCaches==0);
    failTexture=true;water=CreateWake();assert(!water.waveFieldTex.id && !water.waveUploadedPixels);
    Water_UploadWaveField(&water);assert(uploads==7);MapProp_UnloadWaterSurface(&water);
    assert(liveCaches==0);
    puts("water: mask parity, obstacle invalidation, grid scroll, pre-draw staging and upload lifecycle passed");
}
"""


def main():
    parser = argparse.ArgumentParser()
    default_source = ROOT / "maps/toolkit/map_props_water.inl" if (ROOT / "maps/toolkit/map_props_water.inl").exists() else ROOT / "maps/toolkit/map_props_nature.inl"
    parser.add_argument("--source", type=pathlib.Path, default=default_source)
    args = parser.parse_args()
    source = args.source.read_text()
    init = function(source, "Water_InitializeWaveUploadCache")
    neutral = function(source, "Water_FillNeutralWavePixels")
    init_field = function(source, "Water_InitializeWaveField")
    upload = function(source, "Water_UploadWaveField")
    prepare = function(source, "Water_UploadFlowField") + function(source, "MapProp_PrepareWaterSurface")
    obstacles = function(source, "MapProp_SetWaterObstacles") + function(source, "Water_RebuildBlockedMask")
    shift = function(source, "Water_ShiftField")
    destroy = function(source, "MapProp_UnloadWaterSurface")
    create = "static MapWaterSurface CreateWake(void)\n{\n    MapWaterSurface water = {0};\n    Water_InitializeWaveField(&water);\n    water.ready = true;\n    return water;\n}\n"
    draw = function(source, "MapProp_DrawWaterOverlay")
    assert "Water_UploadWaveField((MapWaterSurface *)water);" in draw
    with tempfile.TemporaryDirectory(prefix="wuxing-water-upload-") as directory:
        work = pathlib.Path(directory)
        def run(body, name):
            path = work / (name + ".c")
            binary = work / name
            path.write_text(STUBS + init + neutral + init_field + body + prepare + obstacles +
                            create + destroy + shift + MAIN)
            subprocess.run(["cc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", str(path), "-o", str(binary)], check=True)
            return subprocess.run([str(binary)], capture_output=True, text=True)
        result = run(upload, "water")
        if result.returncode:
            raise RuntimeError(result.stderr)
        print(result.stdout.strip())
        unconditional = "static void Water_UploadWaveField(MapWaterSurface *water)\n{\nif(water->waveFieldTex.id && water->wavePixels) UpdateTexture(water->waveFieldTex,water->wavePixels);\n}\n"
        result = run(unconditional, "former_upload")
        assert result.returncode != 0, "Test failed to reject unconditional wake upload"
        print("water upload: former unconditional-upload behavior rejected")


if __name__ == "__main__":
    main()

