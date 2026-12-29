# Hàn Băng Chưởng Pháp — animation and contact frames

**Authoring convention.** Create seven separate, non-looping, unarmed actions on the humanoid mixamorig rig. Use 60 fps, beginning at frame 0. The last frame is an inclusive time sample. For example, F36 is 0.60 s, giving 37 samples from F0. Keep the root in place, +Y up and +Z forward in game space. Right and left always refer to the performer's own body. Work at one metre per unit.

Export the named actions into [humanoid_anims.glb](../../assets/characters/animations/humanoid_anims.glb). Keep all existing actions. Each action can ship independently. The [school runtime](../water/han_bang_chuong_phap/han_bang_chuong_phap.c) looks for its `hbcp_*` name at cast time, uses the corresponding martial clip when absent, and samples `mixamorig:RightHand` and `mixamorig:LeftHand` about 6 cm along local +Y (plus `mixamorig:RightFoot` and `mixamorig:LeftFoot` on spinning sweep / aerial slam moves to shed pure-white 8×8 cold-vapor flipbooks and distance-stepped fluttering snowflakes). Keep these joints and their local axes intact. Leave all snow, smoke, ice, camera movement and shake out of the export.

| Action name | Contact | End | Active martial clip and contact phase |
|---|---:|---:|---|
| `hbcp_diem_suong` | F15 · 0.25 s | F36 | `cross_punch` 57% |
| `hbcp_phat_tuyet` | F24 · 0.40 s | F51 | `hk_hkmala_000117_02` 31.5% (1.27 s total) |
| `hbcp_han_luu_song_chuong` | F27 · 0.45 s | F66 | `kf_tai_g_482_2` 46% (0.98 s total) |
| `hbcp_hoi_phong_nhiep_tuyet` | F33 · 0.55 s | F72 | `sweep_kick_a_to_b` 22.5% (2.44 s total) |
| `hbcp_bang_ha_hop_an` | F17 · first press, F54 · seal | F90 | `nghich_long_tran_dia` 57% at palm slam (1.58 s total) |
| `hbcp_bao_nguyet` | F18 · 0.30 s | F45 | `two_hand_spell_casting` 47% |
| `hbcp_tuyet_tan_hoi_xuan` | F39 · 0.65 s | F78 | `standing_2h_cast_spell_01` 68.5% |

The [codex](../water/han_bang_chuong_phap/han_bang_chuong_phap_codex.inl) sets the contact times. The two frost paths begin at 0.28 s, nearest F17. The table uses the [gesture durations and measured clip phases](../water/han_bang_chuong_phap/han_bang_chuong_phap.c). Preserve the contact frames if changing the pose.

## Shared body language

**Choreography convention.** Begin and end in the same soft guard. Left foot leads by half a shoe length, heels about shoulder width apart, rear toes out 25°. Keep 55% of the weight over the rear leg. Left hand floats below the chin, right palm rests under the left elbow. Open the armpits, round the back and let the elbows hang. Fingers lengthen together with a small gap around the thumb. Use the heel of the palm to transmit force. Turn the forearm to change the palm plane, keeping the wrist aligned. Let the eyes arrive before the torso and the sleeve settle after the hand.

Keep a planted sole fixed until the weight leaves it. Pivot on the ball with a lifted heel and track each knee over its toes. Put height changes in the hips and knees. Leave horizontal travel to gameplay. Check the silhouette from high rear three-quarter and side views, especially the air gaps between arms and ribs. The following pose directions are authoring conventions.

## 1. Điểm Sương — a single short palm

- **F0–6.** Exhale and drop the pelvis 4 cm. Let the left hand brush down across the centre as the right elbow folds against the floating ribs. The right palm faces up, fingers aimed along the opponent's sternum. Both soles stay flat.
- **F7–12.** Drive from the rear arch. Unwind the right hip through 18°, let the shoulder follow and skim the right hand under the left wrist. Turn the right palm upright during the last third. Draw the left hand back to the breastbone.
- **F13–15.** Deliver the last 12 cm in three frames. Stop the right palm heel at chest height about 70 cm ahead of the torso, fingers up and elbow still soft. The snow snaps forward into a small puff at the nearest target. Keep the head quiet.
- **F16–36.** Hold the shoulder for two frames. Yield first at the elbow, then at the waist. Let the left palm cover the centre before the right hand settles beneath it. Neither foot steps.

## 2. Phất Tuyết — whipping twin-arm snow sweep (`hk_hkmala_000117_02`, 31.5%)

