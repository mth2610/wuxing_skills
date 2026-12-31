#ifndef SCENE_TARGETS_H
#define SCENE_TARGETS_H

/* The render targets the whole frame is built in — scene colour (HDR), scene
 * depth, the previous frame's depth snapshot, and the refraction copy.
 *
 * Split out of screen_distort.h on 19/08/2026. That header declared 22
 * functions of which 3 were about distortion; everything else here is what the
 * rest of the engine was actually asking it for. `ScreenDistort_Add` is
 * unchanged, so no skill or composition needed touching.
 *
 * ALPHA IN THE SCENE TARGET IS UNDEFINED — additive VFX push it past 1.0 and
 * nothing consumes it. Any pass that composites this target must disable
 * blending first (post_fx.c's composite explains what happens when it does not).
 */
#include "raylib.h"
#include "post_process/camera_context.h"

// Khởi tạo scene targets. Render thread only, outside an active pass.
void SceneTargets_Init(int width, int height);

/* ADAPTIVE RENDER SCALE — the scene colour/depth chain is rendered at a size
 * that can differ from the display, and the post composite upscales it. These
 * report the size actually in use (their own source of truth, so a screen-space
 * pass that draws INTO the scene target must use them rather than
 * GetRenderWidth()). RenderScale (post_process/render_scale.c) drives Resize at
 * a frame boundary; it rebuilds textures only, never shaders.
 * Invalid size or failed mandatory allocation leaves the previous scene intact. */
int  SceneTargets_GetWidth(void);
int  SceneTargets_GetHeight(void);
void SceneTargets_Resize(int width, int height);

// Active 3D scene camera clip planes (default near=1.0m, far=1000.0m; open-world maps raise far up to 6000m).
void  SceneTargets_SetClipPlanes(float nearPlane, float farPlane);
float SceneTargets_GetNearPlane(void);
float SceneTargets_GetFarPlane(void);

// Đợt G — true HDR: true if the scene buffer (renderTex, where the whole 3D
// world is drawn) is a 16-bit half-float target, so emissive/additive VFX keep
// values > 1.0 until PostFX tone-maps. false = LDR RGBA8 fallback (GLES2).
// This is the AUTHORITATIVE HDR flag; PostFX_Init matches it. Valid after Init.
bool SceneTargets_IsHDR(void);
// Exact pixel format of the active scene color buffer (R11G11B10F on Vulkan when supported,
// RGBA16F HDR fallback, or RGBA8 LDR). Pure-RGB HDR passes (TAA, Bloom) match this format
// for half-bandwidth 32-bit HDR traffic.
int  SceneTargets_GetColorFormat(void);
/* Caller-owned color-only post target, RGBA16F if HDR preferred/supported,
 * otherwise RGBA8. Point/clamp sampling; no depth attachment. Fully overwrite
 * every pixel with blending disabled. Allocate outside active passes and free
 * with UnloadRenderTexture. Vulkan marks private FBO discard-on-begin. */
RenderTexture2D SceneTargets_CreatePostColorTarget(int width,int height,bool preferHDR);
/* True only after SceneTargets_End and outside world refraction. */
bool SceneTargets_CanRunPostPass(void);
/* Optional persistent resolution policy (default half each axis). Applied on
 * next requested snapshot; allocation failure retains available half-res data. */
void SceneTargets_SetFullResolutionDepth(bool enabled);
// Request native resolution for the next snapshot only. Independent of the persistent policy.
void SceneTargets_RequestFullResolutionDepth(void);
/* Optional camera-aware linearization. Publish once per scene after camera
 * matrices are established. Requires depth_copy_camera.fs. Legacy path unchanged
 * without publication. Caller must still invalidate previous depth on cuts. */
bool SceneTargets_SetDepthCamera(const SceneDepthCamera *value);
bool SceneTargets_GetCurrentDepthCamera(SceneDepthCamera *out);

