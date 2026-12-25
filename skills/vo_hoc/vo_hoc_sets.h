#ifndef SKILLS_VO_HOC_SETS_H
#define SKILLS_VO_HOC_SETS_H

#include "skills/vo_hoc/vo_hoc_codex.h"
#include "raylib.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Returns 0 (none), 4 (Tiểu Thành), or 7 (Đại Thành) for the agent's equipped loadout. */
int VoHoc_GetAgentSetTier(int agentId, VoHocSetId setId);

/* Bàn Thạch Bát Cực Quyền: adds `stacks` of Chấn Ấn (element 3).
 * - At 3 stacks: triggers Địa Liệt Đảo Địa (Launch 0.75s, subject to DR), clears
 *   stacks, sets 3s Kháng Chấn.
 * - Tương Sinh (Hỏa -> Thổ): if target has Fire mark (2) or STATUS_BURN, +1 Chấn Ấn.
 * - Tiểu Thành (>= 4 pieces) — Tụ Thạch Thành Sơn: on 3-stack Launch trigger,
 *   grants caster 14 HP Shield (3.0s) and restores 6 Mana (6s ICD).
 * Returns true if Launch triggered. */
bool VoHoc_ApplyEarthMark(int casterId, int targetId, int stacks);

/* Băng Sơn Toái Chưởng finisher hook: consumes all Chấn Ấn on target.
 * - Base: +12% damage multiplier per stack consumed.
 * - Đại Thành (7/7 pieces) — Bất Động Như Sơn: if >= 3 stacks consumed, reduces
 *   Băng Sơn cooldown by 40% (10s ICD) and triggers aftershock (2.5 m/s KB + 8 dmg
 *   in 2.2m radius around impactPos).
 * Writes damage multiplier to *outMult if non-NULL; returns true if Đại Thành
 * aftershock triggered. */
bool VoHoc_OnBangSonConsume(int casterId, int targetId, int bangSonSkillIndex,
                            Vector3 impactPos, float *outMult);

/* Giáng Long Thập Bát Chưởng: adds `stacks` of Long Ấn (element 2, duration 4.5s).
 * - Shares the Wood-to-Fire budget with Hỏa Chước Ấn.
 * - At 3 stacks (Long Uy Bạo Phát): triggers Burn + Dragon Slam ember burst.
 * - Tiểu Thành (>= 4 pieces): refunds 8 Mana and reduces cooldowns by 0.8s (6s ICD). */
bool VoHoc_ApplyDragonMark(int casterId, int targetId, int stacks);

/* Kháng Long Hữu Hối finisher hook: consumes all Long Ấn on target.
 * - Base: +12% damage multiplier per stack consumed (max +36%).
 * - Đại Thành (7/7 pieces): if >= 3 stacks consumed, halves Kháng Long cooldown (10s ICD)
 *   and resets Tiềm Long Vật Dụng cooldown. */
bool VoHoc_OnKhangLongConsume(int casterId, int targetId, int khangLongSkillIndex,
                              int tiemLongSkillIndex, float *outMult);

/* Xích Dương Lưu Tinh Chưởng: adds `stacks` of Dương Chước Ấn (element 2, duration 4.5s).
 * - Tương Sinh (Mộc -> Hỏa): shares Wood-to-Fire mark/Poison feed budget.
 * - At 3 stacks (Nhật Viêm Bạo): triggers 6.0 HP Burn over 3.0s, clears stacks,
 *   sets 3.0s immunity, and bursts solar embers + mini shockwave.
 * - Tiểu Thành (>= 4 pieces) — Phản Lực Dư Nhiệt: refunds 8 Mana and grants +20% Haste
 *   for 2.0s (6s ICD). */
bool VoHoc_ApplySolarMark(int casterId, int targetId, int stacks);

/* Lưu Tinh Giáng Thế Chưởng finisher hook: consumes Dương Chước Ấn on target.
 * - Base: +10% slam multiplier per stack consumed (max +30%).
 * - Đại Thành (7/7 pieces) — Lưu Tinh Liên Hoàn: if >= 3 stacks consumed, cuts
 *   Lưu Tinh cooldown by 45% (10s ICD) and resets Xích Dương Điểm Chưởng cooldown. */
bool VoHoc_OnLuuTinhConsume(int casterId, int targetId, int luuTinhSkillIndex,
                            int diemChuongSkillIndex, float *outMult);

/* Tuyết Vực Kiếm Pháp: adds `stacks` of Tuyết Ấn (element 0, duration 4.5s / 6.0s Tiểu Thành).
 * - Tương Sinh (Kim -> Thủy): if target has Metal mark (4), consumes it for +1 Tuyết Ấn,
 *   -0.8s cooldown reduction on caster, and +15% Haste (1.5s).
 * - At 3 stacks (Sương Phong): triggers Freeze (0.40s, subject to DR), clears stacks,
 *   sets 3.0s Kháng Tuyết Ấn, and spawns frost shatter feedback.
 * - Tiểu Thành (>= 4 pieces) — Sương Hàn Dư Vận: on 3-stack trigger, restores 8 Mana
 *   and grants +20% Haste for 2.0s (6s ICD). */
