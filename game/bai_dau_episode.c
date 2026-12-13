#include "game/bai_dau_episode.h"

#include "character/modular_character.h"
#include "character/player_profile.h"
#include "character/wardrobe_system.h"
#include "core/resource_manager.h"
#include "maps/map_manager.h"
#include "maps/worlds/bai_dau/bai_dau.h"
#include "story/story_novel.h"
#include "ui/ui_theme.h"

#include "raymath.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#define BAI_DAU_PROCESS_ID _getpid
#else
#include <unistd.h>
#define BAI_DAU_PROCESS_ID getpid
#endif

typedef enum {
    BEAT_CAKE, BEAT_MESSAGE, BEAT_MEET, BEAT_LESSON, BEAT_CARVER,
    BEAT_GUAVA, BEAT_NAME, BEAT_ROOT, BEAT_RIVER, BEAT_MASK, BEAT_NIGHT,
    BEAT_H2_DAWN,
    BEAT_COUNT
} EpisodeBeat;

typedef enum {
    SCENE_NONE, SCENE_CAKE, SCENE_MESSAGE, SCENE_SPAR, SCENE_CARVER, SCENE_TI,
    SCENE_GUAVA, SCENE_NAME, SCENE_SPROUT, SCENE_OINTMENT, SCENE_RIVER, SCENE_PAY,
    SCENE_DINNER, SCENE_MIRROR, SCENE_MASK, SCENE_YARD, SCENE_NIGHT, SCENE_H2_DAWN
} EpisodeScene;

typedef struct {
    float start;
    const char *speaker;
    const char *line;
} Caption;

typedef struct {
    EpisodeScene kind;
    BaiDauAnchor anchor;
    float duration;
    Caption captions[6];
} SceneDef;

static const SceneDef s_scenes[] = {
    { SCENE_CAKE, BAI_DAU_CAKE, 9.0f, {
        {0.2f, "Bà Chín", "Bà còn thiếu một chiếc."},
        {2.7f, "Bà Lựu", "Thiếu cho ai?"},
        {5.4f, "Bà Chín", "Bà cứ cầm lấy. Biết đâu lát nữa lại nhớ ra."},
    } },
    { SCENE_MESSAGE, BAI_DAU_CAKE, 8.0f, {
        {0.2f, "Bà Chín", "Đi hái giúp bà một giỏ lá gai cho hội làng. Xong việc bà trả hai chục đồng."},
        {4.8f, "Đực", "Ông Từ muốn hỏi mày có muốn học võ không đấy."},
    } },
    { SCENE_SPAR, BAI_DAU_TRAINING, 8.0f, {
        {0.1f, "Ông Từ", "Đấm ta một quyền."},
        {2.5f, "A Bá", "Cháu vừa đánh hụt…"},
        {4.5f, "Ông Từ", "Võ học bắt đầu từ cách đứng. Sáng mai ra sân đình."},
    } },
    { SCENE_CARVER, BAI_DAU_WORKSHOP_PORCH, 9.5f, {
        {0.2f, "A Bá", "Ông đang đẽo mặt ai vậy?"},
        {2.8f, "Ông Phác", "Chưa biết. Có khi gỗ nó biết trước cả người đẽo nó."},
        {6.2f, "Ông Phác", "Thứ biết nói chưa chắc đã có miệng. Thứ biết nhìn chưa chắc đã có mắt."},
    } },
    { SCENE_TI, BAI_DAU_STREAM, 7.0f, {
        {0.2f, "Tí", "Anh Bá! Em đánh rơi sáo trúc ở đồi đá."},
        {3.8f, "Tí", "Cây ổi trên ấy biết cười. Để em chỉ anh."},
    } },
    { SCENE_GUAVA, BAI_DAU_GUAVA, 7.0f, {
        {0.8f, "Tí", "Anh thử gãi gốc cây xem."},
        {3.3f, "Tí", "Ma gì mà bé thế?"},
        {5.2f, "???", "Ai bảo ta bé?"},
    } },
    { SCENE_NAME, BAI_DAU_GUAVA, 11.0f, {
        {0.2f, "???", "Ta từng nghe rất nhiều tiếng người. Rồi tất cả đều im lặng."},
        {4.4f, "A Bá", "Tạm gọi ngươi là Tiểu Linh đi."},
        {7.9f, "Tiểu Linh", "Đến khi nào ta nhớ lại tên mình nhé."},
    } },
    { SCENE_SPROUT, BAI_DAU_ENCOUNTER, 8.0f, {
        {0.35f, "Tiểu Linh", "Nó vẫn còn sống."},
        {3.0f, "Tí", "Thế nó đâu rồi?"},
        {5.3f, "Tiểu Linh", "Nó đang ngủ."},
    } },
    { SCENE_OINTMENT, BAI_DAU_DINH, 7.5f, {
        {0.2f, "Ông Từ", "Đấm vào rễ cây rồi đấy à? Cầm lọ thuốc mỡ mà xoa tay."},
        {4.6f, "Ông Từ", "Trên đồi còn gặp gì khác không?"},
    } },
    { SCENE_RIVER, BAI_DAU_RIVER, 19.5f, {
        {0.2f, "Bà Lựu", "Con cò lặn lội bờ sông…"},
        {3.0f, "Tiểu Linh", "Nàng về nuôi cái cùng con…"},
        {6.0f, "Người lái đò", "Bà cứ để phần tôi. Chuyến này xuôi bến về, tôi ăn liền hai chiếc."},
        {11.2f, "Bà Lựu", "Bà còn nhớ cả vết mẻ ở răng ông ấy. Sao bà lại quên mất tên ông ấy rồi?"},
        {16.4f, "Bà Lựu", "Để phần ông thêm lần nữa vậy."},
    } },
    { SCENE_PAY, BAI_DAU_CAKE, 6.0f, {
        {0.15f, "Bà Chín", "Giỏ lá đẹp lắm. Đây, hai chục đồng như đã hẹn."},
    } },
    { SCENE_DINNER, BAI_DAU_HOME_DOOR, 11.0f, {
        {0.2f, "A Bá", "Mấy đứa có ai nhớ tên thật của ông lái đò nhà bà Lựu không?"},
        {4.5f, "Còi", "Ngoài chợ người ta toàn gọi là ông Ba lái đò thôi."},
        {7.8f, "Hạnh", "A Bá, Đực! Sang với cha tôi. Ông cứ bảo có người lạ trong gương."},
    } },
    { SCENE_MIRROR, BAI_DAU_WORKSHOP_MIRROR, 8.0f, {
        {0.2f, "Ông Phác", "Ghé mắt xem hộ ta thằng cha nào đang ngồi trong gương."},
        {3.4f, "Đực", "Trong gương là mặt ông mà."},
        {5.6f, "Ông Phác", "Không phải ta."},
    } },
    { SCENE_MASK, BAI_DAU_WORKSHOP_MASK, 12.0f, {
        {1.0f, NULL, "Cộc. Cộc. Cộc."},
        {4.0f, "Tiểu Linh", "A Bá… đừng chạm vào nó."},
        {6.1f, "Giọng ông Phác", "Hạnh ơi… cha ở đây mà…"},
        {9.2f, NULL, "Ông Phác vẫn ngồi im bên kia gian nhà. Chị Hạnh không hề ngoảnh lại."},
    } },
    { SCENE_YARD, BAI_DAU_HOME_YARD, 9.5f, {
        {0.3f, "Tiểu Linh", "Có thứ võ công nào làm cho người ta hết đau không?"},
        {4.0f, "A Bá", "Nếu gặp người chịu dạy, ta sẽ học."},
        {7.1f, NULL, "Tiếng trống vọng từ phía đình."},
    } },
    { SCENE_NIGHT, BAI_DAU_HOME_WINDOW, 30.0f, {
        {0.3f, NULL, "Tùng."},
        {5.4f, "Tiểu Linh", "Còn một người nữa."},
        {14.9f, "Tiểu Linh", "Lần trước ta nghe tiếng trống thế này, sau mỗi tiếng lại có một người biến mất."},
        {20.2f, "Ông Từ", "Người về đất, bóng về cây. Ai còn nợ một lời thì đừng vội đi xa."},
        {24.1f, "Ông Từ", "Ngủ đi, A Bá. Mai còn phải học võ."},
        {27.2f, "A Bá", "Tiểu Linh."},
    } },
    { SCENE_H2_DAWN, BAI_DAU_WORKSHOP_PORCH, 17.0f, {
        {0.2f, NULL, "Sáng hôm sau, sương trên sông Chu chưa tan. Cả sáu chiếc mặt nạ vẫn nằm nguyên trên bàn thợ mộc."},
        {3.8f, "A Bá", "Chị Hạnh, ông Phác đâu rồi?"},
        {6.4f, "Chị Hạnh", "Ông Phác nào? Ngôi nhà này từ trước tới nay làm gì có người cha nào làm thợ mộc?"},
        {10.2f, "Đực", "Mày nói lạ thế Bá. Tao ở làng này mấy năm chưa từng nghe tên ai là ông Phác."},
        {13.6f, "Tiểu Linh", "A Bá… chỉ còn chúng ta nhớ ông ấy thôi."},
    } },
};

static const char *const s_beatIds[BEAT_COUNT] = {
    "b1c1e1_q01_banh_gai", "b1c1e1_q02_loi_nhan_cua_duc",
    "b1c1e1_q03_ong_lao_trong_dinh", "b1c1e1_q04_tho_thien_cong_phu",
    "b1c1e1_q05_nguoi_deo_mat_na", "b1c1e1_q06_cay_oi_biet_cuoi",
    "b1c1e1_q07_dat_ten_tieu_linh", "b1c1e1_q08_sinh_vat_re_cay",
    "b1c1e1_q09_ben_song_chu", "b1c1e1_q10_chiec_mat_na_thu_sau",
    "b1c1e1_q11_dem_khong_trang", "b1c1e2_q01_nguoi_tho_moc_bi_quen",
};

static const BaiDauAnchor s_restartAnchor[BEAT_COUNT] = {
    BAI_DAU_CAKE, BAI_DAU_CAKE, BAI_DAU_CAKE, BAI_DAU_TRAINING,
    BAI_DAU_DINH, BAI_DAU_CAKE, BAI_DAU_GUAVA, BAI_DAU_GUAVA,
    BAI_DAU_ENCOUNTER, BAI_DAU_CAKE, BAI_DAU_HOME_YARD, BAI_DAU_HOME_YARD,
};

typedef enum {
    ASSET_CAKE, ASSET_CAKE_OPEN, ASSET_MASK_1, ASSET_MASK_2, ASSET_MASK_3,
    ASSET_MASK_4, ASSET_MASK_5, ASSET_MASK_HEWN, ASSET_MASK_SIXTH, ASSET_SPIRIT,
    ASSET_ROOT, ASSET_SPROUT, ASSET_FLUTE, ASSET_BASKET, ASSET_BASKET_FILLED,
    ASSET_GAI, ASSET_BOAT, ASSET_ROBE,
    ASSET_PROP_MIRROR, ASSET_PROP_LANTERN, ASSET_PROP_INCENSE_STICK, ASSET_PROP_OINTMENT,
    ASSET_COUNT
} AssetId;

static const char *const s_modelPaths[ASSET_COUNT] = {
    "story/book01/banh_gai_wrapped", "story/book01/banh_gai_open", "story/book01/mask_joy", "story/book01/mask_anger",
    "story/book01/mask_sorrow", "story/book01/mask_fear", "story/book01/mask_surprise", "story/book01/mask_sixth_noon",
    "story/book01/mask_sixth_night", "story/book01/tieu_linh", "story/book01/root_creature", "story/book01/root_sprout",
    "story/book01/ti_bamboo_flute", "story/book01/gai_basket", "story/book01/gai_basket_filled",
    "story/book01/gai_cluster", "story/book01/song_chu_boat", "story/book01/procession_robe",
    "props/bronze_mirror", "props/lantern", "props/incense_stick", "props/ointment_jar_closed",
};