// Actual samples used by the scene target: 2/4 = hardware MSAA on the offscreen
// HDR target (rlvk/Vulkan only — FLAG_MSAA_4X_HINT reaches the swapchain, which no geometry is
// drawn into); 1 = single-sampled, which is what GL 3.3 / GLES and any device that declines
// the requested offscreen sample count get. Select before Init with WUXING_MSAA=2 or 4;
// default is 1. PostFX FXAA remains enabled alongside MSAA for shader-defined edges.
// Valid after Init.
int SceneTargets_GetSceneSamples(void);

// Giải phóng tài nguyên hệ thống
void SceneTargets_Unload(void);

// Bắt đầu vẽ cảnh 3D vào RenderTexture phụ
void SceneTargets_Begin(void);

// Kết thúc vẽ cảnh 3D
void SceneTargets_End(void);

// Low-level compatibility hooks used by the core/vfx_render.h implementation.
// New feature code uses VFXRender so target/blend/depth state cannot drift
// between particle, trail, ribbon, decal, map and skill renderers.
/* NOTE THAT EndVFXLayer RE-BINDS THE SCENE TARGET rather than unbinding. That
 * is deliberate — these are called many times inside the 3D pass, where the
 * scene target is already the destination — but it means the frame does NOT
 * return to the default framebuffer on its own. Anything that draws to the
 * SCREEN after this point must bind it explicitly. Skipping the distort copy
 * (PostFX_UseDirectSource) removed the BeginTextureMode/EndTextureMode pair
 * that had been doing that silently, and the screen went black until main.c
 * said it out loud. */
void SceneTargets_BeginVFXBody(void);
void SceneTargets_BeginVFXEmission(void);
void SceneTargets_EndVFXLayer(void);

/* WORLD-SPACE REFRACTION LAYER (shield / metaball 3D), the only 3D pass that
 * runs AFTER SceneTargets_End. EndTextureMode restored the WINDOW viewport, and
 * the begin/end helpers above only re-bind the FBO — so a 3D pass started there
 * projects 1/scale too large and off its cast position whenever the scene target
 * is smaller than the window. Bracket such a block with these two: Begin binds
 * the scene FBO with the target viewport, End restores the window viewport that
 * the 2D composite layer expects. Measured on the FLOW SHIELD fixture. */
void SceneTargets_BeginWorldRefraction(void);
void SceneTargets_EndWorldRefraction(void);

/* ============================================================================
 * SOFT PARTICLES — scene depth texture
 * --------------------------------------------------------------------------
 * `renderTex` (RenderTexture nội bộ của module này) là buffer THỰC SỰ chứa
 * toàn cảnh 3D mỗi frame (SceneTargets_Begin/End bọc quanh MyBeginMode3D/
 * MyEndMode3D trong main.c) — đây là nguồn depth per-pixel thật, KHÁC với
 * PostFX's mainRenderTex (chỉ nhận lại 1 quad màu 2D đã distort xong từ
 * ScreenDistort_Draw, không có depth hình học thật).
 *
 * Không thể sample trực tiếp renderTex.depth trong CÙNG frame đang ghi vào
 * nó (feedback loop — đọc/ghi cùng 1 framebuffer attachment là undefined
 * behavior theo spec OpenGL). Giải pháp: snapshot depth của frame TRƯỚC vào
 * 1 texture riêng half-resolution (`prevDepthTex`) ngay sau SceneTargets_End() mỗi frame —
 * particle vẽ trong frame N sample depth của frame N-1 khi hợp lệ.
 * Camera cuts invalidate this history; missing data uses a far-plane fallback.
 *
 * Quy trình dùng (gọi từ main.c — đã wire sẵn):
 *   SceneTargets_Begin(); ... vẽ scene 3D ...; SceneTargets_End();
 *   SceneTargets_SnapshotDepth();   // ngay sau End(), 1 lần/frame
 *
 * Trong skill: gọi SceneTargets_BindDepthForSoftParticles(shader, slot)
 * sau BeginShaderMode(shader), trước Draw; rồi
 * core/shaders/common/soft_particle.glsl trong .fs để tính fade factor;
 * gọi SceneTargets_UnbindSoftParticleDepth(slot) ngay sau khi vẽ xong.
 *
 * QUAN TRỌNG — bài học từ lần revert trước (CORE_ISSUES.md Item 3): chỉ
 * disable depth WRITE (rlDisableDepthMask) là không đủ cho mesh nửa-chìm.
 * Hardware depth TEST vẫn loại bỏ fragment bị che trước khi fragment shader
 * chạy. Phải disable cả depth TEST (rlDisableDepthTest) quanh draw call của
 * soft particle, không chỉ depth write.
 * ==========================================================================*/