- **Active martial clip (`hk_hkmala_000117_02`, 3.85 s → 1.27 s at 3.03×):** Coils waist to −127° with a rapid windmill backhand whip (`u=0.11–0.21`), then drives a high-right-to-low-left diagonal palm slash (`RH 10.9 m/s @0.299`, cutting through `u=0.315` at `t=0.40 s`) paired with an extended forward left palm (`Z=+0.83 m`). Both hands shed pure-white 8×8 puff-smoke cold vapor (`smoke_puff_light_8x8`) and distance-stepped fluttering snow across the 3.4 m frontal cone, sweeping a curved white snow-ice crescent with Guided Motion cold mist and a wide swirling arc of drifting snowflakes.
- **Future dedicated `hbcp_phat_tuyet` convention:** F0–10 coil right; F11–24 rising crescent sweep cutting across belt line at F24 (0.40 s); F25–51 relaxed recovery.

## 3. Hàn Lưu Song Chưởng — Taiji cold-current twin palms (`kf_tai_g_482_2`, 46%)

- **Active martial clip (`kf_tai_g_482_2`, 4.93 s → 0.98 s at 5.04×):** Grounded Tai Chi bow-stance double-palm flow. Coils right with a low circular palm scoop (`u=0.24–0.37`), then drives both palms forward at waist height (`u=0.46`, `t=0.45 s`) to launch the 7.5 m white snow-ice lane and a Guided Motion pure-white flipbook cold-air stream. While the wave advances (`0.45–0.95 s`), both palms circle overhead (`handDist=0.19 m @0.65`) and snap forward a second time (`u=0.89`, `t=0.87 s`), driving a finishing white cold-vapor crest and drifting snow wakes along both corridor flanks.
- **Future dedicated `hbcp_han_luu_song_chuong` convention:** F0–11 fold beside waist; F12–27 compress and drive low double push at F27 (0.45 s); F28–66 hold and settle as ice advances to F57.

## 4. Hồi Phong Nhiếp Tuyết — low 360° frost-cyclone sweep (`sweep_kick_a_to_b`, 22.5%)

- **Active martial clip (`sweep_kick_a_to_b`, 5.40 s → 2.44 s at 2.21×):** Drops into a deep crouch (`Hips Y 0.34–0.39 m`) and executes continuous alternating left/right extended-leg 360° ground sweeps (`LF/RF r=0.91 m @10.4 m/s`, palms skimming `Y=0.14–0.24 m`). Both hands and both feet shed pure-white cold-vapor flipbooks and fluttering snowflakes. Inner white snow-ice forms during crouch spin entry; at `u=0.225` (`t=0.55 s`, completion of first full 360° revolution), the vortex pulls enemies inward across 3.8 m, freezes the full 360° permafrost circle, and swirls converging Guided Motion cold mist with layered 360° fluttering snow rings while Cycle 2 spins smoothly back to upright guard (`0.0°` seam).
- **Future dedicated `hbcp_hoi_phong_nhiep_tuyet` convention:** F0–13 sit and turn left 40°; F14–33 reverse scoop and gather inward at F33 (0.55 s); F34–72 recover.

## 5. Băng Hà Hợp Ấn — inverted aerial somersault & earth palm slam (`nghich_long_tran_dia`, 57%)

- **Active martial clip (`nghich_long_tran_dia`, 2.80 s → 1.58 s at 1.77×):** Coils low (`u=0.00–0.11`) and launches skyward (`u=0.11–0.21`); at `t=0.28 s` (`u=0.18`), twin curving white snow-ice paths and Guided Motion cold-vapor streams open and race toward the target (`0.62 s` C9 telegraph) while all four limbs shed pure-white mist and snowflakes through the inverted somersault apex (`Hips Y=2.22 m`, `Spine2 upY=−0.98`, feet `Y=3.01 m`). Plunges downward with the right palm (`21.3 m/s @0.518`) slamming flat onto the earth at `u=0.57` (`t=0.90 s`, `RH Y=0.03 m`), freezing both the caster's palm print and the 3.0 m target permafrost field with dual Guided Motion white cold-vapor bursts and radial fluttering snowflake blooms before rising cleanly from the kneeling hold (`0.0°` seam).
- **Future dedicated `hbcp_bang_ha_hop_an` convention:** F0–17 bow press starting twin paths at F17 (0.28 s); F18–54 rising riverbanks closing into sternum seal at F54 (0.90 s); F55–90 hold and recover.

## 6. Bão Nguyệt — cradle the moon