typedef enum {
    CAST_ONG_TU, CAST_BA_CHIN, CAST_BA_LUU, CAST_ONG_PHAC,
    CAST_HANH, CAST_DUC, CAST_COI, CAST_TU, CAST_TI, CAST_COUNT
} CastId;

typedef struct {
    const char *body;
    const char *shirt;
    const char *pants;
    const char *hair;
    const char *beard;
    const char *hat;
    float height;
    Color tint;
    Color fallbackFabric;
} CastDef;

static const CastDef s_castDefs[CAST_COUNT] = {
    [CAST_ONG_TU] = {"male_body", "ao_so_nhap_nam", "quan_so_nhap_1", "toc_co_trang_kiem_hiep",
                      "rau_tien_ong", NULL, 1.65f, {163, 157, 130, 255}, {107, 77, 53, 255}},
    [CAST_BA_CHIN] = {"female_body", "ao_so_nhap_nam", "quan_so_nhap_1", "toc_nu_hiep_truong_phat",
                      NULL, NULL, 1.56f, {229, 208, 157, 255}, {98, 95, 66, 255}},
    [CAST_BA_LUU] = {"female_body", "ao_so_nhap_nam", "quan_so_nhap_1", "toc_nu_hiep_truong_phat",
                     NULL, "non_la_hiep_khach", 1.47f, {169, 139, 144, 255}, {105, 70, 76, 255}},
    [CAST_ONG_PHAC] = {"male_body", "ao_so_nhap_nam", "quan_so_nhap_1", "toc_co_trang_kiem_hiep",
                       "rau_son_duong", NULL, 1.62f, {172, 156, 143, 255}, {107, 86, 73, 255}},
    [CAST_HANH] = {"female_body", "ao_so_nhap_nam", "quan_so_nhap_1", "toc_nu_hiep_truong_phat",
                   NULL, NULL, 1.62f, {233, 203, 180, 255}, {100, 79, 90, 255}},
    [CAST_DUC] = {"male_body", "ao_so_nhap_nam", "quan_so_nhap_1", "toc_co_trang_kiem_hiep",
                  "rau_tam_chom", NULL, 1.79f, {189, 195, 175, 255}, {97, 86, 65, 255}},
    [CAST_COI] = {"male_body", "ao_so_nhap_nam", "quan_so_nhap_1", "toc_co_trang_kiem_hiep",
                  NULL, NULL, 1.61f, {197, 219, 181, 255}, {95, 103, 81, 255}},
    [CAST_TU] = {"male_body", "ao_so_nhap_nam", "quan_so_nhap_1", "toc_co_trang_kiem_hiep",
                 "rau_kiem_khach", NULL, 1.64f, {228, 179, 139, 255}, {126, 104, 72, 255}},
    [CAST_TI] = {"male_body", "ao_so_nhap_nam", "quan_so_nhap_1", "toc_co_trang_kiem_hiep",
                 NULL, NULL, 1.18f, {233, 203, 147, 255}, {146, 103, 65, 255}},
};

typedef struct {
    ModularInstance figure;
    bool ready;
} CastMember;

typedef enum {
    CUE_DRUM, CUE_KNOCK, CUE_STEP, CUE_LAUGH, CUE_RIVER, CUE_COUNT
} Cue;

typedef struct {
    bool active;
    bool saveFailed;
    bool interactRequested;
    bool sceneSkipRequested;
    char savePath[768];
    char objectiveText[128];
    int beat;
    int step;
    int health;
    int trainingFinishes;
    int rootHits;
    unsigned harvestMask;
    const StoryBeat *beats[BEAT_COUNT];
    const SceneDef *scene;
    BaiDauRootPhase rootPhase;
    Vector3 rootPosition;
    float phaseClock;
    float stepClock;
    float sceneClock;
    float footDistance;
    float guideDistance;
    float lifeClock;
    bool heldGuard;
    bool glancingPunch;
    Vector3 player;
    Vector3 companion;
    Vector3 cameraPosition;
    Camera3D openWorldCamera;
    bool hasOpenWorldCamera;
    float characterFrameDt;
    bool hasCamera;
    CastMember cast[CAST_COUNT];
    Model models[ASSET_COUNT];
    Sound cue[CUE_COUNT];
    bool audioReady;
} EpisodeState;

static EpisodeState s;

static const Color s_earth = { 75, 49, 37, 255 };
static const Color s_skin = { 182, 140, 108, 255 };
static const Color s_bamboo = { 159, 146, 91, 255 };
static const Color s_leaf = { 87, 132, 76, 255 };
static const Color s_mint = { 150, 222, 173, 255 };
static const Color s_maskWood = { 155, 107, 69, 255 };

static Vector3 Away(BaiDauAnchor anchor, float x, float y, float z)
{
    return Vector3Add(BaiDau_GetAnchor(anchor), (Vector3){ x, y, z });
}

static float PlanarDistance(Vector3 a, Vector3 b)
{
    return Vector2Distance((Vector2){ a.x, a.z }, (Vector2){ b.x, b.z });
}

static Vector3 Grounded(Vector3 p)
{
    BaiDau_ClampPlayer(&p);
    float ground = MapManager_GetGroundHeightAt(p.x, p.z);
    MapManager_ResolveCollision(&p, 0.22f, 0.18f, &ground);
    p.y = ground;
    return p;
}

static bool Finished(EpisodeBeat beat)
{
    return s.beats[beat] && StoryNovel_IsBeatCompleted(s.beats[beat]->index);
}

static bool HasTechnique(void)
{
    return Finished(BEAT_LESSON) && strcmp(s.beats[BEAT_LESSON]->grantSkill, "THO_THIEN_CONG_PHU") == 0;
}

static bool HasCompanion(void)
{
    return (Finished(BEAT_NAME) || (s.beat == BEAT_NAME && s.step == 1)) &&
           strcmp(s.beats[BEAT_NAME]->companionId, "tieu_linh") == 0;
}

static void ApplyLighting(void)
{
    StoryTimeOfDay time = s.beat < BEAT_COUNT ? s.beats[s.beat]->timeOfDay : STORY_TIME_DAWN;
    BaiDau_SetStoryLighting(time == STORY_TIME_ANY ? 1 : (int)time - (int)STORY_TIME_DAWN);
}

static void SaveCheckpoint(void)
{
    if (!s.savePath[0]) return;
    char temp[sizeof(s.savePath) + 32];
    snprintf(temp, sizeof(temp), "%s.%ld.tmp", s.savePath, (long)BAI_DAU_PROCESS_ID());
    s.saveFailed = !StoryNovel_SaveProgress(temp) || rename(temp, s.savePath) != 0;
    if (s.saveFailed) {
        remove(temp);
        TraceLog(LOG_WARNING, "BAI_DAU: couldn't save chapter checkpoint to %s", s.savePath);
    }
}

static void CompleteBeat(void)
{
    if (s.beat >= BEAT_COUNT) return;
    int completedBeat = s.beat;
    if (!StoryNovel_CompleteBeat(s.beats[s.beat]->index)) {
        TraceLog(LOG_ERROR, "BAI_DAU: missing prerequisite for %s", s.beats[s.beat]->id);
        return;
    }
    // Sync earned Bãi Dâu rewards into PlayerProfile (idempotent via story flags 32/33)
    if (completedBeat == BEAT_LESSON && !PlayerProfile_HasStoryFlag(32)) {
        PlayerProfile_SetStoryFlag(32); // THO_THIEN_CONG_PHU mastered
        PlayerProfile_MarkDirty();
    } else if (completedBeat == BEAT_RIVER && !PlayerProfile_HasStoryFlag(33)) {
        PlayerProfile_SetStoryFlag(33); // Bà Chín's 20 đồng lá gai wage paid
        PlayerProfile *prof = PlayerProfile_GetGlobal();
        if (prof) prof->gold += 20;
        PlayerProfile_MarkDirty();
    }
    s.beat++;
    s.step = 0;
    s.stepClock = 0;
    s.guideDistance = 0;
    SaveCheckpoint();
    ApplyLighting();
}

static void SetStep(int step)
{
    s.step = step;
    s.stepClock = 0;
    s.guideDistance = 0;
}

static void StartScene(EpisodeScene scene)
{
    s.scene = &s_scenes[scene - 1];
    s.sceneClock = 0;
}

static void FinishScene(void)
{
    EpisodeScene kind = s.scene->kind;
    s.scene = NULL;
    switch (kind) {
        case SCENE_CARVER:
        case SCENE_TI:
        case SCENE_NAME:
        case SCENE_OINTMENT:
        case SCENE_DINNER:
        case SCENE_YARD:
            SetStep(1);
            break;
        case SCENE_RIVER:
        case SCENE_MIRROR:
            SetStep(2);
            break;
        default:
            CompleteBeat();
            break;
    }
}

static void LoadAudio(void)
{
    if (!IsAudioDeviceReady()) return;
    enum { SAMPLE_RATE = 22050, MAX_SAMPLES = SAMPLE_RATE * 2 };
    static short samples[MAX_SAMPLES];
    static const float duration[CUE_COUNT] = { 1.30f, 0.17f, 0.14f, 0.65f, 2.00f };
    for (int cue = 0; cue < CUE_COUNT; ++cue) {
        unsigned frames = (unsigned)(SAMPLE_RATE * duration[cue]);
        unsigned noiseState = (unsigned)(cue + 1) * 8317u;
        float smoothedNoise = 0;
        for (unsigned frame = 0; frame < frames; ++frame) {
            float t = (float)frame / SAMPLE_RATE;
            noiseState = noiseState * 1664525u + 1013904223u;
            float noise = (float)(noiseState >> 16) / 32768.0f - 1.0f;
            smoothedNoise = Lerp(smoothedNoise, noise, 0.23f);
            float sample;
            switch (cue) {
                case CUE_DRUM:
                    sample = (sinf(6.283185f * 49.0f * t) + 0.25f * sinf(6.283185f * 91.0f * t)) *
                             expf(-5.0f * t) * 0.46f + noise * expf(-54.0f * t) * 0.13f;
                    break;
                case CUE_KNOCK:
                    sample = (sinf(6.283185f * 260.0f * t) + 0.40f * noise) * expf(-57.0f * t) * 0.27f;
                    break;
                case CUE_STEP:
                    sample = (0.5f * sinf(6.283185f * 83.0f * t) + smoothedNoise) * expf(-34.0f * t) * 0.18f;
                    break;
                case CUE_LAUGH: {
                    float syllable = fmodf(t, 0.16f) / 0.16f;
                    float pitch = 550.0f + 70.0f * sinf(t * 13.0f);
                    sample = sinf(6.283185f * t * pitch) * sinf(3.14159f * syllable) *
                             (1.0f - t / duration[cue]) * 0.11f;
                    break;
                }
                default: {
                    float tide = 0.56f + 0.22f * sinf(t * 6.283185f);
                    float seam = Clamp(fminf(t, duration[cue] - t) * 7.0f, 0.0f, 1.0f);
                    sample = smoothedNoise * tide * seam * 0.43f;
                    break;
                }
            }
            samples[frame] = (short)(Clamp(sample, -1.0f, 1.0f) * 32000.0f);
        }
        Wave wave = {
            .frameCount = frames, .sampleRate = SAMPLE_RATE,
            .sampleSize = 16, .channels = 1, .data = samples,
        };
        s.cue[cue] = LoadSoundFromWave(wave);
    }
    s.audioReady = true;
}

static void PlayCue(Cue cue)
{
    if (s.audioReady && s.cue[cue].frameCount > 0) PlaySound(s.cue[cue]);
}

static size_t CountSceneCues(EpisodeScene scene, Cue *cue, const float **schedule)
{
    static const float drum[] = { 0.20f, 1.30f, 2.40f, 3.50f };
    static const float knock[] = { 1.00f, 1.38f, 1.76f };
    static const float laugh[] = { 2.5f };
    static const float yardDrum[] = { 7.12f };
    switch (scene) {
        case SCENE_NIGHT:
            *cue = CUE_DRUM;
            *schedule = drum;
            return sizeof(drum) / sizeof(drum[0]);
        case SCENE_MASK:
            *cue = CUE_KNOCK;
            *schedule = knock;
            return sizeof(knock) / sizeof(knock[0]);
        case SCENE_GUAVA:
            *cue = CUE_LAUGH;
            *schedule = laugh;
            return sizeof(laugh) / sizeof(laugh[0]);
        case SCENE_YARD:
            *cue = CUE_DRUM;
            *schedule = yardDrum;
            return sizeof(yardDrum) / sizeof(yardDrum[0]);
        default:
            return 0;
    }
}