// Gọi đúng 1 lần/frame, ngay sau SceneTargets_End() — copy renderTex.depth
// (frame vừa render xong) sang prevDepthTex để frame KẾ TIẾP particle sample
// an toàn (không feedback loop).
void SceneTargets_SnapshotDepth(void);
/* Submit the region of the DEPTH BUFFER required by soft particles this frame.
 * An intersecting request schedules a FULL half-resolution snapshot. This
 * avoids stale pixels outside a moving particle region and supports GTAO.
 * Requests survive Begin() and are consumed by SnapshotDepth().
 *
 * The rectangle is in SCENE-TARGET pixels (the depth buffer's own space) — a
 * full-screen request is (0,0,SceneTargets_GetWidth(),SceneTargets_GetHeight()).
 * A rectangle built from GetWorldToScreen() is in WINDOW pixels and must go
 * through SceneTargets_WindowRectToTarget() first; the two spaces are identical
 * at scale 1.0, which is why omitting the conversion looked correct until the
 * adaptive render scale existed. */
void SceneTargets_RequestSoftDepthRegion(Rectangle screenRegion);
/* Optional: request full linear depth before SnapshotDepth() for same-frame GTAO. */
void SceneTargets_RequestDepth(void);
/* Call before rendering after a camera cut/teleport; camera metadata also rejects major projection/pose changes. */
void SceneTargets_InvalidateDepthHistory(void);
// Map/screen discontinuity: drop depth and cached luminance. HDR metering also resets adaptation.
void SceneTargets_InvalidateViewHistory(void);

/* GetWorldToScreen rectangle (window px) -> scene-target px. Identity at scale 1.0. */
Rectangle SceneTargets_WindowRectToTarget(Rectangle windowRect);

// Texture độ sâu của frame TRƯỚC (trễ 1 frame) — sample được. Giá trị đã
// LINEARIZED (world-space distance), KHÔNG phải NDC [0..1] thô.
// During Begin/End: previous frame; after End: current frame only.
// Returns id 0 if unavailable/stale, and requests the next snapshot (no GPU work).
Texture2D SceneTargets_GetDepthTexture(void);
// Read this frame's linear depth after SnapshotDepth(), with no new request.
Texture2D SceneTargets_GetCurrentDepthTexture(void);
// Read the previous frame's linear depth & camera for temporal reprojection (P2.4).
Texture2D SceneTargets_GetPreviousDepthTexture(void);
bool SceneTargets_GetPreviousDepthCamera(SceneDepthCamera *out);
// True if any refractive consumer requested a scene snapshot this frame.
bool SceneTargets_HasSceneSnapshotRequest(void);
// Current frame's raw scene attachments. Valid after SceneTargets_End().
Texture2D SceneTargets_GetSceneTexture(void);
// Live scene FBO for backend pipeline preparation. Zero until allocated.
unsigned int SceneTargets_GetFramebufferId(void);
/* After the last scene depth write and with its target closed, materialize the
 * current raw-depth snapshot before a consumer reopens the scene. On native
 * sampled-depth backends this is a no-op; it does not permit live feedback.
 * Returns false if scene depth is unavailable or the backend cannot prepare it. */
bool SceneTargets_PrepareRawDepth(void);
Texture2D SceneTargets_GetRawDepthTexture(void);