- **F0–7.** Draw the chin back. Rock onto the rear leg and circle the right forearm under the left, hands open. Keep the lead toes fixed. The shoulder blades spread around the back.
- **F8–18.** Lift the left hand to eyebrow height with palm out. Float the right hand under it at lower rib height, palm up and slightly forward. Round both elbows around a hollow oval a forearm's length ahead of the body. At F18 arrest the oval with a small outward press. The snow turns upright as the cleanse and shield engage.
- **F19–45.** Let the elbows give 5 cm toward the chest, keeping the face visible above the lower hand. Release the high hand first, then fold the low hand back into guard. Keep both heels grounded.

## 7. Tuyết Tan Hồi Xuân — lift and release the thaw

- **F0–16.** Soften both knees and sink 16 cm. Lower the hands past the thighs, palms toward the earth. Turn the palms up at knee height with the wrists trailing the forearms. Look past the leading hand. Cold mist collects at the ankles.
- **F17–32.** Straighten the legs steadily. Lift cupped hands on either side of the ribs, elbows hanging below the wrists. Lead the left hand by two frames, then let the right catch up. Keep the chest open and the heels weighted.
- **F33–39.** Open the arms diagonally outward at temple height, forearms rotating so the palms face away. Fully extend the fingers at F39. The low snow moves outward to allies as healing, mana and movement speed apply.
- **F40–78.** Keep the ribs buoyant while lowering the arms in a wide arc. The fingers soften last. Breathe out, settle into the same left-leading guard and leave the last four frames calm for blending.

## Contact and balance reference

The rows use the action numbers above. Skill IDs are the uppercase action names. The [school definitions](../water/han_bang_chuong_phap/han_bang_chuong_phap_codex.inl) supply the costs, effects and VFX tiers. The [runtime](../water/han_bang_chuong_phap/han_bang_chuong_phap.c) supplies distances, timing and what moves with the caster.

| # | Role and delivery | Tier and height | Effect at contact, level 1 |
|---|---|---|---|
| 1 | Strike, nearest forward target within 2.1 m | 1 · chest | 20 damage, 30% slow for 1⅔ s, one mark |
| 2 | Strike, 3.4 m forward fan | 2 · waist to floor | 18 damage, 30% slow for 2 s, one mark |
| 3 | Strike, 7.5 m travelling wave | 2 · palms to floor | 19 damage, 30% slow for 2 s, one mark per target |
| 4 | Strike, 3.8 m inward pull | 2 · shins to ribs | 19 damage, 2 m pull over 0.36 s, one mark |
| 5 | Strike, ground seal up to 7 m away | 3 · floor | 26 damage and 0.90 s freeze within 3 m |
| 6 | Support, self | 1 · forearms | Cleanse and 26 shield for 3 s |
| 7 | Support, self and allies within 4.5 m | 1 · feet | 17 health, 20 mana, 30% haste for 3 s |

**Marks and set rewards.** [FrostMark](../water/han_bang_chuong_phap/han_bang_chuong_phap.c) uses shared Water marks. Three stacks within 4.5 s trigger 0.40 s freeze with 3 s mark immunity. Each stack costs 14 × 0.40 / 3 = 1.867 UL. Consuming Metal adds one stack, worth at most 8.18% of a marking strike. Unspent Water feeds [Khô Mộc](../vo_hoc/vo_hoc_sets.c) for one extra Khô Ấn and 4 mana.

At four pieces the first mark trigger per cast refunds 2 mana. Seven pieces also grant 2.5 shield for 2 s. With four paying strikes in a rotation, the upper bounds are 4 UL (1.73% of total budget) and 12 UL including the shield (5.19%).

**UL calculation.** [VoHoc_Evaluate](../vo_hoc/vo_hoc_codex.c) computes budget B from mana, cooldown in seconds, range and wind-up. Solo is hit probability times raw UL. Group multiplies solo by Q here. V averages the two. Standalone removes marks. Radar order is attack, defence, control and support. Values are rounded after calculation.

