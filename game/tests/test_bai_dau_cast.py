"""Exercise the production cast lifecycle with instrumented wardrobe operations."""
from pathlib import Path
import subprocess
import tempfile

GAME = Path(__file__).resolve().parents[1]
episode = (GAME / "bai_dau_episode.c").read_text()
screen = (GAME / "game_screen.c").read_text()


def function(source, signature):
    start = source.index(signature)
    return source[start:source.index("\n}", start) + 2] + "\n"


stubs = r"""
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
enum { MODULAR_SLOT_BASE_BODY, MODULAR_SLOT_TORSO, MODULAR_SLOT_LEGS, MODULAR_SLOT_HAIR,
       MODULAR_SLOT_BEARD, MODULAR_SLOT_HEADGEAR, MODULAR_SLOT_HEAD, MODULAR_SLOT_EYEBROWS,
       MODULAR_SLOT_COUNT };
enum { MODULAR_TIER_HERO, CHAR_ANIM_IDLE, ASSET_COUNT = 1 };
enum { FACE_DETAIL_NONE, FACE_DETAIL_ELDER, FACE_DETAIL_SCAR, FACE_DETAIL_WEATHERED,
       FACE_DETAIL_BLUSH, FACE_DETAIL_GAUNT, FACE_MORPH_COUNT = 11 };
typedef struct { unsigned char r, g, b, a; } Color;
typedef struct { int itemIndices[MODULAR_SLOT_COUNT]; } ModularLoadout;
typedef struct { int updates; } CharacterAnimState;
typedef struct { bool useUniqueGpuBuffers; CharacterAnimState animState;
                 ModularLoadout loadout; int faceDetailId; } ModularInstance;
static bool s_chapterActive, s_chapterPrewarmed;
static struct { bool active, saveFailed; } s;
typedef int Model;
typedef struct { unsigned frameCount; } Sound;
typedef struct { unsigned frameCount, sampleRate, sampleSize, channels; void *data; } Wave;
static int sounds, unloaded;
static bool IsAudioDeviceReady(void) {return true;}
static Sound LoadSoundFromWave(Wave w) {++sounds; return (Sound){w.frameCount};}
static void UnloadSound(Sound snd) {assert(snd.frameCount); ++unloaded;}
static float Clamp(float x,float a,float b) {return fminf(fmaxf(x,a),b);}
static float Lerp(float a,float b,float t) {return a+(b-a)*t;}
static bool StartEpisode(const char *path) {(void)path; return false;}
static const char *s_modelPaths[ASSET_COUNT] = {"placeholder"};
static int loaded, warmed, released, voices;
static bool available = true, voiceReady;
static ModularInstance *cache[2];
static bool IsWindowReady(void) {return true;}
static bool FileExists(const char *s) {(void)s; return false;}
#define ResourceManager_LoadModel(path) 0
#define TraceLog(level, fmt, n, total) assert((n) == (total))
static void SaveCheckpoint(void) {assert(false);}
static void Voice_Init(void) {voiceReady = true;}
static void Voice_Stop(void) {++voices;}
static void StoryNovel_Shutdown(void) {}
static bool CharacterModel_IsLoaded(void) {return available;}
static bool CharacterModel_IsGpuSkinningEnabled(void) {return true;}
static bool missingHair;
static int LoadedPart(const char *id, int slot) {
    return id && !(slot == MODULAR_SLOT_HAIR && missingHair) ? slot : -1;
}
typedef struct { const char *id; Model model; bool loaded; } ModularItemDef;
static const ModularItemDef *ModularSystem_GetItem(int slot) {
    static const ModularItemDef body = {"female_body", 82, true}, hair = {"hair", 86, true};
    assert(slot == MODULAR_SLOT_BASE_BODY || slot == MODULAR_SLOT_HAIR);
    return slot == MODULAR_SLOT_HAIR ? &hair : &body;
}
static int faces, hairs, pipelines;
static void FaceDetail_GetCompositeTexture(const char *id, Model model, int detail) {
    assert(strcmp(id, "female_body") == 0 && model == 82);
    assert(detail == (faces % 2 ? FACE_DETAIL_GAUNT : FACE_DETAIL_ELDER));
    ++faces;
}
static void FaceDetail_GetNeutralHairTexture(Model model) {assert(model == 86); ++hairs;}
static void Appearance_ApplyToInstance(ModularInstance *m, int skin, int hair, int face,
                                      const float *morphs, int n) {
    (void)skin; (void)hair; assert(morphs && n == FACE_MORPH_COUNT); m->faceDetailId = face;
}
static void ModularInstance_SetSlotTint(ModularInstance *m, int slot, Color tint) {
    (void)m; (void)slot; (void)tint;
}
static void ModularInstance_Init(ModularInstance *m, int tier) {(void)m; (void)tier;}
static bool ModularInstance_ApplyLoadout(ModularInstance *m, ModularLoadout *l, int mask, bool hide) {
    m->loadout = *l; (void)mask; (void)hide;
    ++loaded;
    return true;
}
typedef void (*ModularPreparedMeshFn)(void *);
static void VisitPipeline(void *data) {assert(data == &pipelines); ++pipelines;}
static void ModularInstance_Prewarm(ModularInstance *m, ModularPreparedMeshFn visit, void *data) {
    if (visit) {assert(m == cache[0] || m == cache[1]); visit(data); return;}
    assert(!visit && !data && warmed < 2);
    cache[warmed++] = m;
}
static void ModularInstance_ReleaseRenderCache(ModularInstance *m) {
    for (int i=0; i<2; ++i) if (cache[i] == m) cache[i] = NULL;
    ++released;
}
static void CharacterModel_ResetState(CharacterAnimState *state) {state->updates = 0;}
static void CharacterModel_UpdateLocomotion(CharacterAnimState *state, float dt, int slot) {
    (void)dt; (void)slot; ++state->updates;
}
"""
test = r"""
int main(void) {
    // Opening the chapter and cancelling before its first tick.
    s_chapterPrewarmed = true;
    BaiDauEpisode_PrewarmAssets();
    BaiDauEpisode_PrewarmAssets();
    assert(voiceReady && !voices);
    assert(loaded == CAST_COUNT && warmed == 2 && sounds == CUE_COUNT);
    assert(faces == 2 && hairs == 2);
    BaiDauEpisode_PrewarmPipelines(0, VisitPipeline, &pipelines);
    BaiDauEpisode_PrewarmPipelines(1, NULL, NULL);
    assert(pipelines == 0);
    BaiDauEpisode_PrewarmPipelines(1, VisitPipeline, &pipelines);
    BaiDauEpisode_PrewarmPipelines(1, VisitPipeline, &pipelines);
    assert(pipelines == 2);
    BaiDauEpisode_PrewarmPipelines(2, VisitPipeline, &pipelines);
    assert(pipelines == 4);
    GameScreen_Shutdown();
    GameScreen_Shutdown();
    assert(!voices && released == CAST_COUNT && !cache[0] && !cache[1]);
    assert(unloaded == sounds);

    // The first tick clears story state, retains fitted meshes and starts animation.
    warmed = 0;
    BaiDauEpisode_PrewarmAssets();
    memset(&s, 0, sizeof(s));
    s.active = s_chapterActive = true;
    assert(!s_assets.cast[CAST_BA_CHIN].figure.animState.updates);
    LoadCast(false);
    assert(loaded == 2*CAST_COUNT && warmed == 2);
    BaiDauEpisode_PrewarmPipelines(2, VisitPipeline, &pipelines);
    assert(faces == 4 && hairs == 4 && pipelines == 6);
    assert(cache[0] == &s_assets.cast[CAST_BA_CHIN].figure);
    assert(cache[1] == &s_assets.cast[CAST_BA_LUU].figure);
    assert(s_assets.cast[CAST_BA_CHIN].figure.animState.updates == 1);
    GameScreen_Shutdown();
    assert(voices == 1 && released == loaded && !cache[0] && !cache[1]);

    // Loading without an available character model must still allow a cold start.
    available = false;
    BaiDauEpisode_PrewarmAssets();
    available = true;
    s.active = s_chapterActive = true;
    LoadCast(false);
    assert(loaded == 3*CAST_COUNT && warmed == 2);
    assert(faces == 4 && hairs == 4);
    GameScreen_Shutdown();
    assert(released == loaded);

    // A failed manifest load releases pending sounds and both fitted outfits.
    warmed = 0;
    missingHair = true;
    BaiDauEpisode_PrewarmAssets();
    assert(faces == 6 && hairs == 4);
    assert(!BaiDauEpisode_Init(NULL));
    assert(voices == 2); // only the two active chapters stopped playback
    assert(released == loaded && unloaded == sounds && !cache[0] && !cache[1]);
    assert(!s_assets.worldReady && !s_assets.audioReady);
    return 0;
}
"""
cast_defs = episode[episode.index("typedef enum {\n    CAST_ONG_TU"):episode.index("} Cue;") + len("} Cue;")]
assets = episode[episode.index("static struct {\n    CastMember cast["):episode.index("} s_assets;") + len("} s_assets;")]
source = (stubs + cast_defs + assets + function(episode, "static bool OpeningVillager(")
          + function(episode, "void BaiDauEpisode_PrewarmPipelines(")
          + function(episode, "static void LoadCast(")
          + function(episode, "static void LoadAudio(")
          + function(episode, "static void LoadWorld(")
          + function(episode, "static void ReleaseEpisodeAssets(")
          + function(episode, "bool BaiDauEpisode_Init(")
          + function(episode, "void BaiDauEpisode_PrewarmAssets(")
          + function(episode, "void BaiDauEpisode_Unload(")
          + function(screen, "void GameScreen_Shutdown(") + test)
with tempfile.TemporaryDirectory() as work:
    binary = Path(work) / "cast"
    subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-x", "c", "-", "-o", binary, "-lm"],
                   input=source, text=True, check=True)
    subprocess.run([binary], check=True)
print("PASS: Bãi Dâu prewarm, cancellation, retained instances, audio, cold start, failed init and shutdown")