/* ============================================================================
 * SCENE SNAPSHOT — refraction taps (glass shields / refractive volumes)
 * --------------------------------------------------------------------------
 * The VFX body pass binds `renderTex` itself (the split layer targets were
 * retired), so an effect that wants to refract "what is behind it" cannot
 * sample the scene target while drawing into it — undefined in GL, a
 * read/write hazard in Vulkan (engine landmine #15; the same trap that caught
 * LiquidSurface). The safe pattern is the one LiquidSurface uses privately:
 * copy the finished scene into a separate target while it is still only a
 * source, then sample the copy.
 *
 * Frame flow (wired in main.c):
 *   VFX_Compose_Update();          // 1: refractive effect calls Request
 *   SceneTargets_Begin(); ...3D scene incl. VFX_Compose_Draw3D...;
 *   SceneTargets_End();           // 2: the complete scene now exists
 *   SceneTargets_SnapshotScene(); // 3: 2D time — copies renderTex iff a
 *                                  //    request arrived (Effect draws next)
 *
 * The snapshot MUST run at 2D time (outside MyBeginMode3D), even though the
 * copy looks like a plain blit and "would work inside the 3D pass":
 * raylib's EndTextureMode() hard-resets the projection and modelview to
 * screen-space ortho and does NOT restore the caller's matrices, so a copy
 * taken inside the 3D pass silently corrupts every later draw (engine
 * landmine #15 — the glass shield once vanished entirely this way).
 *
 * The request flag is per-frame: a full-resolution copy only happens while
 * some refractive effect is actually alive.
 * ==========================================================================*/
/* BACKGROUND LUMINANCE — what an effect is standing in front of.
 *
 * Call ONCE per frame from inside the scene pass, after the world is drawn and
 * BEFORE any VFX. That ordering is the point: an effect asking how bright its
 * background is must not be told about itself, or it dims itself, brightens
 * because it dimmed, and oscillates at frame rate. A finished-frame snapshot
 * cannot answer this question; only a capture taken before the effects can.
 *
 * The capture does NOT use BeginTextureMode — that would reset the camera for
 * every VFX draw after it (landmine #15). The auxiliary pass restores both
 * camera matrices. Do not call inside a custom shader/blend/scissor scope.
 *
 * The texture is 1/16 on each axis and carries luma in all three RGB channels.
 * Alpha is reserved for the optional log HDR meter.
 * Sample it with the fragment's screen UV. id 0 until the first capture. */
void SceneTargets_CaptureBackgroundLuma(void);
// Checks this frame's capture schedule before switching out of 3D mode.
bool SceneTargets_NeedsBackgroundLuma(void);
// True only when a VFX consumer recently sampled bg luma and this frame needs
// a mid-pass capture; otherwise CaptureBackgroundLuma runs after SceneTargets_End.
bool SceneTargets_NeedsMidFrameBackgroundLuma(void);
Texture2D SceneTargets_GetBackgroundLuma(void);
// Post-scene luma getter for auto-exposure: keeps post-scene capture alive without
// triggering a mid-3D-pass fb=1 split (reserved for VFX consumers).
Texture2D SceneTargets_GetPostBackgroundLuma(void);
// Monotonic serial incremented each time background luma is actually re-captured.
unsigned long long SceneTargets_GetBackgroundLumaSerial(void);

/* AUTO EXPOSURE (§7.5) — one scalar, on the GPU, never read back.
 *
 * Metered from the BACKGROUND luma target, i.e. the scene BEFORE any VFX. That
 * is what satisfies "no spell-caused exposure oscillation" by construction: a
 * spell is not in the image being metered, so it cannot drive the exposure that
 * is then applied to it.
 *
 * THE RESULT IS CLAMPED TO <= 1.0, so this can only ever DARKEN. The night arena
 * meters at ~0.02, asks for a large exposure, is clamped, and renders
 * bit-identically. Only a scene bright enough to need exposing DOWN changes —
 * which is exactly the case where a white background otherwise eats 80% of the
 * display range and leaves nothing for an effect to be brighter than (§7.6d).
 *
 * Call once per frame at 2D time: after SceneTargets_End, before PostFX_Draw.
 * Sample the 1x1 texture's red channel; id 0 until the first update. */
