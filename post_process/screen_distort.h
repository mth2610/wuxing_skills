#ifndef SCREEN_DISTORT_H
#define SCREEN_DISTORT_H

/* Shockwave refraction sources and the full-screen pass that applies them.
 * The scene render targets this header used to declare live in
 * post_process/scene_targets.h since 19/08/2026. */
#include "raylib.h"

#define MAX_DISTORTION_SOURCES 16 // Must match distortion.fs uniform arrays.

typedef struct {
  Vector3 worldPos;     // Vị trí 3D trong không gian game
  float radius;         // Bán kính cực đại (logical screen pixels, không phải world units)
  float strength;       // Cường độ biến dạng khúc xạ (độ méo UV)
  float lifetime;       // Thời gian tồn tại còn lại (giây)
  float maxLifetime;    // Tổng thời gian tồn tại ban đầu (giây)
  float speed;          // Reserved (legacy ABI); expansion follows lifetime
} DistortionSource;

/* The distortion shader and its source list. Call SceneTargets_Init FIRST —
 * the distort pass reads that module's colour target. */
void ScreenDistort_Init(void);
void ScreenDistort_Unload(void);

// Thêm một nguồn biến dạng màn hình (sóng xung kích) tại toạ độ World 3D
void ScreenDistort_Add(Vector3 worldPos, float radius, float strength, float lifetime, float speed);

// Cập nhật thời gian sống của các nguồn biến dạng
void ScreenDistort_Update(float dt);

// Vẽ kết quả màn hình kèm theo biến dạng bằng Shader
void ScreenDistort_Draw(Camera3D camera);

/* False when no source is alive, i.e. ScreenDistort_Draw would be an identity
 * copy of the scene target. The frame loop uses this to skip a full-resolution
 * HDR read+write that changes nothing. */
bool ScreenDistort_HasLiveSources(void);
// Optional tighter zero-copy predicate: tests projected annulus against viewport.
// Call after Update, using the same camera as Draw.
bool ScreenDistort_HasVisibleSources(Camera3D camera);

// ============================================================
// MESH-DRIVEN DISTORTION PASS (Messiah Engine standard)
// Allows sword trails, slash ribbons, or 3D energy palms to distort
// the background scene using flow maps or normal maps.
// ============================================================

// Yêu cầu snapshot cảnh nền cho mesh distortion trong frame hiện tại
void ScreenDistort_RequestMeshPass(void);

// Lấy Shader Mesh Distortion dùng chung
Shader ScreenDistort_GetMeshShader(void);

// Mesh refraction expects a separate current-frame snapshot and normal 3D state.
// Uses straight alpha blending, disables depth writes, leaves depth test unchanged.
// Strength 0 = no-op; [0, 0.25], measured in screen-height UV units.
// Missing/invalid snapshot discards fragments. Flow maps should use repeat wrap
// and linear data (not sRGB); no map = procedural refraction only.
// Prefer TryBegin: false means skip drawing and do not call End. No nesting.
bool ScreenDistort_TryBeginMeshPass(Texture2D flowMap, float strength, Vector2 flowSpeed, Color tintColor);
// Legacy wrapper: caller must ensure shader is available before drawing.
void ScreenDistort_BeginMeshPass(Texture2D flowMap, float strength, Vector2 flowSpeed, Color tintColor);

// End a successfully opened scope; restores alpha blend and enabled depth writes.
// Scene remains bound, matching SceneTargets_EndVFXLayer.
void ScreenDistort_EndMeshPass(void);

#endif // SCREEN_DISTORT_H