static void UpdateScene(float dt, bool skip)
{
    if (skip) {
        FinishScene();
        return;
    }
    float previous = s.sceneClock;
    s.sceneClock += dt;
    Cue cue;
    const float *schedule;
    size_t count = CountSceneCues(s.scene->kind, &cue, &schedule);
    for (size_t i = 0; i < count; ++i) {
        if (previous < schedule[i] && s.sceneClock >= schedule[i]) PlayCue(cue);
    }
    if (s.scene->kind == SCENE_NIGHT && previous < 18.5f && s.sceneClock >= 18.5f) {
        PlayCue(CUE_LAUGH);
    }
    if (s.sceneClock >= s.scene->duration) FinishScene();
}

static Vector3 CurrentGoal(void)
{
    switch (s.beat) {
        case BEAT_CAKE:
        case BEAT_MESSAGE: return BaiDau_GetAnchor(BAI_DAU_CAKE);
        case BEAT_MEET: return BaiDau_GetAnchor(s.step == 0 ? BAI_DAU_DINH : BAI_DAU_TRAINING);
        case BEAT_LESSON: return BaiDau_GetAnchor(BAI_DAU_TRAINING);
        case BEAT_CARVER: return BaiDau_GetAnchor(s.step == 0 ? BAI_DAU_WORKSHOP_PORCH : BAI_DAU_CAKE);
        case BEAT_GUAVA: return BaiDau_GetAnchor(s.step == 0 ? BAI_DAU_STREAM : BAI_DAU_GUAVA);
        case BEAT_NAME: return BaiDau_GetAnchor(s.step == 0 ? BAI_DAU_GUAVA : BAI_DAU_FLUTE);
        case BEAT_ROOT:
            if (s.step == 2) return s.rootPosition;
            if (s.step == 0) {
                Vector3 best = s.player;
                float distance = INFINITY;
                for (int i = 0; i < 3; ++i) {
                    if (s.harvestMask & (1u << i)) continue;
                    Vector3 patch = BaiDau_GetAnchor((BaiDauAnchor)(BAI_DAU_GAI_1 + i));
                    float candidate = PlanarDistance(s.player, patch);
                    if (candidate < distance) {
                        best = patch;
                        distance = candidate;
                    }
                }
                return best;
            }
            return BaiDau_GetAnchor(BAI_DAU_ENCOUNTER);
        case BEAT_RIVER:
            return BaiDau_GetAnchor(s.step == 0 ? BAI_DAU_DINH :
                                    s.step == 1 ? BAI_DAU_RIVER : BAI_DAU_CAKE);
        case BEAT_MASK:
            return BaiDau_GetAnchor(s.step == 0 ? BAI_DAU_HOME_DOOR :
                                    s.step == 1 ? BAI_DAU_WORKSHOP_MIRROR : BAI_DAU_WORKSHOP_MASK);
        case BEAT_NIGHT: return BaiDau_GetAnchor(s.step == 0 ? BAI_DAU_HOME_YARD : BAI_DAU_HOME_WINDOW);
        case BEAT_H2_DAWN: return BaiDau_GetAnchor(BAI_DAU_WORKSHOP_PORCH);
        default: return s.player;
    }
}

static const char *CurrentPrompt(void)
{
    switch (s.beat) {
        case BEAT_CAKE: return "[F] Buộc củi ở lò bánh Bà Chín";
        case BEAT_MESSAGE: return "[F] Nhận việc hái lá và nghe Đực nhắn";
        case BEAT_MEET: return s.step == 0 ? "[F] Chào ông Từ" : "Z  Tung một quyền ở sân đình";
        case BEAT_LESSON:
            if (s.step == 0) return "Giữ F · Tập đứng tấn";
            if (s.step == 1) return s.stepClock < 0.68f ?
                                    "Đợi nhịp cành tre" : "F · Gạt cành tre ngay";
            return "X  Xung chưởng   C  Đạp thấp vào bó rơm";
        case BEAT_CARVER: return s.step == 0 ? "[F] Nói chuyện với ông Phác" : "[F] Lấy giỏ hái lá ở lò bánh";
        case BEAT_GUAVA: return s.step == 0 ? "[F] Hỏi chuyện Tí bên suối cạn" : "[F] Gãi nhẹ vào gốc cây ổi";
        case BEAT_NAME: return s.step == 0 ? "[F] Đặt tên Tiểu Linh" : "[F] Nhặt chiếc sáo của Tí";
        case BEAT_ROOT:
            if (s.step == 0) return "[F] Hái lá gai";
            if (s.step == 1) return "[F] Xuống lối mòn";
            if (!s.health) return "[F] Nghỉ và thử lại";
            if (s.rootPhase == BAI_DAU_ROOT_WINDUP) return "F · Gạt cú quét";
            if (s.rootPhase == BAI_DAU_ROOT_OPEN) return "X  Xung chưởng   C  Đạp thấp";
            if (s.glancingPunch) return "Lớp rễ quá cứng. Chờ nó ra đòn rồi gạt.";
            return "Giữ khoảng cách và quan sát sinh vật";
        case BEAT_RIVER:
            return s.step == 0 ? "[F] Báo ông Từ về sinh vật rễ cây" :
                   s.step == 1 ? "[F] Lắng nghe bên bến sông" : "[F] Giao lá gai cho Bà Chín";
        case BEAT_MASK:
            return s.step == 0 ? "[F] Về nhà và nghe Hạnh báo tin" :
                   s.step == 1 ? "[F] Nhìn vào gương đồng" : "[F] Soi đèn vào chiếc mặt nạ thứ sáu";
        case BEAT_NIGHT: return s.step == 0 ? "Z  Luyện quyền ngoài sân" : "[F] Nhìn qua khe liếp";
        case BEAT_H2_DAWN: return "[F] Kiểm tra xưởng mộc sáng hôm sau";
        default: return NULL;
    }
}

static void MovePlayer(Vector2 input, bool sprint, bool guard, float dt)
{
    if (Vector2LengthSqr(input) <= 0.0001f) return;
    if (Vector2LengthSqr(input) > 1.0f) input = Vector2Normalize(input);
    float speed = sprint ? 7.0f : 4.6f;
    if (s.beat == BEAT_ROOT && s.step == 2) speed = sprint ? 5.0f : 3.8f;
    if (guard) speed *= 0.55f;
    Vector3 next = s.player;
    next.x += input.x * speed * dt;
    next.z += input.y * speed * dt;
    next = Grounded(next);
    float travel = PlanarDistance(s.player, next);
    s.footDistance += travel;
    if (s.footDistance >= 1.35f) {
        PlayCue(CUE_STEP);
        s.footDistance = 0;
    }
    s.player = next;
}

static void ResetEncounter(void)
{
    s.rootPosition = BaiDau_GetAnchor(BAI_DAU_ENCOUNTER);
    s.health = 3;
    s.rootHits = 0;
    s.rootPhase = BAI_DAU_ROOT_APPROACH;
    s.phaseClock = 0;
    s.glancingPunch = false;
}

static void UpdateFight(BaiDauEpisodeInput input, float dt)
{
    if (!s.health) {
        if (input.interact) {
            s.player = Grounded(Away(BAI_DAU_ENCOUNTER, 2.0f, 0, 2.0f));
            ResetEncounter();
            SetStep(1);
        }
        return;
    }
    if (PlanarDistance(s.player, BaiDau_GetAnchor(BAI_DAU_ENCOUNTER)) > 11.0f) {
        ResetEncounter();
        SetStep(1);
        return;
    }
    float distance = PlanarDistance(s.player, s.rootPosition);
    s.phaseClock += dt;
    if (s.rootPhase == BAI_DAU_ROOT_APPROACH) {
        if (distance > 1.45f) {
            Vector3 step = Vector3Scale(Vector3Subtract(s.player, s.rootPosition),
                                        fminf(dt * 2.55f, distance - 1.45f) / distance);
            s.rootPosition = Grounded(Vector3Add(s.rootPosition, step));
        } else {
            s.rootPhase = BAI_DAU_ROOT_WINDUP;
            s.phaseClock = 0;
        }
        if (input.punch && distance <= 2.2f) {
            s.glancingPunch = true;
            PlayCue(CUE_KNOCK);
        }
    } else if (s.rootPhase == BAI_DAU_ROOT_WINDUP) {
        if (s.phaseClock >= 0.84f) {
            if (distance <= 1.98f && !input.guard) s.health--;
            PlayCue(CUE_KNOCK);
            s.rootPhase = BAI_DAU_ROOT_OPEN;
            s.phaseClock = 0;
        }
    } else if (s.phaseClock >= 1.13f || ((input.palm || input.kick) && distance <= 2.1f)) {
        if (s.phaseClock < 1.13f) {
            s.rootHits++;
            PlayCue(CUE_KNOCK);
            if (s.rootHits == 3) {
                SetStep(3);
                StartScene(SCENE_SPROUT);
                return;
            }
        }
        s.rootPhase = BAI_DAU_ROOT_APPROACH;
        s.phaseClock = 0;
    }
}

static void UpdateObjective(BaiDauEpisodeInput input, float dt)
{
    float distance = PlanarDistance(s.player, CurrentGoal());
    bool interact = input.interact && distance <= 2.30f;
    bool close = distance <= 2.8f;
    switch (s.beat) {
        case BEAT_CAKE:
            if (interact) StartScene(SCENE_CAKE);
            break;
        case BEAT_MESSAGE:
            if (interact) StartScene(SCENE_MESSAGE);
            break;
        case BEAT_MEET:
            if (s.step == 0 && interact) SetStep(1);
            else if (s.step == 1 && close && input.punch) StartScene(SCENE_SPAR);
            break;
        case BEAT_LESSON:
            if (!close) { s.stepClock = 0; break; }
            if (s.step == 0) {
                s.stepClock = input.guard ? s.stepClock + dt : 0;
                if (s.stepClock >= 1.15f) SetStep(1);
            } else if (s.step == 1) {
                s.stepClock += dt;
                if (s.stepClock > 1.38f) s.stepClock = 0;
                if (s.stepClock >= 0.68f && input.guard && !s.heldGuard) {
                    PlayCue(CUE_KNOCK);
                    SetStep(2);
                }
            } else {
                if (input.palm) s.trainingFinishes |= 1;
                if (input.kick) s.trainingFinishes |= 2;
                if (input.palm || input.kick) PlayCue(CUE_KNOCK);
                if (s.trainingFinishes == 3) CompleteBeat();
            }
            break;
        case BEAT_CARVER:
            if (s.step == 0 && interact) StartScene(SCENE_CARVER);
            else if (s.step == 1 && interact) CompleteBeat();
            break;
        case BEAT_GUAVA:
            if (interact) StartScene(s.step == 0 ? SCENE_TI : SCENE_GUAVA);
            break;
        case BEAT_NAME:
            if (s.step == 0 && interact) StartScene(SCENE_NAME);
            else if (s.step == 1 && interact) CompleteBeat();
            break;
        case BEAT_ROOT:
            if (s.step == 0 && interact) {
                Vector3 goal = CurrentGoal();
                for (int i = 0; i < 3; ++i) {
                    Vector3 patch = BaiDau_GetAnchor((BaiDauAnchor)(BAI_DAU_GAI_1 + i));
                    if (!(s.harvestMask & (1u << i)) && PlanarDistance(goal, patch) < 0.05f) {
                        s.harvestMask |= 1u << i;
                        break;
                    }
                }
                if (s.harvestMask == 7u) SetStep(1);
            } else if (s.step == 1 && interact) {
                ResetEncounter();
                SetStep(2);
            } else if (s.step == 2) {
                UpdateFight(input, dt);
            }
            break;
        case BEAT_RIVER:
            if (interact) StartScene(s.step == 0 ? SCENE_OINTMENT : s.step == 1 ? SCENE_RIVER : SCENE_PAY);
            break;
        case BEAT_MASK:
            if (interact) StartScene(s.step == 0 ? SCENE_DINNER : s.step == 1 ? SCENE_MIRROR : SCENE_MASK);
            break;
        case BEAT_NIGHT:
            if (s.step == 0 && close && input.punch) StartScene(SCENE_YARD);
            else if (s.step == 1 && interact) StartScene(SCENE_NIGHT);
            break;
        case BEAT_H2_DAWN:
            if (interact) StartScene(SCENE_H2_DAWN);
            break;
        default:
            break;
    }
}

