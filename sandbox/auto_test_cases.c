#include "sandbox/auto_test_cases.h"

#include "sandbox/auto_test.h"
#include "sandbox/vfx_recorder.h"
#include "skills/skill_manager.h"
#include "skills/skill_helper.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "skills/vo_hoc/vo_hoc_sets.h"
#include "skills/water/tuyet_vuc_kiem_phap/tuyet_vuc_kiem_phap.h"
#include "skills/water/trieu_vu_quyen/trieu_vu_quyen.h"
#include "skills/water/han_bang_chuong_phap/han_bang_chuong_phap.h"
#include "skills/earth/tho_thien_cong_phu/tho_thien_cong_phu.h"
#include "skills/taiji/ngu_hanh_quyen/ngu_hanh_quyen.h"
#include "core/composition/visual_composer.h"
#include "core/liquid/liquid_swe.h"
#include "core/liquid/liquid_impact.h"
#include "core/material/material_system.h"
#include "maps/map_manager.h"
#include "entities/entities.h"
#include "combat/combat.h"
#include "control/control.h"
#include "boss/boss_system.h"
#include "game/game_screen.h"
#include "game/game_rules.h"
#include "game/match_layout.h"
#include "game/quest_datau.h"
#include "open_world/ow_world.h"
#include "open_world/ow_autonav.h"
#include "open_world/ow_cultivation.h"
#include "open_world/ow_npc.h"
#include "open_world/ow_story.h"
#include "open_world/ow_weather.h"
#include "open_world/ow_sandbox_modes.h"
#include "open_world/realms/ow_desert_earth.h"
#include "open_world/realms/ow_song_quao.h"
#include "net/net_prediction.h"
#include "ai/ai.h"
#include "formations/formation_system.h"
#include "net/net.h"
#include "net/net_transport.h"
#include "ui/ui.h"
#include "environment/environment_system.h"
#include "character/character_model.h"
#include "character/modular_character.h"
#include "character/wardrobe_system.h"
#include "character/player_profile.h"
#include "ui/ui_wardrobe.h"
#include "sandbox/sandbox_core.h"
#include "raymath.h"
#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static PlayerEntity *s_player;

static AutoTestResult AutoTest_SmokeStep(int frameInCase, char *outReason, int outReasonSize) {
  (void)frameInCase;
  return AutoTest_ExpectTrue(GetRegisteredSkillCount() > 0,
                             "skill manager has registered skills",
                             outReason, outReasonSize)
             ? AUTOTEST_PASS
             : AUTOTEST_FAIL;
}