| # | B formula | B | Solo formula | Solo | Group | V | Standalone | Deviation | Q | Radar |
|---|---|---:|---|---:|---:|---:|---:|---:|---:|---|
| 1 | (12 + 3×2.2) × 1.2 × 1 | 22.320 | 0.85 × 26.867 | 22.837 | 22.837 | 22.837 | 21.250 | +2.31% | 1.0 | 7 / 0 / 3 / 0 |
| 2 | (13.5 + 3×4) × 1.2 × 1.05 | 32.130 | 0.85 × 25.867 | 21.987 | 43.973 | 32.980 | 30.600 | +2.65% | 2.0 | 7 / 0 / 3 / 0 |
| 3 | (12.5 + 3×5) × 1 × 1.05 | 28.875 | 0.8 × 26.867 | 21.493 | 38.688 | 30.091 | 28.000 | +4.21% | 1.8 | 7 / 0 / 3 / 0 |
| 4 | (10 + 3×5.8) × 1.2 × 1.05 | 34.524 | 0.85 × 27.867 | 23.687 | 47.373 | 35.530 | 33.150 | +2.91% | 2.0 | 7 / 0 / 3 / 0 |
| 5 | (10 + 3×7.5) × 1 × 1.1 | 35.750 | 0.55 × 38.600 | 21.230 | 50.952 | 36.091 | 36.091 | +0.95% | 2.4 | 7 / 0 / 3 / 0 |
| 6 | (11 + 3×6) × 1 × 1.05 | 30.450 | 1 × 30.800 | 30.800 | 30.800 | 30.800 | 30.800 | +1.15% | 1.0 | 0 / 10 / 0 / 0 |
| 7 | (13 + 3×10) × 1 × 1.1 | 47.300 | 1 × 31.500 | 31.500 | 63.000 | 47.250 | 47.250 | -0.11% | 2.0 | 0 / 5 / 0 / 5 |

| Rule from [Võ Học balance](../../VO_HOC_BALANCE.md) | Check |
|---|---|
| C1 | Deviation ranges from −0.11% to +4.21%. |
| C2 | Lowest standalone ratio is 21.25 / 22.32 = 95.21%. |
| C3 | Expected burst is 0.85 × (20 + 18 + 19) + 0.80 × 19 + 0.55 × 26 = 77.95 HP. |
| C4 | The codex counts one mark freeze plus one seal, 1.30 s total. Longest single freeze is 0.90 s. |
| C5 | Both freezes use the shared [entity freeze and diminishing returns interface](../../entities/entities.h). |
| C6 | Three effects maximum per move. Control accounts for 20.27% of V. |
| C7 | Five Water strikes and two Water supports. |
| C8 | Attack 4.66 and defence 2.39 total 7.05. Control is 2.03 and support 0.92. Mean Q is 1.74, favouring groups. |
| C9 | The seal shows frost paths for 0.90 − 0.28 = 0.62 s before freezing. |
| C10 | Three tier 1, three tier 2 and one tier 3 give 12 points. |
| C11 | The longest ice patch lasts 1.38 s. Buff durations do not prolong body-height visuals. |
| C12 | Each action above describes preparation, transfer and recovery. Water condenses at moving hands and freezes along the force path. |

**Loadout examples.** The following combinations are design suggestions. Entries before the divider are strikes.

| Build | Five strikes / two supports | Trade-off |
|---|---|---|
| Complete | 1, 2, 3, 4, 5 / 6, 7 | Both mark rewards, limited pursuit |
| Water and Wood | 1, 3, 5, Lão Chi Xuyên Tâm, Tảo Diệp Hồi Phong / 6, Thu Phong Bộ | Four Water pieces and mobility, Wood can spend marks before they freeze |
| Three schools | 1, 4, Truy Phong Thích, Toái Không Kiếm Khí, Lão Chi Xuyên Tâm / 7, Khô Đằng Hộ Thân | Metal feeds Water and Water feeds Wood, no four-piece reward |

## Playback checks

Run `han_bang_chuong_phap_combat` after importing each action. It checks the chosen animation and normalized playback position at contact. Use `han_bang_chuong_phap_capture` to review gather, release, impact and recovery. Inspect sole drift, forearm crossings, wrist continuity and the transition back to idle in motion. The [sandbox tests](../../sandbox/auto_test_cases.c) check the clock and bone availability. Pose quality needs visual review.

## Patch Log

| Date | Editor | Section | Source | Tier |
|---|---|---|---|---|
| 2026-12-27 | Codex | Names, contact and playback | han_bang_chuong_phap.c, han_bang_chuong_phap_codex.inl, auto_test_cases.c | Ground-truth |
| 2026-12-27 | Codex | Poses and exports | Hàn Băng Chưởng Pháp choreography | Convention |
| 2026-12-27 | Codex | Contact, balance and examples | vo_hoc_codex.c, vo_hoc_sets.c, school definitions | Calculations and conventions |
| 2026-12-29 | Antigravity | Wired `hk_hkmala_000117_02`, `kf_tai_g_482_2`, `sweep_kick_a_to_b`, `nghich_long_tran_dia`; migrated cold airflow to reusable `VFX_ComposeColdAirflow` primitive (single white `smoke_puff_light_8x8` flipbook, katabatic ground-crawl, curl-fluttering snow, zero raymarch/trails) | humanoid_anims.glb, player_anims.json, vc_cold_airflow.inl, han_bang_chuong_phap.c | Ground-truth |