static int LoadedPart(const char *itemId, ModularSlot slot)
{
    if (!itemId) return -1;
    int index = ModularSystem_FindItem(itemId);
    if (index < 0) {
        const WardrobeCatalogItem *item = Wardrobe_GetCatalogItem(itemId);
        if (!item || item->slot != slot || !FileExists(item->modelPath)) return -1;
        index = ModularSystem_RegisterItem(item->id, item->slot, item->isSkinned,
            item->boneSocket[0] ? item->boneSocket : NULL, item->socketOffsetPos,
            item->socketOffsetRot, item->modelPath);
        if (index < 0) return -1;
        ModularSystem_SetBodyCoverage(index, item->bodyCoverage);
    }
    const ModularItemDef *part = ModularSystem_GetItem(index);
    return part && part->slot == slot && part->loaded && part->model.meshCount > 0 ? index : -1;
}

static void LoadCast(void)
{
    if (!CharacterModel_IsLoaded()) return;

    bool privateBuffers = !CharacterModel_IsGpuSkinningEnabled();
    int readyCount = 0;
    for (int i = 0; i < CAST_COUNT; ++i) {
        const CastDef *def = &s_castDefs[i];
        ModularLoadout loadout;
        for (int slot = 0; slot < MODULAR_SLOT_COUNT; ++slot) loadout.itemIndices[slot] = -1;
        loadout.itemIndices[MODULAR_SLOT_BASE_BODY] = LoadedPart(def->body, MODULAR_SLOT_BASE_BODY);
        loadout.itemIndices[MODULAR_SLOT_TORSO] = LoadedPart(def->shirt, MODULAR_SLOT_TORSO);
        loadout.itemIndices[MODULAR_SLOT_LEGS] = LoadedPart(def->pants, MODULAR_SLOT_LEGS);
        // The chapter should remain readable if optional wardrobe outfits
        // are missing or installed under the full-outfit slot.
        if (loadout.itemIndices[MODULAR_SLOT_TORSO] < 0)
            loadout.itemIndices[MODULAR_SLOT_TORSO] = LoadedPart("ao_so_nhap_nam", MODULAR_SLOT_TORSO);
        if (loadout.itemIndices[MODULAR_SLOT_LEGS] < 0)
            loadout.itemIndices[MODULAR_SLOT_LEGS] = LoadedPart("quan_so_nhap_1", MODULAR_SLOT_LEGS);
        if (loadout.itemIndices[MODULAR_SLOT_BASE_BODY] < 0 ||
            loadout.itemIndices[MODULAR_SLOT_TORSO] < 0 ||
            loadout.itemIndices[MODULAR_SLOT_LEGS] < 0) {
            continue;
        }
        loadout.itemIndices[MODULAR_SLOT_HAIR] = LoadedPart(def->hair, MODULAR_SLOT_HAIR);
        loadout.itemIndices[MODULAR_SLOT_BEARD] = LoadedPart(def->beard, MODULAR_SLOT_BEARD);
        loadout.itemIndices[MODULAR_SLOT_HEADGEAR] = LoadedPart(def->hat, MODULAR_SLOT_HEADGEAR);

        ModularInstance *figure = &s.cast[i].figure;
        ModularInstance_Init(figure, MODULAR_TIER_HERO);
        figure->useUniqueGpuBuffers = privateBuffers;
        if (!ModularInstance_ApplyLoadout(figure, &loadout, 0, false)) continue;
        CharacterModel_ResetState(&figure->animState);
        CharacterModel_UpdateLocomotion(&figure->animState, (float)i * 0.075f, CHAR_ANIM_IDLE);
        s.cast[i].ready = true;
        readyCount++;
    }
    TraceLog(LOG_INFO, "BAI_DAU: %d/%d chapter characters use the shared humanoid rig", readyCount, CAST_COUNT);
}

static void LoadWorld(void)
{
    for (int i = 0; i < ASSET_COUNT; ++i) {
        char path[128];
        snprintf(path, sizeof(path), "assets/models/%s.glb", s_modelPaths[i]);
        if (FileExists(path)) s.models[i] = ResourceManager_LoadModel(path);
    }
}

void BaiDauEpisode_PrewarmAssets(void)
{
    if (!IsWindowReady()) return;
    for (int i = 0; i < ASSET_COUNT; ++i) {
        char path[128];
        snprintf(path, sizeof(path), "assets/models/%s.glb", s_modelPaths[i]);
        if (FileExists(path)) (void)ResourceManager_LoadModel(path);
    }
    if (!CharacterModel_IsLoaded()) return;
    for (int i = 0; i < CAST_COUNT; ++i) {
        const CastDef *def = &s_castDefs[i];
        (void)LoadedPart(def->body, MODULAR_SLOT_BASE_BODY);
        (void)LoadedPart(def->shirt, MODULAR_SLOT_TORSO);
        (void)LoadedPart(def->pants, MODULAR_SLOT_LEGS);
        (void)LoadedPart(def->hair, MODULAR_SLOT_HAIR);
        (void)LoadedPart(def->beard, MODULAR_SLOT_BEARD);
        (void)LoadedPart(def->hat, MODULAR_SLOT_HEADGEAR);
    }
}

bool BaiDauEpisode_Init(const char *savePath)
{
    if (s.active || !StoryNovel_Init(NULL)) return false;
    memset(&s, 0, sizeof(s));
    if (savePath) {
        if (strlen(savePath) >= sizeof(s.savePath)) { StoryNovel_Shutdown(); return false; }
        snprintf(s.savePath, sizeof(s.savePath), "%s", savePath);
        if (FileExists(s.savePath) && !StoryNovel_LoadProgress(s.savePath)) {
            StoryNovel_Shutdown();
            return false;
        }
    }
    for (int i = 0; i < BEAT_COUNT; ++i) {
        const StoryBeat *beat = StoryNovel_FindBeatById(s_beatIds[i]);
        if (!beat || beat->bookNum != 1 || beat->chapterNum != 1 ||
            (beat->episodeNum != 1 && beat->episodeNum != 2) ||
            strcmp(beat->mapId, "bai_dau") != 0) {
            TraceLog(LOG_ERROR, "BAI_DAU: missing or invalid quest binding %s", s_beatIds[i]);
            StoryNovel_Shutdown();
            return false;
        }
        s.beats[i] = beat;
    }
    while (s.beat < BEAT_COUNT && Finished((EpisodeBeat)s.beat)) s.beat++;
    s.player = BaiDau_GetAnchor(s.beat < BEAT_COUNT ? s_restartAnchor[s.beat] : BAI_DAU_HOME_YARD);
    s.player.z += 1.5f;
    s.player = Grounded(s.player);
    s.companion = s.player;
    s.health = 3;
    s.active = true;
    ApplyLighting();
    if (IsWindowReady()) {
        LoadWorld();
        LoadCast();
        LoadAudio();
    }
    return true;
}

void BaiDauEpisode_Unload(void)
{
    if (!s.active) return;
    if (s.saveFailed) SaveCheckpoint();
    for (int i = 0; i < CAST_COUNT; ++i) {
        if (s.cast[i].ready) ModularInstance_ReleaseRenderCache(&s.cast[i].figure);
    }
    if (s.audioReady) {
        for (int i = 0; i < CUE_COUNT; ++i) {
            if (s.cue[i].frameCount > 0) UnloadSound(s.cue[i]);
        }
    }
    StoryNovel_Shutdown();
    memset(&s, 0, sizeof(s));
}

BaiDauEpisodeView BaiDauEpisode_GetView(void)
{
    return (BaiDauEpisodeView){
        .player = s.player,
        .goal = s.active ? CurrentGoal() : s.player,
        .beatNumber = s.active ? s.beat + 1 : 0,
        .step = s.step,
        .health = s.health,
        .pay = Finished(BEAT_RIVER) ? 20 : 0,
        .rootHits = s.rootHits,
        .harvestMask = s.harvestMask,
        .rootPhase = s.rootPhase,
        .stepClock = s.stepClock,
        .hasTechnique = HasTechnique(),
        .hasCompanion = HasCompanion(),
        .inScene = s.scene != NULL,
        .complete = s.active && s.beat == BEAT_COUNT,
    };
}

static bool IsGuideActive(void)
{
    return s.step == 1 && (s.beat == BEAT_GUAVA || s.beat == BEAT_MASK);
}

static Vector3 GuidePosition(float distance, Vector3 *next)
{
    Vector3 route[7];
    int count;
    if (s.beat == BEAT_GUAVA) {
        route[0] = BaiDau_GetAnchor(BAI_DAU_STREAM);
        route[1] = BaiDau_GetAnchor(BAI_DAU_ENCOUNTER);
        route[2] = Away(BAI_DAU_GUAVA, 1.15f, 0, 1.45f);
        count = 3;
    } else {
        route[0] = BaiDau_GetAnchor(BAI_DAU_HOME_DOOR);
        route[1] = BaiDau_GetAnchor(BAI_DAU_HOME_YARD);
        route[2] = Away(BAI_DAU_HOME_YARD, -8.0f, 0, 2.20f);
        route[3] = Away(BAI_DAU_DINH, -8.0f, 0, 36.0f);
        route[4] = Away(BAI_DAU_DINH, -5.0f, 0, 5.0f);
        route[5] = Away(BAI_DAU_WORKSHOP_PORCH, 2.0f, 0, 7.0f);
        route[6] = Away(BAI_DAU_WORKSHOP_PORCH, 0, 0, 1.03f);
        count = 7;
    }
    for (int i = 1; i < count; ++i) {
        float segment = PlanarDistance(route[i - 1], route[i]);
        if (segment <= 0.001f) continue;
        if (distance <= segment) {
            if (next) *next = route[i];
            Vector3 position = Vector3Lerp(route[i - 1], route[i], distance / segment);
            position.y = MapManager_GetGroundHeightAt(position.x, position.z);
            return position;
        }
        distance -= segment;
    }
    if (next) *next = s.player;
    Vector3 position = route[count - 1];
    position.y = MapManager_GetGroundHeightAt(position.x, position.z);
    return position;
}

