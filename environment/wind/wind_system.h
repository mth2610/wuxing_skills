#ifndef WUXING_WIND_SYSTEM_H
#define WUXING_WIND_SYSTEM_H

#include "environment/wind/wind_types.h"
#include "core/motion/physical_field.h"

// =============================================================================
// WIND SYSTEM API (Ghost of Tsushima Style)
//
// Quản lý gió toàn cục (Macro Wind) và mảng hạt gió cục bộ (Vorticles).
// An toàn trên mọi nền tảng: không malloc trong game loop, static pool O(N), N <= 256; CPU broadphase theo block.
// Single-thread: caller phải đồng bộ nếu truy cập từ nhiều thread.
// =============================================================================

#ifdef __cplusplus
extern "C" {
#endif

// -----------------------------------------------------------------------------
// Vòng đời hệ thống
// -----------------------------------------------------------------------------
void Wind_Init(void);
void Wind_Update(float dt);
void Wind_Unload(void);
void Wind_Clear(void); // Xóa toàn bộ Vorticle đang hoạt động
void Wind_Reset(void); // Xóa Vorticles/motion/guiding gust và đưa macro wind về mặc định (chuyển map)

// -----------------------------------------------------------------------------
// Cấu hình Gió vĩ mô (Macro Wind) & Địa hình
// -----------------------------------------------------------------------------
void Wind_SetMacro(const WindMacroConfig *cfg);
WindMacroConfig Wind_GetMacro(void);

// Thiết lập hàm truy vấn độ cao địa hình để tính toán dòng khí lướt qua dốc.
// Callback trả về NAN/Inf khi điểm không có receiver địa hình; giá trị không
// hữu hạn được lưu là invalid thay vì bị hiểu nhầm thành mặt đất Y=0.
void Wind_SetTerrainHeightQuery(TerrainHeightQueryFn queryFn, void *userData);

// Bake lưới độ cao tĩnh dùng chung cho CPU và compute. halfExtentXZ phải dương;
// grid có 32x32 mẫu và dùng nội suy song tuyến tính trong runtime path.
void Wind_RebuildTerrainGrid(Vector2 centerXZ, Vector2 halfExtentXZ);

// Inspection nội bộ cho GPU packer; con trỏ sống đến lần rebuild/unload kế tiếp.
const WindTerrainGrid *Wind_GetTerrainGrid(void);

// Invalidate memo khi callback terrain động đổi ngay trong cùng tick.
// Nếu dùng grid đã bake, phải gọi Wind_RebuildTerrainGrid để cập nhật CPU/GPU.
void Wind_InvalidateTerrainSampleCache(void);

// Lấy độ cao bề mặt địa hình tại (worldX, worldZ) theo lưới grid hoặc queryFn đã liên kết.
// Trả về false nếu không có dữ liệu địa hình tại tọa độ này.
bool Wind_SampleTerrain(float worldX, float worldZ, float *outHeight);

// -----------------------------------------------------------------------------
// Emitters: Kích phát luồng gió cục bộ (Vorticles)
// Trả về index tạm thời trong ordinary pool, hoặc -1 nếu input không hợp lệ.
// Khi đầy, thay phần tử có lifetime còn lại ngắn nhất; index không phải stable handle.
// `strength` là độ lớn vận tốc khí mục tiêu tại tâm (m/s), không phải lực.
// -----------------------------------------------------------------------------

// 1. Luồng gió thẳng có hướng (vệt chém kiếm, đạn lướt, phi đao)
int Wind_SpawnGust(Vector3 pos, Vector3 dir, float radius, float strength, float duration);

// 2. Vụ nổ xung kích tỏa tròn (chưởng nổ, tiếp đất chấn động, dậm chân)
int Wind_SpawnRadialBlast(Vector3 pos, float radius, float strength, float duration);

// 3. Lốc xoáy quanh trục (dòng đối lưu nhiệt ngọn lửa, lốc xoáy)
int Wind_SpawnVortex(Vector3 pos, Vector3 axis, float radius, float strength, float inwardPull, float duration);

// 4. Nhiễu loạn hash-gradient 3D cục bộ (va chạm skill gây xáo trộn dòng khí)
int Wind_SpawnTurbulence(Vector3 pos, float radius, float strength, float noiseScale, float noiseSpeed, float duration);

// -----------------------------------------------------------------------------
// Receivers: Đánh giá vận tốc và gia tốc gió tại một điểm trong không gian
// -----------------------------------------------------------------------------

// Lấy vận tốc khí mục tiêu tức thời (m/s) tại pos, kết hợp Macro Wind,
// Vorticles và Terrain Lift. Vorticle strength cũng dùng đơn vị m/s.
Vector3 Wind_EvaluateVelocity(Vector3 pos, float time);
/* Same bounded ordinary-wind set, without the Motion publication snapshot.
 * Direct field receivers use this channel so Motion flow is applied once.
 * Aggregate Wind and GPU snapshots retain their legacy additive approximation. */
Vector3 Wind_EvaluateBackgroundVelocity(Vector3 pos, float time);
/* Ordinary air for direct physical receivers: reference air
 * density (1.225 kg/m3), dynamic viscosity (1.81e-5 Pa s), and caller-supplied
 * effective gravity (m/s2). Wind supplies velocity, never body acceleration.
 * Excludes Motion publication exactly as BackgroundVelocity does. A receiver
 * may override material/environment values after sampling this default. */
MediumProperties Wind_EvaluateBackgroundMedium(Vector3 pos, float time,
                                               Vector3 gravityMps2);

// Evaluates one Vorticle using the same formula as the aggregate CPU/GPU wind
// field. Receivers that spatially rasterize sources (for example vegetation)
// use this to avoid maintaining a divergent copy of the Vorticle equations.
Vector3 Wind_EvaluateVorticleVelocity(const VorticleData *vorticle,
                                      Vector3 pos, float time);

// Tính gia tốc kéo receiver về vận tốc khí mục tiêu, đơn vị m/s^2.
Vector3 Wind_EvaluateAcceleration(Vector3 pos, float time, Vector3 currentVel);

// Lấy riêng thành phần gió vĩ mô tại pos
Vector3 Wind_GetMacroAt(Vector3 pos, float time);

// Hệ số điều biến vận tốc gió theo độ cao tương đối so với mặt đất (Atmospheric Boundary Layer)
// Trả về: 0.5 tại mặt đất -> 1.0 tại 2.5m -> 1.4 tại 12m+
float Wind_HeightFactor(float hRel);

// -----------------------------------------------------------------------------
// Buffer & Inspection
// -----------------------------------------------------------------------------
/* Motion registry replaces this borrowed snapshot each simulation update.
 * Copies at most 144 primitives; may evict ordinary vorticles with shortest
 * remaining lifetime to preserve the shared MAX_VORTICLES budget. Invalid
 * records become inactive zero records without changing the motion prefix.
 * GetActiveVorticles returns a combined snapshot capped at MAX_VORTICLES,
 * with motion first so small vegetation/GPU upload budgets see active guides.
 * Borrowed pointer; do not retain across mutations/publications.
 * CPU velocity sampling uses that same bounded set. NULL/0 clears it. */
void Wind_SetMotionAirflow(const VorticleData *sources, int count);
const VorticleData* Wind_GetActiveVorticles(int *outCount);
/* Prefix of GetActiveVorticles published by Motion; direct receivers skip it. */
int Wind_GetPublishedMotionAirflowCount(void);
int Wind_GetActiveCount(void);

// -----------------------------------------------------------------------------
// Guiding Wind (Gió Dẫn Đường - Ghost of Tsushima Windicator Engine)
// Kích phát corridor gió định hướng và các Vorticle phụ; không sửa macro config.
// Stop dừng corridor; các Vorticle đã phát vẫn hết hạn theo lifetime riêng.
// -----------------------------------------------------------------------------
void Wind_TriggerGuidingWind(Vector3 playerPos, Vector3 targetPos, float speed, float duration);
void Wind_StopGuidingWind(void);
bool Wind_IsGuidingWindActive(void);
float Wind_GetGuidingWindProgress(void);
WindGuidingGust Wind_GetGuidingWindState(void);

// Tương tác dạt gió cục bộ do chuyển động nhân vật/vung kiếm (Displacement D_displace)
void Wind_AddDisplacement(Vector3 pos, Vector3 velocity, float radius, float duration);

// -----------------------------------------------------------------------------
// Debug Visualization (Gizmo trực quan hóa hướng gió và mảng quả cầu Vorticle)
// -----------------------------------------------------------------------------
void Wind_DrawDebug(Vector3 anchorPos);

#ifdef __cplusplus
}
#endif

#endif // WUXING_WIND_SYSTEM_H
