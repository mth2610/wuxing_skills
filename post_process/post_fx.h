#ifndef POST_PROCESS_POST_FX_H
#define POST_PROCESS_POST_FX_H

#ifndef POST_FX_H
#define POST_FX_H
#endif

#include "raylib.h"

// Cấu hình tham số hiệu ứng hậu kỳ
typedef struct {
  // Bloom — up to 5 levels (1/4 down to approximately 1/64 of the frame).
  // The upsample chain folds each wide level back into the tighter one above it. The deep
  // levels are what produce a soft far-reaching bleed rather than a tight halo.
  bool bloomEnabled;
  float bloomThreshold; // Ngưỡng lọc sáng (HDR luma, >1.0 = chỉ emissive mới bloom)
  float bloomIntensity; // Cường độ phát sáng cộng dồn
  // How far the glow spreads: the mix factor used when an upsampled level is
  // folded into the level above it. 0 = tight near halo only, 1 = only the
  // widest haze. 0 (the zero-initialised default) means "use the engine
  // default" (0.65), so existing initialisers keep working untouched.
  // Live override: tuning.cfg -> bloom_scatter.
  float bloomScatter;

  // Chromatic Aberration (Tách màu RGB rìa màn hình)
  bool chromaticEnabled;
  float chromaticStrength; // Cường độ dạt màu RGB hướng tâm

  // Vignette (Bo tròn tối góc)
  bool vignetteEnabled;
  float vignetteRadius;    // Bán kính vùng tròn sáng [0.0 .. 1.5]
  float vignetteSoftness;  // Độ mượt rìa đen [0.0 .. 1.0]

  // Color Grading (Cân chỉnh màu nghệ thuật)
  bool colorGradeEnabled;
  float contrast;          // Độ tương phản [0.5 .. 2.0]
  float saturation;        // Độ bão hòa màu sắc [0.0 .. 2.0]
  Vector3 colorTint;       // Bộ lọc nhân tông màu RGB
  // Split-toning (cinematic): multiplicative tint by luminance. shadowTint
  // colours the darks (cool moonlight), highlightTint the brights (warm).
  // Both (1,1,1) = off. Values ~0.85..1.15 per channel are a natural range.
  Vector3 shadowTint;
  Vector3 highlightTint;

  // Tone mapping (Đợt G1 — cinematic base). ACES filmic: rolls bright
  // highlights/bloom off to white smoothly instead of clipping, and gives
  // the frame a filmic response. exposure scales scene brightness pre-curve
  // (1.0 neutral; >1 brighter/more roll-off). Applied AFTER bloom, BEFORE
  // color grade.
  bool  tonemapEnabled;
  float exposure;          // [0.5 .. 2.0], 1.0 = neutral

  // ── Colour-grade LUT (Đợt G5) ──────────────────────────────────────────
  // Applied AFTER tone mapping, on display-referred values — see
  // post_process/color_grade_lut.h. Defaults OFF, and the default LUT is the identity
  // strip, so turning it on with no asset supplied is a visual no-op: "is it
  // wired" stays separable from "do I like the look".
  bool  lutEnabled;
  float lutStrength;       // 0..1 blend toward the graded result; 0 = off

  // ── Radial blur (Đợt E1a) ──────────────────────────────────────────────
  // Screen-space smear away from a focal point — the "violent burst" read.
  // Normally you do NOT set these by hand: call PostFX_RadialBurst() and let
  // PostFX_UpdateTransient decay them. Defaults OFF, so nothing that exists
  // today changes appearance.
  bool    radialBlurEnabled;
  Vector2 radialBlurCenter;   // screen UV [0..1] — the effect, projected
  float   radialBlurStrength; // 0 = off, ~0.15 = strong. Sample offset scale.
  float   radialBlurFalloff;  // UV radius at which the blur reaches full strength

  // ── Anamorphic streak bloom (Đợt E1b) ──────────────────────────────────
  // Stretches the bloom along one axis, the way an anamorphic lens does.
  // Applied inside the bloom downsample, so it costs nothing when bloom is off.
  // Defaults OFF.
  bool  bloomStreakEnabled;
  float bloomStreakStrength; // 0..1 — blend of the streaked tap vs the round one
  float bloomStreakAngle;    // radians, 0 = horizontal (classic anamorphic)
} PostFXConfig;

// Khởi tạo Post-processing Stack (render thread only; width/height >= 8).
void PostFX_Init(int width, int height);

/* ADAPTIVE RENDER SCALE — the post chain (main HDR copy, bloom pyramid, LDR
 * FXAA source) is sized from the scene target it consumes, so it must be
 * resized with it. Textures only: shaders, the LUT and the uniform locations
 * survive a resize, so this never compiles anything. Targets are lazy.
 * Call outside Begin/End, before handing off this frame's direct source.
 * Sizes below 8x8 are ignored (minimized window). */
int  PostFX_GetWidth(void);
int  PostFX_GetHeight(void);
void PostFX_Resize(int width, int height);

// Đợt G — HDR format selected from SceneTargets_IsHDR(): true = RGBA16F,
// false = RGBA8. This reports the selected scene format, not allocation success.
// Valid after PostFX_Init.
bool PostFX_IsHDR(void);