static float SmoothBetween(float from, float to, float value)
{
    float t = Clamp((value - from) / (to - from), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static Vector3 ProcessionPosition(int member, float time)
{
    Vector3 row = Away(BAI_DAU_PROCESSION, (float)(member - 2) * 0.99f, 0.0f,
                       member == 5 ? -1.25f : 0.0f);
    float delay = member == 5 ? 0.0f : 0.84f + (float)member * 0.34f;
    Vector3 stop = Away(BAI_DAU_OFFERING_STONE, 0.52f, 0.0f, 0.23f);
    float walk = Clamp((time - 5.2f - delay) / 6.6f, 0.0f, 1.0f);
    if (time >= 13.15f + delay) {
        Vector3 river = Away(BAI_DAU_OFFERING_STONE, -14.0f, 0.0f, -2.0f);
        float exit = Clamp((time - 13.15f - delay) / 4.2f, 0.0f, 1.0f);
        Vector3 position = Vector3Lerp(stop, river, exit);
        float surface;
        position.y = MapManager_GetWaterInfoAt(position.x, position.z, &surface, NULL) ?
                     Lerp(stop.y, surface - 0.8f, exit) : MapManager_GetGroundHeightAt(position.x, position.z);
        return position;
    }
    Vector3 position = Vector3Lerp(row, stop, walk);
    position.y = MapManager_GetGroundHeightAt(position.x, position.z);
    return position;
}

static Vector3 BoatPosition(float time)
{
    float travel = Clamp((time - 5.8f) / 5.4f, 0.0f, 1.0f);
    Vector3 at = Away(BAI_DAU_RIVER, -9.0f - 1.85f * travel, -0.32f, 1.10f - 4.60f * travel);
    for (int i = 0; i < 9; ++i) {
        float surface;
        if (MapManager_GetWaterInfoAt(at.x, at.z, &surface, NULL)) {
            at.y = surface + 0.13f;
            break;
        }
        if (i < 8) at.x -= 1.25f;
    }
    return at;
}

static void SetNightCamera(Camera3D *camera)
{
    float t = s.sceneClock;
    Vector3 eye = Away(BAI_DAU_HOME_WINDOW, 0.0f, 1.48f, 0.32f);
    Vector3 row = Away(BAI_DAU_PROCESSION, 0.0f, 1.05f, 0.0f);
    if (t < 5.65f) {
        float focus = SmoothBetween(1.45f, 3.38f, t);
        camera->position = Vector3Lerp(eye, Away(BAI_DAU_PROCESSION, 1.70f, 1.73f, 8.28f), focus);
        camera->target = row;
        camera->fovy = Lerp(49.0f, 37.0f, focus);
    } else if (t < 10.7f) {
        Vector3 sixth = ProcessionPosition(5, t);
        camera->position = Vector3Add(sixth, (Vector3){ -3.25f, 2.4f, 6.1f });
        camera->target = Vector3Add(sixth, (Vector3){ 2.0f, 1.0f, -0.80f });
        camera->fovy = 47.0f;
    } else if (t < 14.15f) {
        camera->position = Away(BAI_DAU_OFFERING_STONE, -2.85f, 1.90f, 2.70f);
        camera->target = Away(BAI_DAU_OFFERING_STONE, 0.24f, 0.81f, 0.08f);
        camera->fovy = 35.0f;
    } else if (t < 18.2f) {
        camera->position = Away(BAI_DAU_OFFERING_STONE, 2.90f, 2.2f, 4.8f);
        camera->target = Away(BAI_DAU_OFFERING_STONE, -6.80f, 0.9f, -0.25f);
        camera->fovy = 47.0f;
    } else if (t < 26.3f) {
        camera->position = eye;
        camera->target = Away(BAI_DAU_INCENSE, -0.30f, 0.86f, -0.40f);
        camera->fovy = 47.0f;
    } else {
        camera->position = Away(BAI_DAU_HOME_WINDOW, 1.93f, 1.65f, 2.65f);
        camera->target = Away(BAI_DAU_HOME_WINDOW, 0.23f, 1.27f, -0.25f);
        camera->fovy = 40.0f;
    }
}

static void UpdateEpisodeCamera(Camera3D *camera)
{
    if (!camera) return;
    camera->up = (Vector3){ 0, 1, 0 };
    camera->projection = CAMERA_PERSPECTIVE;
    camera->fovy = 42.0f;
    camera->target = Vector3Add(s.player, (Vector3){ 0, 0.92f, 0 });
    camera->position = Vector3Add(s.player, (Vector3){ 7, 7.8f, 9.5f });
    if (!s.scene) {
        if (PlanarDistance(s.player, BaiDau_GetAnchor(BAI_DAU_WORKSHOP_MASK)) <= 5.0f ||
            PlanarDistance(s.player, BaiDau_GetAnchor(BAI_DAU_WORKSHOP_MIRROR)) <= 4.0f ||
            PlanarDistance(s.player, BaiDau_GetAnchor(BAI_DAU_HOME_WINDOW)) <= 4.0f) {
            camera->position = Vector3Add(s.player, (Vector3){ 1.9f, 4.8f, 2.9f });
        }
        return;
    }

    BaiDauAnchor anchor = s.scene->anchor;
    camera->target = Away(anchor, 0, 1.1f, 0);
    camera->position = Away(anchor, 3.9f, 2.9f, 5.3f);
    switch (s.scene->kind) {
        case SCENE_RIVER:
            camera->position = Away(BAI_DAU_RIVER, 5.3f, 2.8f, 3.5f);
            camera->target = Away(BAI_DAU_RIVER, -2.4f, 0.9f, -0.4f);
            if (s.sceneClock >= 5.8f && s.sceneClock < 11.2f) {
                Vector3 boat = BoatPosition(s.sceneClock);
                boat.y += 0.94f;
                camera->target = boat;
            }
            break;
        case SCENE_MIRROR:
            camera->position = Away(anchor, 1.5f, 1.66f, 1.73f);
            camera->target = Away(anchor, 0, 0.90f, 0);
            break;
        case SCENE_MASK:
            camera->position = Away(anchor, -0.70f, 1.5f, 1.68f);
            camera->target = Away(anchor, 0, 0.85f, 0);
            if (s.sceneClock >= 9.0f) camera->target = Away(BAI_DAU_WORKSHOP_MIRROR, 0, 1.25f, 0);
            break;
        case SCENE_NIGHT:
            SetNightCamera(camera);
            break;
        default:
            break;
    }
}

static void UpdateCastAnimation(float dt, bool guideMoved)
{
    for (int i = 0; i < CAST_COUNT; ++i) {
        if (!s.cast[i].ready) continue;
        CharacterAnimSlot slot = CHAR_ANIM_IDLE;
        if (guideMoved && (i == CAST_TI || i == CAST_HANH || i == CAST_DUC)) {
            slot = CHAR_ANIM_WALK;
        } else if (i == CAST_ONG_TU && s.scene && s.scene->kind == SCENE_NIGHT &&
                   s.sceneClock >= 18.2f && s.sceneClock < 20.01f) {
            slot = CHAR_ANIM_WALK;
        }
        CharacterModel_UpdateLocomotion(&s.cast[i].figure.animState, dt, slot);
    }
}

static void AdvanceEpisode(Camera3D *camera, Vector3 *openWorldPlayer, float dt, BaiDauEpisodeInput input)
{
    if (!s.active) return;
    bool wasInScene = s.scene != NULL;
    if (openWorldPlayer && camera && !wasInScene) {
        s.openWorldCamera = *camera;
        s.hasOpenWorldCamera = true;
    }
    if (openWorldPlayer) s.player = *openWorldPlayer;
    input.interact = input.interact || s.interactRequested;
    input.skip = input.skip || s.sceneSkipRequested;
    s.interactRequested = false;
    s.sceneSkipRequested = false;
    dt = Clamp(dt, 0.0f, 0.12f);
    s.lifeClock += dt;
    const float previousGuideDistance = s.guideDistance;
    if (s.scene) {
        UpdateScene(dt, input.skip);
    } else {
        if (!openWorldPlayer && s.health > 0) MovePlayer(input.move, input.sprint, input.guard, dt);
        if (s.beat < BEAT_COUNT) {
            UpdateObjective(input, dt);
            if (IsGuideActive() && PlanarDistance(s.player, GuidePosition(s.guideDistance, NULL)) < 15.5f) {
                s.guideDistance += dt * 4.4f;
            }
            s.heldGuard = input.guard;
        }
    }
    if (HasCompanion()) {
        Vector3 shoulder = Vector3Add(s.player, (Vector3){ -0.44f, 1.25f, 0.35f });
        s.companion = Vector3Lerp(s.companion, shoulder, Clamp(dt * 6.0f, 0.0f, 1.0f));
    }
    if (s.audioReady && s.cue[CUE_RIVER].frameCount > 0) {
        float distance = PlanarDistance(s.player, BaiDau_GetAnchor(BAI_DAU_RIVER));
        float volume = s.beat < BEAT_NIGHT ? Clamp(1.0f - distance / 24.0f, 0, 1) : 0;
        Sound river = s.cue[CUE_RIVER];
        if (volume > 0) {
            SetSoundVolume(river, volume * 0.36f);
            if (!IsSoundPlaying(river)) PlaySound(river);
        } else if (IsSoundPlaying(river)) {
            StopSound(river);
        }
    }
    Vector3 focus = s.scene && s.scene->kind == SCENE_NIGHT ?
                    BaiDau_GetAnchor(BAI_DAU_HOME_WINDOW) : s.player;
    BaiDau_SetInteriorFocus(focus);
    if (openWorldPlayer) {
        *openWorldPlayer = s.player;
        if (s.scene) UpdateEpisodeCamera(camera);
        else if (wasInScene && camera && s.hasOpenWorldCamera) *camera = s.openWorldCamera;
    } else {
        UpdateEpisodeCamera(camera);
    }
    s.hasCamera = camera != NULL;
    if (camera) s.cameraPosition = camera->position;
    s.characterFrameDt = dt;
    UpdateCastAnimation(dt, s.guideDistance > previousGuideDistance);
}

void BaiDauEpisode_Advance(Camera3D *camera, float dt, BaiDauEpisodeInput input)
{
    AdvanceEpisode(camera, NULL, dt, input);
}

void BaiDauEpisode_AdvanceOpenWorld(Camera3D *camera, Vector3 *playerPosition,
                                    BaiDauEpisodeInput actions, float dt)
{
    if (playerPosition) AdvanceEpisode(camera, playerPosition, dt, actions);
}

static bool DrawAsset(AssetId asset, Vector3 at, float heading, Color tint)
{
    if (s.models[asset].meshCount == 0) return false;
    DrawModelEx(s.models[asset], at, (Vector3){ 0, 1, 0 }, heading,
                (Vector3){ 1, 1, 1 }, tint);
    return true;
}

static Vector3 Raise(Vector3 at, float y)
{
    at.y += y;
    return at;
}

static Color SceneTint(Color original)
{
    if (s.beat >= BEAT_NIGHT) return ColorLerp(original, (Color){ 39, 50, 74, 255 }, 0.34f);
    if (s.beat == BEAT_MASK) return ColorLerp(original, (Color){ 108, 74, 51, 255 }, 0.25f);
    return original;
}

static void Peg(Vector3 from, Vector3 to, float topRadius, float bottomRadius, Color tint)
{
    DrawCylinderEx(from, to, bottomRadius, topRadius, 6, tint);
}

static void DrawPerson(Vector3 at, Vector2 facing, float height, Color fabric,
                       float gait, float attack, bool covered)
{
    Vector3 f = { facing.x, 0, facing.y };
    Vector3 r = { facing.y, 0, -facing.x };
    float width = height * 0.151f;
    Color body = SceneTint(fabric);
    Color skin = SceneTint(s_skin);
    skin.a = fabric.a;
    Color pants = SceneTint(ColorBrightness(fabric, -0.27f));
    Vector3 shoulder = Raise(at, height * 0.79f);
    Vector3 waist = Raise(at, height * 0.52f);
    DrawCylinder(waist, width * 1.20f, width * 0.88f, height * 0.30f, 10, body);
    DrawSphereEx(Raise(at, height * 0.918f), height * 0.089f, 6, 9, skin);
    if (!covered) {
        DrawSphereEx(Vector3Subtract(Raise(at, height * 0.946f), Vector3Scale(f, height * 0.024f)),
                     height * 0.081f, 5, 8, s_earth);
    }
    for (int i = -1; i <= 1; i += 2) {
        Vector3 hip = Vector3Add(waist, Vector3Scale(r, width * 0.47f * i));
        Vector3 heel = Vector3Add(Raise(at, height * 0.050f), Vector3Scale(r, width * 0.56f * i));
        heel = Vector3Add(heel, Vector3Scale(f, gait * i));
        if (i == 1 && attack < 0.0f) {
            heel = Vector3Add(heel, Vector3Scale(f, -0.68f * attack));
            heel.y -= 0.24f * attack;
        }
        Peg(hip, heel, width * 0.37f, width * 0.43f, pants);
        Vector3 sleeve = Vector3Add(shoulder, Vector3Scale(r, width * 0.95f * i));
        Vector3 hand = Vector3Add(Raise(at, height * 0.53f), Vector3Scale(r, width * 1.09f * i));
        float armStrike = i == 1 ? fmaxf(0.0f, attack) : 0.0f;
        hand = Vector3Add(hand, Vector3Scale(f, -gait * i + 0.70f * armStrike));
        hand.y += 0.35f * armStrike;
        Peg(sleeve, hand, width * (covered ? 0.65f : 0.25f), width * 0.40f, body);
        if (!covered) DrawSphereEx(hand, width * 0.24f, 4, 6, skin);
    }
}

static float Heading(Vector2 face)
{
    return atan2f(face.x, face.y) * RAD2DEG;
}

static Vector2 FacingToward(Vector3 at, Vector3 target)
{
    Vector2 delta = { target.x - at.x, target.z - at.z };
    return Vector2LengthSqr(delta) > 0.0001f ? Vector2Normalize(delta) : (Vector2){ 0, 1 };
}

static void DrawCast(CastId id, Vector3 at, Vector2 facing, float gait, float attack, float tilt)
{
    if (s.hasCamera && PlanarDistance(at, s.cameraPosition) > 48.0f) return;

    const CastDef *def = &s_castDefs[id];
    CastMember *member = &s.cast[id];
    if (!member->ready) {
        DrawPerson(at, facing, def->height, def->fallbackFabric, gait, attack, false);
        return;
    }

    ModularInstance *figure = &member->figure;
    float yaw = atan2f(facing.x, facing.y);
    float scale = def->height / 1.78f;
    figure->position = at;
    figure->yaw = yaw;
    figure->scale = scale;
    ModularInstance_UpdateCloth(figure, s.characterFrameDt);
    if (tilt != 0.0f) CharacterModel_SetBodyTilt(tilt, 0.0f, 0.85f);
    ModularInstance_DrawWithState(figure, &figure->animState, at, yaw, scale, SceneTint(def->tint));
    if (tilt != 0.0f) CharacterModel_SetBodyTilt(0.0f, 0.0f, 0.0f);
}

static void NPC(CastId id, BaiDauAnchor anchor, float x, float z)
{
    Vector3 at = Away(anchor, x, 0, z);
    at.y = MapManager_GetGroundHeightAt(at.x, at.z);
    DrawCast(id, at, FacingToward(at, s.player), 0, 0, 0);
}

static void DrawCake(Vector3 at, bool open)
{
    if (DrawAsset(open ? ASSET_CAKE_OPEN : ASSET_CAKE, at, 0, SceneTint(WHITE))) return;
    DrawCube(Raise(at, 0.023f), 0.096f, 0.046f, 0.073f,
             SceneTint(open ? (Color){ 48, 37, 32, 255 } : (Color){ 121, 133, 77, 255 }));
    if (!open) DrawCube(Raise(at, 0.048f), 0.104f, 0.005f, 0.014f, SceneTint(s_bamboo));
}

static void DrawSpirit(Vector3 at, Color core)
{
    at.y += 0.075f * sinf(s.lifeClock * 3.8f);
    if (DrawAsset(ASSET_SPIRIT, at, 0, ColorLerp(WHITE, core, 0.34f))) return;
    // Subtle dark-jade silhouette rim so Tiểu Linh stays readable against bright sky/foliage
    Color rim = { (unsigned char)(core.r / 4), (unsigned char)(core.g / 3), (unsigned char)(core.b / 3), 86 };
    DrawSphereEx(at, 0.152f, 8, 12, rim);
    DrawSphereEx(at, 0.14f, 8, 12, ColorAlpha(core, 0.72f));
    DrawSphereEx(Raise(at, 0.012f), 0.078f, 6, 9, ColorAlpha(ColorLerp(core, WHITE, 0.52f), 0.68f));
    // Internal drifting firefly motes
    Color moteCol = ColorAlpha(ColorLerp(core, (Color){ 255, 240, 175, 255 }, 0.65f), 0.90f);
    for (int m = 0; m < 5; ++m) {
        float ang = s.lifeClock * (1.3f + 0.25f * (float)m) + (float)m * 1.256f;
        float rad = 0.048f + 0.022f * sinf(s.lifeClock * 2.1f + (float)m);
        Vector3 mp = {
            at.x + cosf(ang) * rad,
            at.y + 0.036f * sinf(ang * 1.3f + (float)m),
            at.z + sinf(ang) * rad
        };
        DrawSphereEx(mp, 0.011f, 4, 6, moteCol);
    }
    DrawSphereEx(Vector3Add(at, (Vector3){ -0.045f, 0.035f, 0.119f }), 0.020f, 4, 7, s_earth);
    DrawSphereEx(Vector3Add(at, (Vector3){ 0.045f, 0.035f, 0.119f }), 0.020f, 4, 7, s_earth);
    float sway = 0.028f * sinf(s.lifeClock * 3.1f);
    Vector3 tip = Vector3Add(at, (Vector3){ 0.10f + sway, 0.28f, sway * 0.5f });
    Peg(Raise(at, 0.09f), tip, 0.014f, 0.019f, s_leaf);
    DrawSphereEx(tip, 0.037f, 4, 7, s_mint);
}

static void DrawSprout(void)
{
    Vector3 at = BaiDau_GetAnchor(BAI_DAU_ENCOUNTER);
    DrawSphereEx(Vector3Add(at, (Vector3){ 0.13f, 0.043f, 0.064f }), 0.046f, 5, 7, LIGHTGRAY);
    if (DrawAsset(ASSET_SPROUT, at, 0, WHITE)) return;
    Vector3 tip = Raise(at, 0.19f);
    Peg(at, tip, 0.008f, 0.015f, s_leaf);
    Peg(tip, Vector3Add(tip, (Vector3){ -0.11f, 0.045f, 0 }), 0.018f, 0.012f, GREEN);
    Peg(tip, Vector3Add(tip, (Vector3){ 0.09f, 0.068f, 0.025f }), 0.020f, 0.010f, s_mint);
}

static void DrawRoot(void)
{
    Vector3 at = s.rootPosition;
    Vector2 facing = FacingToward(at, s.player);
    if (s.rootPhase == BAI_DAU_ROOT_WINDUP) {
        DrawCylinder(Raise(at, 0.02f), 0.81f, 0.81f, 0.012f, 24, ColorAlpha(ORANGE, 0.58f));
    }
    if (DrawAsset(ASSET_ROOT, at, Heading(facing), WHITE)) return;
    Color bark = s.rootPhase == BAI_DAU_ROOT_OPEN ? (Color){ 119, 87, 59, 255 } : s_earth;
    Vector3 trunk = Raise(at, 0.47f);
    DrawSphereEx(trunk, 0.31f, 6, 9, bark);
    Vector3 head = Raise(at, 0.79f);
    DrawSphereEx(head, 0.20f, 6, 9, bark);
    Vector3 forward = { facing.x * 0.177f, 0, facing.y * 0.177f };
    Vector3 side = { facing.y, 0, -facing.x };
    for (int i = -1; i <= 1; i += 2) {
        Peg(trunk, Vector3Add(Raise(at, 0.09f), Vector3Scale(side, i * 0.17f)),
            0.085f, 0.11f, bark);
        Vector3 tip = Vector3Add(Raise(at, s.rootPhase == BAI_DAU_ROOT_WINDUP ? 0.89f : 0.28f),
                                 Vector3Scale(side, i * 0.48f));
        Peg(trunk, tip, 0.078f, 0.13f, bark);
        Vector3 eye = Vector3Add(Vector3Add(Raise(head, 0.045f), forward), Vector3Scale(side, i * 0.071f));
        DrawSphereEx(eye, 0.030f, 4, 6, s_mint);
    }
}

static void DrawMask(AssetId asset, Vector3 at, Vector2 face)
{
    if (DrawAsset(asset, at, Heading(face), SceneTint(WHITE))) return;
    const Color expressionColors[] = {
        { 180, 102, 72, 255 }, { 143, 60, 51, 255 }, { 174, 150, 127, 255 },
        { 97, 112, 116, 255 }, { 178, 128, 77, 255 },
    };
    Color wood = asset < ASSET_MASK_HEWN ? expressionColors[asset - ASSET_MASK_1] : s_maskWood;
    Vector3 side = { face.y, 0, -face.x };
    Vector3 forward = { face.x, 0, face.y };
    DrawSphereEx(at, 0.148f, 6, 10, SceneTint(wood));
    Vector3 front = Vector3Add(at, Vector3Scale(forward, 0.128f));
    if (asset != ASSET_MASK_HEWN) {
        for (int i = -1; i <= 1; i += 2) {
            float eyeHeight = asset == ASSET_MASK_2 ? 0.025f + 0.02f * i : 0.050f;
            Vector3 eye = Vector3Add(Raise(front, eyeHeight), Vector3Scale(side, 0.061f * i));
            DrawSphereEx(eye, 0.033f, 5, 8, (Color){ 28, 24, 29, 255 });
        }
    }
    if (asset >= ASSET_MASK_HEWN) return;
    Color carved = (Color){ 33, 24, 25, 255 };
    if (asset == ASSET_MASK_4 || asset == ASSET_MASK_5) {
        float opening = asset == ASSET_MASK_5 ? 0.037f : 0.025f;
        DrawSphereEx(Raise(front, -0.052f), opening, 5, 8, carved);
    } else {
        float centerDepth = asset == ASSET_MASK_1 ? -0.082f :
                            asset == ASSET_MASK_3 ? -0.046f : -0.065f;
        float cornerDepth = asset == ASSET_MASK_1 ? -0.048f :
                            asset == ASSET_MASK_3 ? -0.075f : -0.067f;
        Vector3 middle = Raise(front, centerDepth);
        for (int i = -1; i <= 1; i += 2) {
            Vector3 corner = Vector3Add(Raise(front, cornerDepth), Vector3Scale(side, i * 0.061f));
            Peg(corner, middle, 0.012f, 0.009f, carved);
        }
    }
    for (int i = -1; i <= 1; i += 2) {
        float inward = asset == ASSET_MASK_2 ? 0.067f : 0.092f;
        float outward = asset == ASSET_MASK_2 ? 0.095f : 0.082f;
        Vector3 innerBrow = Vector3Add(Raise(front, inward), Vector3Scale(side, i * 0.034f));
        Vector3 outerBrow = Vector3Add(Raise(front, outward), Vector3Scale(side, i * 0.099f));
        Peg(outerBrow, innerBrow, 0.010f, 0.008f, SceneTint(ColorBrightness(wood, -0.25f)));
    }
}

static Vector3 LeveledBetween(Vector3 a, Vector3 b, float k)
{
    Vector3 at = Vector3Lerp(a, b, Clamp(k, 0.0f, 1.0f));
    at.y = MapManager_GetGroundHeightAt(at.x, at.z);
    return at;
}

static void DrawProcession(void)
{
    float t = s.sceneClock;
    Vector3 window = BaiDau_GetAnchor(BAI_DAU_HOME_WINDOW);
    Vector3 river = Away(BAI_DAU_OFFERING_STONE, -14.0f, 0.0f, -2.0f);
    for (int i = 0; i <= 5; ++i) {
        bool sixth = i == 5;
        if (sixth && t < 5.02f) continue;
        float delay = sixth ? 0.0f : 0.84f + (float)i * 0.34f;
        if (t >= 17.35f + delay) continue;
        Vector3 actor = ProcessionPosition(i, t);
        bool inMotion = (t > 5.2f + delay && t < 11.8f + delay) || t > 13.15f + delay;
        Vector2 posture = inMotion || sixth ? FacingToward(actor, river) : (Vector2){ 0.0f, -1.0f };
        Vector2 maskFacing = !sixth && t > 3.46f && t < 5.2f + delay ? FacingToward(actor, window) : posture;
        float gait = inMotion ? 0.13f * sinf(t * 11.3f - (float)i * 0.43f) : 0.0f;
        float bend = 0.0f;
        if (sixth && t >= 11.8f && t <= 13.15f) {
            bend = sinf(3.14159f * (t - 11.8f) / (13.15f - 11.8f));
        }
        actor.y -= 0.35f * bend;
        if (!DrawAsset(ASSET_ROBE, actor, Heading(posture), SceneTint((Color){ 100, 104, 119, 255 }))) {
            DrawPerson(actor, posture, 1.66f, (Color){ 63, 63, 76, 255 }, gait, bend * 0.38f, true);
        }
        Vector3 mask = Vector3Add(Raise(actor, 1.54f),
                                  (Vector3){ maskFacing.x * 0.15f, -0.10f * bend, maskFacing.y * 0.15f });
        DrawMask(sixth ? ASSET_MASK_SIXTH : (AssetId)(ASSET_MASK_1 + i), mask, maskFacing);
        if (sixth && t >= 12.35f) {
            Vector3 hand = Vector3Add(Raise(actor, 0.96f), (Vector3){
                posture.x * 0.34f + posture.y * 0.26f, 0.0f,
                posture.y * 0.34f - posture.x * 0.26f,
            });
            Vector3 parcel = Vector3Lerp(Away(BAI_DAU_OFFERING_STONE, 0.0f, 0.62f, 0.0f),
                                      hand, SmoothBetween(12.35f, 13.0f, t));
            DrawCake(parcel, false);
        }
    }
}

static void DrawBoatMemory(void)
{
    if (!s.scene || s.scene->kind != SCENE_RIVER || s.sceneClock < 5.8f || s.sceneClock >= 11.2f) return;
    float t = (s.sceneClock - 5.8f) / 5.4f;
    Vector3 at = BoatPosition(s.sceneClock);
    float alpha = 0.48f * Clamp(fminf(t, 1 - t) * 12.0f, 0, 1);
    Color mist = ColorAlpha((Color){ 218, 212, 186, 255 }, alpha);
    if (!DrawAsset(ASSET_BOAT, at, -23, mist)) {
        const Vector2 outline[] = {
            { 0.0f, -2.20f }, { 0.63f, -1.24f }, { 0.68f, 1.20f },
            { 0.0f, 2.18f }, { -0.68f, 1.20f }, { -0.63f, -1.24f },
        };
        Color planks = ColorAlpha((Color){ 180, 162, 136, 255 }, alpha);
        for (int i = 0; i < 6; ++i) {
            Vector2 a = outline[i];
            Vector2 b = outline[(i + 1) % 6];
            Vector3 edgeA = Vector3Add(at, (Vector3){ a.x, 0.35f, a.y });
            Vector3 edgeB = Vector3Add(at, (Vector3){ b.x, 0.35f, b.y });
            Vector3 baseA = Vector3Add(at, (Vector3){ a.x * 0.67f, 0.05f, a.y * 0.84f });
            Vector3 baseB = Vector3Add(at, (Vector3){ b.x * 0.67f, 0.05f, b.y * 0.84f });
            DrawTriangle3D(baseA, edgeA, edgeB, planks);
            DrawTriangle3D(baseA, edgeB, baseB, planks);
            DrawTriangle3D(Raise(at, 0.22f), edgeB, edgeA, mist);
        }
    }
    DrawPerson(Raise(at, 0.22f), (Vector2){ 0.8f, 0.6f }, 1.68f,
               ColorAlpha((Color){ 142, 117, 94, 255 }, alpha), 0, 0, true);
    DrawCylinder(Raise(at, 1.96f), 0.03f, 0.25f, 0.12f, 12, mist);
    Peg(Vector3Add(at, (Vector3){ 0.58f, 1.65f, 0.20f }),
        Vector3Add(at, (Vector3){ 1.25f, -0.36f, 0.40f }), 0.019f, 0.028f, mist);
    // Warm golden memory motes drifting upward & dispersing as the vision fades
    Color goldMote = ColorAlpha((Color){ 246, 212, 128, 255 }, alpha * 1.45f);
    for (int i = 0; i < 8; ++i) {
        float ph = (float)i * 0.785f + s.sceneClock * 1.1f;
        float spread = 0.65f + t * 0.85f;
        Vector3 mp = {
            at.x + cosf(ph) * spread,
            at.y + 0.35f + fmodf(s.sceneClock * 0.42f + (float)i * 0.31f, 2.1f),
            at.z + sinf(ph) * (spread * 1.35f)
        };
        DrawSphereEx(mp, 0.028f * (1.1f - 0.5f * t), 4, 6, goldMote);
    }
}

static void DrawVillagers(void)
{
    NPC(CAST_BA_CHIN, BAI_DAU_CAKE, -1.3f, 0.75f);
    if (s.beat == BEAT_LESSON || (s.scene && s.scene->kind == SCENE_SPAR)) {
        NPC(CAST_ONG_TU, BAI_DAU_TRAINING, -1.35f, -0.35f);
    } else {
        NPC(CAST_ONG_TU, BAI_DAU_DINH, -0.85f, 1.05f);
    }
    if (s.beat <= BEAT_MESSAGE) {
        NPC(CAST_BA_LUU, BAI_DAU_CAKE, 0.95f, 0.18f);
        if (s.beat == BEAT_MESSAGE) NPC(CAST_DUC, BAI_DAU_CAKE, 1.95f, 1.35f);
    }
    if (s.beat <= BEAT_CARVER) {
        NPC(CAST_ONG_PHAC, BAI_DAU_WORKSHOP_PORCH, -0.9f, -0.26f);
    }
    if (s.beat == BEAT_GUAVA && s.step == 0) {
        NPC(CAST_TI, BAI_DAU_STREAM, 0.85f, 0.45f);
    }
    if (IsGuideActive() && !s.scene) {
        Vector3 toward;
        Vector3 at = GuidePosition(s.guideDistance, &toward);
        Vector2 facing = FacingToward(at, toward);
        float stride = PlanarDistance(s.player, at) < 15.5f ? 0.15f * sinf(s.guideDistance * 7.0f) : 0;
        if (s.beat == BEAT_GUAVA) {
            DrawCast(CAST_TI, at, facing, stride, 0, 0);
        } else {
            DrawCast(CAST_HANH, at, facing, stride, 0, 0);
            Vector3 ahead;
            Vector3 duc = GuidePosition(fmaxf(0.0f, s.guideDistance - 1.3f), &ahead);
            DrawCast(CAST_DUC, duc, FacingToward(duc, ahead), -stride, 0, 0);
        }
    }
    if ((s.scene && s.scene->kind == SCENE_GUAVA) || s.beat == BEAT_NAME || s.beat == BEAT_ROOT) {
        if (s.beat == BEAT_ROOT && s.step >= 1) {
            NPC(CAST_TI, BAI_DAU_ENCOUNTER, 3.3f, -1.55f);
        } else {
            NPC(CAST_TI, BAI_DAU_GUAVA, 0.57f, 1.25f);
        }
    }
    if (s.beat == BEAT_RIVER) {
        NPC(CAST_BA_LUU, BAI_DAU_OFFERING_STONE, 1.20f, 0.1f);
    }
    if (s.beat == BEAT_MASK && s.step == 0) {
        NPC(CAST_DUC, BAI_DAU_HOME_DOOR, -1.0f, 0.72f);
        NPC(CAST_HANH, BAI_DAU_HOME_DOOR, 1.1f, 0.90f);
        NPC(CAST_COI, BAI_DAU_HOME_DOOR, -0.4f, -1.5f);
        NPC(CAST_TU, BAI_DAU_HOME_DOOR, 1.7f, -1.25f);
    }
    if (s.beat == BEAT_MASK && s.step >= 1) {
        NPC(CAST_ONG_PHAC, BAI_DAU_WORKSHOP_MIRROR, -0.80f, -0.45f);
        if (s.step == 2 || s.scene) {
            NPC(CAST_HANH, BAI_DAU_WORKSHOP_MIRROR, -1.72f, 0.85f);
            NPC(CAST_DUC, BAI_DAU_WORKSHOP_MIRROR, -1.12f, 1.60f);
        }
    }
    if (s.beat >= BEAT_H2_DAWN) {
        // Hồi 2 Dawn: Ông Phác has vanished completely; Chị Hạnh, Đực & Còi stand outside the workshop
        NPC(CAST_HANH, BAI_DAU_WORKSHOP_PORCH, -0.85f, 0.65f);
        NPC(CAST_DUC, BAI_DAU_WORKSHOP_PORCH, 1.15f, 0.95f);
        NPC(CAST_COI, BAI_DAU_WORKSHOP_PORCH, 1.75f, 0.25f);
    }
}

static void DrawStoryProps(void)
{
    if (s.beat <= BEAT_MESSAGE) {
        DrawCake(Away(BAI_DAU_CAKE, -1.1f, 0.68f, 0.55f), false);
        DrawCake(Away(BAI_DAU_CAKE, -0.74f, 0.68f, 0.59f), false);
    }
    if (s.beat == BEAT_CARVER && s.step == 0) {
        DrawMask(ASSET_MASK_HEWN, Away(BAI_DAU_WORKSHOP_PORCH, -0.45f, 0.76f, 0),
                 (Vector2){ 0, 1 });
    } else if ((s.beat == BEAT_MASK && s.step >= 1) || s.beat >= BEAT_H2_DAWN) {
        Vector3 mirror = Away(BAI_DAU_WORKSHOP_MIRROR, 0, 0.97f, 0);
        if (!DrawAsset(ASSET_PROP_MIRROR, mirror, 0, SceneTint(WHITE))) {
            Peg(mirror, Vector3Add(mirror, (Vector3){ 0, 0.0f, 0.039f }), 0.219f, 0.206f,
                (Color){ 118, 104, 71, 255 });
            Peg(Vector3Add(mirror, (Vector3){ 0, 0.0f, 0.043f }),
                Vector3Add(mirror, (Vector3){ 0, 0.0f, 0.048f }), 0.178f, 0.178f,
                (Color){ 148, 147, 129, 255 });
        }
        if (s.scene && s.scene->kind == SCENE_MIRROR) {
            Vector3 face = Vector3Add(mirror, (Vector3){ 0.015f, 0.022f, 0.052f });
            DrawSphereEx(face, 0.094f, 6, 8, ColorAlpha(s_skin, 0.86f));
            DrawSphereEx(Raise(face, 0.045f), 0.087f, 6, 8, ColorAlpha(GRAY, 0.83f));
            DrawSphereEx(Vector3Add(face, (Vector3){ -0.040f, 0.023f, 0.083f }), 0.012f, 4, 6, s_earth);
            DrawSphereEx(Vector3Add(face, (Vector3){  0.040f, 0.023f, 0.083f }), 0.012f, 4, 6, s_earth);
        }
        for (int i = 0; i < 5; ++i) {
            DrawMask((AssetId)(ASSET_MASK_1 + i),
                     Away(BAI_DAU_WORKSHOP_MASK, (i - 2) * 0.30f, 0.78f, -0.31f),
                     (Vector2){ 0, 1 });
        }
        DrawMask(ASSET_MASK_SIXTH, Away(BAI_DAU_WORKSHOP_MASK, -0.02f, 0.79f, 0.26f),
                 (Vector2){ 0, 1 });
        if (s.scene && s.scene->kind == SCENE_MASK) {
            Vector3 lantern = Away(BAI_DAU_WORKSHOP_MASK, 0.62f, 0.92f, 0.29f);
            if (!DrawAsset(ASSET_PROP_LANTERN, lantern, 0, WHITE)) {
                DrawCube(lantern, 0.15f, 0.22f, 0.15f, (Color){ 191, 132, 57, 255 });
                DrawSphereEx(Raise(lantern, 0.06f), 0.086f, 6, 9, GOLD);
            }
            if (s.sceneClock >= 7.25f && s.sceneClock <= 9.2f) {
                Vector3 tear = Away(BAI_DAU_WORKSHOP_MASK, 0.036f,
                                       0.83f - (s.sceneClock - 7.25f) * 0.037f, 0.408f);
                DrawSphereEx(tear, 0.014f, 5, 7, (Color){ 197, 217, 222, 255 });
            }
        }
    }
    if (s.scene && s.scene->kind == SCENE_OINTMENT) {
        Vector3 jar = Away(BAI_DAU_DINH, -0.45f, 0.52f, 0.85f);
        if (!DrawAsset(ASSET_PROP_OINTMENT, jar, 0, WHITE)) {
            DrawCylinder(jar, 0.045f, 0.052f, 0.095f, 10, (Color){ 58, 44, 34, 255 });
        }
    }

    if (s.beat == BEAT_RIVER || s.beat == BEAT_MASK || s.beat == BEAT_NIGHT) {
        Vector3 parcel = Away(BAI_DAU_OFFERING_STONE, 0.0f, 0.62f, 0.0f);
        bool pickedUp = s.scene && s.scene->kind == SCENE_NIGHT && s.sceneClock >= 12.35f;
        if (s.scene && s.scene->kind == SCENE_RIVER) {
            float time = s.sceneClock;
            Vector3 grass = Away(BAI_DAU_OFFERING_STONE, 0.66f, 0.03f, 0.14f);
            Vector3 held = Away(BAI_DAU_OFFERING_STONE, 1.0f, 0.96f, 0.46f);
            if (time < 13.2f) parcel = Vector3Lerp(parcel, grass, SmoothBetween(10.5f, 11.6f, time));
            else if (time < 16.3f) parcel = Vector3Lerp(grass, held, SmoothBetween(13.2f, 13.85f, time));
            else parcel = Vector3Lerp(held, parcel, SmoothBetween(16.3f, 17.1f, time));
        }
        if (!pickedUp) DrawCake(parcel, false);
        if (s.beat == BEAT_RIVER && s.step < 2) {
            DrawCake(Away(BAI_DAU_OFFERING_STONE, 0.13f, 0.62f, 0.16f), true);
        }
    }
    if (s.beat == BEAT_NAME && s.step == 1) {
        Vector3 flute = Away(BAI_DAU_FLUTE, 0, 0.035f, 0);
        if (!DrawAsset(ASSET_FLUTE, flute, 0, WHITE)) {
            Peg(flute, Vector3Add(flute, (Vector3){ 0.28f, 0, 0.12f }), 0.018f, 0.018f, s_bamboo);
        }
    }
    if (s.beat == BEAT_ROOT && s.step == 0 && s.models[ASSET_GAI].meshCount > 0) {
        for (int i = 0; i < 3; ++i) {
            if (!(s.harvestMask & (1u << i))) {
                DrawAsset(ASSET_GAI, BaiDau_GetAnchor((BaiDauAnchor)(BAI_DAU_GAI_1 + i)),
                          i * 29.0f, WHITE);
            }
        }
    }
    if (Finished(BEAT_CARVER) && !Finished(BEAT_RIVER)) {
        Vector3 basket = Vector3Add(s.player, (Vector3){ 0.31f, 0.66f, -0.07f });
        bool filled = (s.harvestMask != 0u) || Finished(BEAT_ROOT);
        AssetId bAsset = (filled && s.models[ASSET_BASKET_FILLED].meshCount > 0)
                             ? ASSET_BASKET_FILLED : ASSET_BASKET;
        if (!DrawAsset(bAsset, basket, 0, WHITE)) {
            DrawCylinder(basket, 0.176f, 0.13f, 0.2f, 12, s_bamboo);
            if (filled) {
                DrawSphereEx(Raise(basket, 0.205f), 0.13f, 5, 8, s_leaf);
            }
        }
    }
}

static void DrawNightIncense(void)
{
    bool ritual = s.scene && s.scene->kind == SCENE_NIGHT && s.sceneClock >= 18.2f;
    if (!ritual && !Finished(BEAT_NIGHT)) return;
    Vector3 incense = BaiDau_GetAnchor(BAI_DAU_INCENSE);
    if (ritual && s.sceneClock < 25.9f) {
        float time = s.sceneClock;
        float approach = SmoothBetween(18.2f, 20.01f, time);
        Vector3 stand = Away(BAI_DAU_INCENSE, -0.48f, 0, -0.42f);
        Vector3 monk = LeveledBetween(Away(BAI_DAU_INCENSE, 2.25f, 0, -2.4f), stand, approach);
        float bow = SmoothBetween(19.6f, 20.2f, time) * (1.0f - SmoothBetween(20.75f, 21.42f, time));
        monk.y -= 0.32f * bow;
        Vector3 look = time > 23.2f ? BaiDau_GetAnchor(BAI_DAU_HOME_WINDOW) : incense;
        DrawCast(CAST_ONG_TU, monk, FacingToward(monk, look),
                 (1.0f - approach) * sinf(time * 12.0f) * 0.18f, 0.30f * bow, 0.55f * bow);
        if (time < 20.2f) {
            Vector3 stick = Vector3Lerp(Vector3Add(monk, (Vector3){ 0.29f, 0.91f, 0.11f }),
                                       incense, bow);
            Peg(stick, Raise(stick, 0.31f), 0.012f, 0.018f, s_earth);
            DrawSphereEx(Raise(stick, 0.32f), 0.027f, 5, 7, (Color){ 236, 118, 59, 255 });
        }
    }
    if (!ritual || s.sceneClock >= 20.2f) {
        if (!DrawAsset(ASSET_PROP_INCENSE_STICK, incense, 0, WHITE)) {
            Peg(incense, Raise(incense, 0.31f), 0.012f, 0.018f, s_earth);
        }
        DrawSphereEx(Raise(incense, 0.32f), 0.027f, 5, 7, (Color){ 236, 118, 59, 255 });
        DrawSphereEx(Raise(incense, 0.32f), 0.058f, 5, 7, ColorAlpha((Color){ 245, 108, 48, 255 }, 0.28f));
        // Rising incense smoke curl
        for (int w = 0; w < 4; ++w) {
            float cyc = fmodf(s.lifeClock * 0.38f + (float)w * 0.25f, 1.0f);
            Vector3 sp = {
                incense.x + 0.055f * sinf(cyc * 5.2f + (float)w),
                incense.y + 0.36f + cyc * 0.68f,
                incense.z + 0.042f * cosf(cyc * 4.4f + (float)w)
            };
            float rad = 0.022f + cyc * 0.052f;
            float a = (1.0f - cyc) * 0.30f;
            DrawSphereEx(sp, rad, 5, 7, ColorAlpha((Color){ 208, 214, 220, 255 }, a));
        }
    }
}

void BaiDauEpisode_DrawOpenWorld3D(void)
{
    if (!s.active) return;
    bool windowScene = s.scene && s.scene->kind == SCENE_NIGHT;
    if (s.beat < BEAT_NIGHT || s.beat >= BEAT_H2_DAWN) DrawVillagers();
    DrawStoryProps();
    if (s.beat == BEAT_ROOT && s.step == 2) DrawRoot();
    if (Finished(BEAT_ROOT) || (s.scene && s.scene->kind == SCENE_SPROUT)) DrawSprout();

    bool firstAppearance = s.scene && s.scene->kind == SCENE_GUAVA && s.sceneClock >= 2.5f;
    if (firstAppearance || (s.beat == BEAT_NAME && s.step == 0)) {
        Vector3 at = Away(BAI_DAU_GUAVA, -0.24f, 1.44f, 0.69f);
        Color tint = s.scene && s.scene->kind == SCENE_NAME && s.sceneClock > 4.4f ?
            (Color){ 235, 210, 122, 255 } : s_mint;
        DrawSpirit(at, tint);
    } else if (windowScene) {
        Vector3 at = s.sceneClock < 26.3f ?
            Away(BAI_DAU_HOME_WINDOW, 0.40f, 1.24f, -0.60f) :
            Away(BAI_DAU_HOME_WINDOW, 0.32f, 1.08f, 1.15f);
        DrawSpirit(at, (Color){ 134, 192, 209, 255 });
    } else if (HasCompanion()) {
        Vector3 at = s.companion;
        if (s.scene && s.scene->kind == SCENE_SPROUT) at = Away(BAI_DAU_ENCOUNTER, -0.25f, 0.58f, 0);
        Color tint = s.beat >= BEAT_MASK ? (Color){ 134, 192, 209, 255 } : s_mint;
        if (s.scene && s.scene->kind == SCENE_MASK && s.sceneClock >= 4.0f) {
            tint = (Color){ 111, 142, 153, 255 };
        }
        DrawSpirit(at, tint);
    }

    DrawBoatMemory();
    if (windowScene) DrawProcession();
    DrawNightIncense();
}

static const Caption *ActiveCaption(void)
{
    if (!s.scene) return NULL;
    const Caption *caption = NULL;
    for (size_t i = 0; i < sizeof(s.scene->captions) / sizeof(s.scene->captions[0]); ++i) {
        const Caption *line = &s.scene->captions[i];
        if (line->line && s.sceneClock >= line->start) caption = line;
    }
    return caption;
}

bool BaiDauEpisode_IsActive(void)
{
    return s.active;
}

bool BaiDauEpisode_IsSceneActive(void)
{
    return s.active && s.scene != NULL;
}

bool BaiDauEpisode_GetOpenWorldQuest(StoryQuestDef *out)
{
    if (!out || !s.active || s.beat >= BEAT_COUNT) return false;

    const StoryBeat *beat = s.beats[s.beat];
    const char *prompt = CurrentPrompt();
    if (prompt && strncmp(prompt, "[F] ", 4) == 0) prompt += 4;
    if (s.beat == BEAT_ROOT && s.step == 0) {
        unsigned n = (s.harvestMask & 1u) + ((s.harvestMask >> 1) & 1u) + ((s.harvestMask >> 2) & 1u);
        snprintf(s.objectiveText, sizeof(s.objectiveText), "Hái lá gai %u/3", n);
        prompt = s.objectiveText;
    } else if (s.beat == BEAT_ROOT && s.step == 2 && s.health > 0) {
        snprintf(s.objectiveText, sizeof(s.objectiveText), "%s · %d/3",
                 s.rootPhase == BAI_DAU_ROOT_WINDUP ? "F · Gạt cú quét" :
                 s.rootPhase == BAI_DAU_ROOT_OPEN ? "X/C · Phản công" : "Quan sát sinh vật",
                 s.rootHits);
        prompt = s.objectiveText;
    }

    *out = (StoryQuestDef){
        .questId = -1,
        .actNumber = beat->episodeNum,
        .actTitleVN = (beat->episodeNum >= 2) ? "Hồi 2 · Chiếc mặt nạ thứ sáu" : "Hồi 1 · Người không có tên",
        .titleVN = beat->title,
        .objectiveTextVN = prompt ? prompt : beat->objective,
        .summaryVN = beat->objective,
        .objType = STORY_OBJ_TALK_NPC,
    };
    return true;
}

bool BaiDauEpisode_GetOpenWorldDialogue(StoryDialogueView *out)
{
    if (!out || !BaiDauEpisode_IsSceneActive()) return false;
    const Caption *caption = ActiveCaption();
    const char *line = caption ? caption->line : "";
    *out = (StoryDialogueView){
        .open = true,
        .speakerName = caption && caption->speaker ? caption->speaker : "Bãi Dâu",
        .fullText = line,
        .revealChars = (float)strlen(line),
        .timedScene = true,
    };
    return true;
}

bool BaiDauEpisode_GetOpenWorldGuide(Vector3 *out)
{
    if (!s.active || s.scene || (s.beat == BEAT_ROOT && s.step == 2)) return false;
    if (out) *out = s.beat < BEAT_COUNT ? CurrentGoal() : BaiDau_GetLamKinhEntrance();
    return true;
}

const char *BaiDauEpisode_GetOpenWorldPrompt(Vector3 playerPosition)
{
    if (!s.active || s.scene || s.beat >= BEAT_COUNT) return NULL;
    if (s.beat == BEAT_ROOT && s.step == 2 && s.health == 0) return "[F] Nghỉ và thử lại";
    const char *prompt = CurrentPrompt();
    if (PlanarDistance(playerPosition, CurrentGoal()) <= 2.30f &&
        prompt && strncmp(prompt, "[F] ", 4) == 0) {
        return prompt;
    }
    return NULL;
}

bool BaiDauEpisode_RequestOpenWorldInteract(Vector3 playerPosition)
{
    if (!BaiDauEpisode_GetOpenWorldPrompt(playerPosition)) return false;
    s.interactRequested = true;
    return true;
}

void BaiDauEpisode_SkipScene(void)
{
    if (BaiDauEpisode_IsSceneActive()) s.sceneSkipRequested = true;
}