// Module 1 DoD (MODULES_ROADMAP.md): team-filtered AoE/buff, mana gate,
// meditate refill, Vô Hệ majority element, real dash. Self-contained: drives
// Entity_Update with its own dt and kills its test agents when done.
static AutoTestResult AutoTest_EntitiesCombatV2Step(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  // Spawn away from the sandbox spawns (nearest: training dummy at (6,0,8))
  // but inside arena radius (center (6,0,4.4), r=18) so neither ring-out nor
  // the 5m team-query radius picks up strangers.
  Vector3 base = { 6.0f, 0.0f, 14.0f };
  int a = Entity_SpawnAgent(base, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  int b = Entity_SpawnAgent((Vector3){ base.x + 1.0f, 0, base.z }, 100.0f, 2, TEAM_ENEMY, ARCH_HERO);
  int c = Entity_SpawnAgent((Vector3){ base.x - 1.0f, 0, base.z }, 100.0f, 1, TEAM_ALLY, ARCH_HERO);
  bool ok = AutoTest_ExpectTrue(a >= 0 && b >= 0 && c >= 0, "spawned 3 team agents", outReason, outReasonSize);

  // Team-filtered AoE damage: ALLY attack hits only the ENEMY.
  Entity_ApplyAoEDamage(base, 5.0f, 10.0f, 0.0f, TEAM_ALLY);
  ok = ok && AutoTest_ExpectFloatNear(Entity_GetAgent(b)->health, 90.0f, 0.01f, "AoE hit enemy", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(Entity_GetAgent(a)->health, 100.0f, 0.01f, "AoE spared ally A", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(Entity_GetAgent(c)->health, 100.0f, 0.01f, "AoE spared ally C", outReason, outReasonSize);

  // Team-filtered buff: only allies get the speed modifier.
  Entity_ApplyAoEBuff(base, 5.0f, 1.5f, 5.0f, TEAM_ALLY);
  ok = ok && AutoTest_ExpectFloatNear(Entity_GetSpeedMult(a), 1.5f, 0.01f, "buff hit ally", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(Entity_GetSpeedMult(b), 1.0f, 0.01f, "buff spared enemy", outReason, outReasonSize);

  // Team query.
  int ids[8];
  ok = ok && AutoTest_ExpectTrue(Entity_GetNearbyTargetsTeam(base, 5.0f, TEAM_ENEMY, ids, 8) == 1,
                                 "team query finds 1 enemy", outReason, outReasonSize);

  // Mana gate: drain then over-spend fails.
  ok = ok && AutoTest_ExpectTrue(Entity_TrySpendMana(a, 100.0f), "spend full mana ok", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(!Entity_TrySpendMana(a, 50.0f), "over-spend fails when drained", outReason, outReasonSize);

  // Meditate: 3s refills the default pool (drive update manually).
  Entity_StartMeditate(a);
  ok = ok && AutoTest_ExpectTrue(Entity_IsMeditating(a), "meditate started", outReason, outReasonSize);
  for (int i = 0; i < 7; i++) Entity_Update(0.5f);
  ok = ok && AutoTest_ExpectTrue(!Entity_IsMeditating(a), "meditate ended after 3s", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(Entity_GetAgent(a)->mana, Entity_GetAgent(a)->maxMana, 0.01f,
                                      "meditate refilled mana", outReason, outReasonSize);

  // Meditate cancels on damage.
  Entity_StartMeditate(b);
  Entity_ApplyDamage(b, 1.0f, (Vector3){ 0 });
  ok = ok && AutoTest_ExpectTrue(!Entity_IsMeditating(b), "damage cancels meditate", outReason, outReasonSize);

  // Vô Hệ: majority element across equipped slots, re-equip flips it.
  Entity_SetEquippedSkill(a, 0, 10, 2); // fire
  Entity_SetEquippedSkill(a, 1, 11, 2); // fire
  Entity_SetEquippedSkill(a, 2, 12, 0); // water
  Entity_SetEquippedSkill(a, 3, 13, 4); // metal
  ok = ok && AutoTest_ExpectTrue(Entity_GetAgent(a)->currentElement == 2, "majority element = fire", outReason, outReasonSize);
  Entity_SetEquippedSkill(a, 1, 14, 0); // swap a fire for water → water majority
  ok = ok && AutoTest_ExpectTrue(Entity_GetAgent(a)->currentElement == 0, "re-equip flips to water", outReason, outReasonSize);

  // Real dash: covers ~speed*0.15s horizontally, gated by cooldown.
  float xBefore = Entity_GetAgent(c)->position.x;
  Entity_Dash(c, (Vector3){ 1.0f, 0.0f, 0.0f }, 10.0f);
  for (int i = 0; i < 6; i++) Entity_Update(0.05f);
  float dashDist = Entity_GetAgent(c)->position.x - xBefore;
  ok = ok && AutoTest_ExpectFloatNear(dashDist, 1.5f, 0.3f, "dash moved ~1.5m", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(Entity_GetAgent(c)->dashCooldown > 0.0f, "dash set cooldown", outReason, outReasonSize);

  // Cleanup: kill test agents so later cases see a clean pool.
  Entity_ApplyDamage(a, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(b, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(c, 1e9f, (Vector3){ 0 });

  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

// Module 2 DoD: active map (DEFAULT_ARENA) exposes its nature zones; point
// queries resolve river/forest/desert vs none.
static AutoTestResult AutoTest_MapZonesStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;
  bool ok = AutoTest_ExpectTrue(Map_GetZoneCount() == 3, "default arena has 3 zones", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(Map_QueryZoneAt((Vector3){ 0.0f, 0, -2.0f }) == NAT_RIVER,
                                 "river zone at its center", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(Map_QueryZoneAt((Vector3){ 14.0f, 0, 10.0f }) == NAT_FOREST,
                                 "forest zone at its center", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(Map_QueryZoneAt((Vector3){ -2.0f, 0, 10.0f }) == NAT_DESERT_ZONE,
                                 "desert zone at its center", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(Map_QueryZoneAt((Vector3){ 6.0f, 0, 4.4f }) == NAT_NONE,
                                 "arena center is zone-free", outReason, outReasonSize);
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

// Module 3 DoD: Thủy–Hỏa head-on clash → Thủy wins with correct events both
// sides; same-team projectiles pass through silently; projectile→agent hit
// applies damage via combat with a CLASH_HIT_AGENT event; 128-collider cap.
static AutoTestResult AutoTest_CombatClashStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  Vector3 base = { 6.0f, 0.0f, -6.0f }; // clear of sandbox spawns + zones
  int ally = Entity_SpawnAgent(base, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  int foe  = Entity_SpawnAgent((Vector3){ base.x + 4.0f, 0, base.z }, 100.0f, 2, TEAM_ENEMY, ARCH_HERO);
  bool ok = AutoTest_ExpectTrue(ally >= 0 && foe >= 0, "spawned clash agents", outReason, outReasonSize);

  // Thủy (ally) vs Hỏa (foe) at the same point → Thủy khắc Hỏa.
  Vector3 mid = { base.x + 2.0f, 0.5f, base.z };
  Combat_SubmitProjectile(ally, ELEM_WATER, mid, 0.3f, 10.0f, 0.0f, 101);
  Combat_SubmitProjectile(foe,  ELEM_FIRE,  mid, 0.3f, 10.0f, 0.0f, 202);
  Combat_Update(1.0f / 60.0f);
  ClashEvent ev[8];
  int n = Combat_PollEvents(ev, 8);
  ok = ok && AutoTest_ExpectTrue(n == 2, "clash produced 2 events", outReason, outReasonSize);
  bool waterWon = false, fireLost = false;
  for (int i = 0; i < n; i++) {
    if (ev[i].skillInstanceId == 101 && ev[i].outcome == CLASH_A_WINS && ev[i].otherElem == ELEM_FIRE) waterWon = true;
    if (ev[i].skillInstanceId == 202 && ev[i].outcome == CLASH_B_WINS && ev[i].otherElem == ELEM_WATER) fireLost = true;
  }
  ok = ok && AutoTest_ExpectTrue(waterWon, "water projectile won", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(fireLost, "fire projectile lost", outReason, outReasonSize);

  // Same team → pass through, no events.
  Combat_SubmitProjectile(ally, ELEM_WATER, mid, 0.3f, 10.0f, 0.0f, 103);
  Combat_SubmitProjectile(ally, ELEM_FIRE,  mid, 0.3f, 10.0f, 0.0f, 104);
  Combat_Update(1.0f / 60.0f);
  ok = ok && AutoTest_ExpectTrue(Combat_PollEvents(ev, 8) == 0, "same-team pass through", outReason, outReasonSize);

  // Projectile → enemy agent: combat applies the damage + emits HIT_AGENT.
  Combat_SubmitProjectile(ally, ELEM_WATER, Entity_GetAgent(foe)->position, 0.3f, 10.0f, 0.0f, 105);
  Combat_Update(1.0f / 60.0f);
  n = Combat_PollEvents(ev, 8);
  ok = ok && AutoTest_ExpectTrue(n == 1 && ev[0].outcome == CLASH_HIT_AGENT && ev[0].otherAgentId == foe,
                                 "agent hit event", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(Entity_GetAgent(foe)->health, 90.0f, 0.01f,
                                      "combat applied projectile damage", outReason, outReasonSize);

  // Capacity: 128 colliders accepted, the 129th dropped.
  bool capOk = true;
  for (int i = 0; i < MAX_COMBAT_PROJECTILES; i++) {
    capOk = capOk && Combat_SubmitProjectile(ally, ELEM_WOOD,
              (Vector3){ base.x + 100.0f + i, 0, base.z }, 0.1f, 1.0f, 0.0f, 300 + i);
  }
  ok = ok && AutoTest_ExpectTrue(capOk, "128 submissions accepted", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(!Combat_SubmitProjectile(ally, ELEM_WOOD, base, 0.1f, 1.0f, 0.0f, 999),
                                 "129th submission rejected", outReason, outReasonSize);
  Combat_Update(1.0f / 60.0f);
  Combat_PollEvents(ev, 8);

  Entity_ApplyDamage(ally, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(foe,  1e9f, (Vector3){ 0 });
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

// Module 4 DoD: intent-driven movement (with speedMult), dash burst,
// meditate start + cancel-on-move, mana-charged skill cast with cooldown.
// Drives Control_Apply directly — ReadIntent needs a real keyboard.
static AutoTestResult AutoTest_ControlStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  Vector3 base = { 0.0f, 0.0f, -4.0f };
  int agent = Entity_SpawnAgent(base, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  bool ok = AutoTest_ExpectTrue(agent >= 0, "spawned control agent", outReason, outReasonSize);
  Control_Init(agent);

  // Movement: 1s at 6.4 m/s (normal run speed).
  PlayerIntent intent = { 0 };
  intent.castSkillSlot = -1;
  intent.moveDir = (Vector2){ 1.0f, 0.0f };
  Control_Apply(&intent, 1.0f);
  ok = ok && AutoTest_ExpectFloatNear(Entity_GetAgent(agent)->position.x, base.x + 6.4f, 0.01f,
                                      "moved 6.4m in 1s", outReason, outReasonSize);

  // speedMult respected: 2x modifier → 12.8m in 1s.
  Entity_AddModifier(agent, 2.0f, 5.0f);
  float xBefore = Entity_GetAgent(agent)->position.x;
  Control_Apply(&intent, 1.0f);
  ok = ok && AutoTest_ExpectFloatNear(Entity_GetAgent(agent)->position.x - xBefore, 12.8f, 0.01f,
                                      "speedMult doubles move speed", outReason, outReasonSize);

  // Meditate starts when idle, breaks on a real move.
  PlayerIntent idle = { 0 };
  idle.castSkillSlot = -1;
  idle.meditate = true;
  Control_Apply(&idle, 1.0f / 60.0f);
  ok = ok && AutoTest_ExpectTrue(Entity_IsMeditating(agent), "meditate via intent", outReason, outReasonSize);
  Control_Apply(&intent, 1.0f / 60.0f); // move again
  ok = ok && AutoTest_ExpectTrue(!Entity_IsMeditating(agent), "moving breaks meditate", outReason, outReasonSize);

  // Dash via intent: burst timer + cooldown armed.
  PlayerIntent dash = { 0 };
  dash.castSkillSlot = -1;
  dash.dash = true;
  dash.moveDir = (Vector2){ 1.0f, 0.0f };
  Control_Apply(&dash, 1.0f / 60.0f);
  ok = ok && AutoTest_ExpectTrue(Entity_GetAgent(agent)->dashTimer > 0.0f, "dash burst armed", outReason, outReasonSize);

  // Cast slot 0: equip a real registered skill, cast at a nearby aim point —
  // mana must drop (CastSkill charges it) and the cooldown must engage.
  ok = ok && AutoTest_ExpectTrue(GetRegisteredSkillCount() > 0, "have a skill to equip", outReason, outReasonSize);
  Entity_SetEquippedSkill(agent, 0, 0, Entity_GetAgent(agent)->currentElement);
  float manaBefore = Entity_GetAgent(agent)->mana;
  PlayerIntent cast = { 0 };
  cast.castSkillSlot = 0;
  cast.aimPoint = (Vector3){ Entity_GetAgent(agent)->position.x + 2.0f, 0.0f,
                             Entity_GetAgent(agent)->position.z };
  Control_Apply(&cast, 1.0f / 60.0f);
  ok = ok && AutoTest_ExpectTrue(Entity_GetAgent(agent)->mana < manaBefore,
                                 "cast charged mana", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(!SkillManager_CanCast(0, agent),
                                 "cast engaged cooldown", outReason, outReasonSize);

  Entity_ApplyDamage(agent, 1e9f, (Vector3){ 0 });
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

// Module 6 DoD: balanced 2 Âm + 2 Dương loadout enters Thái Cực; taiji
// projectiles are immune to elemental counters; Phong deflects enemy
// projectiles + exposes its center for Lôi; Lôi damages through the
// team-aware AoE; mana hitting zero exits the state.
static AutoTestResult AutoTest_TaijiStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  Vector3 base = { 12.0f, 0.0f, -2.0f };
  int a = Entity_SpawnAgent(base, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  int b = Entity_SpawnAgent((Vector3){ base.x + 2.0f, 0, base.z }, 100.0f, 0, TEAM_ENEMY, ARCH_HERO);
  bool ok = AutoTest_ExpectTrue(a >= 0 && b >= 0, "spawned taiji agents", outReason, outReasonSize);

  // 2 Âm (Thủy/Mộc) + 2 Dương (Hỏa/Kim) → Thái Cực.
  Entity_SetEquippedSkill(a, 0, 10, 0); // water (âm)
  Entity_SetEquippedSkill(a, 1, 11, 1); // wood  (âm)
  Entity_SetEquippedSkill(a, 2, 12, 2); // fire  (dương)
  Entity_SetEquippedSkill(a, 3, 13, 4); // metal (dương)
  ok = ok && AutoTest_ExpectTrue(Entity_IsTaijiActive(a), "2am+2duong enters taiji", outReason, outReasonSize);

  // Immunity: taiji FIRE beats non-taiji WATER (matrix says the opposite).
  Vector3 mid = { base.x + 1.0f, 0.5f, base.z };
  Combat_SubmitProjectile(a, ELEM_FIRE,  mid, 0.3f, 10.0f, 0.0f, 401);
  Combat_SubmitProjectile(b, ELEM_WATER, mid, 0.3f, 10.0f, 0.0f, 402);
  Combat_Update(1.0f / 60.0f);
  ClashEvent ev[8];
  int n = Combat_PollEvents(ev, 8);
  bool taijiWon = false;
  for (int i = 0; i < n; i++) {
    if (ev[i].skillInstanceId == 401 && ev[i].outcome == CLASH_A_WINS) taijiWon = true;
  }
  ok = ok && AutoTest_ExpectTrue(taijiWon, "taiji projectile immune to counter", outReason, outReasonSize);

  // Phong deflect: enemy projectile inside the radius dies with a B_WINS
  // event for its owner (deflect is called between submissions and update).
  Combat_SubmitProjectile(b, ELEM_WATER, mid, 0.3f, 10.0f, 0.0f, 403);
  int deflected = Combat_DeflectProjectilesInRadius(mid, 5.0f, a);
  Combat_Update(1.0f / 60.0f);
  n = Combat_PollEvents(ev, 8);
  ok = ok && AutoTest_ExpectTrue(deflected == 1, "phong deflected 1 projectile", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(n == 1 && ev[0].skillInstanceId == 403 && ev[0].outcome == CLASH_B_WINS,
                                 "deflect event reached owner", outReason, outReasonSize);

  // Taiji state remains active while mana > 0 and exits when mana is drained.
  int galaxyIdx = Skill_GetIndexByName("GALAXY_SPIRAL");
  ok = ok && AutoTest_ExpectTrue(galaxyIdx >= 0, "taiji skill registered", outReason, outReasonSize);
  Vector3 vortex = Entity_GetAgent(b)->position;
  ok = ok && AutoTest_ExpectTrue(CastSkill(galaxyIdx, a, base, vortex, (SkillParams){ .level = 1 }),
                                 "galaxy spiral cast went through", outReason, outReasonSize);

  // Dry pool exits the state.
  Entity_TrySpendMana(a, Entity_GetAgent(a)->mana);
  Entity_Update(1.0f / 600.0f);
  ok = ok && AutoTest_ExpectTrue(!Entity_IsTaijiActive(a), "empty mana exits taiji", outReason, outReasonSize);

  Entity_ApplyDamage(a, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(b, 1e9f, (Vector3){ 0 });
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

// Module 7 DoD: full match loop — intro title card spawns the boss and
// enters FIGHTING; boss death → VICTORY; player death → DEFEAT; reset
// re-arms the intro. Zone rule table sanity-checked directly.
static AutoTestResult AutoTest_GameModeStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  Camera3D cam = { .position = { 10, 8, 10 }, .target = { 6, 0, 4.4f },
                   .up = { 0, 1, 0 }, .fovy = 45.0f, .projection = CAMERA_PERSPECTIVE };

  GameScreen_Init(s_player);
  bool ok = AutoTest_ExpectTrue(GameScreen_GetState() == GAME_ARENA_INTRO, "match starts in intro", outReason, outReasonSize);

  // 2s intro at fixed dt → boss spawns, fight begins.
  for (int i = 0; i < 130 && GameScreen_GetState() == GAME_ARENA_INTRO; i++) {
    GameScreen_Update(s_player, &cam, 1.0f / 60.0f);
  }
  ok = ok && AutoTest_ExpectTrue(GameScreen_GetState() == GAME_FIGHTING, "intro leads to fighting", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(Boss_IsAlive(), "boss spawned by intro", outReason, outReasonSize);

  // Boss death → victory.
  Entity_ApplyDamage(Boss_GetAgentId(), 1e9f, (Vector3){ 0 });
  Boss_Update(0.0f);
  GameScreen_Update(s_player, &cam, 1.0f / 60.0f);
  ok = ok && AutoTest_ExpectTrue(GameScreen_GetState() == GAME_VICTORY, "boss death gives victory", outReason, outReasonSize);

  // Fresh match, player death → defeat.
  GameScreen_Init(s_player);
  for (int i = 0; i < 130 && GameScreen_GetState() == GAME_ARENA_INTRO; i++) {
    GameScreen_Update(s_player, &cam, 1.0f / 60.0f);
  }
  Entity_ApplyDamage(s_player->agentId, 1e9f, (Vector3){ 0 });
  GameScreen_Update(s_player, &cam, 1.0f / 60.0f);
  ok = ok && AutoTest_ExpectTrue(GameScreen_GetState() == GAME_DEFEAT, "player death gives defeat", outReason, outReasonSize);

  // Zone rule table (the one place gameplay rules live).
  ok = ok && AutoTest_ExpectFloatNear(GameRules_CooldownMult(0, NAT_RIVER), 0.5f, 0.001f, "thuy in river halves cooldown", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(GameRules_DamageMult(2, NAT_RIVER), 0.5f, 0.001f, "hoa in river halves damage", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(GameRules_GrantsStealth(1, NAT_FOREST), "moc in forest stealths", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(GameRules_CooldownMult(2, NAT_RIVER), 1.0f, 0.001f, "no rule leaves 1.0", outReason, outReasonSize);

  // Reset for a clean pool (respawns the player agent, clears the boss).
  GameScreen_Init(s_player);
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static void AutoTest_ResetArenaToDefault(void); // defined below (uses s_player)

// Step 0 (post-Module-7 hardening): real skills feed the combat registry.
// Casts a real FIRE dragon at an enemy agent and waits for the combat-
// applied hit (skills no longer damage projectiles themselves), and checks
// the match loop equips the default loadout.
static int s_step0Ally = -1, s_step0Foe = -1;
static AutoTestResult AutoTest_SkillRegistryStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase == 0) {
    GameScreen_Init(s_player); // also applies the default loadout
    AutoTest_ResetArenaToDefault();
    const Agent *pa = Entity_GetAgent(s_player->agentId);
    if (!AutoTest_ExpectTrue(pa && pa->equippedSkills[0] >= 0 && pa->equippedSkills[3] >= 0,
                             "default loadout equipped", outReason, outReasonSize)) return AUTOTEST_FAIL;

    s_step0Ally = Entity_SpawnAgent((Vector3){ 0, 0, 0 }, 100.0f, 2, TEAM_ALLY, ARCH_HERO);
    s_step0Foe  = Entity_SpawnAgent((Vector3){ 4.0f, 0, 0 }, 100.0f, 0, TEAM_ENEMY, ARCH_HERO);
    if (!AutoTest_ExpectTrue(s_step0Ally >= 0 && s_step0Foe >= 0, "spawned duel agents", outReason, outReasonSize)) return AUTOTEST_FAIL;

    int fireIdx = Skill_GetIndexByName("INFERNO_SURGE");
    if (!AutoTest_ExpectTrue(fireIdx >= 0, "FIRE registered", outReason, outReasonSize)) return AUTOTEST_FAIL;
    Vector3 from = { 0, 0.5f, 0 };
    if (!AutoTest_ExpectTrue(CastSkill(fireIdx, s_step0Ally, from, (Vector3){ 4.0f, 0.5f, 0 },
                                       (SkillParams){ .level = 1, .quantity = 1, .sizeScale = 1.0f }),
                             "fire cast went through", outReason, outReasonSize)) return AUTOTEST_FAIL;
    return AUTOTEST_RUNNING;
  }

  const Agent *foe = Entity_GetAgent(s_step0Foe);
  if (foe == NULL || foe->health < 100.0f) {
    // Combat registry applied the dragon's hit (or knocked the foe out).
    Entity_ApplyDamage(s_step0Ally, 1e9f, (Vector3){ 0 });
    if (foe) Entity_ApplyDamage(s_step0Foe, 1e9f, (Vector3){ 0 });
    GameScreen_Init(s_player);
    return AUTOTEST_PASS;
  }
  return AUTOTEST_RUNNING; // maxFrames timeout fails the case
}

// The match (game_mode_loop test) pins SONG_QUAO + its ring-out bounds
// and parks the player at the island spawn. Tests that spawn actors at
// DEFAULT_ARENA coordinates must restore that world first, or their agents
// (and the parked player) fall out of the new bounds mid-test.
static void AutoTest_ResetArenaToDefault(void) {
  for (int i = 0; i < MapManager_GetCount(); i++) {
    if (strcmp(MapManager_GetName(i), "DEFAULT_ARENA") == 0) {
      MapManager_SetActiveIndex(i);
      break;
    }
  }
  Entity_SetArenaBounds((Vector3){ 6.0f, 0.0f, 4.4f }, 18.0f);
  s_player->position = (Vector3){ -11.0f, 0.0f, 4.4f }; // sandbox home
  Entity_SetPosition(s_player->agentId, s_player->position);
}

// Module 11 (wire core) DoD: PlayerIntent survives a pack/unpack round trip
// bit-exact; an agent-pool snapshot packs and parses back with matching
// fields; corrupted/mismatched packets are rejected.
static AutoTestResult AutoTest_NetWireStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;
  AutoTest_ResetArenaToDefault(); // snapshot probe spawns at arena coords

  // Intent round trip.
  PlayerIntent in = { 0 };
  in.moveDir = (Vector2){ 0.7071f, -0.7071f };
  in.jump = true; in.meditate = true;
  in.castSkillSlot = 2;
  in.basicAttack = 3; // KICK + 1 — v2 melee field must round-trip
  in.aimPoint = (Vector3){ 6.25f, 0.0f, -3.5f };
  unsigned char buf[64];
  int len = Net_PackIntent(&in, buf, sizeof(buf));
  bool ok = AutoTest_ExpectTrue(len > 0, "intent packed", outReason, outReasonSize);
  PlayerIntent out = { 0 };
  ok = ok && AutoTest_ExpectTrue(Net_UnpackIntent(&out, buf, len), "intent unpacked", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(out.jump && !out.dash && out.meditate && out.castSkillSlot == 2 &&
                                 out.basicAttack == 3,
                                 "intent flags/slot survive", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(out.moveDir.x, in.moveDir.x, 0.0001f, "moveDir survives", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(out.aimPoint.z, in.aimPoint.z, 0.0001f, "aimPoint survives", outReason, outReasonSize);

  // Corruption / version guard.
  buf[2] = (unsigned char)(NET_PROTOCOL_VERSION + 1);
  ok = ok && AutoTest_ExpectTrue(!Net_UnpackIntent(&out, buf, len), "version mismatch rejected", outReason, outReasonSize);

  // Snapshot round trip: a known agent shows up with matching fields.
  int probe = Entity_SpawnAgent((Vector3){ -4.0f, 0.0f, 8.0f }, 77.0f, 4, TEAM_ENEMY, ARCH_MINION);
  ok = ok && AutoTest_ExpectTrue(probe >= 0, "spawned snapshot probe", outReason, outReasonSize);
  static unsigned char snap[16 * 1024];
  int snapLen = Net_PackAgentSnapshot(snap, (int)sizeof(snap));
  ok = ok && AutoTest_ExpectTrue(snapLen > 0, "snapshot packed", outReason, outReasonSize);
  static NetAgentState states[MAX_AGENTS];
  int n = Net_UnpackAgentSnapshot(states, MAX_AGENTS, snap, snapLen);
  ok = ok && AutoTest_ExpectTrue(n > 0, "snapshot unpacked", outReason, outReasonSize);
  bool found = false;
  for (int i = 0; i < n; i++) {
    if (states[i].agentId != (unsigned char)probe) continue;
    found = states[i].team == (unsigned char)TEAM_ENEMY &&
            states[i].archetype == (unsigned char)ARCH_MINION &&
            states[i].element == 4 &&
            fabsf(states[i].health - 77.0f) < 0.001f &&
            fabsf(states[i].position.z - 8.0f) < 0.001f;
  }
  ok = ok && AutoTest_ExpectTrue(found, "probe agent fields survive snapshot", outReason, outReasonSize);

  // Roster round trip (protocol v3 — multi-peer room list).
  NetRosterEntry roster[3] = {
    { 0, 0, 12, NET_ROSTER_OCCUPIED | NET_ROSTER_HOST },
    { 1, 1, 34, NET_ROSTER_OCCUPIED },
    { 5, 0, NET_ROSTER_NONE, NET_ROSTER_OCCUPIED | NET_ROSTER_BOT },
  };
  unsigned char rbuf[64];
  int rlen = Net_PackRoster(roster, 3, rbuf, (int)sizeof(rbuf));
  ok = ok && AutoTest_ExpectTrue(rlen > 0, "roster packed", outReason, outReasonSize);
  NetRosterEntry rout[NET_MAX_PLAYERS];
  int rn = Net_UnpackRoster(rout, NET_MAX_PLAYERS, rbuf, rlen);
  ok = ok && AutoTest_ExpectTrue(rn == 3, "roster unpacked 3 entries", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(rn == 3 &&
                                 rout[0].flags == (NET_ROSTER_OCCUPIED | NET_ROSTER_HOST) &&
                                 rout[1].slot == 1 && rout[1].team == 1 && rout[1].agentId == 34 &&
                                 rout[2].agentId == NET_ROSTER_NONE &&
                                 (rout[2].flags & NET_ROSTER_BOT) != 0,
                                 "roster fields survive", outReason, outReasonSize);
  rbuf[2] = (unsigned char)(NET_PROTOCOL_VERSION + 1);
  ok = ok && AutoTest_ExpectTrue(Net_UnpackRoster(rout, NET_MAX_PLAYERS, rbuf, rlen) < 0,
                                 "roster version mismatch rejected", outReason, outReasonSize);

  // Room management (Đợt A2): a real host endpoint, no peers needed. The
  // roster starts as host-only; bots fill sides; toggling flips teams.
  ok = ok && AutoTest_ExpectTrue(Net_StartHost(7997), "host endpoint up", outReason, outReasonSize);
  int rc = Net_GetRoster(rout, NET_MAX_PLAYERS);
  ok = ok && AutoTest_ExpectTrue(rc == 1 && (rout[0].flags & NET_ROSTER_HOST) &&
                                 rout[0].team == 0,
                                 "fresh room = host only, team 0", outReason, outReasonSize);
  Net_HostAddBot(1);
  Net_HostAddBot(1);
  rc = Net_GetRoster(rout, NET_MAX_PLAYERS);
  ok = ok && AutoTest_ExpectTrue(rc == 3 && (rout[1].flags & NET_ROSTER_BOT) &&
                                 rout[1].team == 1 && rout[2].team == 1,
                                 "two bots on side 1", outReason, outReasonSize);
  Net_HostToggleTeam(1); // bot #1 → side 0
  rc = Net_GetRoster(rout, NET_MAX_PLAYERS);
  int bots0 = 0, bots1 = 0;
  for (int i = 0; i < rc; i++)
    if (rout[i].flags & NET_ROSTER_BOT) { if (rout[i].team == 0) bots0++; else bots1++; }
  ok = ok && AutoTest_ExpectTrue(bots0 == 1 && bots1 == 1, "bot moved sides", outReason, outReasonSize);
  Net_HostToggleTeam(0); // host flips to side 1
  rc = Net_GetRoster(rout, NET_MAX_PLAYERS);
  ok = ok && AutoTest_ExpectTrue(rc == 3 && rout[0].team == 1, "host flipped team", outReason, outReasonSize);
  Net_HostRemoveBot(0);
  Net_HostRemoveBot(1);
  rc = Net_GetRoster(rout, NET_MAX_PLAYERS);
  ok = ok && AutoTest_ExpectTrue(rc == 1, "bots removed", outReason, outReasonSize);
  Net_HostStartMatch();
  ok = ok && AutoTest_ExpectTrue(Net_ConsumeMatchStart(), "start flag arms", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(!Net_ConsumeMatchStart(), "start flag consumed once", outReason, outReasonSize);
  Net_Stop();
  ok = ok && AutoTest_ExpectTrue(Net_GetMode() == NET_MODE_OFF, "net stopped clean", outReason, outReasonSize);

  Entity_ApplyDamage(probe, 1e9f, (Vector3){ 0 });
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

// Đợt A3 DoD: team-battle elimination — the exact count game_screen's
// FIGHTING check reads must hit zero when one side is wiped, and only then.
static AutoTestResult AutoTest_TeamEliminationStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;
  AutoTest_ResetArenaToDefault();

  // Clean slate: retire every leftover ENEMY hero from earlier cases so the
  // baseline is unambiguous (ALLY keeps the sandbox player — counted).
  for (int i = 0; i < MAX_AGENTS; i++) {
    const Agent *a = Entity_GetAgent(i);
    if (a != NULL && a->archetype == ARCH_HERO && a->team == TEAM_ENEMY)
      Entity_ApplyDamage(i, 1e9f, (Vector3){ 0 });
  }
  bool ok = AutoTest_ExpectTrue(GameRules_CountAliveHeroes(TEAM_ENEMY) == 0,
                                "enemy side starts empty", outReason, outReasonSize);

  int allyBase = GameRules_CountAliveHeroes(TEAM_ALLY);
  int a1 = Entity_SpawnAgent((Vector3){ -2.0f, 0, 0 }, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  int a2 = Entity_SpawnAgent((Vector3){ -2.0f, 0, 2.0f }, 100.0f, 1, TEAM_ALLY, ARCH_HERO);
  int e1 = Entity_SpawnAgent((Vector3){  2.0f, 0, 0 }, 100.0f, 2, TEAM_ENEMY, ARCH_HERO);
  int e2 = Entity_SpawnAgent((Vector3){  2.0f, 0, 2.0f }, 100.0f, 3, TEAM_ENEMY, ARCH_HERO);
  ok = ok && AutoTest_ExpectTrue(a1 >= 0 && a2 >= 0 && e1 >= 0 && e2 >= 0,
                                 "spawned 2v2", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(GameRules_CountAliveHeroes(TEAM_ALLY) == allyBase + 2 &&
                                 GameRules_CountAliveHeroes(TEAM_ENEMY) == 2,
                                 "2v2 counted", outReason, outReasonSize);

  Entity_ApplyDamage(e1, 1e9f, (Vector3){ 0 });
  ok = ok && AutoTest_ExpectTrue(GameRules_CountAliveHeroes(TEAM_ENEMY) == 1,
                                 "one enemy down, side still alive", outReason, outReasonSize);
  Entity_ApplyDamage(e2, 1e9f, (Vector3){ 0 });
  ok = ok && AutoTest_ExpectTrue(GameRules_CountAliveHeroes(TEAM_ENEMY) == 0 &&
                                 GameRules_CountAliveHeroes(TEAM_ALLY) == allyBase + 2,
                                 "enemy side wiped -> elimination fires for ALLY",
                                 outReason, outReasonSize);

  Entity_ApplyDamage(a1, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(a2, 1e9f, (Vector3){ 0 });
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

// Đợt A4 DoD: hero-bot brain (spawns, fights, stays on the arena) + the
// handicap table + HP scaling for the short-handed side.
static AutoTestResult AutoTest_HeroBotHandicapStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;
  AutoTest_ResetArenaToDefault();
  AI_ClearHeroBots();

  // Handicap table: identity at 0, per-player steps, capped at 3.
  TeamHandicap h0 = GameRules_HandicapFor(0);
  TeamHandicap h2 = GameRules_HandicapFor(2);
  TeamHandicap h9 = GameRules_HandicapFor(9);
  bool ok = AutoTest_ExpectFloatNear(h0.maxHpMult, 1.0f, 0.001f, "deficit 0 = no buff", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(h2.maxHpMult, 1.30f, 0.001f, "deficit 2 HP mult", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(h9.maxHpMult, 1.45f, 0.001f, "deficit caps at 3", outReason, outReasonSize);

  // HP scaling applies to max + current.
  int probe = Entity_SpawnAgent((Vector3){ 0, 0, 0 }, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  Entity_ScaleMaxHealth(probe, h2.maxHpMult);
  const Agent *pa = Entity_GetAgent(probe);
  ok = ok && AutoTest_ExpectTrue(pa != NULL && fabsf(pa->maxHealth - 130.0f) < 0.01f &&
                                 fabsf(pa->health - 130.0f) < 0.01f,
                                 "HP scaled 100 -> 130", outReason, outReasonSize);

  // Bot brain: spawn one ENEMY bot vs an ALLY target, tick 5 simulated
  // seconds — it must survive, stay inside the ring, and have cast at
  // least once (casting spends mana).
  int bot = AI_SpawnHeroBot((Vector3){ 3.0f, 0, 4.4f }, TEAM_ENEMY);
  ok = ok && AutoTest_ExpectTrue(bot >= 0, "bot spawned", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(AI_GetHeroBotCount(TEAM_ENEMY) == 1, "bot counted", outReason, outReasonSize);
  {
    static const struct { const char *name; int element; } kBotLoad[2] = {
      { "ICE_CRYSTAL_LANCE", 0 }, { "INFERNO_SURGE", 2 },
    };
    for (int slot = 0; slot < 2; slot++) {
      int idx = Skill_GetIndexByName(kBotLoad[slot].name);
      if (idx >= 0) Entity_SetEquippedSkill(bot, slot, idx, kBotLoad[slot].element);
    }
  }
  /* Drain anything an earlier case logged, so the poll after the loop counts
   * only this bot's casts. */
  {
    HeroBotCast drain[16];
    AI_PollHeroCasts(drain, 16);
  }
  for (int i = 0; i < 300; i++) { // ~5s @60fps
    AI_Update(1.0f / 60.0f);
    Entity_Update(1.0f / 60.0f);
    UpdateSkillManager(1.0f / 60.0f, (Vector3){ 0, 0, 0 }, 0.35f);
  }
  const Agent *ba = Entity_GetAgent(bot);
  ok = ok && AutoTest_ExpectTrue(ba != NULL, "bot alive after 5s", outReason, outReasonSize);
  if (ba != NULL) {
    float ex = ba->position.x - 6.0f, ez = ba->position.z - 4.4f;
    ok = ok && AutoTest_ExpectTrue(sqrtf(ex * ex + ez * ez) < 18.0f,
                                   "bot stayed on the arena", outReason, outReasonSize);
    /* Ask the cast LOG, not the mana level. "mana is below max right now" is a
     * state standing in for an event, and the two come apart: mana regenerates
     * at 5/s (entities.c MANA_REGEN_PER_SEC), so over these 5 simulated seconds
     * a bot that casts early is back at full before the check runs and the
     * assertion fails on a bot that did exactly what was asked. Measured 4
     * failures in 6 runs that way; the RNG behind the bot's think cadence only
     * decides WHEN it casts, which is what made it look random. */
    HeroBotCast casts[16];
    int castCount = AI_PollHeroCasts(casts, 16);
    ok = ok && AutoTest_ExpectTrue(castCount > 0,
                                   "bot cast at least once", outReason, outReasonSize);
  }

  // Đợt A5: free-cast mode bypasses the mana gate (client VFX replay) —
  // and turning it off restores the gate.
  {
    int caster = Entity_SpawnAgent((Vector3){ 1.0f, 0, 1.0f }, 100.0f, 2, TEAM_ALLY, ARCH_HERO);
    int fire = Skill_GetIndexByName("INFERNO_SURGE");
    const Agent *ca = Entity_GetAgent(caster);
    if (ca != NULL) Entity_TrySpendMana(caster, ca->mana); // drain exactly
    SkillParams sp = { .level = 1, .quantity = 1, .sizeScale = 1.0f };
    ok = ok && AutoTest_ExpectTrue(fire >= 0 &&
                                   !CastSkill(fire, caster, (Vector3){ 1, 0, 1 }, (Vector3){ 5, 0, 5 }, sp),
                                   "drained caster rejected", outReason, outReasonSize);
    SkillManager_SetFreeCast(true);
    ok = ok && AutoTest_ExpectTrue(CastSkill(fire, caster, (Vector3){ 1, 0, 1 }, (Vector3){ 5, 0, 5 }, sp),
                                   "free-cast bypasses mana gate", outReason, outReasonSize);
    SkillManager_SetFreeCast(false);
    Entity_ApplyDamage(caster, 1e9f, (Vector3){ 0 });
  }

  AI_ClearHeroBots();
  Entity_ApplyDamage(probe, 1e9f, (Vector3){ 0 });
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

// Module 10 DoD: mana-gated deploy, river resonance deepens Hàn Băng's slow
// (0.4 vs 0.6 speedMult), duration expiry frees the slot, pool caps at 4.
static AutoTestResult AutoTest_FormationStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;
  AutoTest_ResetArenaToDefault(); // formation resonance reads DEFAULT_ARENA's river

  Vector3 river = { 0.0f, 0.0f, -2.0f }; // DEFAULT_ARENA river zone center
  int owner = Entity_SpawnAgent((Vector3){ river.x + 1.0f, 0, river.z }, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  int foe   = Entity_SpawnAgent(river, 100.0f, 2, TEAM_ENEMY, ARCH_HERO);
  bool ok = AutoTest_ExpectTrue(owner >= 0 && foe >= 0, "spawned formation actors", outReason, outReasonSize);

  // Mana gate: drain, deploy must fail, nothing sticks.
  Entity_TrySpendMana(owner, 95.0f);
  ok = ok && AutoTest_ExpectTrue(Formation_Deploy(&FORMATION_HAN_BANG_THUY_TUYET, river, owner) < 0,
                                 "deploy rejected on low mana", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(Formation_GetActiveCount() == 0, "no ghost formation", outReason, outReasonSize);

  // Fresh owner: deploy on the river → resonant Hàn Băng (slow 0.4).
  int owner2 = Entity_SpawnAgent((Vector3){ river.x - 1.0f, 0, river.z }, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  int slot = Formation_Deploy(&FORMATION_HAN_BANG_THUY_TUYET, river, owner2);
  ok = ok && AutoTest_ExpectTrue(slot >= 0, "deploy went through", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(Entity_GetAgent(owner2)->mana, 70.0f, 0.1f,
                                      "deploy charged 30 mana", outReason, outReasonSize);
  for (int i = 0; i < 3; i++) Formation_Update(0.4f); // past the 0.5s refresh tick
  ok = ok && AutoTest_ExpectFloatNear(Entity_GetSpeedMult(foe), 0.4f, 0.01f,
                                      "resonant slow (0.4) on enemy in circle", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(Entity_GetSpeedMult(owner2), 1.0f, 0.01f,
                                      "own team not slowed", outReason, outReasonSize);

  // Duration expiry frees the slot.
  for (int i = 0; i < 30; i++) Formation_Update(0.5f); // 15s >> 10s duration
  ok = ok && AutoTest_ExpectTrue(Formation_GetActiveCount() == 0, "formation expired", outReason, outReasonSize);

  // Pool cap: 4 deploys fit (2 owners × 2 × 30 mana), the 5th is rejected.
  int owner3 = Entity_SpawnAgent((Vector3){ river.x, 0, river.z + 1.0f }, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  bool four = true;
  four = four && Formation_Deploy(&FORMATION_HAN_BANG_THUY_TUYET, river, owner2) >= 0;
  four = four && Formation_Deploy(&FORMATION_HAN_BANG_THUY_TUYET, river, owner2) >= 0;
  four = four && Formation_Deploy(&FORMATION_CUU_THIEN_LOI_DONG, river, owner3) >= 0;
  four = four && Formation_Deploy(&FORMATION_HAN_BANG_THUY_TUYET, river, owner3) >= 0;
  ok = ok && AutoTest_ExpectTrue(four, "4 deploys fill the pool", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(Formation_Deploy(&FORMATION_HAN_BANG_THUY_TUYET, river, owner3) < 0,
                                 "5th deploy rejected (pool full)", outReason, outReasonSize);
  for (int i = 0; i < 30; i++) Formation_Update(0.5f); // let them all expire

  Entity_ApplyDamage(owner, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(owner2, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(owner3, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(foe, 1e9f, (Vector3){ 0 });
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

// Module 9 DoD: auto-target prefers an incoming enemy projectile (đối-đòn)
// over the boss, falls back to the boss, and reports no target when neither
// exists.
static AutoTestResult AutoTest_AutoTargetStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;
  AutoTest_ResetArenaToDefault();

  Vector3 base = { 6.0f, 0.0f, -4.0f };
  int ally = Entity_SpawnAgent(base, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  int foe  = Entity_SpawnAgent((Vector3){ base.x, 0, base.z - 3.0f }, 100.0f, 2, TEAM_ENEMY, ARCH_HERO);
  int bossId = Boss_Spawn(&BOSS_HAC_DIEN_TON_GIA, (Vector3){ base.x, 0, base.z - 6.0f }, TEAM_ENEMY);
  bool ok = AutoTest_ExpectTrue(ally >= 0 && foe >= 0 && bossId >= 0, "spawned aim actors", outReason, outReasonSize);

  // Priority 2 first: no projectiles in flight → aim at the boss core.
  Combat_Update(1.0f / 60.0f); // empty resolve — clears the projectile snapshot
  bool has = false;
  Vector3 aim = UI_GetAutoAimPoint(ally, &has);
  ok = ok && AutoTest_ExpectTrue(has, "boss targeted when no projectile", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(aim.z, base.z - 6.0f, 0.01f, "aim at boss position", outReason, outReasonSize);

  // Priority 1: an enemy projectile in flight (5m away, boss is 6m) wins.
  Combat_SubmitProjectile(foe, ELEM_FIRE, (Vector3){ base.x + 5.0f, 0.5f, base.z }, 0.3f, 10.0f, 0.0f, 901);
  Combat_Update(1.0f / 60.0f); // snapshot now holds the projectile
  aim = UI_GetAutoAimPoint(ally, &has);
  ok = ok && AutoTest_ExpectTrue(has, "projectile targeted", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(aim.x, base.x + 5.0f, 0.01f, "aim at projectile over boss", outReason, outReasonSize);

  // No boss, no projectile → no target.
  Entity_ApplyDamage(bossId, 1e9f, (Vector3){ 0 });
  Boss_Update(0.0f);
  Combat_Update(1.0f / 60.0f); // empty resolve clears the snapshot again
  UI_GetAutoAimPoint(ally, &has);
  ok = ok && AutoTest_ExpectTrue(!has, "no target when field is clear", outReason, outReasonSize);

  Entity_ApplyDamage(ally, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(foe, 1e9f, (Vector3){ 0 });
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

// Module 8 DoD: minion waves spawn around a boss inheriting team/element,
// march toward the opposing boss, self-destruct with team-aware AoE + a
// poll event, and the pool absorbs a 40-minion wave.
static AutoTestResult AutoTest_MinionAIStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;
  AutoTest_ResetArenaToDefault();

  // Two "boss" pole agents inside the arena, 4m apart.
  Vector3 allyPole = { -2.0f, 0.0f, -6.0f };
  Vector3 foePole  = { -6.0f, 0.0f, -6.0f };
  int allyBoss = Entity_SpawnAgent(allyPole, 200.0f, 1, TEAM_ALLY, ARCH_BOSS);
  int foeBoss  = Entity_SpawnAgent(foePole, 200.0f, 2, TEAM_ENEMY, ARCH_BOSS);
  bool ok = AutoTest_ExpectTrue(allyBoss >= 0 && foeBoss >= 0, "spawned pole bosses", outReason, outReasonSize);

  // Wave inherits the ally boss's team + element.
  int spawned = AI_SpawnMinionWave(allyBoss, 4);
  ok = ok && AutoTest_ExpectTrue(spawned == 4, "wave of 4 spawned", outReason, outReasonSize);
  int ids[16];
  int minionCount = 0;
  int n = Entity_GetNearbyTargetsTeam(allyPole, 3.0f, TEAM_ALLY, ids, 16);
  for (int i = 0; i < n; i++) {
    const Agent *a = Entity_GetAgent(ids[i]);
    if (a && a->archetype == ARCH_MINION) {
      minionCount++;
      ok = ok && AutoTest_ExpectTrue(a->currentElement == 1, "minion inherits element", outReason, outReasonSize);
    }
  }
  ok = ok && AutoTest_ExpectTrue(minionCount == 4, "minions near their boss", outReason, outReasonSize);

  // March + detonation: drive AI_Update; minions cover ~4m at 2 m/s and
  // blow up on the enemy boss. Collect explosion events as we go (the main
  // loop's own poll runs earlier in the frame, so these are ours).
  float foeHpBefore = Entity_GetAgent(foeBoss)->health;
  int booms = 0;
  MinionExplosion ev[8];
  for (int step = 0; step < 60; step++) {
    AI_Update(0.1f);
    booms += AI_PollExplosions(ev, 8);
  }
  ok = ok && AutoTest_ExpectTrue(booms >= 1, "explosion events emitted", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(Entity_GetAgent(foeBoss)->health < foeHpBefore,
                                 "explosions damaged enemy boss", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectFloatNear(Entity_GetAgent(allyBoss)->health, 200.0f, 0.01f,
                                      "friendly boss untouched", outReason, outReasonSize);

  // Capacity: a 40-minion wave fits the shared pool.
  ok = ok && AutoTest_ExpectTrue(AI_SpawnMinionWave(allyBoss, 40) == 40, "40-minion wave", outReason, outReasonSize);

  // Cleanup: kill every remaining test agent (minions included).
  for (int i = 0; i < MAX_AGENTS; i++) {
    const Agent *a = Entity_GetAgent(i);
    if (!a) continue;
    if (a->archetype == ARCH_MINION || i == allyBoss || i == foeBoss) {
      Entity_ApplyDamage(i, 1e9f, (Vector3){ 0 });
    }
  }
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

// Module 5 DoD: boss spawns as ARCH_BOSS pool agent, phase follows %HP with
// biến hệ (element change = visual cue source), AI cast fires through the
// skill manager at a nearby opposing-team target, death via the normal
// entities damage path ends the fight.
static AutoTestResult AutoTest_BossStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  Vector3 pos = { -6.0f, 0.0f, -4.0f }; // inside arena, clear of other cases
  int bossId = Boss_Spawn(&BOSS_HAC_DIEN_TON_GIA, pos, TEAM_ENEMY);
  bool ok = AutoTest_ExpectTrue(bossId >= 0, "boss spawned", outReason, outReasonSize);
  const Agent *boss = Entity_GetAgent(bossId);
  ok = ok && AutoTest_ExpectTrue(boss && boss->archetype == ARCH_BOSS, "boss archetype", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(boss && boss->currentElement == 0, "phase 0 element = water", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(Boss_GetPhase() == 0, "starts in phase 0", outReason, outReasonSize);

  // A player-side target in range so the AI has someone to shoot.
  int hero = Entity_SpawnAgent((Vector3){ pos.x + 5.0f, 0, pos.z }, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  ok = ok && AutoTest_ExpectTrue(hero >= 0, "spawned boss target", outReason, outReasonSize);

  // Phase transitions follow %HP (400 max: 75% at 300, 50% at 200).
  Entity_ApplyDamage(bossId, 150.0f, (Vector3){ 0 }); // 62.5%
  Boss_Update(1.0f / 60.0f);
  ok = ok && AutoTest_ExpectTrue(Boss_GetPhase() == 1, "phase 1 at 62.5% HP", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(Entity_GetAgent(bossId)->currentElement == 2, "biến hệ to fire", outReason, outReasonSize);

  Entity_ApplyDamage(bossId, 100.0f, (Vector3){ 0 }); // 37.5%
  Boss_Update(1.0f / 60.0f);
  ok = ok && AutoTest_ExpectTrue(Boss_GetPhase() == 2, "phase 2 at 37.5% HP", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(Entity_GetAgent(bossId)->currentElement == 3, "biến hệ to earth", outReason, outReasonSize);

  // AI cast: STONE_PRISON (phase 2 skill) cooldown must be engaged after an
  // update tick with a target in range — i.e. the boss actually cast.
  int phaseSkill = Skill_GetIndexByName("EARTH_PILLAR_PRISON");
  ok = ok && AutoTest_ExpectTrue(phaseSkill >= 0, "phase skill registered", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(!SkillManager_CanCast(phaseSkill, bossId), "boss cast engaged cooldown", outReason, outReasonSize);

  // Death through the normal entities path ends the fight.
  Entity_ApplyDamage(bossId, 1e9f, (Vector3){ 0 });
  Boss_Update(1.0f / 60.0f);
  ok = ok && AutoTest_ExpectTrue(!Boss_IsAlive() && Boss_GetPhase() == -1, "boss death ends fight", outReason, outReasonSize);

  Entity_ApplyDamage(hero, 1e9f, (Vector3){ 0 });

  // Test Boss Mộc Linh (3D skeletal animated boss)
  int mocId = Boss_Spawn(&BOSS_MOC_LINH, pos, TEAM_ENEMY);
  ok = ok && AutoTest_ExpectTrue(mocId >= 0, "moc linh spawned", outReason, outReasonSize);
  ok = ok && AutoTest_ExpectTrue(Boss_GetPhase() == 0, "moc linh starts in phase 0", outReason, outReasonSize);
  Boss_Draw(); // Tests drawVisual, 3D model loading and animation evaluation
  Entity_ApplyDamage(mocId, 1e9f, (Vector3){ 0 });
  Boss_Update(1.0f / 60.0f);
  ok = ok && AutoTest_ExpectTrue(!Boss_IsAlive() && Boss_GetPhase() == -1, "moc linh death ends fight", outReason, outReasonSize);

  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}
// M3 guard — the INSTANCED shader permutation, on a real graphics context.
//
// This is the one thing core/tests/shader_permutation_test.c cannot answer: it
// checks the seam textually, but whether the variant COMPILES and LINKS needs a
// device. No VFX-test fixture reaches these programs (sandbox's harness takes
// one primary API per .inl, and water/ice_crystal.inl's is VFX_ComposeIceCrystal
// rather than the instanced VFX_DrawIceCrystalBurst beside it), so without this
// case the instanced path is first exercised by a player casting Glacial Cannon.
//
// The decisive check is the attribute, not the link. `in mat4 instanceTransform`
// must exist in the instanced program and must NOT exist in the other one —
// reading it unbound on a plain DrawMesh is undefined behaviour across drivers,
// and that is the entire reason this is a compile-time define rather than a
// runtime branch. rlvk resolves the name through its canonical attribute table
// (RLVK_ATTRIB_INSTANCE_TX), so a -1 here really does mean "not declared".
static AutoTestResult AutoTest_ShaderPermutationStep(int frameInCase, char *outReason, int outReasonSize) {
  (void)frameInCase;

  EffectMaterial            effect;   Material_LoadCustom(&effect, NULL);
  EffectMaterialInstanced   effectI;  EffectMaterialInstanced_Load(&effectI, NULL);
  CrystalMaterial           crystal;  CrystalMaterial_Load(&crystal, NULL);
  CrystalMaterialInstanced  crystalI; CrystalMaterialInstanced_Load(&crystalI, NULL);

  bool ok = true;

  ok &= AutoTest_ExpectTrue(effectI.shader.id != 0 && effectI.shader.locs != NULL,
                            "instanced effect_material program compiled and linked",
                            outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(crystalI.shader.id != 0 && crystalI.shader.locs != NULL,
                            "instanced crystal program compiled and linked",
                            outReason, outReasonSize);

  // Same .vs/.fs pair, different defines => different programs. If the cache
  // keyed on paths alone it would hand back the non-instanced program here, and
  // every instanced draw would read a matModel that is not per-instance.
  ok &= AutoTest_ExpectTrue(effectI.shader.id != effect.shader.id,
                            "shader cache keys on the defines (effect_material)",
                            outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(crystalI.shader.id != crystal.shader.id,
                            "shader cache keys on the defines (crystal)",
                            outReason, outReasonSize);

  ok &= AutoTest_ExpectTrue(GetShaderLocationAttrib(effectI.shader, "instanceTransform") >= 0,
                            "instanced effect variant declares instanceTransform",
                            outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(GetShaderLocationAttrib(effect.shader, "instanceTransform") < 0,
                            "non-instanced effect variant does NOT declare it",
                            outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(GetShaderLocationAttrib(crystalI.shader, "instanceTransform") >= 0,
                            "instanced crystal variant declares instanceTransform",
                            outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(GetShaderLocationAttrib(crystal.shader, "instanceTransform") < 0,
                            "non-instanced crystal variant does NOT declare it",
                            outReason, outReasonSize);

  // And the parameter table resolved against the real program: a table that
  // silently matched nothing would leave every material at shader defaults,
  // which renders as something rather than as an error.
  int resolved = 0;
  for (int i = 0; i < crystalI.layoutCount; i++)
    if (crystalI.locs[i] >= 0) resolved++;
  ok &= AutoTest_ExpectTrue(crystalI.layoutCount > 0 && resolved >= 8,
                            "the crystal parameter table resolved against the instanced program",
                            outReason, outReasonSize);

  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_AtmosphereFogStep(int frameInCase, char *outReason, int outReasonSize)
{
  if (frameInCase > 0) return AUTOTEST_PASS;

  bool ok = true;

  // 1. Verify default AtmosphereProfile
  AtmosphereProfile defaultAtmos = Environment_GetAtmosphereProfile();
  ok &= AutoTest_ExpectTrue(defaultAtmos.optics.rayleighLMS.x > 0.005f,
                            "default Rayleigh LMS X is valid", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(defaultAtmos.optics.multipleScatteringAmp > 1.5f,
                            "default Multiple Scattering boost is > 1.5 (tuned for map)", outReason, outReasonSize);

  // 2. Test 2-way synchronization between legacy EnvFogConfig and new AtmosphereProfile
  EnvFogConfig originalFog = Environment_GetFogConfig();

  EnvFogConfig customFog = {
      .color = (Color){ 45, 55, 65, 255 },
      .start = 150.0f,
      .end = 850.0f,
      .density = 0.008f,
      .enabled = true
  };
  Environment_SetFogConfig(customFog);

  AtmosphereProfile syncedAtmos = Environment_GetAtmosphereProfile();
  ok &= AutoTest_ExpectTrue(syncedAtmos.color.r == 45 && syncedAtmos.color.g == 55,
                            "Atmosphere color synced from EnvFogConfig", outReason, outReasonSize);
  ok &= AutoTest_ExpectFloatNear(syncedAtmos.start, 150.0f, 0.01f,
                                 "Atmosphere start distance synced", outReason, outReasonSize);
  ok &= AutoTest_ExpectFloatNear(syncedAtmos.density.baseDensity, 0.008f, 0.0001f,
                                 "Atmosphere base density synced", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(syncedAtmos.enabled == true,
                            "Atmosphere enabled flag synced", outReason, outReasonSize);

  // 3. Test LocalFogVolume lifecycle and pool constraints
  FogVolume_ClearAll();
  ok &= AutoTest_ExpectTrue(FogVolume_GetActiveCount() == 0,
                            "FogVolume_ClearAll emptied pool", outReason, outReasonSize);

  LocalFogVolume permVol = {0};
  permVol.shape = FOG_SHAPE_SPHERE;
  permVol.position = (Vector3){ 10.0f, 0.0f, 10.0f };
  permVol.extents = (Vector3){ 15.0f, 15.0f, 15.0f };
  permVol.color = (Color){ 200, 220, 255, 255 };
  permVol.density = 0.5f;
  permVol.edgeSoftness = 0.8f;
  permVol.maxLifetime = 0.0f;
  int idPermanent = FogVolume_Create(&permVol);
  int idTransient = FogVolume_SpawnTransient((Vector3){ 0.0f, 0.0f, 0.0f }, 8.0f, (Color){ 100, 255, 100, 255 }, 0.8f, 0.5f);     // 0.5s lifetime
  ok &= AutoTest_ExpectTrue(idPermanent > 0 && idTransient > 0,
                            "Created 2 fog volumes with positive IDs", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(FogVolume_GetActiveCount() == 2,
                            "Fog volume active count is 2", outReason, outReasonSize);

  const LocalFogVolume *vPerm = FogVolume_GetById(idPermanent);
  ok &= AutoTest_ExpectTrue(vPerm != NULL && vPerm->density == 0.5f,
                            "Retrieved permanent fog volume correctly", outReason, outReasonSize);

  // Simulate 1.0s passing — transient volume should expire, permanent volume should remain
  Environment_Update(1.0f);
  ok &= AutoTest_ExpectTrue(FogVolume_GetActiveCount() == 1,
                            "Transient fog volume expired after lifetime", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(FogVolume_GetById(idTransient) == NULL,
                            "Expired volume lookup returns NULL", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(FogVolume_GetById(idPermanent) != NULL,
                            "Permanent volume still alive", outReason, outReasonSize);

  // Clean up
  FogVolume_Destroy(idPermanent);
  ok &= AutoTest_ExpectTrue(FogVolume_GetActiveCount() == 0,
                            "Destroyed remaining fog volume", outReason, outReasonSize);

  // Restore original fog config
  Environment_SetFogConfig(originalFog);

  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_CharacterAnimSystemStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  bool ok = true;
  ok &= AutoTest_ExpectTrue(CharacterModel_IsLoaded(), "CharacterModel is loaded", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(CharacterModel_GetTotalAnimCount() >= 13, "Total animation count >= 13", outReason, outReasonSize);

  // Check multi-variant slots
  int slashVariants = CharacterModel_GetVariantCount(CHAR_ANIM_SWORD_SLASH);
  ok &= AutoTest_ExpectTrue(slashVariants >= 2, "SWORD_SLASH has multiple variants", outReason, outReasonSize);

  int jumpDownVariants = CharacterModel_GetVariantCount(CHAR_ANIM_JUMP_DOWN);
  ok &= AutoTest_ExpectTrue(jumpDownVariants >= 1, "JUMP_DOWN slot has matched clip", outReason, outReasonSize);

  // Verify core locomotion slots map to true idle/run/sword_idle clips (never dance/flip/sheathe loops)
  int idleIdx = CharacterModel_GetSlotAnimIndex(CHAR_ANIM_IDLE, 0);
  int runIdx = CharacterModel_GetSlotAnimIndex(CHAR_ANIM_RUN, 0);
  int swordIdleIdx = CharacterModel_GetSlotAnimIndex(CHAR_ANIM_SWORD_IDLE, 0);
  int swordWalkIdx = CharacterModel_GetSlotAnimIndex(CHAR_ANIM_SWORD_WALK, 0);
  int swordRunIdx = CharacterModel_GetSlotAnimIndex(CHAR_ANIM_SWORD_RUN, 0);
  int fallIdx = CharacterModel_GetSlotAnimIndex(CHAR_ANIM_FALL, 0);
  ok &= AutoTest_ExpectTrue(idleIdx >= 0 && strcmp(CharacterModel_GetAnimName(idleIdx), "idle") == 0,
                            "CHAR_ANIM_IDLE variant 0 is 'idle'", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(runIdx >= 0 && strcmp(CharacterModel_GetAnimName(runIdx), "running") == 0,
                            "CHAR_ANIM_RUN variant 0 is 'running'", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(swordIdleIdx >= 0 && strcmp(CharacterModel_GetAnimName(swordIdleIdx), "idle") == 0,
                            "CHAR_ANIM_SWORD_IDLE variant 0 is 'idle'", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(swordWalkIdx >= 0 && strcmp(CharacterModel_GetAnimName(swordWalkIdx), "walking") == 0,
                            "CHAR_ANIM_SWORD_WALK variant 0 is 'walking'", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(swordRunIdx >= 0 && strcmp(CharacterModel_GetAnimName(swordRunIdx), "running") == 0,
                            "CHAR_ANIM_SWORD_RUN variant 0 is 'running'", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(fallIdx >= 0 && strcmp(CharacterModel_GetAnimName(fallIdx), "falling_idle") == 0,
                            "CHAR_ANIM_FALL variant 0 is 'falling_idle'", outReason, outReasonSize);

  // Test state transitions & trigger by name
  CharacterAnimState testState;
  CharacterModel_ResetState(&testState);
  ok &= AutoTest_ExpectTrue(testState.currentSlot == CHAR_ANIM_IDLE, "ResetState sets IDLE", outReason, outReasonSize);

  CharacterModel_TriggerVariant(&testState, CHAR_ANIM_SWORD_SLASH, 1);
  ok &= AutoTest_ExpectTrue(testState.oneShotActive, "TriggerVariant activates oneShot", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(testState.activeVariant == 1, "TriggerVariant sets variant 1", outReason, outReasonSize);

  bool triggered = CharacterModel_TriggerByName(&testState, "jumping_down", 0.0f);
  ok &= AutoTest_ExpectTrue(triggered, "TriggerByName finds and triggers jumping_down", outReason, outReasonSize);

  // Verify every skill/combo clip name and canonical alias resolves in humanoid_anims.glb
  static const char *kRequiredClips[] = {
      "withdrawing_sword",
      "sheath_sword_1",
      "stable_sword_outward_slash",
      "sword_and_shield_slash",
      "sword_and_shield_slash_2",
      "great_sword_impact",
      "thrust_slash",
      "sword_and_shield_casting",
      "standing_1h_cast_spell_01",
      "taiji_cloud_hands",
      "hell_slammer_a",
      "crouch_idle",
      "mutant_jump_attack",
      "mutant_roaring",
      "crane_wing_strike",
      "flying_kick",
      "fist_fight_a",
      "receive_stomach_uppercut",
      "sword_horizontal_cleave",
      "sword_diagonal_backhand",
      "sword_lunge_thrust",
      "sword_parry_guard"
  };
  for (int i = 0; i < (int)(sizeof(kRequiredClips) / sizeof(kRequiredClips[0])); i++) {
    int idx = CharacterModel_FindAnimIndex(kRequiredClips[i]);
    if (idx < 0) {
      snprintf(outReason, (size_t)outReasonSize, "Missing clip in humanoid_anims.glb: %s", kRequiredClips[i]);
      ok = false;
      break;
    }
  }

  // Verify 4-beat combo, hit-apex resolution, cancel window, and active parry
  Entity_Init();
  int hero = Entity_SpawnAgent((Vector3){0.0f, 0.0f, 0.0f}, 200.0f, 3 /* ELEMENT_METAL */, TEAM_ALLY, ARCH_HERO);
  int dummy = Entity_SpawnAgent((Vector3){0.0f, 0.0f, 1.5f}, 200.0f, 1 /* ELEMENT_WOOD */, TEAM_ENEMY, ARCH_MINION);
  ok &= AutoTest_ExpectTrue(hero >= 0 && dummy >= 0, "Spawned hero and dummy for combo test", outReason, outReasonSize);

  if (hero >= 0 && dummy >= 0) {
    float swingSec = 0.0f;
    Vector3 tgtPos = {0};
    int beat0 = Entity_StartBasicAttackCombo(hero, (Vector3){0.0f, 0.0f, 1.0f}, &tgtPos, &swingSec);
    ok &= AutoTest_ExpectTrue(beat0 == 0 && swingSec > 0.0f, "Beat 0 starts with positive swing duration", outReason, outReasonSize);

    // Step past hit apex (0.12s) into cancel window (0.28s duration)
    BasicAttackHitEvent hits[4];
    int totalHits = 0;
    for (int step = 0; step < 4; step++) {
      Entity_Update(0.05f);
      totalHits += Entity_PollBasicAttackHits(hits + totalHits, 4 - totalHits);
    }
    ok &= AutoTest_ExpectTrue(totalHits >= 1 && hits[0].targetId == dummy && hits[0].beat == 0,
                              "Beat 0 resolved hit at apex", outReason, outReasonSize);
    ok &= AutoTest_ExpectTrue(Entity_IsInCancelWindow(hero), "Cancel window active during combo recovery", outReason, outReasonSize);
    const Agent *dummyAgent = Entity_GetAgent(dummy);
    ok &= AutoTest_ExpectTrue(dummyAgent && dummyAgent->health < 200.0f,
                              "Dummy took damage from beat 0 apex", outReason, outReasonSize);

    // Step past cadence (0.28s) and chain beats 1 -> 2 -> 3
    for (int step = 0; step < 4; step++) {
      Entity_Update(0.05f);
    }
    int beat1 = Entity_StartBasicAttackCombo(hero, (Vector3){0.0f, 0.0f, 1.0f}, NULL, NULL);
    ok &= AutoTest_ExpectTrue(beat1 == 1, "Combo chained to beat 1", outReason, outReasonSize);
    for (int step = 0; step < 8; step++) Entity_Update(0.05f);
    Entity_PollBasicAttackHits(hits, 4);

    int beat2 = Entity_StartBasicAttackCombo(hero, (Vector3){0.0f, 0.0f, 1.0f}, NULL, NULL);
    for (int step = 0; step < 8; step++) Entity_Update(0.05f);
    Entity_PollBasicAttackHits(hits, 4);

    int beat3 = Entity_StartBasicAttackCombo(hero, (Vector3){0.0f, 0.0f, 1.0f}, NULL, NULL);
    ok &= AutoTest_ExpectTrue(beat2 == 2 && beat3 == 3, "Combo chained through beats 2 and 3", outReason, outReasonSize);
    for (int step = 0; step < 10; step++) Entity_Update(0.05f);
    Entity_PollBasicAttackHits(hits, 4);

    // Active Parry/Deflect window
    bool parryStarted = Entity_StartParry(hero);
    ok &= AutoTest_ExpectTrue(parryStarted && Entity_IsParrying(hero),
                              "Entity_StartParry activates parry window", outReason, outReasonSize);
  }
  Entity_Init();

  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_ModularCharacterSystemStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  bool ok = true;
  ModularSystem_Init();

  // Test register item
  int wepIdx = ModularSystem_RegisterItem("kiem_thuan_thien", MODULAR_SLOT_WEAPON_R, false,
                                          "mixamorig:RightHand", (Vector3){0, 0.05f, 0}, (Vector3){0, 0, 0},
                                          "assets/characters/equipment/weapons/kiem_thuan_thien.glb");
  ok &= AutoTest_ExpectTrue(wepIdx >= 0, "RegisterItem returns valid index", outReason, outReasonSize);

  // Test find item
  int foundIdx = ModularSystem_FindItem("kiem_thuan_thien");
  ok &= AutoTest_ExpectTrue(foundIdx == wepIdx, "FindItem returns matching index", outReason, outReasonSize);

  // Test instance init and equip
  ModularInstance heroInst;
  ModularInstance_Init(&heroInst, MODULAR_TIER_HERO);
  ok &= AutoTest_ExpectTrue(heroInst.tier == MODULAR_TIER_HERO, "ModularInstance_Init sets hero tier", outReason, outReasonSize);

  bool equipped = ModularInstance_Equip(&heroInst, MODULAR_SLOT_WEAPON_R, "kiem_thuan_thien");
  ok &= AutoTest_ExpectTrue(equipped, "ModularInstance_Equip equips registered weapon", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(heroInst.loadout.itemIndices[MODULAR_SLOT_WEAPON_R] == wepIdx, "Loadout holds equipped weapon index", outReason, outReasonSize);

  // Test instance update (unarmed -> IDLE, armed -> SWORD_IDLE)
  ModularInstance_Update(&heroInst, 0.016f, false);
  ok &= AutoTest_ExpectTrue(heroInst.animState.currentSlot == CHAR_ANIM_SWORD_IDLE, "ModularInstance_Update auto-detects sword stance", outReason, outReasonSize);
  ModularInstance_EquipIndex(&heroInst, MODULAR_SLOT_WEAPON_R, -1);
  ModularInstance_Update(&heroInst, 0.016f, false);
  ok &= AutoTest_ExpectTrue(heroInst.animState.currentSlot == CHAR_ANIM_IDLE, "ModularInstance_Update reverts to IDLE when unarmed", outReason, outReasonSize);

  // Test socket matrix calculation
  Matrix socketMat;
  bool gotSocket = ModularSystem_GetSocketMatrix(heroInst.position, heroInst.yaw, heroInst.scale,
                                                MODULAR_SLOT_WEAPON_R, MatrixIdentity(), &socketMat);
  ok &= AutoTest_ExpectTrue(gotSocket, "ModularSystem_GetSocketMatrix computes matrix", outReason, outReasonSize);

  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_PlayerWardrobeSystemStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  bool ok = true;
  Wardrobe_InitCatalog();
  ok &= AutoTest_ExpectTrue(Wardrobe_GetCatalogCount() >= 10, "Wardrobe catalog has items", outReason, outReasonSize);

  // Auto-discovery regression guard: dropping a .glb into <root>/equipment/<slot>/
  // must surface it in the wardrobe with no code or table edit. This broke once
  // because LoadDirectoryFilesEx's filter is not a shell glob ("*.glb" matched
  // nothing), and the failure is silent — an empty wardrobe, not an error.
  {
    const char *probeRoot = "/tmp/wuxing_equip_probe";
    MakeDirectory(probeRoot);
    MakeDirectory("/tmp/wuxing_equip_probe/equipment");
    MakeDirectory("/tmp/wuxing_equip_probe/equipment/torso");

    int probeSize = 0;
    unsigned char *probeBytes = LoadFileData("assets/characters/equipment/torso/ao_giao_linh.glb", &probeSize);
    bool wroteProbe = (probeBytes != NULL &&
                       SaveFileData("/tmp/wuxing_equip_probe/equipment/torso/probe_robe.glb", probeBytes, probeSize));
    if (probeBytes) UnloadFileData(probeBytes);

    int before = Wardrobe_GetCatalogCount();
    int discovered = Wardrobe_ScanEquipmentFolders("/tmp/wuxing_equip_probe/equipment");
    const WardrobeCatalogItem *probe = Wardrobe_GetCatalogItem("probe_robe");
    ok &= AutoTest_ExpectTrue(wroteProbe && discovered == 1,
                              "dropped .glb is auto-discovered from its equipment folder", outReason, outReasonSize);
    ok &= AutoTest_ExpectTrue(probe != NULL && probe->slot == MODULAR_SLOT_TORSO && probe->isSkinned,
                              "auto-discovered garment uses its folder's slot and skins", outReason, outReasonSize);
    ok &= AutoTest_ExpectTrue(Wardrobe_GetCatalogCount() == before + 1,
                              "auto-discovery adds exactly one catalog entry", outReason, outReasonSize);

    // Drop the probe again: it must not be registered twice (the scan reruns every boot).
    int rescanned = Wardrobe_ScanEquipmentFolders("/tmp/wuxing_equip_probe/equipment");
    ok &= AutoTest_ExpectTrue(rescanned == 0 && Wardrobe_GetCatalogCount() == before + 1,
                              "re-scanning is idempotent", outReason, outReasonSize);

    remove("/tmp/wuxing_equip_probe/equipment/torso/probe_robe.glb");
    Wardrobe_ShutdownCatalog();
    Wardrobe_InitCatalog();
    ok &= AutoTest_ExpectTrue(Wardrobe_GetCatalogItem("probe_robe") == NULL,
                              "catalog rebuild drops the test probe", outReason, outReasonSize);
  }

  // Initialize player wardrobe (starts with online starter set: body, torso, legs, boots)
  PlayerWardrobe pw;
  PlayerWardrobe_Init(&pw, "Hero_Customizer");
  ok &= AutoTest_ExpectTrue(pw.unlockedCount >= 4, "Player wardrobe starts with online starter set", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(PlayerWardrobe_GetCombatStance(&pw) == COMBAT_STANCE_UNARMED,
                            "Initial combat stance is UNARMED before finding weapon", outReason, outReasonSize);

  // Unlock and equip sword -> switches to SWORD stance
  PlayerWardrobe_UnlockItem(&pw, "kiem_thuan_thien");
  PlayerWardrobe_Equip(&pw, "kiem_thuan_thien");
  ok &= AutoTest_ExpectTrue(PlayerWardrobe_GetCombatStance(&pw) == COMBAT_STANCE_SWORD,
                            "Combat stance is SWORD when sword is equipped", outReason, outReasonSize);

  // Unequip weapon -> switches to Tay Khong (Unarmed)
  PlayerWardrobe_Unequip(&pw, MODULAR_SLOT_WEAPON_R);
  ok &= AutoTest_ExpectTrue(PlayerWardrobe_GetCombatStance(&pw) == COMBAT_STANCE_UNARMED,
                            "Combat stance switches to UNARMED when no weapon", outReason, outReasonSize);

  // Re-equip sword
  PlayerWardrobe_Equip(&pw, "kiem_thuan_thien");
  ok &= AutoTest_ExpectTrue(PlayerWardrobe_GetCombatStance(&pw) == COMBAT_STANCE_SWORD,
                            "Combat stance switches back to SWORD", outReason, outReasonSize);

  // Test unlocking newly discovered exploration item (online progression)
  bool unlockedNew = PlayerWardrobe_UnlockItem(&pw, "vo_kiem_son_mai");
  ok &= AutoTest_ExpectTrue(unlockedNew, "UnlockItem returns true for newly discovered item", outReason, outReasonSize);
  bool unlockedAgain = PlayerWardrobe_UnlockItem(&pw, "vo_kiem_son_mai");
  ok &= AutoTest_ExpectTrue(!unlockedAgain, "UnlockItem returns false when already owned", outReason, outReasonSize);

  // Test Full Outfit and occupied slots suppression
  bool unlockedOutfit = PlayerWardrobe_UnlockItem(&pw, "truong_bao_ngan_long");
  ok &= AutoTest_ExpectTrue(unlockedOutfit, "UnlockItem unlocks Full Outfit", outReason, outReasonSize);
  PlayerWardrobe_Equip(&pw, "truong_bao_ngan_long");
  ok &= AutoTest_ExpectTrue(strcmp(PlayerWardrobe_GetEquippedId(&pw, MODULAR_SLOT_FULL_OUTFIT), "truong_bao_ngan_long") == 0,
                            "Equipped full outfit", outReason, outReasonSize);

  // Test apply to 3D modular instance (verify occupied slot mask)
  ModularInstance inst;
  ModularInstance_Init(&inst, MODULAR_TIER_HERO);
  bool applied = PlayerWardrobe_ApplyToInstance(&pw, &inst);
  ok &= AutoTest_ExpectTrue(applied, "PlayerWardrobe_ApplyToInstance syncs to 3D instance", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue((inst.occupiedSlotsMask & MODULAR_OCCUPIED_TORSO) != 0,
                            "Full outfit suppresses occupied torso slot", outReason, outReasonSize);

  // Test combat attribute calculation (HP, MP, speed)
  WardrobeItemStats stats = PlayerWardrobe_GetTotalStats(&pw);
  ok &= AutoTest_ExpectTrue(stats.bonusHealth > 100.0f, "PlayerWardrobe_GetTotalStats aggregates health", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(stats.speedMultiplier >= 1.0f, "PlayerWardrobe_GetTotalStats aggregates speed", outReason, outReasonSize);

  // Test serialization (Save/Load)
  const char *testSavePath = "/tmp/test_player_wardrobe.json";
  bool saved = PlayerWardrobe_SaveToFile(&pw, testSavePath);
  ok &= AutoTest_ExpectTrue(saved, "PlayerWardrobe_SaveToFile writes JSON", outReason, outReasonSize);

  PlayerWardrobe loadedPw;
  bool loaded = PlayerWardrobe_LoadFromFile(&loadedPw, testSavePath);
  ok &= AutoTest_ExpectTrue(loaded, "PlayerWardrobe_LoadFromFile reads JSON", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(strcmp(PlayerWardrobe_GetEquippedId(&loadedPw, MODULAR_SLOT_WEAPON_R), "kiem_thuan_thien") == 0,
                            "Loaded wardrobe preserves equipped sword", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(strcmp(PlayerWardrobe_GetEquippedId(&loadedPw, MODULAR_SLOT_FULL_OUTFIT), "truong_bao_ngan_long") == 0,
                            "Loaded wardrobe preserves equipped full outfit", outReason, outReasonSize);

  // Test global wardrobe instance accessors
  ok &= AutoTest_ExpectTrue(Wardrobe_GetGlobalPlayer() != NULL, "Wardrobe_GetGlobalPlayer returns valid pointer", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(Wardrobe_GetGlobalModularInstance() != NULL, "Wardrobe_GetGlobalModularInstance returns valid pointer", outReason, outReasonSize);

  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_UIWardrobeStep(int frameInCase, char *outReason, int outReasonSize) {
  PlayerWardrobe *pw = Sandbox_GetPlayerWardrobe();
  ModularInstance *inst = Sandbox_GetPlayerModularInstance();
  if (!pw || !inst) {
    return AutoTest_ExpectTrue(false, "Sandbox player wardrobe initialized", outReason, outReasonSize) ? AUTOTEST_PASS : AUTOTEST_FAIL;
  }

  // UI_Wardrobe_Close() persists the loadout to assets/saves/player_wardrobe.json.
  // A test must not rewrite the player's real save, so the file is snapshotted on
  // the first frame and restored after the panel closes.
  static unsigned char *s_saveBackup = NULL;
  static int s_saveBackupSize = 0;
  static const char *kSavePath = "assets/saves/player_wardrobe.json";

  if (frameInCase == 0) {
    if (!s_saveBackup) s_saveBackup = LoadFileData(kSavePath, &s_saveBackupSize);
    PlayerWardrobe_UnlockItem(pw, "male_body");
    PlayerWardrobe_UnlockItem(pw, "ao_giao_linh");
    PlayerWardrobe_UnlockItem(pw, "quan_wuxia");
    PlayerWardrobe_UnlockItem(pw, "chien_hai_van_du");
    PlayerWardrobe_UnlockItem(pw, "kiem_thuan_thien");
    PlayerWardrobe_UnlockItem(pw, "vo_kiem_son_mai");
    PlayerWardrobe_UnlockItem(pw, "non_la_hiep_khach");
    PlayerWardrobe_Equip(pw, "male_body");
    PlayerWardrobe_Equip(pw, "ao_giao_linh");
    PlayerWardrobe_Equip(pw, "quan_wuxia");
    PlayerWardrobe_Equip(pw, "chien_hai_van_du");
    PlayerWardrobe_Unequip(pw, MODULAR_SLOT_WEAPON_R);
    PlayerWardrobe_Equip(pw, "vo_kiem_son_mai");
    PlayerWardrobe_Equip(pw, "non_la_hiep_khach");
    PlayerWardrobe_ApplyToInstance(pw, inst);

    AutoTest_SaveScreenshot("preview_sandbox_hud_button");
    UI_Wardrobe_Open(pw, inst);
    UI_Wardrobe_SetPreviewYaw(0.0f);
    return AUTOTEST_RUNNING;
  }

  if (frameInCase == 1) {
    AutoTest_SaveScreenshot("preview_wardrobe_ui");
    UI_Wardrobe_SetPreviewYaw(3.14159f);
    return AUTOTEST_RUNNING;
  }

  if (frameInCase == 2) {
    AutoTest_SaveScreenshot("preview_wardrobe_back");

    // Show the auto-discovered / rig-driven cloth garment: its tà áo, tay áo
    // thụng and dải lụa are simulated by the spring-bone solver.
    PlayerWardrobe_UnlockItem(pw, "ao_giao_linh_2");
    PlayerWardrobe_Equip(pw, "ao_giao_linh_2");
    PlayerWardrobe_ApplyToInstance(pw, inst);
    UI_Wardrobe_SetPreviewYaw(0.0f);
    return AUTOTEST_RUNNING;
  }

  if (frameInCase == 3) {
    AutoTest_SaveScreenshot("preview_wardrobe_cloth");

    // Gameplay draws the hero through CharacterModel_Draw() and never calls
    // ModularInstance_Update() for it, so that draw path has to step the cloth
    // solver itself. Without it the chains stay uninitialised in-game and every
    // cloth bone takes the rigid fallback — the robe splayed out like a cape.
    bool worldDrew = true;
    {
      SpringBone_Reset(&inst->springBones);
      CharacterModel_Draw(&inst->animState, inst->position, inst->yaw, inst->scale, WHITE);
      int liveSkirt = 0;
      for (int i = 0; i < inst->springBones.boneCount; i++) {
        if (inst->springBones.bones[i].initialized &&
            strstr(inst->springBones.bones[i].name, "skirt")) liveSkirt++;
      }
      worldDrew = AutoTest_ExpectTrue(liveSkirt > 0,
                                      "world draw path (CharacterModel_Draw) steps the cloth solver",
                                      outReason, outReasonSize);
    }

    UI_Wardrobe_Close();
    // main.c persists the global wardrobe again on exit, so the in-memory copy has
    // to go back to the player's own loadout too — restoring only the file would be
    // overwritten by the shutdown save.
    bool saveRestored = true;
    if (s_saveBackup && s_saveBackupSize > 0) {
      saveRestored = SaveFileData(kSavePath, s_saveBackup, s_saveBackupSize);
      PlayerWardrobe *globalPw = Wardrobe_GetGlobalPlayer();
      if (globalPw) saveRestored = PlayerWardrobe_LoadFromFile(globalPw, kSavePath) && saveRestored;
      UnloadFileData(s_saveBackup);
      s_saveBackup = NULL;
      s_saveBackupSize = 0;
    }
    return (worldDrew && saveRestored) ? AUTOTEST_PASS : AUTOTEST_FAIL;
  }

  return AUTOTEST_PASS;
}

// -----------------------------------------------------------------------------
// Cloth secondary motion (tà áo / tay áo thụng / dải lụa)
//
// Regression guard for the whole chain: `cloth_*` bones discovered from the
// garment rig -> spring-bone solve -> per-bone pose override -> re-skinned
// vertices. Each assertion fails if a link is broken, which is what "the robe
// is stiff / does not follow the animation / ignores wind" looks like.
// -----------------------------------------------------------------------------

static ModularInstance s_clothInst;
static unsigned int   s_clothVertexHash = 0;
static Vector3        s_clothTipStart = { 0 };
static bool           s_clothPrepared = false;

static unsigned int ClothTest_HashAllMeshes(const Model *model) {
    unsigned int h = 2166136261u;
    if (!model) return h;
    for (int m = 0; m < model->meshCount; m++) {
        const Mesh *mesh = &model->meshes[m];
        if (!mesh->vertices && !mesh->animVertices) continue;
        for (int v = 0; v < mesh->vertexCount; v++) {
            Vector3 p = {0};
            if (!CharacterModel_EvalSkinnedVertex(*model, m, v, &p)) continue;
            float coords[3] = { p.x, p.y, p.z };
            for (int c = 0; c < 3; c++) {
                unsigned int bits = 0;
                memcpy(&bits, &coords[c], sizeof(bits));
                h = (h ^ bits) * 16777619u;
            }
        }
    }
    return h;
}

// Bounds of the last skinned garment. Used to catch a garment that collapsed
// onto its parent bone (hem at the hips) or exploded sideways (sleeves splayed).
static void ClothTest_SkinnedBounds(const Model *model, float *outMinY, float *outMaxAbsX) {
    float minY = 1.0e9f, maxAbsX = 0.0f;
    if (model) {
        for (int m = 0; m < model->meshCount; m++) {
            const Mesh *mesh = &model->meshes[m];
            if (!mesh->vertices && !mesh->animVertices) continue;
            for (int v = 0; v < mesh->vertexCount; v++) {
                Vector3 p = {0};
                if (!CharacterModel_EvalSkinnedVertex(*model, m, v, &p)) continue;
                if (p.y < minY) minY = p.y;
                if (fabsf(p.x) > maxAbsX) maxAbsX = fabsf(p.x);
            }
        }
    }
    if (outMinY) *outMinY = minY;
    if (outMaxAbsX) *outMaxAbsX = maxAbsX;
}

static Vector3 ClothTest_ZeroWind(Vector3 worldPos, void *userData) {
    (void)worldPos; (void)userData;
    return (Vector3){ 0.0f, 0.0f, 0.0f };
}

static Vector3 ClothTest_GaleWind(Vector3 worldPos, void *userData) {
    (void)worldPos; (void)userData;
    return (Vector3){ 7.0f, 0.0f, 0.0f };
}

static AutoTestResult AutoTest_ClothSecondaryMotionStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase == 0) {
    bool ok = true;
    ModularSystem_Init();

    int bodyIdx = ModularSystem_RegisterItem("male_body", MODULAR_SLOT_BASE_BODY, true, NULL,
                                             (Vector3){ 0 }, (Vector3){ 0 },
                                             "assets/characters/bodies/humanoid/male_body.glb");
    int robeIdx = ModularSystem_RegisterItem("ao_giao_linh_2", MODULAR_SLOT_TORSO, true, NULL,
                                             (Vector3){ 0 }, (Vector3){ 0 },
                                             "assets/characters/equipment/torso/ao_giao_linh_2.glb");
    const ModularItemDef *robe = ModularSystem_GetItem(robeIdx);
    ok &= AutoTest_ExpectTrue(bodyIdx >= 0 && robeIdx >= 0, "base body + ao_giao_linh_2 registered",
                              outReason, outReasonSize);
    ok &= AutoTest_ExpectTrue(robe && robe->loaded && robe->model.meshCount > 0,
                              "ao_giao_linh_2 GLB loads with skinned meshes", outReason, outReasonSize);

    ModularInstance_Init(&s_clothInst, MODULAR_TIER_HERO);
    ModularInstance_EquipIndex(&s_clothInst, MODULAR_SLOT_BASE_BODY, bodyIdx);
    ModularInstance_EquipIndex(&s_clothInst, MODULAR_SLOT_TORSO, robeIdx);
    s_clothInst.position = (Vector3){ 6.0f, 0.0f, 4.4f };
    s_clothInst.yaw = 0.0f;
    s_clothInst.scale = 1.0f;

    // 1. Chains come from the rig, not from a table.
    ok &= AutoTest_ExpectTrue(s_clothInst.springBones.boneCount >= 16,
                              "cloth chains discovered from the garment rig", outReason, outReasonSize);

    bool hasSleeve = false, hasSkirt = false, hasRibbon = false;
    for (int i = 0; i < s_clothInst.springBones.boneCount; i++) {
      const char *n = s_clothInst.springBones.bones[i].name;
      if (strstr(n, "sleeve")) hasSleeve = true;
      if (strstr(n, "skirt"))  hasSkirt = true;
      if (strstr(n, "ribbon")) hasRibbon = true;
    }
    ok &= AutoTest_ExpectTrue(hasSleeve, "ống tay áo (sleeve) chains present", outReason, outReasonSize);
    ok &= AutoTest_ExpectTrue(hasSkirt, "tà áo trước/sau (skirt) chains present", outReason, outReasonSize);
    ok &= AutoTest_ExpectTrue(hasRibbon, "dải lụa thắt lưng (ribbon) chains present", outReason, outReasonSize);

    // 2. Chains are parented: a 2-segment hem must reference its root.
    int chained = 0;
    for (int i = 0; i < s_clothInst.springBones.boneCount; i++) {
      if (s_clothInst.springBones.bones[i].parentSpring >= 0) chained++;
    }
    ok &= AutoTest_ExpectTrue(chained >= 8, "multi-segment cloth chains linked (incl. left sleeve)",
                              outReason, outReasonSize);

    // 3. Wind response: identical solvers, identical pose, different air.
    Vector3 noWindTip = { 0 }, galeTip = { 0 };
    bool gotNoWind = false, gotGale = false;
    {
      SpringBoneSystem calm, gale;
      calm = s_clothInst.springBones;
      gale = s_clothInst.springBones;
      SpringBone_Reset(&calm);
      SpringBone_Reset(&gale);
      for (int f = 0; f < 90; f++) {
        SpringBone_UpdateWithWind(&calm, &s_clothInst.animState, s_clothInst.position, 0.0f, 1.0f,
                                  1.0f / 60.0f, ClothTest_ZeroWind, NULL);
        SpringBone_UpdateWithWind(&gale, &s_clothInst.animState, s_clothInst.position, 0.0f, 1.0f,
                                  1.0f / 60.0f, ClothTest_GaleWind, NULL);
      }
      gotNoWind = SpringBone_GetBoneWorldPos(&calm, "cloth_skirt_f_c_02", NULL, &noWindTip);
      gotGale = SpringBone_GetBoneWorldPos(&gale, "cloth_skirt_f_c_02", NULL, &galeTip);
    }
    ok &= AutoTest_ExpectTrue(gotNoWind && gotGale, "front hem tip is queryable", outReason, outReasonSize);
    float windDeltaX = galeTip.x - noWindTip.x;
    ok &= AutoTest_ExpectTrue(fabsf(windDeltaX) > 0.02f,
                              "hem trails downwind (wind actually drives the cloth)", outReason, outReasonSize);

    // 4. The cloth frame is anchored to the skeleton: the same pose at a
    //    different character yaw must give the same MODEL-space head.
    Vector3 headYaw0 = { 0 }, headYaw90 = { 0 }, dirYaw0 = { 0 }, dirYaw90 = { 0 };
    {
      SpringBoneSystem a, b;
      a = s_clothInst.springBones;
      b = s_clothInst.springBones;
      SpringBone_Reset(&a);
      SpringBone_Reset(&b);
      for (int f = 0; f < 45; f++) {
        SpringBone_UpdateWithWind(&a, &s_clothInst.animState, s_clothInst.position, 0.0f, 1.0f,
                                  1.0f / 60.0f, ClothTest_ZeroWind, NULL);
        SpringBone_UpdateWithWind(&b, &s_clothInst.animState, s_clothInst.position, PI * 0.5f, 1.0f,
                                  1.0f / 60.0f, ClothTest_ZeroWind, NULL);
      }
      SpringBone_GetBoneModelPose(&a, "cloth_skirt_f_c_02", &headYaw0, &dirYaw0);
      SpringBone_GetBoneModelPose(&b, "cloth_skirt_f_c_02", &headYaw90, &dirYaw90);
      SpringBone_GetBoneWorldPos(&a, "cloth_skirt_f_c_02", NULL, &s_clothTipStart);
    }
    ok &= AutoTest_ExpectTrue(Vector3Distance(headYaw0, headYaw90) < 0.02f,
                              "cloth heads stay in model space across character yaw",
                              outReason, outReasonSize);
    ok &= AutoTest_ExpectTrue(Vector3DotProduct(dirYaw0, dirYaw90) > 0.98f,
                              "cloth rest direction follows the hips, not the world",
                              outReason, outReasonSize);

    // 5. Skin the garment once so the animVertices buffer is populated.
    CharacterModel_DrawCustomCloth(robe->model, &s_clothInst.animState,
                                   s_clothInst.position, s_clothInst.yaw, s_clothInst.scale,
                                   WHITE, &s_clothInst.springBones);
    s_clothVertexHash = ClothTest_HashAllMeshes(&robe->model);
    s_clothPrepared = true;

    // 6. Rigid fallback (no solver attached): every cloth bone must ride its
    //    parent at its authored local offset. Dropping that conjugation used to
    //    collapse the robe onto the hips — a floor-length tà áo became a band at
    //    the waist with the legs exposed (character/docs/LANDMINES.md §13).
    {
      CharacterModel_DrawCustomCloth(robe->model, &s_clothInst.animState,
                                     s_clothInst.position, s_clothInst.yaw, s_clothInst.scale,
                                     WHITE, NULL);
      float minY = 0.0f, maxAbsX = 0.0f;
      ClothTest_SkinnedBounds(&robe->model, &minY, &maxAbsX);
      char detail[160];
      snprintf(detail, sizeof(detail), "hem y=%.2f (want <0.45), half-width x=%.2f (want <1.0)",
               minY, maxAbsX);
      ok &= AutoTest_ExpectTrue(minY < 0.45f && maxAbsX < 1.0f,
                                detail, outReason, outReasonSize);
    }

    return ok ? AUTOTEST_RUNNING : AUTOTEST_FAIL;
  }

  if (!s_clothPrepared) return AUTOTEST_FAIL;

  // Let the solver settle while the idle animation plays, re-skinning each frame.
  ModularInstance_Update(&s_clothInst, 1.0f / 60.0f, false);
  const ModularItemDef *robe = ModularSystem_GetItem(s_clothInst.loadout.itemIndices[MODULAR_SLOT_TORSO]);
  if (robe && robe->loaded) {
    CharacterModel_DrawCustomCloth(robe->model, &s_clothInst.animState,
                                   s_clothInst.position, s_clothInst.yaw, s_clothInst.scale,
                                   WHITE, &s_clothInst.springBones);
  }

  if (frameInCase < 124) return AUTOTEST_RUNNING;

  bool ok = true;
  Vector3 tipNow = { 0 };
  bool gotTip = SpringBone_GetBoneWorldPos(&s_clothInst.springBones, "cloth_skirt_f_c_02", NULL, &tipNow);
  ok &= AutoTest_ExpectTrue(gotTip, "hem tip still alive after simulation", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(Vector3Distance(tipNow, s_clothTipStart) > 0.005f,
                            "hem moves while the animation plays", outReason, outReasonSize);

  unsigned int hashNow = ClothTest_HashAllMeshes(robe ? &robe->model : NULL);
  ok &= AutoTest_ExpectTrue(hashNow != s_clothVertexHash,
                            "garment vertices are re-skinned from the cloth pose",
                            outReason, outReasonSize);

  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_PvEPvPBalanceStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  int a = Entity_SpawnAgent((Vector3){ 6.0f, 0.0f, 4.4f }, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  bool ok = AutoTest_ExpectTrue(a >= 0, "spawned balance test agent", outReason, outReasonSize);

  AgentPvEBonuses pve = {
    .bonusMaxHealth  = 60.0f,
    .bonusMaxMana    = 40.0f,
    .moveSpeedMult   = 1.20f,
    .damageOutMult   = 1.50f,
    .damageTakenMult = 0.50f,
    .manaRegenMult   = 2.00f,
  };
  Entity_SetPvEBonuses(a, &pve);
  const Agent *pa = Entity_GetAgent(a);
  ok &= AutoTest_ExpectFloatNear(pa->maxHealth, 160.0f, 0.01f, "PvE maxHealth boosted to 160", outReason, outReasonSize);
  ok &= AutoTest_ExpectFloatNear(pa->maxMana, 140.0f, 0.01f, "PvE maxMana boosted to 140", outReason, outReasonSize);
  ok &= AutoTest_ExpectFloatNear(Entity_GetSpeedMult(a), 1.20f, 0.01f, "PvE speedMult 1.20", outReason, outReasonSize);
  ok &= AutoTest_ExpectFloatNear(Entity_GetDamageOutMult(a), 1.50f, 0.01f, "PvE dmgOutMult 1.50", outReason, outReasonSize);

  // Incoming damage halved by PvE armor
  Entity_ApplyDamage(a, 20.0f, (Vector3){ 0 });
  ok &= AutoTest_ExpectFloatNear(Entity_GetAgent(a)->health, 150.0f, 0.01f, "PvE damageTakenMult halved 20->10", outReason, outReasonSize);

  // Switch to PvP -> 100% fair-play normalization
  Entity_SetPvEBonuses(a, NULL);
  pa = Entity_GetAgent(a);
  ok &= AutoTest_ExpectFloatNear(pa->maxHealth, 100.0f, 0.01f, "PvP maxHealth normalized to 100", outReason, outReasonSize);
  ok &= AutoTest_ExpectFloatNear(pa->maxMana, 100.0f, 0.01f, "PvP maxMana normalized to 100", outReason, outReasonSize);
  ok &= AutoTest_ExpectFloatNear(Entity_GetSpeedMult(a), 1.0f, 0.01f, "PvP speedMult normalized to 1.0", outReason, outReasonSize);
  ok &= AutoTest_ExpectFloatNear(Entity_GetDamageOutMult(a), 1.0f, 0.01f, "PvP dmgOutMult normalized to 1.0", outReason, outReasonSize);

  // Skill level progression: Lv.1 -> Lv.2 in PvE, but PvP always returns 1
  int testSkill = 0;
  PlayerProfile *prof = PlayerProfile_GetGlobal();
  uint8_t savedLvl = prof->skillLevel[testSkill];
  uint32_t savedXp = prof->skillXp[testSkill];
  prof->skillLevel[testSkill] = 1;
  prof->skillXp[testSkill] = 0;
  bool leveled = PlayerProfile_AddSkillXp(testSkill, 150);
  ok &= AutoTest_ExpectTrue(leveled && prof->skillLevel[testSkill] == 2,
                            "skill leveled up to 2 in profile", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(PlayerProfile_GetEffectiveSkillLevel(testSkill, false) == 2,
                            "PvE effective skill level is 2", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(PlayerProfile_GetEffectiveSkillLevel(testSkill, true) == 1,
                            "PvP effective skill level normalized to 1", outReason, outReasonSize);
  prof->skillLevel[testSkill] = savedLvl;
  prof->skillXp[testSkill] = savedXp;

  Entity_ApplyDamage(a, 1e9f, (Vector3){ 0 });
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_LoadoutFiveSlotsStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  int a = Entity_SpawnAgent((Vector3){ 6.0f, 0.0f, 4.4f }, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  bool ok = AutoTest_ExpectTrue(a >= 0, "spawned 7-slot loadout agent", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(AGENT_SKILL_SLOTS == 7, "AGENT_SKILL_SLOTS is 7 (5 Strike + 2 Buff)", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(AGENT_STRIKE_SLOTS == 5 && AGENT_BUFF_SLOTS == 2,
                            "5 strike + 2 buff slots", outReason, outReasonSize);

  /* Equip 7 skills across slots 0..6 and verify majority element computation */
  for (int s = 0; s < 5; s++) Entity_SetEquippedSkill(a, s, 10 + s, 0); /* 5 Water */
  Entity_SetEquippedSkill(a, 5, 15, 2);
  Entity_SetEquippedSkill(a, 6, 16, 2);
  ok &= AutoTest_ExpectTrue(Entity_GetAgent(a)->currentElement == 0, "7-slot majority = Water", outReason, outReasonSize);

  /* Role slot guard: Strike skills only in 0..4, Support skills only in 5..6 */
  ok &= AutoTest_ExpectTrue(VoHoc_IsSkillRoleCompatibleWithSlot("TVKP_SO_TUYET_DIEM_KIEM", 0),
                            "strike allowed in slot 0", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(!VoHoc_IsSkillRoleCompatibleWithSlot("TVKP_SO_TUYET_DIEM_KIEM", 5),
                            "strike rejected in buff slot 5", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(VoHoc_IsSkillRoleCompatibleWithSlot("TVKP_TUYET_VUC_TINH_TAM", 5),
                            "support allowed in buff slot 5", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(!VoHoc_IsSkillRoleCompatibleWithSlot("TVKP_TUYET_VUC_TINH_TAM", 0),
                            "support rejected in strike slot 0", outReason, outReasonSize);

  Entity_ApplyDamage(a, 1e9f, (Vector3){ 0 });
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_VoHocBudgetStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;
  char err[256] = { 0 };
  bool valid = VoHoc_ValidateAll(err, (int)sizeof(err));
  if (!valid) {
    snprintf(outReason, (size_t)outReasonSize, "VoHoc_ValidateAll failed: %s", err);
    return AUTOTEST_FAIL;
  }
  int cnt = 0;
  const VoHocSkillDef *defs = VoHoc_GetAllSkills(&cnt);
  bool ok = AutoTest_ExpectTrue(cnt >= 7 && defs != NULL, "at least 7 VoHoc skills defined", outReason, outReasonSize);
  for (int i = 0; i < cnt; i++) {
    int idx = Skill_GetIndexByName(defs[i].skillName);
    ok &= AutoTest_ExpectTrue(idx >= 0, defs[i].skillName, outReason, outReasonSize);
  }
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_VoHocEntitiesExtStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;
  int a = Entity_SpawnAgent((Vector3){ 6.0f, 0.0f, 4.4f }, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  int b = Entity_SpawnAgent((Vector3){ 8.0f, 0.0f, 4.4f }, 100.0f, 2, TEAM_ENEMY, ARCH_HERO);
  bool ok = AutoTest_ExpectTrue(a >= 0 && b >= 0, "spawned test agents", outReason, outReasonSize);

  /* Shield absorbs damage before HP */
  Entity_AddShield(a, 30.0f, 4.0f);
  Entity_ApplyDamage(a, 20.0f, (Vector3){ 0 });
  ok &= AutoTest_ExpectTrue(fabsf(Entity_GetShield(a) - 10.0f) < 0.1f && fabsf(Entity_GetAgent(a)->health - 100.0f) < 0.1f,
                            "shield absorbed 20 dmg", outReason, outReasonSize);
  Entity_ApplyDamage(a, 25.0f, (Vector3){ 0 });
  ok &= AutoTest_ExpectTrue(Entity_GetShield(a) <= 0.01f && fabsf(Entity_GetAgent(a)->health - 85.0f) < 0.1f,
                            "overflow damage hits HP", outReason, outReasonSize);

  /* Poison reduces healing by 40% */
  Entity_ApplyStatus(a, STATUS_POISON, 2.0f, 3.0f, b);
  Entity_Heal(a, 10.0f); /* +6 HP instead of +10 */
  ok &= AutoTest_ExpectTrue(fabsf(Entity_GetAgent(a)->health - 91.0f) < 0.2f,
                            "poison reduced heal by 40%", outReason, outReasonSize);

  /* Cleanse clears Poison & Root */
  Entity_ApplyRoot(a, 1.0f);
  Entity_Cleanse(a);
  ok &= AutoTest_ExpectTrue(!Entity_HasStatus(a, STATUS_POISON) && !Entity_IsRooted(a),
                            "cleanse cleared poison & root", outReason, outReasonSize);

  /* Hard CC Diminishing Returns: 0.8 -> 0.4 -> 0.2 -> 0.0 */
  Entity_ApplyFreeze(b, 0.8f);
  ok &= AutoTest_ExpectTrue(fabsf(Entity_GetAgent(b)->freezeTimer - 0.8f) < 0.05f, "DR 1st=0.8s", outReason, outReasonSize);
  Entity_Update(0.85f);
  Entity_ApplyFreeze(b, 0.8f);
  ok &= AutoTest_ExpectTrue(fabsf(Entity_GetAgent(b)->freezeTimer - 0.4f) < 0.05f, "DR 2nd=0.4s", outReason, outReasonSize);
  Entity_Update(0.45f);
  Entity_ApplyFreeze(b, 0.8f);
  ok &= AutoTest_ExpectTrue(fabsf(Entity_GetAgent(b)->freezeTimer - 0.2f) < 0.05f, "DR 3rd=0.2s", outReason, outReasonSize);
  Entity_Update(0.25f);
  Entity_ApplyFreeze(b, 0.8f);
  ok &= AutoTest_ExpectTrue(Entity_GetAgent(b)->freezeTimer <= 0.01f, "DR 4th=immune", outReason, outReasonSize);

  /* 3 Tuyết Ấn triggers Freeze & Mark Immune */
  Entity_Update(4.5f); /* decay DR window */
  ok &= AutoTest_ExpectTrue(!VoHoc_ApplyFrostMark(a, b, 2), "2 marks no freeze yet", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(VoHoc_ApplyFrostMark(a, b, 1), "3rd mark triggers freeze", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(Entity_IsFrozen(b), "target frozen on 3rd mark", outReason, outReasonSize);

  Entity_ApplyDamage(a, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(b, 1e9f, (Vector3){ 0 });
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_SkillCooldownRegistryStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;
  int idx = Skill_GetIndexByName("TVKP_BANG_LUAN_TOA_DIA");
  bool ok = AutoTest_ExpectTrue(idx >= 0, "TVKP_BANG_LUAN_TOA_DIA registered", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(fabsf(Skill_GetCooldown(idx) - 8.0f) < 0.05f, "codex cooldown=8.0s", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(fabsf(Skill_GetManaCost(idx) - 16.0f) < 0.05f, "codex mana=16", outReason, outReasonSize);
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_LiquidSweWiringStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;
  LiquidSWEDesc desc = LiquidSWE_DefaultDesc();
  desc.pattern = LIQUID_SWE_PATTERN_CURLING_WAVE;
  desc.source = (Vector3){ 6.0f, 0.0f, 4.4f };
  desc.target = (Vector3){ 12.0f, 0.0f, 4.4f };
  desc.duration = 1.0f;
  int h = LiquidSWE_Spawn(&desc);
  bool ok = AutoTest_ExpectTrue(h >= 0, "LiquidSWE_Spawn returned valid handle", outReason, outReasonSize);
  LiquidSWE_Update(0.05f);
  float maxH = 0.0f, vol = 0.0f, foam = 0.0f;
  ok &= AutoTest_ExpectTrue(LiquidSWE_GetStats(h, &maxH, &vol, &foam) && vol > 0.0f,
                            "LiquidSWE simulated water volume > 0", outReason, outReasonSize);
  LiquidSWE_Kill(h);
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_DaTauQuestStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  PlayerProfile *prof = PlayerProfile_GetGlobal();
  int savedGold = prof->gold;
  int savedPts = prof->daTauPoints;
  int savedStreak = prof->daTauStreak;
  int savedTotal = prof->daTauTotalCompleted;

  DaTau_Init(0);
  const DaTauQuest *q = DaTau_GetCurrent();
  bool ok = AutoTest_ExpectTrue(q->active && q->targetCount > 0, "datau quest rolled", outReason, outReasonSize);

  int needed = q->targetCount;
  bool completed = false;
  for (int i = 0; i < needed + 5 && !completed; i++) {
    if (q->type == DATAU_FORAGE_COLLECT) {
      completed = DaTau_OnForageCollected(1);
    } else if (q->type == DATAU_ZONE_HOLD) {
      DaTau_TickZoneHold(1.0f, true);
      completed = (prof->daTauStreak > savedStreak);
    } else {
      completed = DaTau_OnMonsterKilled(MONSTER_RANGED_CASTER, 0, true);
      if (!completed) completed = DaTau_OnMonsterKilled(MONSTER_ELITE_GUARD, 0, true);
    }
  }
  ok &= AutoTest_ExpectTrue(completed, "datau quest completed", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(prof->daTauStreak == savedStreak + 1, "streak incremented", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(prof->gold > savedGold && prof->daTauPoints > savedPts,
                            "gold and points rewarded", outReason, outReasonSize);

  prof->gold = savedGold;
  prof->daTauPoints = savedPts;
  prof->daTauStreak = savedStreak;
  prof->daTauTotalCompleted = savedTotal;
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_DualBossEscortStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  Boss_ClearAll();
  Vector3 c = { 6.0f, 0.0f, 4.4f };
  int b0 = Boss_SpawnSlot(0, &BOSS_MOC_LINH, (Vector3){ 2.0f, 0.0f, 4.4f }, TEAM_ALLY);
  int b1 = Boss_SpawnSlot(1, &BOSS_HAC_DIEN_TON_GIA, (Vector3){ 10.0f, 0.0f, 4.4f }, TEAM_ENEMY);
  bool ok = AutoTest_ExpectTrue(b0 >= 0 && b1 >= 0, "both bosses spawned", outReason, outReasonSize);

  BossRoute r0 = { .waypoints = { c }, .waypointCount = 1, .marchSpeedMps = 4.0f };
  BossRoute r1 = { .waypoints = { c }, .waypointCount = 1, .marchSpeedMps = 4.0f };
  Boss_SetRoute(0, &r0);
  Boss_SetRoute(1, &r1);

  float x0Before = Entity_GetAgent(b0)->position.x;
  float x1Before = Entity_GetAgent(b1)->position.x;
  for (int f = 0; f < 30; f++) {
    Boss_Update(1.0f / 60.0f);
    Entity_Update(1.0f / 60.0f);
  }
  float x0After = Entity_GetAgent(b0)->position.x;
  float x1After = Entity_GetAgent(b1)->position.x;
  ok &= AutoTest_ExpectTrue(x0After > x0Before + 0.5f && x1After < x1Before - 0.5f,
                            "both bosses march toward convergence", outReason, outReasonSize);

  Boss_ClearAll();
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_SkillXpAndPvpNullificationStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  PlayerProfile *prof = PlayerProfile_GetGlobal();
  int testSkill = 0;
  uint8_t savedLv = prof->skillLevel[testSkill];
  uint32_t savedXp = prof->skillXp[testSkill];

  prof->skillLevel[testSkill] = 10;
  prof->skillXp[testSkill] = 0;

  int lvlPve = 0, qtyPve = 0, lvlPvp = 0, qtyPvp = 0;
  float dmgPve = 0.0f, dmgPvp = 0.0f;
  PlayerProfile_GetSkillScaling(testSkill, false, &lvlPve, NULL, &qtyPve, NULL, &dmgPve, NULL);
  PlayerProfile_GetSkillScaling(testSkill, true,  &lvlPvp, NULL, &qtyPvp, NULL, &dmgPvp, NULL);

  bool ok = AutoTest_ExpectTrue(lvlPve == 10 && qtyPve == 4 && fabsf(dmgPve - 2.62f) < 0.01f,
                                "PvE Lv.10 scaling active", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(lvlPvp == 1 && qtyPvp == 1 && fabsf(dmgPvp - 1.0f) < 0.01f,
                            "PvP normalized to Lv.1", outReason, outReasonSize);

  int attacker = Entity_SpawnAgent((Vector3){ 6.0f, 0.0f, 4.4f }, 100.0f, 3, TEAM_ALLY, ARCH_HERO);
  int minion   = Entity_SpawnAgent((Vector3){ 8.0f, 0.0f, 4.4f }, 100.0f, 0, TEAM_ENEMY, ARCH_MINION);
  int heroTgt  = Entity_SpawnAgent((Vector3){ 7.0f, 0.0f, 4.4f }, 100.0f, 2, TEAM_ALLY, ARCH_HERO);
  ok &= AutoTest_ExpectTrue(attacker >= 0 && minion >= 0 && heroTgt >= 0, "agents spawned", outReason, outReasonSize);

  AgentPvEBonuses bonus = { .damageOutMult = 1.5f, .damageTakenMult = 0.5f };
  Entity_SetPvEBonuses(attacker, &bonus);
  Entity_SetPvEBonuses(heroTgt, &bonus);
  Entity_SetLastCast(attacker, testSkill, dmgPve);

  // 1) Vs Monster: receives full skill level (2.62x) * gear (1.5x) = 39.3 dmg
  Entity_ApplyDamageFrom(minion, attacker, 10.0f, 0.0f, (Vector3){ 0 });
  float minionLost = 100.0f - Entity_GetAgent(minion)->health;
  ok &= AutoTest_ExpectTrue(fabsf(minionLost - 39.3f) < 0.1f, "monster takes full PvE skill+gear dmg", outReason, outReasonSize);

  // 2) Vs Real Player with Duel Flag ON: normalized to base 10.0 dmg
  Entity_SetDuelFlag(attacker, true);
  Entity_SetDuelFlag(heroTgt, true);
  Entity_ApplyDamageFrom(heroTgt, attacker, 10.0f, 0.0f, (Vector3){ 0 });
  float heroLost = 100.0f - Entity_GetAgent(heroTgt)->health;
  ok &= AutoTest_ExpectTrue(fabsf(heroLost - 10.0f) < 0.01f, "PK target ignores PvE skill+gear dmg", outReason, outReasonSize);

  // 3) Safe Zone blocks PK damage completely
  Entity_SetSafeZone(heroTgt, true);
  Entity_ApplyDamageFrom(heroTgt, attacker, 10.0f, 0.0f, (Vector3){ 0 });
  ok &= AutoTest_ExpectTrue(fabsf(Entity_GetAgent(heroTgt)->health - 90.0f) < 0.01f,
                            "safe zone blocks PK damage", outReason, outReasonSize);

  Entity_ApplyDamage(attacker, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(minion, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(heroTgt, 1e9f, (Vector3){ 0 });
  prof->skillLevel[testSkill] = savedLv;
  prof->skillXp[testSkill] = savedXp;
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_DesertOpenWorldLoopStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  OW_Init(OWRealm_GetDesertEarth(), false);
  bool ok = AutoTest_ExpectTrue(OW_GetZoneAt((Vector3){ 170.68f, 0, 230.41f }) == 0,
                                "oasis safe zone detected", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(OW_GetZoneAt((Vector3){ 135.0f, 0, 195.0f }) == 1,
                            "starter dunes zone detected", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(OW_GetZoneAt((Vector3){ 94.1f, 0, 150.0f }) == 2,
                            "relic canyon zone detected", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(OW_GetZoneAt((Vector3){ 65.0f, 0, 95.0f }) == 3,
                            "boss badlands zone detected", outReason, outReasonSize);

  int before = OW_GetActiveNodeCount();
  ok &= AutoTest_ExpectTrue(before >= 10, "desert nodes initialized", outReason, outReasonSize);

  bool harvested = OW_TryInteractNearest((Vector3){ 122.0f, 0.0f, 178.0f });
  ok &= AutoTest_ExpectTrue(harvested && OW_GetActiveNodeCount() == before - 1,
                            "buried chest harvested", outReason, outReasonSize);

  OW_TriggerSandstormEvent();
  ok &= AutoTest_ExpectTrue(OW_GetActiveNodeCount() == before,
                            "sandstorm revealed golden chest", outReason, outReasonSize);

  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_DaTauNpcCycleAndWispStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  PlayerProfile *prof = PlayerProfile_GetGlobal();
  int savedGold = prof->gold;
  int savedPts = prof->daTauPoints;
  int savedStreak = prof->daTauStreak;
  int savedTotal = prof->daTauTotalCompleted;

  OW_Init(OWRealm_GetDesertEarth(), false);
  const DaTauQuest *q = DaTau_GetCurrent();
  bool ok = AutoTest_ExpectTrue(q->npcFlowEnabled && q->phase == DATAU_PHASE_WAIT_ACCEPT,
                                "starts waiting for NPC accept", outReason, outReasonSize);

  Vector3 npcPos = OW_GetDaTauNpcPos();
  Vector3 guide1 = OW_GetGuideTarget((Vector3){ 150.0f, 0.0f, 210.0f });
  ok &= AutoTest_ExpectTrue(fabsf(guide1.x - npcPos.x) < 0.2f && fabsf(guide1.z - npcPos.z) < 0.2f,
                            "wisp points to Da Tau NPC when WAIT_ACCEPT", outReason, outReasonSize);

  ok &= AutoTest_ExpectTrue(DaTau_AcceptFromNPC() && DaTau_GetCurrent()->phase == DATAU_PHASE_IN_PROGRESS,
                            "NPC accept transitions to IN_PROGRESS", outReason, outReasonSize);
  OW_SyncQuestEncounter();

  Vector3 guide2 = OW_GetGuideTarget((Vector3){ 160.0f, 0.0f, 222.0f });
  ok &= AutoTest_ExpectTrue(hypotf(guide2.x - npcPos.x, guide2.z - npcPos.z) > 10.0f,
                            "wisp points away from NPC to quest objective", outReason, outReasonSize);

  bool ready = DaTau_AdvanceObjective(DaTau_GetCurrent()->targetCount);
  ok &= AutoTest_ExpectTrue(ready && DaTau_GetCurrent()->phase == DATAU_PHASE_READY_RETURN,
                            "completing objective transitions to READY_RETURN", outReason, outReasonSize);

  Vector3 guide3 = OW_GetGuideTarget((Vector3){ 120.0f, 0.0f, 170.0f });
  ok &= AutoTest_ExpectTrue(fabsf(guide3.x - npcPos.x) < 0.2f && fabsf(guide3.z - npcPos.z) < 0.2f,
                            "wisp points back to Da Tau NPC for turn-in", outReason, outReasonSize);

  ok &= AutoTest_ExpectTrue(DaTau_TurnInToNPC() && DaTau_GetCurrent()->phase == DATAU_PHASE_WAIT_ACCEPT,
                            "NPC turn-in grants reward and rolls next WAIT_ACCEPT quest", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(prof->gold > savedGold && prof->daTauStreak == savedStreak + 1,
                            "gold & streak updated on turn-in", outReason, outReasonSize);

  prof->gold = savedGold;
  prof->daTauPoints = savedPts;
  prof->daTauStreak = savedStreak;
  prof->daTauTotalCompleted = savedTotal;
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_NetP2PExploreOptStep(int frameInCase, char *outReason, int outReasonSize) {
  if (frameInCase > 0) return AUTOTEST_PASS;

  int h  = Entity_SpawnAgent((Vector3){ 10.0f, 0.0f, 10.0f }, 100.0f, 3, TEAM_ALLY, ARCH_HERO);
  int m1 = Entity_SpawnAgent((Vector3){ 25.0f, 0.0f, 10.0f }, 50.0f,  3, TEAM_ENEMY, ARCH_MINION);
  int m2 = Entity_SpawnAgent((Vector3){ 120.0f, 0.0f, 10.0f }, 50.0f, 3, TEAM_ENEMY, ARCH_MINION); // > 45m
  int b1 = Entity_SpawnAgent((Vector3){ 140.0f, 0.0f, 10.0f }, 500.0f, 3, TEAM_ENEMY, ARCH_BOSS);   // > 45m but BOSS!
  Entity_SetDuelFlag(h, true);
  unsigned char monMeta = (unsigned char)((MONSTER_LEAPER & 0x3u) |
                                          ((MON_STATE_TELEGRAPH & 0x7u) << 2) |
                                          ((5u & 0x7u) << 5));
  Entity_SetNetMonsterMeta(m1, monMeta);
  Entity_SetFacingYaw(m1, 1.57f);

  // Verify client-authoritative pose round-trips in PlayerIntent
  PlayerIntent poseIn = { 0 };
  poseIn.castSkillSlot = -1;
  poseIn.hasClientPose = true;
  poseIn.clientInAir   = true;
  poseIn.clientDashing = true;
  poseIn.clientPos     = (Vector3){ 42.5f, 1.25f, -18.0f };
  poseIn.clientYaw     = 2.0f;
  unsigned char ibuf[64];
  int ilen = Net_PackIntent(&poseIn, ibuf, (int)sizeof(ibuf));
  PlayerIntent poseOut = { 0 };
  bool okPose = (ilen == 33) && Net_UnpackIntent(&poseOut, ibuf, ilen) &&
                poseOut.hasClientPose && poseOut.clientInAir && poseOut.clientDashing &&
                fabsf(poseOut.clientPos.x - 42.5f) < 0.1f &&
                fabsf(poseOut.clientPos.z + 18.0f) < 0.1f;

  unsigned char buf[1024];
  int bytes = Net_PackAgentSnapshotFor((Vector3){ 10.0f, 0.0f, 10.0f }, NET_INTEREST_RADIUS, buf, (int)sizeof(buf));
  bool ok = AutoTest_ExpectTrue(okPose, "client pose round-trips in 33B intent", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(bytes > 0 && bytes <= 4 + 4 * 18, "quantized packet <= 18B/agent", outReason, outReasonSize);

  NetAgentState out[16];
  int n = Net_UnpackAgentSnapshot(out, 16, buf, bytes);
  bool hasHero = false, hasNearMinion = false, hasFarMinion = false, hasFarBoss = false, duelPreserved = false;
  bool hasMonMeta = false;
  for (int i = 0; i < n; i++) {
    if (out[i].agentId == h) {
      hasHero = true;
      duelPreserved = (out[i].flags & 8) != 0;
    }
    if (out[i].agentId == m1) {
      hasNearMinion = true;
      hasMonMeta = (out[i].flags == monMeta) && (fabsf(out[i].yaw - 1.57f) < 0.1f);
    }
    if (out[i].agentId == m2) hasFarMinion = true;
    if (out[i].agentId == b1) hasFarBoss = true;
  }
  ok &= AutoTest_ExpectTrue(hasHero && duelPreserved, "hero & duelFlag synced", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(hasNearMinion && !hasFarMinion, "interest culling filters >45m minions", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(hasMonMeta, "monster kind/telegraph/yaw replicated in 18B snapshot", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(hasFarBoss, "distant boss always synced", outReason, outReasonSize);

  Entity_ApplyDamage(h, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(m1, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(m2, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(b1, 1e9f, (Vector3){ 0 });
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_DesertSandboxAndWeatherStep(int frameInCase, char *outReason, int outReasonSize)
{
  (void)frameInCase;
  const OWRealmDef *realm = OWRealm_GetDesertEarth();
  OW_Init(realm, false);

  // 1. 3-state PK rules: PEACE blocks, SPAR clamps at 1 HP, SLAUGHTER attacks non-safe targets
  int h1 = Entity_SpawnAgent((Vector3){ 120.0f, 0.0f, 170.0f }, 100.0f, 3, TEAM_ALLY, ARCH_HERO);
  int h2 = Entity_SpawnAgent((Vector3){ 123.0f, 0.0f, 170.0f }, 100.0f, 3, TEAM_ALLY, ARCH_HERO);
  bool ok = AutoTest_ExpectTrue(h1 >= 0 && h2 >= 0, "spawned two open-world heroes", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(!Entity_CanDamageTarget(h1, h2), "PEACE blocks hero damage", outReason, outReasonSize);

  Entity_SetPkMode(h1, PK_MODE_SPAR);
  Entity_SetPkMode(h2, PK_MODE_SPAR);
  ok &= AutoTest_ExpectTrue(Entity_CanDamageTarget(h1, h2), "SPAR allows mutual spar damage", outReason, outReasonSize);
  Entity_ApplyDamageFrom(h2, h1, 500.0f, 1.0f, (Vector3){ 0 });
  const Agent *a2 = Entity_GetAgent(h2);
  int attId = -1;
  bool sparEnded = Entity_ConsumeSparDefeated(h2, &attId);
  ok &= AutoTest_ExpectTrue(a2 != NULL && a2->health >= 0.99f && a2->health <= 1.01f && sparEnded && attId == h1,
                            "SPAR non-lethal clamp holds at 1.0 HP and flags sparDefeated", outReason, outReasonSize);

  Entity_SetPkMode(h1, PK_MODE_SLAUGHTER);
  Entity_SetPkMode(h2, PK_MODE_PEACE);
  ok &= AutoTest_ExpectTrue(Entity_CanDamageTarget(h1, h2), "SLAUGHTER can attack non-safe hero", outReason, outReasonSize);
  Entity_SetSafeZone(h2, true);
  ok &= AutoTest_ExpectTrue(!Entity_CanDamageTarget(h1, h2), "SafeZone blocks SLAUGHTER", outReason, outReasonSize);

  Entity_ApplyDamage(h1, 1e9f, (Vector3){ 0 });
  Entity_ApplyDamage(h2, 1e9f, (Vector3){ 0 });

  // 2. Data-driven Weather cycling (4 desert profiles)
  ok &= AutoTest_ExpectTrue(OWWeather_GetProfileCount() == 4, "Desert realm defines 4 weather profiles", outReason, outReasonSize);
  OWWeather_SetWeather(1, 30.0f);
  ok &= AutoTest_ExpectTrue(OWWeather_GetCurrentIndex() == 1 && OWWeather_GetMoveSpeedMult() > 1.2f,
                            "Sandstorm grants tailwind speed bonus", outReason, outReasonSize);
  OWWeather_SetWeather(2, 30.0f);
  ok &= AutoTest_ExpectTrue(OWWeather_GetCurrentIndex() == 2 && OWWeather_GetXpMult() >= 1.49f,
                            "Mirage weather grants 1.5x skill XP multiplier", outReason, outReasonSize);

  // 3. Data-driven Spawner presets & Clear
  PlayerEntity tmpPlayer = { 0 };
  tmpPlayer.agentId = Entity_SpawnAgent((Vector3){ 120.0f, 0.0f, 170.0f }, 100.0f, 3, TEAM_ALLY, ARCH_HERO);
  ok &= AutoTest_ExpectTrue(OWSandbox_TriggerPreset(&tmpPlayer, 0), "Spawn monster pack preset succeeds", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(OWSandbox_GetActiveCustomSpawnCount() == realm->spawnerPresets[0].count, "preset monster pack spawned", outReason, outReasonSize);
  OWSandbox_ClearCustomSpawns();
  ok &= AutoTest_ExpectTrue(OWSandbox_GetActiveCustomSpawnCount() == 0, "ClearCustomSpawns removes all spawned monsters", outReason, outReasonSize);
  Entity_ApplyDamage(tmpPlayer.agentId, 1e9f, (Vector3){ 0 });

  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_SpatialHashEquivalenceStep(int frameInCase, char *outReason, int outReasonSize)
{
  (void)frameInCase;
  Entity_Init();
  int ids[200];
  int spawned = 0;
  for (int i = 0; i < 200; i++) {
    Vector3 p = {
      (float)((i * 73) % 700) + 20.0f,
      0.0f,
      (float)((i * 137) % 1100) + 20.0f
    };
    AgentTeam team = (i % 3 == 0) ? TEAM_ALLY : TEAM_ENEMY;
    ids[i] = Entity_SpawnAgent(p, 50.0f, i % 5, team, ARCH_MINION);
    if (ids[i] >= 0) spawned++;
  }
  bool ok = AutoTest_ExpectTrue(spawned == 200, "spawned 200 test agents", outReason, outReasonSize);

  for (int q = 0; q < 25; q++) {
    Vector3 center = { (float)((q * 97) % 700) + 20.0f, 0.0f, (float)((q * 193) % 1100) + 20.0f };
    float r = 2.0f + (float)(q % 6) * 3.5f;
    int got[MAX_AGENTS];
    int gotCount = Entity_GetNearbyTargets(center, r, got, MAX_AGENTS);

    int expected = 0;
    for (int i = 0; i < MAX_AGENTS; i++) {
      const Agent *a = Entity_GetAgent(i);
      if (!a) continue;
      float dx = a->position.x - center.x;
      float dz = a->position.z - center.z;
      if (dx * dx + dz * dz <= r * r) expected++;
    }
    if (gotCount != expected) {
      ok = AutoTest_ExpectTrue(false, "spatial hash query count matches brute-force", outReason, outReasonSize);
      break;
    }
  }
  for (int i = 0; i < 200; i++) {
    if (ids[i] >= 0) Entity_ApplyDamage(ids[i], 1e9f, (Vector3){ 0 });
  }
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_HordeSwarmAIStressStep(int frameInCase, char *outReason, int outReasonSize)
{
  (void)frameInCase;
  Entity_Init();
  AI_Init();
  Combat_Init();
  Entity_SetPlayableRect(0.0f, 300.0f, 0.0f, 300.0f);

  Vector3 safeC = { 200.0f, 0.0f, 200.0f };
  AI_SetSafeZone(safeC, 18.0f);
  int heroId = Entity_SpawnAgent((Vector3){ 100.0f, 0.0f, 100.0f }, 500.0f, 0, TEAM_ALLY, ARCH_HERO);
  bool ok = AutoTest_ExpectTrue(heroId >= 0, "spawned test hero", outReason, outReasonSize);

  AIHordeZoneDef hz = {
    .center = { 100.0f, 0.0f, 100.0f },
    .radius = 45.0f,
    .element = 3,
    .baseCount = 160,
    .maxConcurrent = 180,
    .waveIntervalSec = 4.0f,
    .waveBatchSize = 10,
    .leaperRatio = 0.2f,
    .spitterRatio = 0.15f,
    .eliteCount = 2
  };
  AI_RegisterHordeZone(&hz);

  double t0 = GetTime();
  for (int f = 0; f < 90; f++) {
    Combat_BeginFrame();
    Entity_Update(1.0f / 60.0f);
    AI_Update(1.0f / 60.0f);
    Combat_Update(1.0f / 60.0f);
  }
  double elapsedMs = (GetTime() - t0) * 1000.0;
  double msPerTick = elapsedMs / 90.0;

  AIMonsterRenderInfo rinfo[AI_MAX_CAMP_MONSTERS];
  int activeCount = AI_QueryMonsterRenderData(rinfo, AI_MAX_CAMP_MONSTERS);
  ok &= AutoTest_ExpectTrue(activeCount >= 120, "horde zone woke >= 120 simultaneous monsters", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(msPerTick < 6.0, "90-frame horde AI+Spatial+Combat tick under budget", outReason, outReasonSize);

  // Check Boids separation: average nearest-neighbor distance > 0.65m
  double nnSum = 0.0;
  for (int i = 0; i < activeCount; i++) {
    float bestSq = 1e9f;
    for (int j = 0; j < activeCount; j++) {
      if (i == j) continue;
      float dx = rinfo[i].pos.x - rinfo[j].pos.x;
      float dz = rinfo[i].pos.z - rinfo[j].pos.z;
      float d2 = dx * dx + dz * dz;
      if (d2 < bestSq) bestSq = d2;
    }
    nnSum += sqrt((double)bestSq);
  }
  double avgNN = (activeCount > 1) ? (nnSum / (double)activeCount) : 1.0;
  ok &= AutoTest_ExpectTrue(avgNN > 0.65, "boids separation prevents stacking collapse", outReason, outReasonSize);

  AI_ClearHordeZones();
  AI_ClearMonsterCamps();
  Entity_ClearPlayableRect();
  Entity_ApplyDamage(heroId, 1e9f, (Vector3){ 0 });
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_DemDualScaleTiledStep(int frameInCase, char *outReason, int outReasonSize)
{
  (void)frameInCase;
  int sqIdx = -1;
  for (int i = 0; i < MapManager_GetCount(); i++) {
    if (strcmp(MapManager_GetName(i), "SONG_QUAO") == 0) { sqIdx = i; break; }
  }
  bool ok = AutoTest_ExpectTrue(sqIdx >= 0, "SONG_QUAO map registered", outReason, outReasonSize);
  if (sqIdx < 0) return AUTOTEST_FAIL;

  MapManager_SetScaleMode(MAP_SCALE_MOBA);
  MapManager_SetActiveIndex(sqIdx);
  Vector3 mobaCenter; float mobaRadius;
  MapManager_GetActiveBounds(&mobaCenter, &mobaRadius);

  MapManager_SetScaleMode(MAP_SCALE_OPEN_WORLD);
  MapManager_SetActiveIndex(sqIdx);
  Vector3 owCenter; float owRadius;
  MapManager_GetActiveBounds(&owCenter, &owRadius);

  ok &= AutoTest_ExpectTrue(owRadius >= mobaRadius * 3.8f, "Open World scale expands bounds 4x over MOBA", outReason, outReasonSize);
  float rMinX, rMaxX, rMinZ, rMaxZ;
  ok &= AutoTest_ExpectTrue(MapManager_GetActivePlayableRect(&rMinX, &rMaxX, &rMinZ, &rMaxZ), "Playable rect active", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue((rMaxX - rMinX) > 650.0f && (rMaxZ - rMinZ) > 1000.0f, "Open World spans > 650m x 1000m", outReason, outReasonSize);

  Vector3 sp = MapManager_GetActiveSpawnPoint();
  ok &= AutoTest_ExpectTrue(sp.y > -10.0f, "Open World spawn point has valid ground height", outReason, outReasonSize);

  // Restore MOBA scale for remaining tests
  MapManager_SetScaleMode(MAP_SCALE_MOBA);
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_BotUtilityAIStep(int frameInCase, char *outReason, int outReasonSize)
{
  (void)frameInCase;
  Entity_Init();
  AI_Init();
  Combat_Init();
  Entity_SetArenaBounds((Vector3){ 6.0f, 0.0f, 4.4f }, 30.0f);

  // 1. Spawn bot with explicit persona + verify profile metadata
  int botId = AI_SpawnHeroBotEx((Vector3){ 6.0f, 0.0f, 4.4f }, TEAM_ALLY, AI_PERSONA_WANDERER, NULL);
  bool ok = AutoTest_ExpectTrue(botId >= 0, "AI_SpawnHeroBotEx returns valid agentId", outReason, outReasonSize);
  AIBotProfile prof = { 0 };
  ok &= AutoTest_ExpectTrue(AI_GetHeroBotProfile(botId, &prof) && prof.displayName[0] != '\0',
                            "bot has valid Wuxia profile & displayName", outReason, outReasonSize);

  int strikeIdx = Skill_GetIndexByName("TVKP_SO_TUYET_DIEM_KIEM");
  int healIdx = Skill_GetIndexByName("TVKP_TUYET_VUC_TINH_TAM");
  if (strikeIdx >= 0) Entity_SetEquippedSkill(botId, 0, strikeIdx, 0);
  if (healIdx >= 0) Entity_SetEquippedSkill(botId, 5, healIdx, 0);

  // 2. Open-World mode: spawn camp monster & verify bot attacks/damages it
  int monId = AI_SpawnOneShotMonster((Vector3){ 10.5f, 0.0f, 4.4f }, 2, MONSTER_SWARM_MELEE);
  const Agent *monInit = Entity_GetAgent(monId);
  float monHp0 = monInit ? monInit->health : 30.0f;

  AIBotWorldContext owCtx = {
      .mode = AI_BOT_MODE_OPEN_WORLD,
      .safeCenter = (Vector3){ 0.0f, 0.0f, 0.0f },
      .safeRadius = 3.0f,
      .npcQuestPos = (Vector3){ 0.0f, 0.0f, 0.0f },
      .allyBossId = -1,
      .enemyBossId = -1
  };
  AI_SetBotWorldContext(&owCtx);

  for (int f = 0; f < 90; f++) {
    Combat_BeginFrame();
    Entity_Update(1.0f / 60.0f);
    AI_Update(1.0f / 60.0f);
    UpdateSkillManager(1.0f / 60.0f, (Vector3){ 10.5f, 0.0f, 4.4f }, 0.5f);
    Combat_Update(1.0f / 60.0f);
  }
  const Agent *monAfter = Entity_GetAgent(monId);
  ok &= AutoTest_ExpectTrue(monAfter == NULL || monAfter->health < monHp0,
                            "Open-world bot targets and damages camp monster", outReason, outReasonSize);

  // 3. MOBA Escort mode: Spirit Orb contest moves bot toward orb
  AI_ClearMonsterCamps();
  const Agent *baBefore = Entity_GetAgent(botId);
  Vector3 orbPos = { baBefore ? baBefore->position.x + 8.0f : 14.0f, 0.0f, 4.4f };
  float distBefore = baBefore ? fabsf(baBefore->position.x - orbPos.x) : 8.0f;
  AIBotWorldContext mobaCtx = {
      .mode = AI_BOT_MODE_MOBA_ESCORT,
      .allyBossId = -1,
      .enemyBossId = -1,
      .spiritOrbActive = true,
      .spiritOrbPos = orbPos
  };
  AI_SetBotWorldContext(&mobaCtx);
  for (int f = 0; f < 45; f++) {
    Entity_Update(1.0f / 60.0f);
    AI_Update(1.0f / 60.0f);
  }
  const Agent *baAfter = Entity_GetAgent(botId);
  float distAfter = baAfter ? fabsf(baAfter->position.x - orbPos.x) : 999.0f;
  ok &= AutoTest_ExpectTrue(distAfter < distBefore - 0.5f,
                            "MOBA bot moves to contest active Spirit Orb", outReason, outReasonSize);

  // 4. Social emote reply
  int senderId = Entity_SpawnAgent(baAfter ? baAfter->position : (Vector3){ 6.0f, 0.0f, 4.4f },
                                   100.0f, 0, TEAM_ALLY, ARCH_HERO);
  AI_NotifyBotSocialEvent(senderId, botId, 1);
  for (int f = 0; f < 100; f++) {
    AI_Update(1.0f / 60.0f);
  }
  AIBotSocialEvent sev[4];
  int nsev = AI_PollBotSocialEvents(sev, 4);
  ok &= AutoTest_ExpectTrue(nsev >= 1 && sev[0].agentId == botId && sev[0].emoteId == 1,
                            "Bot replies to Greet social emote", outReason, outReasonSize);

  AI_ClearHeroBots();
  AI_SetBotWorldContext(NULL);
  Entity_ApplyDamage(senderId, 1e9f, (Vector3){ 0 });
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_MatchLayoutAndLaneAIStep(int frameInCase, char *outReason, int outReasonSize)
{
  (void)frameInCase;
  Entity_Init();
  AI_Init();
  Boss_ClearAll();
  Combat_Init();
  Vector3 center = { 6.0f, 0.0f, 4.4f };
  Entity_SetArenaBounds(center, 30.0f);

  // 1. Symmetric MatchLayout_Compute
  MatchLayout ml;
  MatchLayout_Compute(center, 30.0f, true, 2, &ml);
  bool ok = AutoTest_ExpectTrue(ml.bossRoutes[0].waypointCount == 5 && ml.bossRoutes[1].waypointCount == 5,
                                "MatchLayout produces 5-waypoint dual-lane Boss routes", outReason, outReasonSize);
  float end0 = fabsf(ml.bossRoutes[0].waypoints[4].x - center.x) + fabsf(ml.bossRoutes[0].waypoints[4].z - center.z);
  float end1 = fabsf(ml.bossRoutes[1].waypoints[4].x - center.x) + fabsf(ml.bossRoutes[1].waypoints[4].z - center.z);
  ok &= AutoTest_ExpectTrue(end0 < 0.5f && end1 < 0.5f,
                            "Both Boss routes converge at arenaCenter", outReason, outReasonSize);
  float spawnSep = fabsf(ml.heroSpawns[0][0].x - ml.heroSpawns[1][0].x);
  ok &= AutoTest_ExpectTrue(spawnSep >= 12.0f &&
                            ml.heroSpawns[0][0].x < center.x &&
                            ml.heroSpawns[1][0].x > center.x,
                            "Team spawns are symmetrically separated across arenaCenter", outReason, outReasonSize);

  // 2. Boss weighted targeting: Hero > Minion at equal distance
  int bossId = Boss_SpawnSlot(0, &BOSS_HAC_DIEN_TON_GIA, center, TEAM_ALLY);
  int minId = Entity_SpawnAgent((Vector3){ center.x + 5.0f, 0.0f, center.z }, 50.0f, 0, TEAM_ENEMY, ARCH_MINION);
  int heroId = Entity_SpawnAgent((Vector3){ center.x - 5.0f, 0.0f, center.z }, 100.0f, 0, TEAM_ENEMY, ARCH_HERO);
  Boss_Update(0.05f);
  const Agent *ba = Entity_GetAgent(bossId);
  ok &= AutoTest_ExpectTrue(ba != NULL && ba->facingYaw < 0.0f,
                            "Boss prioritizes enemy Hero (-X) over equidistant Minion (+X)", outReason, outReasonSize);
  (void)minId;
  (void)heroId;

  // 3. 2-Role Minion Wave: spawns Vanguard + Ranged Spirit & fires bolts
  int waveCount = AI_SpawnMinionWave(bossId, 3);
  ok &= AutoTest_ExpectTrue(waveCount == 3, "AI_SpawnMinionWave spawns 3 lane minions", outReason, outReasonSize);
  int rangedFound = 0;
  for (int i = 0; i < MAX_AGENTS; i++) {
    const Agent *a = Entity_GetAgent(i);
    if (a && a->archetype == ARCH_MINION && a->team == TEAM_ALLY) {
      if ((a->netMonsterMeta & 0x3u) == MONSTER_RANGED_CASTER) rangedFound++;
    }
  }
  ok &= AutoTest_ExpectTrue(rangedFound == 1, "3-minion wave contains 1 Ranged Spirit Caster", outReason, outReasonSize);

  for (int f = 0; f < 85; f++) {
    Combat_BeginFrame();
    Entity_Update(1.0f / 60.0f);
    AI_Update(1.0f / 60.0f);
    Combat_Update(1.0f / 60.0f);
  }
  AIMinionBoltRenderInfo bolts[16];
  int nb = AI_QueryMinionBolts(bolts, 16);
  ok &= AutoTest_ExpectTrue(nb >= 1, "Ranged lane minion fires MinionBolts at opposing target", outReason, outReasonSize);

  Boss_ClearAll();
  AI_ClearMonsterCamps();
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_OwProfileNamelessStep(int frameInCase, char *outReason, int outReasonSize)
{
  (void)frameInCase;
  bool ok = true;
  bool prevDev = PlayerProfile_IsDevUnlockAll();
  PlayerProfile_SetGlobalPersistenceEnabled(false);
  PlayerProfile_SetDevUnlockAll(false);
  PlayerProfile_ResetNewJourney();

  PlayerProfile *p = PlayerProfile_GetGlobal();
  ok &= AutoTest_ExpectTrue(p->cultivationRealm == CULT_PHAM_NHAN, "Nameless save starts at Phàm Nhân", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(p->cultivationQi == 0u, "Nameless save starts with 0 Qi", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(p->lastRealmId == 1, "Nameless save starts in Sông Quao (realmId=1)", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(PlayerProfile_CountUnlockedSkills() == 0, "Nameless save starts with 0 unlocked skills", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(p->equippedSkillNames[0][0] == '\0', "Nameless save starts with empty skill slot 0", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(PlayerProfile_GetUnlockedSkillSlotCount(false) == 2, "Phàm Nhân unlocks 2 slots in PvE", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(PlayerProfile_GetUnlockedSkillSlotCount(true) == PROFILE_SKILL_SLOTS, "PvP always has all 7 slots", outReason, outReasonSize);

  // Verify JSON v2 roundtrip persistence to scratch temp file
  p->cultivationRealm = CULT_HAU_THIEN;
  p->cultivationQi = 315u;
  PlayerProfile_UnlockTamPhap(TP_THANH_TAM_DAN_KHI);
  PlayerProfile_SetStoryFlag(SFLAG_FAST_TRAVEL_OPEN);
  PlayerProfile_MarkDiscoveredPoi(10);
  PlayerProfile_UnlockLore(3);
  PlayerProfile_UnlockSkillByName("NDTC_XA_ANH_DOC_CHUONG", true);

  const char *tmpPath = "autotest_output/test_profile_v2.json";
  ok &= AutoTest_ExpectTrue(PlayerProfile_SaveToFile(p, tmpPath), "Save v2 profile JSON succeeds", outReason, outReasonSize);
  PlayerProfile loaded = { 0 };
  ok &= AutoTest_ExpectTrue(PlayerProfile_LoadFromFile(&loaded, tmpPath), "Load v2 profile JSON succeeds", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(loaded.cultivationRealm == CULT_HAU_THIEN, "Loaded realm matches Hậu Thiên", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(loaded.cultivationQi == 315u, "Loaded Qi matches 315", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(loaded.activeTamPhapMain == TP_THANH_TAM_DAN_KHI, "Loaded Main Tâm Pháp matches", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue((loaded.unlockedLoreMask & (1u << 3)) != 0u, "Loaded Lore bit preserved", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(strcmp(loaded.equippedSkillNames[0], "NDTC_XA_ANH_DOC_CHUONG") == 0, "Auto-equipped learned skill preserved", outReason, outReasonSize);
  remove(tmpPath);

  Entity_ClearPlayableRect();
  PlayerProfile_SetDevUnlockAll(prevDev);
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

// Developer mode ([F9] HUD chip in open world): ON = all skills learned +
// all slots open; OFF = organic unlocks again; and the mode is virtual, so
// saving while ON must not persist any unlock into the profile file.
static AutoTestResult AutoTest_OwDevUnlockAllToggleStep(int frameInCase, char *outReason, int outReasonSize)
{
  (void)frameInCase;
  bool ok = true;
  bool prevDev = PlayerProfile_IsDevUnlockAll();
  PlayerProfile_SetGlobalPersistenceEnabled(false);
  PlayerProfile_SetDevUnlockAll(false);
  PlayerProfile_ResetNewJourney();

  int total = GetRegisteredSkillCount();
  if (total > MAX_PROFILE_SKILLS) total = MAX_PROFILE_SKILLS;
  ok &= AutoTest_ExpectTrue(total > 0, "Skills registered for dev-unlock test", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(!PlayerProfile_IsDevUnlockAll(), "Dev mode starts OFF", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(PlayerProfile_CountUnlockedSkills() == 0, "Fresh profile has 0 learned skills", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(!PlayerProfile_IsSkillUnlocked(total - 1), "Last skill locked while dev OFF", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(!PlayerProfile_IsSlotUnlocked(PROFILE_SKILL_SLOTS - 1, false), "Slot 7 locked at Phàm Nhân while dev OFF", outReason, outReasonSize);

  PlayerProfile_SetDevUnlockAll(true);
  ok &= AutoTest_ExpectTrue(PlayerProfile_IsDevUnlockAll(), "Dev mode ON after toggle", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(PlayerProfile_CountUnlockedSkills() == total, "Dev ON: every registered skill learned", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(PlayerProfile_IsSkillUnlocked(0) && PlayerProfile_IsSkillUnlocked(total - 1), "Dev ON: first+last skill learned", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(PlayerProfile_GetUnlockedSkillSlotCount(false) == PROFILE_SKILL_SLOTS, "Dev ON: all 7 slots open", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(PlayerProfile_IsSlotUnlocked(PROFILE_SKILL_SLOTS - 1, false), "Dev ON: slot 7 open", outReason, outReasonSize);

  // Virtual unlock: a save written while dev ON carries no learned skills.
  const char *tmpPath = "autotest_output/test_dev_unlock.json";
  ok &= AutoTest_ExpectTrue(PlayerProfile_SaveToFile(PlayerProfile_GetGlobal(), tmpPath), "Save profile while dev ON succeeds", outReason, outReasonSize);

  PlayerProfile_SetDevUnlockAll(false);
  ok &= AutoTest_ExpectTrue(PlayerProfile_CountUnlockedSkills() == 0, "Dev OFF restores 0 learned skills", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(!PlayerProfile_IsSkillUnlocked(total - 1), "Dev OFF locks last skill again", outReason, outReasonSize);

  PlayerProfile loaded = { 0 };
  ok &= AutoTest_ExpectTrue(PlayerProfile_LoadFromFile(&loaded, tmpPath), "Load dev-ON save succeeds", outReason, outReasonSize);
  bool anyPersisted = false;
  for (int i = 0; i < total; i++) if (loaded.skillUnlocked[i]) anyPersisted = true;
  ok &= AutoTest_ExpectTrue(!anyPersisted, "Dev unlocks not persisted into save file", outReason, outReasonSize);
  remove(tmpPath);

  PlayerProfile_SetDevUnlockAll(prevDev);
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_OwCultivationPvpIsolationStep(int frameInCase, char *outReason, int outReasonSize)
{
  (void)frameInCase;
  bool ok = true;
  bool prevDev = PlayerProfile_IsDevUnlockAll();
  PlayerProfile_SetGlobalPersistenceEnabled(false);
  PlayerProfile_SetDevUnlockAll(false);
  PlayerProfile_ResetNewJourney();

  PlayerProfile *p = PlayerProfile_GetGlobal();
  p->cultivationRealm = CULT_TIEN_THIEN;
  PlayerProfile_UnlockTamPhap(TP_HAU_THO_BAT_DONG);
  PlayerProfile_UnlockTamPhap(TP_LIET_DUONG_PHAN_HUYET);
  OWCultivation_EquipTamPhap(TP_HAU_THO_BAT_DONG, false);
  OWCultivation_EquipTamPhap(TP_LIET_DUONG_PHAN_HUYET, true);

  AgentPvEBonuses b = { .moveSpeedMult = 1.0f, .damageOutMult = 1.0f, .damageTakenMult = 1.0f, .manaRegenMult = 1.0f };
  OWCultivation_AccumulatePvEBonuses(&b);
  ok &= AutoTest_ExpectTrue(b.bonusMaxHealth > 120.0f, "Tiên Thiên + Main/Sub Tâm Pháp adds >120 PvE HP", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(b.damageOutMult > 1.40f, "Tiên Thiên + Tâm Pháp boosts PvE damageOutMult", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(b.damageTakenMult < 0.80f, "Tiên Thiên + Hậu Thổ reduces PvE damageTakenMult", outReason, outReasonSize);

  // Verify PvP normalization clears bonuses cleanly
  int aid = Entity_SpawnAgent((Vector3){ 0, 0, 0 }, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
  Entity_SetPvEBonuses(aid, &b);
  ok &= AutoTest_ExpectTrue(Entity_GetAgent(aid)->maxHealth > 200.0f, "PvE bonuses increase agent maxHealth", outReason, outReasonSize);
  Entity_SetPvEBonuses(aid, NULL);
  ok &= AutoTest_ExpectTrue(fabsf(Entity_GetAgent(aid)->maxHealth - 100.0f) < 0.1f, "PvP clears cultivation bonuses back to 100 HP", outReason, outReasonSize);
  Entity_ApplyDamage(aid, 1e9f, (Vector3){ 0 });

  Entity_ClearPlayableRect();
  PlayerProfile_SetDevUnlockAll(prevDev);
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_OwStoryAct1FlowStep(int frameInCase, char *outReason, int outReasonSize)
{
  (void)frameInCase;
  bool ok = true;
  bool prevDev = PlayerProfile_IsDevUnlockAll();
  PlayerProfile_SetGlobalPersistenceEnabled(false);
  PlayerProfile_SetDevUnlockAll(false);
  PlayerProfile_ResetNewJourney();

  OW_Init(OWRealm_GetSongQuao(1), false);
  const StoryQuestDef *q0 = OWStory_GetActiveQuest();
  ok &= AutoTest_ExpectTrue(q0 != NULL && q0->questId == 0, "Act I starts at Q00 Sương Sớm Bạch Khê", outReason, outReasonSize);

  // Step through Q00 dialogue with Trần Mộc Bá
  OWStory_TryInteractNpc(NPC_TRAN_MOC_BA, NULL, s_player);
  ok &= AutoTest_ExpectTrue(OWStory_IsDialogueOpen(), "Interacting with Trần Mộc Bá opens dialogue", outReason, outReasonSize);
  for (int i = 0; i < 12 && OWStory_IsDialogueOpen(); i++) OWStory_AdvanceDialogue(0);
  ok &= AutoTest_ExpectTrue(OWStory_GetActiveQuest()->questId == 1, "Q00 advances to Q01 Quyền Cước Nhập Môn", outReason, outReasonSize);

  // Hit training dummy 3 times -> Q02
  OWStory_OnDummyHit();
  OWStory_OnDummyHit();
  OWStory_OnDummyHit();
  ok &= AutoTest_ExpectTrue(OWStory_GetActiveQuest()->questId == 2, "3 dummy hits advance Q01 -> Q02", outReason, outReasonSize);

  // Talk to A Thanh -> Q03
  OWStory_TryInteractNpc(NPC_A_THANH, NULL, s_player);
  for (int i = 0; i < 8 && OWStory_IsDialogueOpen(); i++) OWStory_AdvanceDialogue(0);
  ok &= AutoTest_ExpectTrue(OWStory_GetActiveQuest()->questId == 3, "A Thanh dialogue advances Q02 -> Q03", outReason, outReasonSize);

  // Harvest 2 herbs -> unlocks Thanh Tâm Dẫn Khí Quyết & advances to Q04
  OWStory_OnNodeHarvested(2);
  ok &= AutoTest_ExpectTrue(OWStory_GetActiveQuest()->questId == 4, "Harvesting 2 nodes advances Q03 -> Q04", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(PlayerProfile_HasTamPhap(TP_THANH_TAM_DAN_KHI), "Q03 grants starter Tâm Pháp", outReason, outReasonSize);

  // Breakthrough to Luyện Khí -> advances to Q05
  PlayerProfile_GetGlobal()->cultivationRealm = CULT_LUYEN_KHI;
  OWStory_OnBreakthrough(CULT_LUYEN_KHI);
  ok &= AutoTest_ExpectTrue(OWStory_GetActiveQuest()->questId == 5, "Breakthrough advances Q04 -> Q05", outReason, outReasonSize);

  // Verify Q06 opens Fast Travel + Dã Tẩu
  PlayerProfile_GetGlobal()->currentStoryQuestId = 6;
  OWStory_TryInteractNpc(NPC_TRAN_MOC_BA, NULL, s_player);
  for (int i = 0; i < 12 && OWStory_IsDialogueOpen(); i++) OWStory_AdvanceDialogue(0);
  ok &= AutoTest_ExpectTrue(OWStory_GetActiveQuest()->questId == 7, "Q06 dialogue advances to Q07", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(PlayerProfile_HasStoryFlag(SFLAG_FAST_TRAVEL_OPEN), "Q06 opens Dịch Trạm fast travel", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(PlayerProfile_HasStoryFlag(SFLAG_DATAU_UNLOCKED), "Q06 unlocks Dã Tẩu commissions", outReason, outReasonSize);

  Entity_ClearPlayableRect();
  PlayerProfile_SetDevUnlockAll(prevDev);
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_OwAutoNavQuestFlowStep(int frameInCase, char *outReason, int outReasonSize)
{
  (void)frameInCase;
  bool ok = true;
  bool prevDev = PlayerProfile_IsDevUnlockAll();
  PlayerProfile_SetGlobalPersistenceEnabled(false);
  PlayerProfile_SetDevUnlockAll(false);
  PlayerProfile_ResetNewJourney();

  OW_Init(OWRealm_GetSongQuao(1), false);
  Vector3 npcPos = { 0 };
  ok &= AutoTest_ExpectTrue(OWNpc_GetNpcPosition(NPC_TRAN_MOC_BA, &npcPos), "Trần Mộc Bá NPC position found", outReason, outReasonSize);

  // Isolate from any earlier failing test (e.g. leftover wardrobe modal or stale agent state)
  UI_Wardrobe_Close();
  Control_SetMoveSpeedMult(1.0f);
  Entity_SetPlayableRect(-1000.0f, 1000.0f, -1000.0f, 1000.0f);
  Vector3 startPos = { npcPos.x + 12.0f, MapManager_GetGroundHeightAt(npcPos.x + 12.0f, npcPos.z), npcPos.z };
  int savedAgentId = s_player->agentId;
  int testAgentId = Entity_SpawnAgent(startPos, 100.0f, 1, TEAM_ALLY, ARCH_HERO);
  ok &= AutoTest_ExpectTrue(testAgentId >= 0, "Spawned fresh hero agent for AutoNav test", outReason, outReasonSize);
  s_player->agentId = testAgentId;
  s_player->position = startPos;
  Control_Init(testAgentId);

  ok &= AutoTest_ExpectTrue(OWAutoNav_Start(AUTONAV_SOURCE_STORY, startPos), "AutoNav starts for Q00 Story quest", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(OWAutoNav_IsActive(), "AutoNav is active after start", outReason, outReasonSize);

  // Step auto-navigation up to 240 frames (4s simulated @ 60Hz)
  float camAngle = 0.0f;
  const float dt = 1.0f / 60.0f;
  for (int f = 0; f < 240 && OWAutoNav_IsActive(); f++) {
    PlayerIntent intent = { .castSkillSlot = -1 };
    OWAutoNav_DriveIntent(s_player, &intent, &camAngle, false, dt);
    Control_Apply(&intent, dt);
    Entity_Update(dt);
    const Agent *pa = Entity_GetAgent(testAgentId);
    if (pa) s_player->position = pa->position;
  }

  ok &= AutoTest_ExpectTrue(!OWAutoNav_IsActive(), "AutoNav stops cleanly upon arriving at Trần Mộc Bá", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(OWStory_IsDialogueOpen(), "Arriving at Story NPC auto-opens dialogue", outReason, outReasonSize);
  OWStory_CloseDialogue();

  // Verify instant manual WASD override cancels AutoNav on first frame
  Entity_SetPosition(testAgentId, startPos);
  s_player->position = startPos;
  ok &= AutoTest_ExpectTrue(OWAutoNav_Start(AUTONAV_SOURCE_STORY, startPos), "AutoNav restarts for override test", outReason, outReasonSize);
  PlayerIntent manualIntent = { .moveDir = { 1.0f, 0.0f }, .castSkillSlot = -1 };
  OWAutoNav_DriveIntent(s_player, &manualIntent, &camAngle, false, dt);
  ok &= AutoTest_ExpectTrue(!OWAutoNav_IsActive(), "Manual WASD input cancels AutoNav immediately", outReason, outReasonSize);

  Entity_ApplyDamage(testAgentId, 1e9f, (Vector3){ 0 });
  s_player->agentId = savedAgentId;
  Entity_ClearPlayableRect();
  PlayerProfile_SetDevUnlockAll(prevDev);
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static AutoTestResult AutoTest_OwAutoNavLakeAvoidanceStep(int frameInCase, char *outReason, int outReasonSize)
{
  (void)frameInCase;
  bool ok = true;
  int prevMap = MapManager_GetActiveIndex();
  MapScaleMode prevScale = MapManager_GetScaleMode();

  // Load real SONG_QUAO DEM map at Open-World 4x scale
  MapManager_SetScaleMode(MAP_SCALE_OPEN_WORLD);
  int sqIdx = -1;
  for (int i = 0; i < MapManager_GetCount(); i++) {
    if (strcmp(MapManager_GetName(i), "SONG_QUAO") == 0) { sqIdx = i; break; }
  }
  ok &= AutoTest_ExpectTrue(sqIdx >= 0, "SONG_QUAO map registered", outReason, outReasonSize);
  if (sqIdx < 0) return AUTOTEST_FAIL;
  MapManager_SetActiveIndex(sqIdx);

  float minX = 0, maxX = 0, minZ = 0, maxZ = 0;
  if (MapManager_GetActivePlayableRect(&minX, &maxX, &minZ, &maxZ)) {
    Entity_SetPlayableRect(minX, maxX, minZ, maxZ);
  } else {
    Entity_SetPlayableRect(-2000.0f, 2000.0f, -2000.0f, 2000.0f);
  }

  UI_Wardrobe_Close();
  Control_SetMoveSpeedMult(1.0f);
  OWAutoNav_Init();
  OWAutoNav_RebuildNavGrid();

  // Two dry banks across Hồ Sông Quao (straight chord passes straight through deep lake water!)
  float s = MapManager_GetWorldScaleXZ();
  Vector3 startPos = { 150.0f * s, 0.0f, 246.0f * s };
  startPos.y = MapManager_GetGroundHeightAt(startPos.x, startPos.z);
  Vector3 goalPos  = { 172.0f * s, 0.0f, 208.0f * s };
  goalPos.y = MapManager_GetGroundHeightAt(goalPos.x, goalPos.z);

  int savedAgentId = s_player->agentId;
  int testAgentId = Entity_SpawnAgent(startPos, 100.0f, 1, TEAM_ALLY, ARCH_HERO);
  ok &= AutoTest_ExpectTrue(testAgentId >= 0, "Spawned hero on SW bank of Song Quao Lake", outReason, outReasonSize);
  s_player->agentId = testAgentId;
  s_player->position = startPos;
  Control_Init(testAgentId);

  ok &= AutoTest_ExpectTrue(OWAutoNav_StartToPoint(goalPos, "Bờ Bắc Hồ Sông Quao", 3.2f, startPos),
                            "A* AutoNav starts across Song Quao Lake", outReason, outReasonSize);
  int wpCount = OWAutoNav_GetWaypointCount();
  ok &= AutoTest_ExpectTrue(wpCount >= 2, "A* generated multi-waypoint shoreline detour around lake", outReason, outReasonSize);

  float camAngle = 0.0f;
  const float dt = 1.0f / 60.0f;
  float maxDepthSeen = 0.0f;
  int reversals = 0;
  Vector2 prevDir = { 0.0f, 0.0f };
  bool hasPrevDir = false;

  for (int f = 0; f < 3000 && OWAutoNav_IsActive(); f++) {
    PlayerIntent intent = { .castSkillSlot = -1 };
    OWAutoNav_DriveIntent(s_player, &intent, &camAngle, false, dt);
    float dlen = hypotf(intent.moveDir.x, intent.moveDir.y);
    if (dlen > 0.1f) {
      Vector2 nd = { intent.moveDir.x / dlen, intent.moveDir.y / dlen };
      if (hasPrevDir) {
        float dot = prevDir.x * nd.x + prevDir.y * nd.y;
        if (dot < -0.5f) reversals++; // >120 deg whip reversal
      }
      prevDir = nd;
      hasPrevDir = true;
    }
    Control_Apply(&intent, dt);
    Entity_Update(dt);
    const Agent *pa = Entity_GetAgent(testAgentId);
    if (pa) {
      s_player->position = pa->position;
      float sy = 0.0f, wd = 0.0f;
      if (MapManager_GetWaterInfoAt(pa->position.x, pa->position.z, &sy, &wd) && wd > maxDepthSeen) {
        maxDepthSeen = wd;
      }
    }
  }

  float finalDist = hypotf(s_player->position.x - goalPos.x, s_player->position.z - goalPos.z);
  ok &= AutoTest_ExpectTrue(!OWAutoNav_IsActive() && finalDist <= 4.5f,
                            "Hero reached opposite shore cleanly via A* detour", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(maxDepthSeen <= 0.65f,
                            "Hero avoided deep lake water (depth <= 0.65m)", outReason, outReasonSize);
  ok &= AutoTest_ExpectTrue(reversals == 0,
                            "Zero >120-deg spinning/whip reversals along route", outReason, outReasonSize);

  Entity_ApplyDamage(testAgentId, 1e9f, (Vector3){ 0 });
  s_player->agentId = savedAgentId;
  Entity_ClearPlayableRect();
  MapManager_SetScaleMode(prevScale);
  MapManager_SetActiveIndex(prevMap);
  return ok ? AUTOTEST_PASS : AUTOTEST_FAIL;
}

static const char *const s_nguHanhNames[AGENT_SKILL_SLOTS] = {
  "NHQ_KIM_PHONG_QUYEN", "NHQ_THUY_BA_CHUONG", "NHQ_MOC_DANG_CHUONG",
  "NHQ_HOA_DIEM_QUYEN", "NHQ_THO_CHAN_CUOC", "NHQ_DUONG_KHI", "NHQ_NGU_HANH_HO_THE"
};

static AutoTestResult AutoTest_NguHanhCombat(int frame, char *reason, int size)
{
  (void)frame;
  if (!VoHoc_ValidateSet(VH_SET_NGU_HANH_QUYEN, reason, size)) return AUTOTEST_FAIL;
  NguHanhQuyen_ResetState();
  Ttcp_ResetState();
  bool unlocked[256] = {false};
  int count = GetRegisteredSkillCount();
  if (!AutoTest_ExpectTrue(count <= (int)(sizeof(unlocked) / sizeof(unlocked[0])),
                           "NHQ shop unlock capacity", reason, size)) return AUTOTEST_FAIL;
  AutoTest_ResetArenaToDefault();
  Entity_Init();
  const Vector3 zero = {0};
  const SkillParams params = {.level = 1, .quantity = 1, .sizeScale = 1.0f};
  int ids[AGENT_SKILL_SLOTS];
  for (int i = 0; i < AGENT_SKILL_SLOTS; ++i) {
    const char *name = s_nguHanhNames[i];
    const VoHocSkillDef *def = VoHoc_FindByName(name);
    ids[i] = Skill_GetIndexByName(name);
    int wrongSlot = i < AGENT_STRIKE_SLOTS ? AGENT_STRIKE_SLOTS : 0;
    if (!def || def->setId != VH_SET_NGU_HANH_QUYEN || ids[i] < 0 || ids[i] >= count ||
        !VoHoc_IsSkillRoleCompatibleWithSlot(name, i) || VoHoc_IsSkillRoleCompatibleWithSlot(name, wrongSlot)) {
      snprintf(reason, (size_t)size, "%s missing or incompatible with slot %d", name, i);
      return AUTOTEST_FAIL;
    }
    int gold = 0, element = -1, stones = 0;
    VoHocSetId set = VH_SET_NONE;
    VoHoc_GetSkillUnlockCost(name, unlocked, count, &gold, &element, &stones, &set);
    if (gold != (i == 0 ? 150 : 300) || stones != (i == 0 ? 3 : 6) ||
        element < 0 || element > 4 || set != VH_SET_NGU_HANH_QUYEN) {
      snprintf(reason, (size_t)size, "%s bad price %d/%d elem=%d set=%d", name, gold, stones, element, (int)set);
      return AUTOTEST_FAIL;
    }
    unlocked[ids[i]] = true;
  }

  /* Verify TTCP remains pure 0-mana physical kung-fu with zero elemental riders. */
  Vector3 origin = {0.0f, 0.0f, 0.0f};
  Vector3 aim = {1.5f, 0.0f, 0.0f};
  Vector3 rearPos = {-1.2f, 0.0f, 0.0f};
  int caster = Entity_SpawnAgent(origin, 100.0f, 1, TEAM_ALLY, ARCH_HERO);
  int target = Entity_SpawnAgent(aim, 200.0f, 0, TEAM_ENEMY, ARCH_HERO);
  int rear = Entity_SpawnAgent(rearPos, 100.0f, 0, TEAM_ENEMY, ARCH_HERO);
  const Agent *c = Entity_GetAgent(caster), *t = Entity_GetAgent(target), *r = Entity_GetAgent(rear);
  if (!AutoTest_ExpectTrue(c && t && r, "spawn NHQ agents", reason, size)) return AUTOTEST_FAIL;
  int ttcp0 = Skill_GetIndexByName("TTCP_DON_CUI_QUYEN");
  Entity_RestoreMana(caster, 100.0f);
  float preMana = c->mana;
  CastSkill(ttcp0, caster, origin, aim, params);
  if (!AutoTest_ExpectTrue(ttcp0 >= 0 && fabsf(c->mana - preMana) < 0.01f &&
                           !Entity_HasStatus(target, STATUS_BLEED) &&
                           !Entity_HasStatus(target, STATUS_BURN) &&
                           !Entity_IsRooted(target),
                           "TTCP stays pure 0-mana physical", reason, size)) return AUTOTEST_FAIL;

  /* Equip full 7/7 separate Ngũ Hành Quyền loadout. */
  Entity_SetPosition(target, aim);
  Entity_Heal(target, 200.0f);
  for (int i = 0; i < AGENT_SKILL_SLOTS; ++i) {
    const VoHocSkillDef *def = VoHoc_FindByName(s_nguHanhNames[i]);
    Entity_SetEquippedSkill(caster, i, ids[i], def->element);
  }
  Entity_RestoreMana(caster, 100.0f);

  /* Replay must stay visual-only. */
  SkillManager_SetFreeCast(true);
  CastSkill(ids[0], caster, origin, aim, params);
  SkillManager_SetFreeCast(false);
  UpdateSkillManager(0.60f, aim, 0.35f);
  if (!AutoTest_ExpectFloatNear(t->health, 200.0f, 0.01f, "NHQ replay no dmg", reason, size)) return AUTOTEST_FAIL;

  /* 0: Kim Phong Quyền (Đốn Củi + Kim) -> Bleed + no rear hit. */
  CastSkill(ids[0], caster, origin, aim, params);
  UpdateSkillManager(0.60f, aim, 0.35f);
  if (!AutoTest_ExpectTrue(Entity_HasStatus(target, STATUS_BLEED) && fabsf(t->health - 185.0f) < 0.05f &&
                           fabsf(r->health - 100.0f) < 0.05f, "Kim Phong bleed/front", reason, size))
    return AUTOTEST_FAIL;

  /* 1: Thủy Ba Chưởng (Đẩy Mái Chèo + Thủy) -> fan wave hits front enemy. */
  float preWaterHp = t->health;
  CastSkill(ids[1], caster, origin, aim, params);
  UpdateSkillManager(0.70f, aim, 0.35f);
  if (!AutoTest_ExpectFloatNear(t->health, preWaterHp - 12.0f, 0.05f, "Thuy Ba dmg", reason, size)) return AUTOTEST_FAIL;

  /* 2: Mộc Đằng Chưởng (Đá Gốc Dâu + Mộc) -> Root. */
  Entity_SetPosition(target, aim);
  CastSkill(ids[2], caster, origin, aim, params);
  UpdateSkillManager(0.70f, aim, 0.35f);
  if (!AutoTest_ExpectTrue(Entity_IsRooted(target), "Moc Dang root", reason, size)) return AUTOTEST_FAIL;

  /* 3: Hỏa Diễm Quyền (Phong Trần Bộ + Hỏa) -> lunge + Burn. */
  Entity_SetPosition(caster, origin);
  Entity_SetPosition(target, aim);
  float preFireHp = t->health;
  CastSkill(ids[3], caster, origin, aim, params);
  UpdateSkillManager(0.80f, aim, 0.35f);
  if (!AutoTest_ExpectTrue(Entity_HasStatus(target, STATUS_BURN) &&
                           fabsf(t->health - (preFireHp - 24.5f)) < 0.05f, "Hoa Diem burn/dmg", reason, size))
    return AUTOTEST_FAIL;

  /* 4: Thổ Chấn Cước (Tảo Địa Quét Cước + Thổ) -> 360 sweep hits front AND rear, Stun + Weaken. */
  Entity_SetPosition(caster, origin);
  Entity_SetPosition(target, aim);
  Entity_SetPosition(rear, rearPos);
  float preEarthHp = t->health;
  CastSkill(ids[4], caster, origin, aim, params);
  UpdateSkillManager(0.80f, aim, 0.35f);
  if (!AutoTest_ExpectTrue(Entity_IsStunned(target) && Entity_HasStatus(target, STATUS_WEAKEN) &&
                           fabsf(t->health - (preEarthHp - 16.0f)) < 0.05f &&
                           fabsf(r->health - 84.0f) < 0.05f, "Tho Chan sweep/stun/weaken", reason, size))
    return AUTOTEST_FAIL;

  /* 5: Dưỡng Khí (Dưỡng Tức + Mộc/Khí) -> finite recovery (36 Mana + 24 HP over 4s, then stops). */
  Entity_ApplyDamage(caster, 40.0f, zero);
  Entity_TrySpendMana(caster, c->mana - 20.0f);
  CastSkill(ids[5], caster, origin, aim, params);
  UpdateSkillManager(0.30f, aim, 0.35f);
  for (int k = 0; k < 20; ++k) UpdateSkillManager(0.20f, aim, 0.35f);
  float manaAfter4s = c->mana;
  float hpAfter4s = c->health;
  for (int k = 0; k < 10; ++k) UpdateSkillManager(0.20f, aim, 0.35f);
  if (!AutoTest_ExpectTrue(hpAfter4s > 79.0f && manaAfter4s > 40.0f &&
                           fabsf(c->mana - manaAfter4s) < 0.01f &&
                           fabsf(c->health - hpAfter4s) < 0.01f, "Duong Khi finite regen", reason, size))
    return AUTOTEST_FAIL;

  /* 6: Ngũ Hành Hộ Thể (Thủ Tấn + Thổ/Hộ Thể) -> finite Shield + Cleanse. */
  Entity_ApplyRoot(caster, 1.0f);
  CastSkill(ids[6], caster, origin, aim, params);
  UpdateSkillManager(0.60f, aim, 0.35f);
  if (!AutoTest_ExpectTrue(c->shield >= 33.9f && !Entity_IsRooted(caster), "Ho The shield/cleanse", reason, size))
    return AUTOTEST_FAIL;

  NguHanhQuyen_ResetState();
  return AUTOTEST_PASS;
}

static AutoTestResult AutoTest_NguHanhCapture(int frame, char *reason, int size)
{
  static int slot, elapsed, hit, targetId;
  if (frame == 0) {
    slot = elapsed = 0;
    targetId = -1;
    NguHanhQuyen_ResetState();
    AutoTest_ResetArenaToDefault();
    Entity_Init();
    s_player->agentId = Entity_SpawnAgent(s_player->position, 100, 1, TEAM_ALLY, ARCH_HERO);
    if (!AutoTest_ExpectTrue(s_player->agentId >= 0, "spawn nhq capture player", reason, size))
      return AUTOTEST_FAIL;
    targetId = Entity_SpawnAgent(Vector3Add(s_player->position, (Vector3){2.05f, 0.0f, 0.0f}),
                                 5000.0f, 1, TEAM_ENEMY, ARCH_HERO);
    if (!AutoTest_ExpectTrue(targetId >= 0, "spawn nhq capture target", reason, size))
      return AUTOTEST_FAIL;
    for (int i = 0; i < AGENT_SKILL_SLOTS; ++i)
      Entity_SetEquippedSkill(s_player->agentId, i, Skill_GetIndexByName(s_nguHanhNames[i]), 1);
    camera.fovy = 34.0f;
    return AUTOTEST_RUNNING;
  }
  const char *name = s_nguHanhNames[slot];
  Vector3 p = s_player->position;
  bool isStrike = (slot < AGENT_STRIKE_SLOTS);
  Vector3 strikeTarget = Vector3Add(p, (Vector3){2.05f, 0.0f, 0.0f});
  if (elapsed == 0) {
    const VoHocSkillDef *def = VoHoc_FindByName(name);
    int id = Skill_GetIndexByName(name);
    Vector3 aim = isStrike ? strikeTarget : Vector3Add(p, (Vector3){0.45f, 0.0f, 1.95f});
    Entity_RestoreMana(s_player->agentId, 100);
    Entity_SetPosition(targetId, isStrike ? strikeTarget : Vector3Add(p, (Vector3){25.0f, 0.0f, 25.0f}));
    Entity_Heal(targetId, 5000.0f);
    if (!def || id < 0 || !CastSkill(id, s_player->agentId, p, aim,
            (SkillParams){.level = 1, .quantity = 1, .sizeScale = 1.0f})) {
      snprintf(reason, (size_t)size, "Cannot capture %s", name);
      return AUTOTEST_FAIL;
    }
    Sandbox_FacePlayerToward(s_player, aim);
    hit = (int)ceilf(def->castSecs * 60.0f);
  }
  if (elapsed == hit + 3) {
    char label[96];
    snprintf(label, sizeof(label), "nhq_%s_impact", name);
    Vector3 focus = isStrike ? Vector3Add(p, (Vector3){1.25f, 0.95f, 0.0f})
                             : Vector3Add(p, (Vector3){0.15f, 1.00f, 0.15f});
    float dist = (slot == 1 || slot == 4) ? 4.2f : (isStrike ? 3.35f : 2.95f);
    AutoTest_SaveScreenshotWorld(label, camera, focus, dist);
  }
  if (++elapsed > hit + 95) {
    VFX_EarthSpike_KillAll();
    VFX_EarthCrack_KillAll();
    elapsed = 0;
    if (++slot == AGENT_SKILL_SLOTS) return AUTOTEST_PASS;
  }
  return AUTOTEST_RUNNING;
}

static const char *const s_tvqMoves[AGENT_SKILL_SLOTS] = {
  "TVQ_DAN_LUU", "TVQ_HOI_LAN", "TVQ_TAO_TRIEU", "TVQ_XUYEN_HA",
  "TVQ_HAI_TRIEU", "TVQ_HU_THUY", "TVQ_LOC_VU"
};

static bool AutoTest_WaterSetup(const char *const moves[AGENT_SKILL_SLOTS],
                                char *reason, int size, bool keepMap)
{
  TrieuVuQuyen_ResetState();
  HanBangChuongPhap_ResetState();
  Entity_Init();
  if (!keepMap) AutoTest_ResetArenaToDefault();
  Entity_ClearPlayableRect();
  s_player->position = (Vector3){-6.0f, 0.0f, 4.4f};
  s_player->position.y = MapManager_GetGroundHeightAt(s_player->position.x, s_player->position.z);
  int caster = Entity_SpawnAgent(s_player->position, 100, 0, TEAM_ALLY, ARCH_HERO);
  s_player->agentId = caster;
  CharacterModel_ResetState(&s_player->anim);
  // The sandbox moves its legacy enemy each frame. Keep that slot separate
  // from the stationary training dummy used to verify contact.
  int enemy = Entity_SpawnAgent((Vector3){9, 0, 3.5f}, 100, 0, TEAM_ENEMY, ARCH_HERO);
  SkillManager_SetEnemyAgentId(enemy);
  Sandbox_ResetTrainingDummy();
  if (!AutoTest_ExpectTrue(caster >= 0 && enemy >= 0 && Sandbox_GetTrainingDummyAgentId() >= 0 &&
                           SkillManager_GetAgentAnim(caster) == &s_player->anim,
                           "Water sandbox actors and animation provider", reason, size)) return false;
  for (int i = 0; i < AGENT_SKILL_SLOTS; ++i)
    Entity_SetEquippedSkill(caster, i, Skill_GetIndexByName(moves[i]), 0);
  return true;
}

static bool AutoTest_WaterCastAt(const char *const moves[AGENT_SKILL_SLOTS], int slot,
                                 Vector3 offset, char *reason, int size)
{
  const char *name = moves[slot];
  int id = Skill_GetIndexByName(name), caster = s_player->agentId;
  Vector3 p = s_player->position, aim = Vector3Add(p, offset);
  Entity_SetPosition(Sandbox_GetTrainingDummyAgentId(), slot < AGENT_STRIKE_SLOTS
                     ? aim : (Vector3){6.0f, 0, 8.0f});
  Entity_RestoreMana(caster, 100);
  if (id < 0 || !CastSkill(id, caster, p, aim, (SkillParams){.level=1, .quantity=1, .sizeScale=1}) ||
      !SkillHelper_PlayRequestedAnimation(caster, &s_player->anim)) {
    snprintf(reason, (size_t)size, "%s cast or animation failed (id=%d)", name, id);
    return false;
  }
  Sandbox_FacePlayerToward(s_player, aim);
  return true;
}

static bool AutoTest_TvqSetup(char *reason, int size, bool keepMap)
{
  return AutoTest_WaterSetup(s_tvqMoves, reason, size, keepMap);
}

static bool AutoTest_TvqCastAt(int slot, Vector3 offset, char *reason, int size)
{
  return AutoTest_WaterCastAt(s_tvqMoves, slot, offset, reason, size);
}

static bool AutoTest_TvqCast(int slot, char *reason, int size)
{
  return AutoTest_TvqCastAt(slot, (Vector3){1.8f, 0, 0}, reason, size);
}

// Rear camera isolates disconnected palms, holes in the crest and wall clipping.
static AutoTestResult AutoTest_HaiTrieuRear(int frame, char *reason, int size)
{
  const int slot = 4;
  static bool record, miss;
  static float initialHP;
  if (frame == 0) {
    if (!AutoTest_TvqSetup(reason, size, true)) return AUTOTEST_FAIL;
    Environment_SetTimeOfDaySpeed(0);
    Environment_SetTimeOfDay(0.36f);
    Vector3 origin = MapManager_GetActiveSpawnPoint();
    if (!strcmp(MapManager_GetName(MapManager_GetActiveIndex()), "DEFAULT_ARENA"))
      origin = (Vector3){6, 0, 6};
    origin.y = MapManager_GetGroundHeightAt(origin.x, origin.z);
    TraceLog(LOG_INFO, "TVQ rear %s at %.2f %.2f %.2f",
             MapManager_GetName(MapManager_GetActiveIndex()), origin.x, origin.y, origin.z);
    Entity_SetArenaBounds(origin, 18.0f);
    s_player->position = origin;
    Entity_SetPosition(s_player->agentId, s_player->position);
    camera.fovy = 38;
    const char *video = getenv("WUXING_TVQ_VIDEO");
    record = video && strcmp(video, "1") == 0;
    miss = getenv("WUXING_TVQ_MISS") && !strcmp(getenv("WUXING_TVQ_MISS"), "1");
    const char *output = miss ? "autotest_output/hai_trieu_miss.mp4" : "autotest_output/hai_trieu_rear.mp4";
    if (record && !VFXRecorder_Start(output, 60)) {
      snprintf(reason, (size_t)size, "Rear view recorder unavailable");
      return AUTOTEST_FAIL;
    }
    return AUTOTEST_RUNNING;
  }
  if (frame == 4 && !AutoTest_TvqCastAt(slot, (Vector3){-.9f, 0, -4.5f}, reason, size)) {
    if (record) VFXRecorder_Stop();
    return AUTOTEST_FAIL;
  }
  int dummy = Sandbox_GetTrainingDummyAgentId();
  if (frame == 4) {
    initialHP = Entity_GetAgent(dummy)->health;
    if (miss) Entity_SetPosition(dummy, Vector3Add(s_player->position, (Vector3){6, 0, -4}));
  }
  int t = frame - 4 - (int)ceilf(60 * VoHoc_FindByName(s_tvqMoves[slot])->castSecs);
  if (t == 25 || t == 51 || t == 132) {
    int active = 0;
    LiquidImpact_GetStats(&active, NULL);
    const Agent *a = Entity_GetAgent(dummy);
    bool damaged = a && a->health < initialHP;
    bool expected = t < 132 && (!miss || t > 25);
    TraceLog(LOG_INFO, "TVQ contact t=%d damaged=%d active=%d", t, damaged, active);
    if (!a || damaged == miss || (active > 0) != expected ||
        (t == 51 && TrieuVuQuyen_IsActive(s_player->agentId))) {
      if (record) VFXRecorder_Stop();
      snprintf(reason, (size_t)size, "TVQ hit/settlement mismatch t=%d damaged=%d active=%d", t, damaged, active);
      return AUTOTEST_FAIL;
    }
  }
  if (t == -6 || t == 4 || t == 11 || t == 18 || t == 26 || t == 31 || t == 36 || t == 44 || t == 55 || t == 75 || t == 106) {
    char label[64];
    snprintf(label, sizeof(label), "TVQ_HAI_TRIEU_%s_%d", miss ? "miss" : "rear", t);
    AutoTest_SaveScreenshot(label);
  }
  if (t <= 132) return AUTOTEST_RUNNING;
  if (record && !VFXRecorder_Stop()) {
    snprintf(reason, (size_t)size, "Rear view video export failed");
    return AUTOTEST_FAIL;
  }
  return AUTOTEST_PASS;
}

static AutoTestResult AutoTest_TrieuVuCombat(int frame, char *reason, int size)
{
  (void)frame;
  if (!VoHoc_ValidateSet(VH_SET_TRIEU_VU_QUYEN, reason, size) || !AutoTest_TvqSetup(reason, size, false))
    return AUTOTEST_FAIL;
  int count = GetRegisteredSkillCount();
  if (!AutoTest_ExpectTrue(count <= MAX_PROFILE_SKILLS, "TVQ profile capacity", reason, size))
    return AUTOTEST_FAIL;
  int caster = s_player->agentId;
  const Agent *user = Entity_GetAgent(caster), *target = Entity_GetAgent(Sandbox_GetTrainingDummyAgentId());
  if (!AutoTest_ExpectTrue(user && target && VoHoc_EvalLoadout(user->equippedSkills, AGENT_SKILL_SLOTS).setTier
                           == VO_HOC_TIER_MAJOR_COUNT, "TVQ full set tier", reason, size)) return AUTOTEST_FAIL;
  bool learned[MAX_PROFILE_SKILLS] = {false};
  Entity_ApplyDamage(caster, 45.0f, (Vector3){0});
  for (int slot = 0; slot < AGENT_SKILL_SLOTS; ++slot) {
    const char *name = s_tvqMoves[slot];
    const VoHocSkillDef *def = VoHoc_FindByName(name);
    int id = user->equippedSkills[slot], gold, elem, stones;
    VoHocSetId set;
    VoHoc_GetSkillUnlockCost(name, learned, count, &gold, &elem, &stones, &set);
    if (!def || id < 0 || id >= count || set != VH_SET_TRIEU_VU_QUYEN || elem != 0 ||
        gold != (slot ? 300 : 150) || stones != (slot ? 6 : 3) ||
        !VoHoc_IsSkillRoleCompatibleWithSlot(name, slot)) {
      snprintf(reason, (size_t)size, "%s registry, slot or shop mismatch", name);
      return AUTOTEST_FAIL;
    }
    learned[id] = true;
    float hp = target->health, selfHp = user->health;
    if (!AutoTest_TvqCast(slot, reason, size)) return AUTOTEST_FAIL;
    if (slot == 6) Entity_ApplyRoot(caster, 2.0f);
    // Peak reach in the humanoid bank (foot on the sweep, overhead on the heal).
    static const float reachPhase[] = {0.57f, 0.52f, 0.48f, 0.605f, 0.73f, 0.47f, 0.685f};
    for (int f = 0; f < (int)ceilf((def->castSecs + 0.55f) * 60); ++f) {
      CharacterModel_Update(&s_player->anim, 1.0f/60, false);
      if (f + 1 == (int)roundf(def->castSecs * 60) &&
          !AutoTest_ExpectFloatNear(CharacterModel_GetOneShotProgress(&s_player->anim),
                                    reachPhase[slot], 0.04f, name, reason, size))
        return AUTOTEST_FAIL;
      UpdateSkillManager(1.0f/60, target->position, 0.35f);
    }
    bool ok = slot < AGENT_STRIKE_SLOTS ? target->health < hp
             : slot == 5 ? user->shield > 0.0f : user->health > selfHp && !Entity_IsRooted(caster);
    if (!ok) {
      snprintf(reason, (size_t)size, "%s missing combat effect", name);
      return AUTOTEST_FAIL;
    }
    AbortSkill(id, caster);
  }
  TrieuVuQuyen_ResetState();
  return AUTOTEST_PASS;
}

static AutoTestResult AutoTest_TrieuVuCapture(int frame, char *reason, int size)
{
  static const int impactDelay[] = {5, 8, 6, 16, 18, 7, 10};
  static int slot, elapsed, release;
  static bool record;
  if (frame == 0) {
    if (!AutoTest_TvqSetup(reason, size, false)) return AUTOTEST_FAIL;
    const char *video = getenv("WUXING_TVQ_VIDEO");
    record = video && strcmp(video, "1") == 0;
    if (record && !VFXRecorder_Start("autotest_output/trieu_vu_quyen.mp4", 60)) {
      snprintf(reason, (size_t)size, "TVQ video recorder unavailable");
      return AUTOTEST_FAIL;
    }
    slot = elapsed = 0;
    return AUTOTEST_RUNNING;
  }
  const char *name = s_tvqMoves[slot];
  const bool wide = slot == 3 || slot == 4;
  if (elapsed == 0) {
    if (!AutoTest_TvqCast(slot, reason, size)) return AUTOTEST_FAIL;
    // Keep one framing for all three poses, including the long outgoing jets.
    camera.fovy = wide ? 38.0f : slot == 2 ? 25.0f : 22.0f;
    release = (int)ceilf(60 * VoHoc_FindByName(name)->castSecs);
  }
  int gather = (int)(0.80f * release), impact = release + impactDelay[slot];
  if (elapsed == gather || elapsed == release || elapsed == impact) {
    if (elapsed == gather) {
      Matrix bone;
      const char *socket = slot == 2 ? "mixamorig:RightFoot" : "mixamorig:RightHand";
      if (!s_player->anim.oneShotActive || !CharacterModel_GetBoneTransform(socket, &s_player->anim, &bone) ||
          (slot >= 3 && !CharacterModel_GetBoneTransform("mixamorig:LeftHand", &s_player->anim, &bone))) {
        snprintf(reason, (size_t)size, "%s missing animated socket", name);
        return AUTOTEST_FAIL;
      }
    }
    char label[80];
    snprintf(label, sizeof(label), "%s_%s", name,
             elapsed == gather ? "gather" : elapsed == release ? "release" : "impact");
    Vector3 center = Vector3Add(s_player->position,
        (Vector3){wide ? 1.8f : slot < AGENT_STRIKE_SLOTS ? 0.75f : 0, 1.0f, 0});
    AutoTest_SaveScreenshotWorld(label, camera, center, wide ? 4.8f : 2.55f);
  }
  if (++elapsed > impact + 55) {
    elapsed = 0;
    if (++slot == AGENT_SKILL_SLOTS) {
      if (record && !VFXRecorder_Stop()) {
        snprintf(reason, (size_t)size, "TVQ video export failed");
        return AUTOTEST_FAIL;
      }
      return AUTOTEST_PASS;
    }
  }
  return AUTOTEST_RUNNING;
}

static const char *const s_hbcpMoves[AGENT_SKILL_SLOTS] = {
  "HBCP_DIEM_SUONG", "HBCP_PHAT_TUYET", "HBCP_HAN_LUU_SONG_CHUONG",
  "HBCP_HOI_PHONG_NHIEP_TUYET", "HBCP_BANG_HA_HOP_AN", "HBCP_BAO_NGUYET",
  "HBCP_TUYET_TAN_HOI_XUAN"
};

static bool AutoTest_HbcpCast(int slot, char *reason, int size)
{
  static const float distance[] = {1.65f, 2.45f, 5.3f, 2.6f, 4.7f, 1.5f, 1.5f};
  Vector3 p = s_player->position;
  float ground = MapManager_GetGroundHeightAt(p.x + distance[slot], p.z);
  return AutoTest_WaterCastAt(s_hbcpMoves, slot, (Vector3){distance[slot], ground - p.y, 0}, reason, size);
}

static AutoTestResult AutoTest_HanBangCombat(int frame, char *reason, int size)
{
  (void)frame;
  const VoHocSetId school = VH_SET_HAN_BANG_CHUONG_PHAP;
  const int count = GetRegisteredSkillCount();
  if (!VoHoc_ValidateSet(school, reason, size) ||
      !AutoTest_ExpectTrue(count <= MAX_PROFILE_SKILLS && school < PROFILE_MAX_SETS,
                           "HBCP profile capacity", reason, size) ||
      !AutoTest_WaterSetup(s_hbcpMoves, reason, size, false)) return AUTOTEST_FAIL;

  int caster = s_player->agentId, dummy = Sandbox_GetTrainingDummyAgentId();
  int ally = Entity_SpawnAgent(Vector3Add(s_player->position, (Vector3){0,0,3}),
                               100, 0, TEAM_ALLY, ARCH_HERO);
  const Agent *user = Entity_GetAgent(caster), *target = Entity_GetAgent(dummy);
  const Agent *allyAgent = Entity_GetAgent(ally);
  if (!AutoTest_ExpectTrue(user && target && allyAgent &&
      VoHoc_GetAgentSetTier(caster, school) == VO_HOC_TIER_MAJOR_COUNT,
      "HBCP actors and full set", reason, size)) return AUTOTEST_FAIL;

  bool learned[MAX_PROFILE_SKILLS] = {false};
  for (int slot = 0; slot < AGENT_SKILL_SLOTS; ++slot) {
    const char *name = s_hbcpMoves[slot];
    const VoHocSkillDef *def = VoHoc_FindByName(name);
    int id = user->equippedSkills[slot], gold, elem, stones;
    VoHocSetId set;
    VoHoc_GetSkillUnlockCost(name, learned, count, &gold, &elem, &stones, &set);
    if (!def || id < 0 || id >= count || set != school || elem != 0 ||
        gold != (slot ? 300 : 150) || stones != (slot ? 6 : 3) ||
        !VoHoc_IsSkillRoleCompatibleWithSlot(name, slot)) {
      snprintf(reason, (size_t)size, "%s registry, slot or shop mismatch", name);
      return AUTOTEST_FAIL;
    }
    learned[id] = true;
    if (slot == 5) Entity_ApplyDamage(caster, 40.0f, (Vector3){0}); // Before the shield.
    if (slot == 6) {
      Entity_ApplyDamage(ally, 40.0f, (Vector3){0});
      Entity_TrySpendMana(ally, 40.0f);
    }
    float hp = target->health, selfHp = user->health;
    float allyHp = allyAgent->health, allyMana = allyAgent->mana;
    if (!AutoTest_HbcpCast(slot, reason, size)) return AUTOTEST_FAIL;
    if (slot == 5) Entity_ApplyRoot(caster, 2.0f);

    // The custom bank may be installed one clip at a time. Verify both the
    // selected clip and its playback phase when the palm reaches contact.
    static const char *const fallback[] = {
      "cross_punch", "hook_punch", "standing_2h_magic_attack_02", "wide_arm_spell_casting",
      "standing_2h_magic_attack_05", "two_hand_spell_casting", "standing_2h_cast_spell_01"
    };
    static const float fallbackPhase[] = {.57f, .52f, .58f, .71f, .60f, .47f, .685f};
    static const float customSecs[] = {.60f, .85f, 1.10f, 1.20f, 1.50f, .75f, 1.30f};
    char clip[PROFILE_SKILL_NAME_LEN];
    snprintf(clip, sizeof(clip), "%s", name);
    for (char *p = clip; *p; ++p) *p = (char)tolower((unsigned char)*p);
    int custom = CharacterModel_FindAnimIndex(clip);
    int expected = custom >= 0 ? custom : CharacterModel_FindAnimIndex(fallback[slot]);
    float phase = custom >= 0 ? def->castSecs / customSecs[slot] : fallbackPhase[slot];
    int release = (int)roundf(def->castSecs * 60), hits = 0, firstHit = -1;
    for (int f = 1; f <= release + 42; ++f) {
      CharacterModel_Update(&s_player->anim, 1.0f / 60, false);
      if (f == release &&
          (!AutoTest_ExpectTrue(expected >= 0 && s_player->anim.activeAnimIndex == expected &&
                                HanBangChuongPhap_IsActive(caster), name, reason, size) ||
           !AutoTest_ExpectFloatNear(CharacterModel_GetOneShotProgress(&s_player->anim),
                                     phase, .04f, name, reason, size))) return AUTOTEST_FAIL;
      float before = target->health;
      UpdateSkillManager(1.0f / 60, target->position, 0.35f);
      if (target->health < before && ++hits == 1) firstHit = f;
    }
    // The third palm travels several metres before hitting. The return pull
    // and the seal must resolve on contact, and supports must spare enemies.
    bool ok = slot < AGENT_STRIKE_SLOTS
        ? hits == 1 && target->health < hp && firstHit >= release - 1
        : hits == 0;
    if (slot < 2) ok &= Entity_GetSpeedMult(dummy) < 1.0f;
    if (slot == 2) ok &= firstHit > release + 8;
    if (slot == 3) ok &= target->pullTimer > 0.0f;
    if (slot == 4) ok &= Entity_IsFrozen(dummy);
    if (slot == 5) ok &= Entity_GetShield(caster) > 0.0f && !Entity_IsRooted(caster);
    if (slot == 6) ok &= user->health > selfHp && allyAgent->health > allyHp && allyAgent->mana > allyMana &&
                         Entity_GetSpeedMult(ally) > 1.0f;
    AbortSkill(id, caster);
    if (!ok) {
      snprintf(reason, (size_t)size, "%s effect mismatch (hits=%d first=%d release=%d)",
               name, hits, firstHit, release);
      return AUTOTEST_FAIL;
    }
  }
  // Reset both actors and skill state. Respawning only the dummy can reuse
  // its frozen slot while the previous rotation's casts are still winding down.
  if (!AutoTest_WaterSetup(s_hbcpMoves, reason, size, true)) return AUTOTEST_FAIL;
  caster = s_player->agentId;
  dummy = Sandbox_GetTrainingDummyAgentId();
  target = Entity_GetAgent(dummy);
  int seal = Skill_GetIndexByName(s_hbcpMoves[4]);
  if (!AutoTest_ExpectTrue(target && !Entity_IsFrozen(dummy), "HBCP fresh dummy", reason, size))
    return AUTOTEST_FAIL;
  float hp = target->health;
  if (!AutoTest_HbcpCast(4, reason, size)) return AUTOTEST_FAIL;
  UpdateSkillManager(.4f, target->position, .35f); // Telegraph visible, seal still open.
  if (!AutoTest_ExpectTrue(Skill_HasActiveInstance(seal, caster), "Seal missing before interrupt", reason, size))
    return AUTOTEST_FAIL;
  AbortSkill(seal, caster);
  if (!AutoTest_ExpectTrue(!Skill_HasActiveInstance(seal, caster), "Seal still active after abort", reason, size))
    return AUTOTEST_FAIL;
  UpdateSkillManager(.65f, target->position, .35f);
  if (!AutoTest_ExpectTrue(target->health == hp, "Interrupted seal damaged the dummy", reason, size) ||
      !AutoTest_ExpectTrue(!Entity_IsFrozen(dummy), "Interrupted seal froze the dummy", reason, size))
    return AUTOTEST_FAIL;

  SkillManager_SetFreeCast(true);
  bool replay = AutoTest_HbcpCast(0, reason, size);
  SkillManager_SetFreeCast(false);
  if (!replay) return AUTOTEST_FAIL;
  UpdateSkillManager(.4f, target->position, .35f);
  if (!AutoTest_ExpectTrue(target->health == hp && Entity_GetSpeedMult(dummy) == 1.0f,
                           "Client replay damaged or slowed the dummy", reason, size)) return AUTOTEST_FAIL;
  AbortSkill(Skill_GetIndexByName(s_hbcpMoves[0]), caster);

  if (!AutoTest_HbcpCast(2, reason, size)) return AUTOTEST_FAIL;
  UpdateSkillManager(.4f, target->position, .35f);
  UpdateSkillManager(.6f, target->position, .35f); // Cross the entire wave in one late frame.
  if (!AutoTest_ExpectTrue(target->health < hp, "Late wave skipped the dummy", reason, size))
    return AUTOTEST_FAIL;
  HanBangChuongPhap_ResetState();
  return AUTOTEST_PASS;
}

static AutoTestResult AutoTest_HanBangCapture(int frame, char *reason, int size)
{
  static int slot, elapsed, release;
  static bool record, daylight;
  if (frame == 0) {
    const char *day = getenv("WUXING_HBCP_DAYLIGHT");
    daylight = day && !strcmp(day, "1");
    if (daylight && !strcmp(MapManager_GetName(MapManager_GetActiveIndex()), "DEFAULT_ARENA")) {
      for (int i = 0; i < MapManager_GetCount(); ++i) {
        if (strcmp(MapManager_GetName(i), "SONG_QUAO")) continue;
        MapManager_SetActiveIndex(i);
        break;
      }
    }
    if (!AutoTest_WaterSetup(s_hbcpMoves, reason, size, daylight)) return AUTOTEST_FAIL;
    if (daylight) {
      Environment_SetTimeOfDaySpeed(0);
      Environment_SetTimeOfDay(.36f);
      Vector3 origin = MapManager_GetActiveSpawnPoint();
      Entity_SetArenaBounds(origin, 18.0f);
      s_player->position = origin;
      Entity_SetPosition(s_player->agentId, origin);
      TraceLog(LOG_INFO, "HBCP daylight %s at %.2f %.2f %.2f",
               MapManager_GetName(MapManager_GetActiveIndex()), origin.x, origin.y, origin.z);
    }
    const char *video = getenv("WUXING_HBCP_VIDEO");
    record = video && !strcmp(video, "1");
    const char *path = daylight ? "autotest_output/han_bang_chuong_phap_day.mp4"
                                : "autotest_output/han_bang_chuong_phap.mp4";
    if (record && !VFXRecorder_Start(path, 60)) {
      snprintf(reason, (size_t)size, "HBCP video recorder unavailable");
      return AUTOTEST_FAIL;
    }
    slot = elapsed = 0;
    return AUTOTEST_RUNNING;
  }
  const char *name = s_hbcpMoves[slot];
  if (elapsed == 0) {
    const VoHocSkillDef *def = VoHoc_FindByName(name);
    if (!def || !AutoTest_HbcpCast(slot, reason, size)) {
      if (record) VFXRecorder_Stop();
      if (!def) snprintf(reason, (size_t)size, "%s missing from codex", name);
      return AUTOTEST_FAIL;
    }
    static const float fov[] = {22, 27, 42, 34, 44, 22, 35};
    camera.fovy = fov[slot];
    release = (int)roundf(60 * def->castSecs);
  }
  int gather = release * 2 / 3, impact = release + (slot == 2 ? 22 : 8);
  if (elapsed == gather || elapsed == release || elapsed == impact || elapsed == impact + 22) {
    Matrix bone;
    if (elapsed == gather && (!HanBangChuongPhap_IsActive(s_player->agentId) ||
        !s_player->anim.oneShotActive ||
        !CharacterModel_GetBoneTransform("mixamorig:RightHand", &s_player->anim, &bone) ||
        !CharacterModel_GetBoneTransform("mixamorig:LeftHand", &s_player->anim, &bone))) {
      if (record) VFXRecorder_Stop();
      snprintf(reason, (size_t)size, "%s inactive or missing hand sockets", name);
      return AUTOTEST_FAIL;
    }
    char label[80];
    snprintf(label, sizeof(label), "%s%s_%s", name, daylight ? "_day" : "",
             elapsed == gather ? "gather" : elapsed == release ? "release" :
             elapsed == impact ? "impact" : "settle");
    AutoTest_SaveScreenshot(label);
  }
  if (++elapsed <= impact + 72) return AUTOTEST_RUNNING;
  elapsed = 0;
  if (++slot < AGENT_SKILL_SLOTS) return AUTOTEST_RUNNING;
  if (record && !VFXRecorder_Stop()) {
    snprintf(reason, (size_t)size, "HBCP video export failed");
    return AUTOTEST_FAIL;
  }
  return AUTOTEST_PASS;
}

void AutoTestCases_Register(PlayerEntity *player)
{
  s_player = player;
  AutoTest_Register("smoke_skill_manager_init", AutoTest_SmokeStep, 5);
  AutoTest_Register("entities_combat_v2", AutoTest_EntitiesCombatV2Step, 5);
  AutoTest_Register("map_trigger_zones", AutoTest_MapZonesStep, 5);
  AutoTest_Register("combat_clash_matrix", AutoTest_CombatClashStep, 5);
  AutoTest_Register("control_intent", AutoTest_ControlStep, 5);
  AutoTest_Register("boss_hac_dien", AutoTest_BossStep, 5);
  AutoTest_Register("taiji_state", AutoTest_TaijiStep, 5);
  AutoTest_Register("game_mode_loop", AutoTest_GameModeStep, 5);
  AutoTest_Register("skill_combat_registry", AutoTest_SkillRegistryStep, 300);
  AutoTest_Register("minion_ai", AutoTest_MinionAIStep, 5);
  AutoTest_Register("ui_auto_target", AutoTest_AutoTargetStep, 5);
  AutoTest_Register("formation_tran_phap", AutoTest_FormationStep, 5);
  AutoTest_Register("net_wire_format", AutoTest_NetWireStep, 5);
  AutoTest_Register("team_elimination", AutoTest_TeamEliminationStep, 5);
  AutoTest_Register("hero_bot_handicap", AutoTest_HeroBotHandicapStep, 5);
  AutoTest_Register("shader_permutation", AutoTest_ShaderPermutationStep, 5);
  AutoTest_Register("atmosphere_and_fog_volumes", AutoTest_AtmosphereFogStep, 5);
  AutoTest_Register("character_animation_system", AutoTest_CharacterAnimSystemStep, 5);
  AutoTest_Register("modular_character_system", AutoTest_ModularCharacterSystemStep, 5);
  AutoTest_Register("player_wardrobe_system", AutoTest_PlayerWardrobeSystemStep, 5);
  AutoTest_Register("ui_wardrobe_system", AutoTest_UIWardrobeStep, 5);
  AutoTest_Register("cloth_secondary_motion", AutoTest_ClothSecondaryMotionStep, 130);
  AutoTest_Register("pve_pvp_balance_norm", AutoTest_PvEPvPBalanceStep, 5);
  AutoTest_Register("loadout_five_slots", AutoTest_LoadoutFiveSlotsStep, 5);
  AutoTest_Register("datau_quest_chain", AutoTest_DaTauQuestStep, 5);
  AutoTest_Register("pvp_dual_boss_escort", AutoTest_DualBossEscortStep, 5);
  AutoTest_Register("skill_use_xp_and_pvp_nullification", AutoTest_SkillXpAndPvpNullificationStep, 5);
  AutoTest_Register("desert_open_world_loop", AutoTest_DesertOpenWorldLoopStep, 5);
  AutoTest_Register("datau_npc_cycle_and_guiding_wisp", AutoTest_DaTauNpcCycleAndWispStep, 5);
  AutoTest_Register("net_p2p_explore_optimization", AutoTest_NetP2PExploreOptStep, 5);
  AutoTest_Register("ow_desert_sandbox_and_weather", AutoTest_DesertSandboxAndWeatherStep, 5);
  AutoTest_Register("spatial_hash_equivalence", AutoTest_SpatialHashEquivalenceStep, 5);
  AutoTest_Register("horde_swarm_ai_stress", AutoTest_HordeSwarmAIStressStep, 5);
  AutoTest_Register("dem_dual_scale_tiled", AutoTest_DemDualScaleTiledStep, 5);
  AutoTest_Register("vo_hoc_budget", AutoTest_VoHocBudgetStep, 5);
  AutoTest_Register("vo_hoc_entities_ext", AutoTest_VoHocEntitiesExtStep, 5);
  AutoTest_Register("skill_cooldown_registry", AutoTest_SkillCooldownRegistryStep, 5);
  AutoTest_Register("liquid_swe_wiring", AutoTest_LiquidSweWiringStep, 5);
  AutoTest_Register("bot_utility_ai", AutoTest_BotUtilityAIStep, 5);
  AutoTest_Register("match_layout_and_lane_ai", AutoTest_MatchLayoutAndLaneAIStep, 5);
  AutoTest_Register("ow_profile_nameless", AutoTest_OwProfileNamelessStep, 5);
  AutoTest_Register("ow_dev_unlock_all_toggle", AutoTest_OwDevUnlockAllToggleStep, 5);
  AutoTest_Register("ow_cultivation_pvp_isolation", AutoTest_OwCultivationPvpIsolationStep, 5);
  AutoTest_Register("ow_story_act1_flow", AutoTest_OwStoryAct1FlowStep, 5);
  AutoTest_Register("ow_autonav_quest_flow", AutoTest_OwAutoNavQuestFlowStep, 5);
  AutoTest_Register("ow_autonav_lake_avoidance", AutoTest_OwAutoNavLakeAvoidanceStep, 5);
  Tvkp_RegisterSelfTest();
  AutoTest_Register("ngu_hanh_quyen_combat", AutoTest_NguHanhCombat, 1);
  AutoTest_Register("trieu_vu_quyen_combat", AutoTest_TrieuVuCombat, 1);
  AutoTest_Register("han_bang_chuong_phap_combat", AutoTest_HanBangCombat, 1);
  const char *only = getenv("WUXING_AUTOTEST_CASE");
  if (only && strcmp(only, "han_bang_chuong_phap_capture") == 0)
    AutoTest_Register(only, AutoTest_HanBangCapture, 1100);
  if (only && strcmp(only, "hai_trieu_rear") == 0)
    AutoTest_Register(only, AutoTest_HaiTrieuRear, 200);
  if (only && strcmp(only, "trieu_vu_quyen_capture") == 0)
    AutoTest_Register(only, AutoTest_TrieuVuCapture, 1100);
  if (only && strcmp(only, "ngu_hanh_quyen_capture") == 0)
    AutoTest_Register(only, AutoTest_NguHanhCapture, 1100);
}