// Set by PostFX_SetMapProfile before drawing. Switching modes primes the next valid meter.
void SceneTargets_SetHDRMetering(bool enabled);
void SceneTargets_UpdateExposure(float dt, float targetGrey, float minExposure,
                                 float speedDown, float speedUp);
Texture2D SceneTargets_GetExposureTexture(void);

void SceneTargets_RequestSceneSnapshot(void);
// Copy renderTex -> private snapshot; no-op unless requested this frame.
void SceneTargets_SnapshotScene(void);
// Sample-safe copy of the current frame's scene; texture.id 0 until the
// first successful snapshot of THIS frame. Same storage orientation as renderTex, so sample
// with gl_FragCoord.xy / u_resolution.
Texture2D SceneTargets_GetSceneSnapshotTexture(void);

// Bind depth texture vào textureSlot + set u_cameraDepthTex/u_cameraNear/
// u_cameraFar/u_resolution lên shader (bỏ qua an toàn nếu shader không khai
// báo, cùng pattern SkillManager_BeginShader). Gọi sau BeginShaderMode(shader),
// trước Draw. Bắt buộc gọi SceneTargets_UnbindSoftParticleDepth() cùng slot
// sau khi vẽ xong để giải phóng texture unit.
// A missing/stale snapshot uses a 1x1 linear far-plane texture if supported.
// If false, select a no-soft-depth shader variant (no valid sampler available).
// Reserve a backend-supported nonzero texture slot. Unbind flushes the batch.
bool SceneTargets_CanBindSoftDepth(void);
// Call after shader hot-reload if the backend recycles shader IDs/locs.
void SceneTargets_InvalidateSoftShaderCache(void);
void SceneTargets_BindDepthForSoftParticles(Shader shader, int textureSlot);
void SceneTargets_UnbindSoftParticleDepth(int textureSlot);

/* ============================================================================
 * AAA PHASE 2 — THIN G-BUFFER MRT PRE-PASS (Normal+RM, Velocity, Material/Reactive Flags)
 * --------------------------------------------------------------------------
 * Shares renderTex.depth so opaques can populate Normal/Roughness/Metallic/Velocity
 * in a lightweight pre-pass, then shade in Forward+ with Early-Z EQUAL and zero overdraw.
 * Lazily allocated on GFX_HIGH/GFX_ULTRA when single-sampled (s_sceneSamples == 1).
 * ==========================================================================*/
bool      SceneTargets_HasGBuffer(void);
bool      SceneTargets_BeginPrePass(Camera3D camera);
void      SceneTargets_EndPrePass(void);
// After SceneTargets_End(), draw against shared scene depth without writing it.
// This pass writes UV velocity at location 0 and flags (green = reactivity) at 1.
// The geometry prepass above keeps its separate normal/velocity/flags layout.
bool      SceneTargets_BeginVelocityPass(void);
void      SceneTargets_EndVelocityPass(void);
bool      SceneTargets_PrePassPopulatedThisFrame(void);
Shader    SceneTargets_GetPrePassShader(void);
Shader    SceneTargets_GetPrePassSkinnedShader(void);
Texture2D SceneTargets_GetGBufferNormalRM(void);
Texture2D SceneTargets_GetGBufferVelocity(void);
Texture2D SceneTargets_GetGBufferFlags(void);
void      SceneTargets_PublishCameraMatrices(Matrix currViewProjNoJitter, Matrix prevViewProjNoJitter, bool hasPrev);
bool      SceneTargets_GetCameraMatrices(Matrix *outCurrVP, Matrix *outPrevVP);

#endif // SCENE_TARGETS_H