bool VoHoc_ApplyFrostMark(int casterId, int targetId, int stacks);

/* Thiên Sương Toái Vực finisher hook: consumes all Tuyết Ấn on target.
 * - Base: +12% damage multiplier per stack consumed (max +36%).
 * - Đại Thành (7/7 pieces) — Toái Tuyết Quy Tông: if >= 3 stacks consumed or target is Frozen,
 *   deals +10 Toái Băng bonus damage, cuts Thiên Sương cooldown by 40% (10s ICD), and
 *   resets Sơ Tuyết Điểm Kiếm cooldown. */
float VoHoc_OnThienSuongConsume(int casterId, int targetId, int thienSuongSkillIndex,
                                int soTuyetSkillIndex, float *outMult);

/* Lăng Phong Kiếm Pháp (Hệ Kim): adds `stacks` of Kiếm Ngân (element 4, duration 4.5s / 6.0s Tiểu Thành).
 * - Tương Sinh (Thổ -> Kim): if target has Earth mark (3), consumes it for +1 Kiếm Ngân & +15% Haste.
 * - At 3 stacks (Đoạn Cân): triggers 6.0 HP Bleed over 3.0s, clears stacks, sets 3.0s immunity,
 *   and spawns crisp steel clash sparks.
 * - Tiểu Thành (>= 4 pieces) — Ngự Kiếm Lăng Phong: restores 8 Mana & +20% Haste for 2.0s (6s ICD). */
bool VoHoc_ApplySteelMark(int casterId, int targetId, int stacks);

/* Nhất Kiếm Quang Hàn finisher hook: consumes all Kiếm Ngân on target.
 * - Base: +12% damage multiplier per stack consumed (max +36%).
 * - Đại Thành (7/7 pieces) — Quang Hàn Cửu Châu: if >= 3 stacks consumed, adds +10 execution
 *   damage and cuts Nhất Kiếm Quang Hàn cooldown by 40% (10s ICD). */
float VoHoc_OnQuangHanConsume(int casterId, int targetId, int quangHanSkillIndex, float *outMult);

/* Thập Hoàn Vũ Điệu (Hệ Kim): adds `stacks` of Hoàn Ấn (element 4, duration 4.5s / 6.0s Tiểu Thành).
 * - Tương Sinh (Thổ -> Kim): if target has Earth mark (3), consumes it for +1 Hoàn Ấn & +15% Haste.
 * - At 3 stacks: triggers 6.0 HP Bleed over 3.0s, clears stacks, sets 3.0s immunity, and bursts sparks.
 * - Tiểu Thành (>= 4 pieces) — Liên Hoàn Cộng Hưởng: restores 8 Mana & +20% Haste for 2.0s (6s ICD). */
bool VoHoc_ApplyRingMark(int casterId, int targetId, int stacks);

/* Thập Hoàn Bạo Phá finisher hook: consumes all Hoàn Ấn on target.
 * - Base: +12% damage multiplier per stack consumed (max +36%).
 * - Đại Thành (7/7 pieces) — Thập Hoàn Quy Nhất: if >= 3 stacks consumed, adds +10 resonant
 *   damage and cuts Thập Hoàn Bạo Phá cooldown by 40% (10s ICD). */
float VoHoc_OnBaoPhaConsume(int casterId, int targetId, int baoPhaSkillIndex, float *outMult);

/* Khô Mộc Kiếm Pháp (Hệ Mộc): adds `stacks` of Khô Ấn (element 1, duration 4.5s / 6.0s Tiểu Thành).
 * - Tương Sinh (Thủy -> Mộc): if target has Water mark (0), consumes it for +1 Khô Ấn & +4 Mana.
 * - At 3 stacks (Khô Đằng Trói Hồn): triggers 0.95s Root + 4.5 HP Bleed (3.0s), clears stacks,
 *   sets 3.0s immunity, and scatters a gentle swirl of dry leaves.
 * - Tiểu Thành (>= 4 pieces) — Lạc Diệp Quy Căn: restores 8 Mana & +18% Haste for 2.0s (6s ICD). */
bool VoHoc_ApplyDryWoodMark(int casterId, int targetId, int stacks);

/* Lạc Diệp Trụy Thiên finisher hook: consumes all Khô Ấn on target.
 * - Base: +10% damage multiplier per stack consumed (max +30%).
 * - Đại Thành (7/7 pieces) — Khô Mộc Trụy Thiên: if >= 3 stacks consumed, adds +10 severance
 *   damage and cuts Lạc Diệp Trụy Thiên cooldown by 40% (10s ICD). */
float VoHoc_OnTruyThienConsume(int casterId, int targetId, int truyThienSkillIndex, float *outMult);

#ifdef __cplusplus
}
#endif

#endif /* SKILLS_VO_HOC_SETS_H */