// Giải phóng tài nguyên
void PostFX_Unload(void);

// Bắt đầu pass copy/distortion vào color-only target của PostFX.
// Pair with End; not a general 3D target (no depth attachment).
void PostFX_Begin(void);

// Kết thúc vẽ cảnh chính
void PostFX_End(void);

// Thực thi hậu kỳ: TAA -> GTAO -> bloom -> composite -> optional FXAA.
// Consumes the current frame source even when config == NULL; call once per frame.
void PostFX_Draw(const PostFXConfig *config);

/* Point this frame's composite at a texture other than PostFX's own copy —
 * used to skip that copy entirely on frames where the distortion pass would
 * only have performed an identity transform. Call INSTEAD of the
 * PostFX_Begin/End block, before PostFX_Draw; it lasts exactly one frame.
 *
 * The source's alpha is not consumed: post_process.fs writes a literal 1.0, so
 * handing it the scene target (whose alpha is accumulated VFX coverage and
 * means nothing) is safe. See post_process/scene_targets.h.
 * The texture is borrowed, not owned; keep it alive until Draw returns. */
void PostFX_UseDirectSource(Texture2D sceneTex);
// Set the current scene camera before its depth snapshot so GTAO can request it.
void PostFX_SetCamera(Camera3D camera);

// Cảnh Giới Thái Cực: blend composite saturation toward zero, no extra target.
void PostFX_SetMonochrome(float intensity01);

// ── Transient radial burst (Đợt E1a) ─────────────────────────────────────────
// Fire-and-forget: an effect asks for a burst at a WORLD position and the decay
// is handled here, mirroring CameraFX_Shake's trauma model. Effects must not
// poke PostFXConfig's radialBlur* fields directly — several effects firing in
// the same frame would each clobber the others, and nothing would decay.
// The strongest live burst wins (a bigger explosion should not be softened by a
// small one that happens to start later).
void PostFX_RadialBurst(Vector3 worldPos, float strength, float duration);

// Decays live bursts and projects the winner's world position to a screen UV.
// Call once per frame from the frame loop, next to VFXLight_Update, BEFORE
// PostFX_Draw. `cam` is the camera the scene was rendered with — the projection
// has to match or the smear centre lands somewhere the effect is not.
void PostFX_UpdateTransient(Camera3D cam, float dt);

// True while a burst is live — lets a caller skip work when nothing is running.
bool PostFX_HasTransient(void);

// Writes the live burst's radialBlur* values into `config`. PostFX_Draw calls
// this itself; exposed so a caller that keeps its own config copy can see what
// was applied.
void PostFX_ApplyTransient(PostFXConfig *config);

// Per-map artistic color-grade / exposure / bloom profile (optional).
// Applied in PostFX_Draw before live tuning overrides so each map can define
// its own cinematic split-toning and filmic contrast without mutating global config.
typedef struct {
  bool    enabled;
  float   contrast;
  float   saturation;
  Vector3 shadowTint;
  Vector3 highlightTint;
  float   bloomIntensity;
  float   exposure;
  float   bloomThreshold; // Optional per-map override (>0.0 overrides config bloomThreshold)
  float   bloomKnee;      // Optional per-map override (>0.0 overrides default knee)
  float   hueRestore;     // >0 per-map override; 0 = default (off).
                          // tuning postfx_hue_restore >=0 overrides; -1 uses map/default.
  float   gtaoStrength;   // >0 enables on High and overrides Ultra's 0.42. <0 disables.
  Vector3 gtaoTint;       // Optional multi-bounce occlusion tint (0,0,0 = legacy neutral black)
  float   bloomScatter;   // Optional (>0 overrides default 0.65 bloom pyramid spread)
  float   highlightProtection; // (0,1] enables cut-aware HDR metering and softens neutral highlights.
  float   gtaoRadius;      // Positive metres enable native-depth detail + broad AO (0.5–5 m). Zero keeps legacy AO.
  float   gamutCompression; // [0,1] blends in a soft grade with hue-preserving gamut limits.
} PostFXMapProfile;

// AAA Phase 7 — Selectable filmic tone mapping operators (0 = ACES legacy baseline,
// 1 = Troy Sobotka AgX, 2 = ACES 2.0). Live-togglable via Dev Drawer or tuning.cfg.
typedef enum {
  POSTFX_TONEMAP_ACES  = 0,
  POSTFX_TONEMAP_AGX   = 1,
  POSTFX_TONEMAP_ACES2 = 2
} PostFXTonemapMode;

void              PostFX_SetTonemapMode(PostFXTonemapMode mode);
PostFXTonemapMode PostFX_GetTonemapMode(void);

// Player graphics setting toggles for FXAA 3.11 and SMAA 1x.
void              PostFX_SetFXAAEnabled(bool enabled);
bool              PostFX_IsFXAAEnabled(void);
void              PostFX_SetSMAAEnabled(bool enabled);
bool              PostFX_IsSMAAEnabled(void);

void PostFX_SetMapProfile(PostFXMapProfile profile);
void PostFX_ClearMapProfile(void);

#endif // POST_PROCESS_POST_FX_H
