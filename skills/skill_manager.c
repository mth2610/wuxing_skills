#include "skills/skill_manager.h"
#include "ui/ui_theme.h"
#include "core/time_fx.h"   // TimeFX_Elapsed — pinned clock; GetTime() is wall clock
#include "skills/skills_config.h"
#include "entities/entities.h"

#if HAS_SKILL_ELECTRIC
#include "skills/taiji/lightning/electric_skill.h"
#endif
#if HAS_SKILL_FIRE
#include "skills/fire/fire_ball/fire_skill.h"
#endif
#if HAS_SKILL_FLUID
#include "skills/water/water_projectile/fluid_skill.h"
#endif
#if HAS_SKILL_METAL
#include "skills/metal/metal_projectile/metal_skill.h"
#endif
#include "raymath.h"
#include "environment/environment_system.h"
#include "post_process/scene_targets.h"
#if HAS_SKILL_SHIELD
#include "skills/water/water_shield/shield_skill.h"
#endif
#if HAS_SKILL_TUBE
#include "skills/water/water_stream/tube_skill.h"
#endif
#if HAS_SKILL_WIND
#include "skills/taiji/wind_storm/wind_skill.h"
#endif
#if HAS_SKILL_WOOD
#include "skills/wood/wood_roots/wood_skill.h"
#endif
#include "sandbox/sandbox_core.h"
#include "skills/skills_generated.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>
#include "maps/map_manager.h"

extern PlayerEntity player;

static Vector3 g_currentEnemyPos = {0};
static float g_currentEnemyRadius = 0.0f;
static float g_skillManagerTime = 0.0f;

#define MAX_FLOATING_TEXTS 64
#define MAX_TEMP_PROJECTILES 128
#define MAX_SKILLS 128

typedef struct
{
  Vector3 position;
  char text[32];
  Color color;
  float size;
  float lifetime;
  float maxLifetime;
  bool active;
} FloatingText;

static FloatingText floatingTexts[MAX_FLOATING_TEXTS];
static SkillProjectile tempProjectiles[MAX_TEMP_PROJECTILES];

static float slowTimer = 0.0f;
static float burnTimer = 0.0f;
static float burnTickAccumulator = 0.0f;
static float rootTimer = 0.0f;

// Wall Registry — see skill_manager.h's SkillManager_RegisterWall/FindNearbyWall.
#define MAX_WALLS 8
typedef struct
{
  Vector3 position;
  int element;
  float radius;
  float timer; // seconds remaining; <=0 = inactive slot
} WallSlot;
static WallSlot s_walls[MAX_WALLS];

// Per-skill mana cost override — see RegisterSkillManaCost/Skill_GetManaCost.
static float s_skillManaCost[MAX_SKILLS];
static bool s_skillManaCostSet[MAX_SKILLS];
#define DEFAULT_MANA_COST 5.0f

// Per-skill base cooldown override — see RegisterSkillCooldown/Skill_GetCooldown.
static float s_skillCooldown[MAX_SKILLS];
static bool s_skillCooldownSet[MAX_SKILLS];
#define DEFAULT_SKILL_COOLDOWN 1.0f

// Per-skill cast-flourish duration — see RegisterSkillCastAnimSeconds.
static float s_skillCastAnimSecs[MAX_SKILLS];
static bool s_skillCastAnimSecsSet[MAX_SKILLS];
#define DEFAULT_CAST_ANIM_SECONDS 1.5f

#define MAX_ACTIVE_PORTALS 16

typedef struct
{
  Vector3 position;
  Color color;
  float maxLifetime;
  float lifetime;
  float size;
  float angle;
  bool active;
  bool isGround;
} CastPortal;

static CastPortal activePortals[MAX_ACTIVE_PORTALS];

typedef struct
{
  char name[128];
  Color color;
  int forcePathType;
  int forceAnchorType;
  int forceQuantity;
  float forceSizeScale;
  void (*init)(int screenWidth, int screenHeight);
  void (*cast)(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
  void (*update)(float dt, Vector3 enemyPos, float enemyRadius);
  void (*draw)(void);
  void (*unload)(void);
} SkillRegistryEntry;

static SkillRegistryEntry skillRegistry[MAX_SKILLS];
static int registeredSkillCount = 0;
static bool builtInRegistered = false;

// Keep in sync with entities/entities.h's MAX_AGENTS (256) — core/ must not
// #include entities/ (wrong dependency direction, entities sits above core),
// so this is a private, duplicated cap rather than a shared constant. Same
// class of fragile coupling as CORE_ISSUES.md Item 3's
// SOFT_PARTICLE_SCENE_NEAR/_FAR; if entities/entities.h's MAX_AGENTS ever
// changes, update this too.
#define SKILL_MANAGER_MAX_AGENTS 256

// Item 16: cooldown gating state, keyed by (skillIndex, agentId) — each
// caster gets an independent cooldown per skill. 0.0f = ready to cast.
static float skillCooldownRemaining[MAX_SKILLS][SKILL_MANAGER_MAX_AGENTS];
/* Sparse active agents: same per-tick float subtraction as the old array.
 * The mask is updated transactionally whenever a cooldown changes. */
#define COOLDOWN_WORDS ((SKILL_MANAGER_MAX_AGENTS + 31) / 32)
#define SKILL_BITSET_WORDS ((MAX_SKILLS + 63) / 64)
static uint32_t s_cooldownMask[MAX_SKILLS][COOLDOWN_WORDS];
static uint64_t s_activeCooldownSkills[SKILL_BITSET_WORDS];
static unsigned LowBit32(uint32_t bits)
{
#if defined(__GNUC__) || defined(__clang__)
  return (unsigned)__builtin_ctz(bits);
#else
  unsigned i=0; while (!(bits & 1u)) { bits >>= 1; ++i; } return i;
#endif
}
static void SetCooldownValue(int skill, int agent, float seconds)
{
  skillCooldownRemaining[skill][agent] = seconds;
  uint32_t *word = &s_cooldownMask[skill][agent/32];
  uint32_t bit = UINT32_C(1) << (agent%32);
  int skillWord = skill / 64;
  uint64_t skillBit = UINT64_C(1) << (skill % 64);
  if (seconds > 0.0f) { *word |= bit; s_activeCooldownSkills[skillWord] |= skillBit; }
  else {
    *word &= ~bit;
    if (!*word) {
      for (int w=0; w<COOLDOWN_WORDS; ++w) if (s_cooldownMask[skill][w]) return;
      s_activeCooldownSkills[skillWord] &= ~skillBit;
    }
  }
}
static void TickCooldowns(float dt)
{
  for (int sw = 0; sw < SKILL_BITSET_WORDS; ++sw) {
    uint64_t skills = s_activeCooldownSkills[sw];
    while (skills) {
      uint32_t lo = (uint32_t)skills;
      int bitIdx = (int)(lo ? LowBit32(lo) : 32u + LowBit32((uint32_t)(skills >> 32)));
      skills &= skills - 1;
      int s = sw * 64 + bitIdx;
      if (s >= registeredSkillCount) continue;
      bool any = false;
      for (int w = 0; w < COOLDOWN_WORDS; ++w) {
        uint32_t bits = s_cooldownMask[s][w], alive = bits;
        if (bits == UINT32_MAX) {
          // Dense fast path: no bit scan for a completely occupied word.
          float *row = &skillCooldownRemaining[s][w * 32];
          for (unsigned b = 0; b < 32; ++b) {
            float rem = row[b] - dt;
            if (rem <= 0.0f) { rem = 0.0f; alive &= ~(UINT32_C(1) << b); }
            row[b] = rem;
          }
        } else while (bits) {
          unsigned b = LowBit32(bits); bits &= bits - 1;
          int a = w * 32 + (int)b;
          float rem = skillCooldownRemaining[s][a] - dt;
          if (rem <= 0.0f) { rem = 0.0f; alive &= ~(UINT32_C(1) << b); }
          skillCooldownRemaining[s][a] = rem;
        }
        s_cooldownMask[s][w] = alive;
        any |= alive != 0;
      }
      if (!any) s_activeCooldownSkills[sw] &= ~(UINT64_C(1) << bitIdx);
    }
  }
}

// Item 14: optional per-skill abort callback, registered separately from
// RegisterSkill() so it stays backward compatible. Receives the agentId
// AbortSkill() was called with.
static void (*skillAbortCallback[MAX_SKILLS])(int agentId);
// Item 13: optional lifecycle-end query, mirrors skillAbortCallback's shape.
static bool (*skillLifecycleQuery[MAX_SKILLS])(int agentId);

// Optional per-skill tunable-parameter registration (sandbox live-tuning UI).
static SkillTunableEntry skillTunables[MAX_SKILLS][MAX_SKILL_TUNABLES];
static int skillTunableCount[MAX_SKILLS];

// --- PROTOTYPES CỦA SKILL WRAPPERS ---
#if HAS_SKILL_FLUID
static void CastWaterWrapper(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
static void UpdateFluidSkillWrapper(float dt, Vector3 enemyPos, float enemyRadius);
#endif

#if HAS_SKILL_TUBE
static void CastTubeWrapper(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
static void UpdateTubeSkillWrapper(float dt, Vector3 enemyPos, float enemyRadius);
#endif

#if HAS_SKILL_METAL
static void CastMetalWrapper(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
static void UpdateMetalSkillWrapper(float dt, Vector3 enemyPos, float enemyRadius);
#endif

#if HAS_SKILL_FIRE
static void CastFireWrapper(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
static void UpdateFireSkillWrapper(float dt, Vector3 enemyPos, float enemyRadius);
#endif

#if HAS_SKILL_WOOD
static void CastWoodWrapper(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
static void UpdateWoodSkillWrapper(float dt, Vector3 enemyPos, float enemyRadius);
#endif

#if HAS_SKILL_ELECTRIC
static void CastElectricWrapper(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
static void UpdateElectricSkillWrapper(float dt, Vector3 enemyPos, float enemyRadius);
#endif

#if HAS_SKILL_WIND
static void CastWindWrapper(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
static void UpdateWindWrapper(float dt, Vector3 enemyPos, float enemyRadius);
#endif

#if HAS_SKILL_SHIELD
static void CastShieldWrapper(int agentId, Vector3 startPos, Vector3 target, SkillParams params);
static void UpdateShieldSkillWrapper(float dt, Vector3 enemyPos, float enemyRadius)
{
  (void)enemyPos;
  (void)enemyRadius;
  UpdateShieldSkill(dt, player.position);
}
#endif

static void DrawCircleLines3D(Vector3 center, float radius, Color color)
{
  const int segments = 24;
  Vector3 prevPoint = {0};
  for (int i = 0; i <= segments; i++)
  {
    float t = ((float)i / (float)segments) * PI * 2.0f;
    Vector3 point = {center.x + radius * cosf(t), center.y,
                     center.z + radius * sinf(t)};
    if (i > 0)
      DrawLine3D(prevPoint, point, color);
    prevPoint = point;
  }
}

static bool SkillFinite3(Vector3 v) { return isfinite(v.x) && isfinite(v.y) && isfinite(v.z); }

static void AddCastPortal(Vector3 pos, Color portalColor, CastPathType pathType,
                          float sizeScale, Vector3 target)
{
  (void)target;
  if (!SkillFinite3(pos) || !isfinite(sizeScale) || sizeScale <= 0.0f) return;
  for (int i = 0; i < MAX_ACTIVE_PORTALS; i++)
  {
    if (!activePortals[i].active)
    {
      activePortals[i].position = pos;
      activePortals[i].color = ColorAlpha(portalColor, 0.8f);
      activePortals[i].maxLifetime = 0.8f;
      activePortals[i].lifetime = 0.8f;
      activePortals[i].size = 0.7f * sizeScale;
      activePortals[i].active = true;
      activePortals[i].angle = 0.0f;
      activePortals[i].isGround = (pathType == CAST_PATH_UNDERGROUND);
      break;
    }
  }
}

void AddFloatingText(Vector3 pos, const char *text, Color color,
                     float size, float maxLife)
{
  if (!text || !SkillFinite3(pos) || !isfinite(size) || size <= 0 || !isfinite(maxLife) || maxLife <= 0) return;
  for (int i = 0; i < MAX_FLOATING_TEXTS; i++)
  {
    if (!floatingTexts[i].active)
    {
      floatingTexts[i].position = pos;
      floatingTexts[i].position.x += (float)GetRandomValue(-25, 25) * 0.01f;
      floatingTexts[i].position.y += (float)GetRandomValue(-15, 5) * 0.01f;
      snprintf(floatingTexts[i].text, sizeof(floatingTexts[i].text), "%s",
               text);
      floatingTexts[i].color = color;
      floatingTexts[i].size = size;
      floatingTexts[i].lifetime = maxLife;
      floatingTexts[i].maxLifetime = maxLife;
      floatingTexts[i].active = true;
      break;
    }
  }
}

static void EnsureBuiltInRegistered(void)
{
  if (!builtInRegistered)
  {
    builtInRegistered = true;

#if HAS_SKILL_FLUID
    RegisterSkill("WATER", SKYBLUE, InitFluidSkill, CastWaterWrapper,
                  UpdateFluidSkillWrapper, NULL, UnloadFluidSkill);
#endif

#if HAS_SKILL_TUBE
    RegisterSkill("TIDAL_STREAM", BLUE, InitTubeSkill, CastTubeWrapper,
                  UpdateTubeSkillWrapper, NULL, UnloadTubeSkill);
#endif

#if HAS_SKILL_METAL
    RegisterSkill("METAL", GOLD, InitMetalSkill, CastMetalWrapper,
                  UpdateMetalSkillWrapper, NULL, UnloadMetalSkill);
#endif

#if HAS_SKILL_FIRE
    RegisterSkill("INFERNO_SURGE", ORANGE, InitFireSkill, CastFireWrapper,
                  UpdateFireSkillWrapper, NULL, UnloadFireSkill);
#endif

#if HAS_SKILL_WOOD
    RegisterSkill("WOOD", LIME, InitWoodSkill, CastWoodWrapper,
                  UpdateWoodSkillWrapper, NULL, UnloadWoodSkill);
#endif

#if HAS_SKILL_ELECTRIC
    RegisterSkill("ELECTRIC", PURPLE, InitElectricSkill, CastElectricWrapper,
                  UpdateElectricSkillWrapper, NULL, UnloadElectricSkill);
#endif

#if HAS_SKILL_WIND
    RegisterSkill("WIND", LIGHTGRAY, InitWindSkill, CastWindWrapper,
                  UpdateWindWrapper, NULL, UnloadWindSkill);
#endif

#if HAS_SKILL_SHIELD
    RegisterSkill("SHIELD", SKYBLUE, InitShieldSkill, CastShieldWrapper,
                  UpdateShieldSkillWrapper, NULL, UnloadShieldSkill);
#endif

    // MỚI: Đăng ký các kỹ năng tự động quét từ thư mục
    RegisterGeneratedSkills();
  }
}

int RegisterSkill(const char *name, Color color,
                  void (*init)(int screenWidth, int screenHeight),
                  void (*cast)(int agentId, Vector3 startPos, Vector3 target,
                               SkillParams params),
                  void (*update)(float dt, Vector3 enemyPos, float enemyRadius),
                  void (*draw)(void), void (*unload)(void))
{
  if (!builtInRegistered)
    EnsureBuiltInRegistered();
  if (!name || !*name || strlen(name) >= sizeof(skillRegistry[0].name)) return -1;
  for (int i = 0; i < registeredSkillCount; i++)
  {
    if (strcmp(skillRegistry[i].name, name) == 0)
      return i;
  }
  if (registeredSkillCount >= MAX_SKILLS) return -1;
  int index = registeredSkillCount++;
  snprintf(skillRegistry[index].name, sizeof(skillRegistry[index].name), "%s",
           name);
  skillRegistry[index].color = color;
  skillRegistry[index].forcePathType = -1;
  skillRegistry[index].forceAnchorType = -1;
  skillRegistry[index].forceQuantity = -1;
  skillRegistry[index].forceSizeScale = 0.0f;
  skillRegistry[index].init = init;
  skillRegistry[index].cast = cast;
  skillRegistry[index].update = update;
  skillRegistry[index].draw = draw;
  skillRegistry[index].unload = unload;
  return index;
}

void SetSkillOverrides(int skillIndex, int pathType, int anchorType,
                       int quantity, float sizeScale)
{
  if (skillIndex < 0 || skillIndex >= registeredSkillCount)
    return;
  skillRegistry[skillIndex].forcePathType = pathType;
  skillRegistry[skillIndex].forceAnchorType = anchorType;
  skillRegistry[skillIndex].forceQuantity = quantity;
  skillRegistry[skillIndex].forceSizeScale = sizeScale;
}

int GetRegisteredSkillCount(void)
{
  EnsureBuiltInRegistered();
  return registeredSkillCount;
}

const char *GetRegisteredSkillName(int index)
{
  EnsureBuiltInRegistered();
  if (index < 0 || index >= registeredSkillCount)
    return "";
  return skillRegistry[index].name;
}

Color GetRegisteredSkillColor(int index)
{
  EnsureBuiltInRegistered();
  if (index < 0 || index >= registeredSkillCount)
    return WHITE;
  return skillRegistry[index].color;
}

int Skill_GetIndexByName(const char *name)
{
  EnsureBuiltInRegistered();
  if (name == NULL)
    return -1;
  for (int i = 0; i < registeredSkillCount; i++)
  {
    if (strcmp(skillRegistry[i].name, name) == 0)
      return i;
  }
  return -1;
}

void InitSkillManager(int screenWidth, int screenHeight)
{
  EnsureBuiltInRegistered();
  memset(skillCooldownRemaining,0,sizeof(skillCooldownRemaining));
  memset(s_cooldownMask,0,sizeof(s_cooldownMask));
  memset(s_activeCooldownSkills, 0, sizeof(s_activeCooldownSkills));
  SkillManager_InvalidateShaderCache();
  g_skillManagerTime=0.0f;
  for (int i = 0; i < registeredSkillCount; i++)
  {
    if (skillRegistry[i].init)
      skillRegistry[i].init(screenWidth, screenHeight);
  }
  slowTimer = 0.0f;
  burnTimer = 0.0f;
  burnTickAccumulator = 0.0f;
  rootTimer = 0.0f;
  for (int i = 0; i < MAX_FLOATING_TEXTS; i++)
    floatingTexts[i].active = false;
  for (int i = 0; i < MAX_ACTIVE_PORTALS; i++)
    activePortals[i].active = false;
}

void UpdateSkillManager(float dt, Vector3 enemyPos, float enemyRadius)
{
  EnsureBuiltInRegistered();
  if (!isfinite(dt) || dt < 0.0f) return;
  if (!SkillFinite3(enemyPos)) enemyPos = g_currentEnemyPos;
  if (!isfinite(enemyRadius)) enemyRadius = 0.0f;
  g_currentEnemyPos = enemyPos;
  g_currentEnemyRadius = enemyRadius;
  if (isfinite(g_skillManagerTime + dt)) g_skillManagerTime += dt;

  TickCooldowns(dt);

  if (slowTimer > 0.0f)
    slowTimer -= dt;
  if (rootTimer > 0.0f)
    rootTimer -= dt;
  if (burnTimer > 0.0f)
  {
    burnTimer -= dt;
    burnTickAccumulator += dt;
    if (burnTickAccumulator >= 0.5f)
    {
      burnTickAccumulator = 0.0f;
      Vector3 tickPos = enemyPos;
      tickPos.x += (float)GetRandomValue(-20, 20)*0.01f;
      tickPos.y += (float)GetRandomValue(-20, 20)*0.01f;
      tickPos.z += (float)GetRandomValue(-20, 20)*0.01f;
      AddFloatingText(tickPos, "12", RED, 16.0f, 0.4f);
    }
  }
  else
    burnTickAccumulator = 0.0f;

  for (int i = 0; i < MAX_WALLS; i++)
  {
    if (s_walls[i].timer > 0.0f)
    {
      s_walls[i].timer -= dt;
      if (s_walls[i].timer < 0.0f)
        s_walls[i].timer = 0.0f;
    }
  }

  for (int i = 0; i < MAX_ACTIVE_PORTALS; i++)
  {
    if (activePortals[i].active)
    {
      activePortals[i].lifetime -= dt;
      if (activePortals[i].lifetime <= 0.0f)
        activePortals[i].active = false;
    }
  }
  for (int i = 0; i < registeredSkillCount; i++)
  {
    if (skillRegistry[i].update)
      skillRegistry[i].update(dt, enemyPos, enemyRadius);
  }
  for (int i = 0; i < MAX_FLOATING_TEXTS; i++)
  {
    if (floatingTexts[i].active)
    {
      floatingTexts[i].lifetime -= dt;
      floatingTexts[i].position.y += 0.55f * dt;
      if (floatingTexts[i].lifetime <= 0.0f)
        floatingTexts[i].active = false;
    }
  }
}

void DrawSkillManagerWorld3D(void)
{
  float time = TimeFX_Elapsed();
  EnsureBuiltInRegistered();

  for (int i = 0; i < MAX_ACTIVE_PORTALS; i++)
  {
    if (activePortals[i].active)
    {
      float progress =
          1.0f - (activePortals[i].lifetime / activePortals[i].maxLifetime);
      float currentScale = 1.0f;
      if (progress < 0.2f)
        currentScale = progress / 0.2f;
      else if (progress > 0.8f)
        currentScale = (1.0f - progress) / 0.2f;
      if (!(currentScale > 0.0f)) continue;
      float r = activePortals[i].size * currentScale;
      Color col = activePortals[i].color;

      for (float f = 1.0f; f <= 1.4f; f += 0.1f)
      {
        float alphaFactor = (1.4f - f) / 0.4f;
        DrawCircle3D(activePortals[i].position, r * f,
                     (Vector3){1.0f, 0.0f, 0.0f}, 90.0f,
                     ColorAlpha(col, 0.15f * alphaFactor * currentScale));
      }
      DrawCircle3D(activePortals[i].position, r * 0.75f,
                   (Vector3){1.0f, 0.0f, 0.0f}, 90.0f,
                   ColorAlpha(BLACK, 0.95f * currentScale));
      DrawCircleLines3D(activePortals[i].position, r * 0.85f,
                        ColorAlpha(col, 0.8f * currentScale));
      DrawCircleLines3D(activePortals[i].position, r * 0.65f,
                        ColorAlpha(col, 0.5f * currentScale));

      int spokes = 8;
      for (int s = 0; s < spokes; s++)
      {
        float spAngle = (float)s * (PI * 2.0f / spokes) + time * 1.5f;
        Vector3 pInner = {
            activePortals[i].position.x + r * 0.5f * cosf(spAngle),
            activePortals[i].position.y,
            activePortals[i].position.z + r * 0.5f * sinf(spAngle)};
        Vector3 pOuter = {
            activePortals[i].position.x + r * 1.15f * cosf(spAngle),
            activePortals[i].position.y,
            activePortals[i].position.z + r * 1.15f * sinf(spAngle)};
        DrawLine3D(pInner, pOuter, ColorAlpha(col, 0.35f * currentScale));
      }
      float rotSpeed = time * 7.0f;
      for (int p = 0; p < 8; p++)
      {
        float angleOffset = (float)p * (PI * 0.25f) + rotSpeed;
        Vector3 sparkPos = {
            activePortals[i].position.x + r * 0.85f * cosf(angleOffset),
            activePortals[i].position.y,
            activePortals[i].position.z + r * 0.85f * sinf(angleOffset)};
        DrawSphere(sparkPos, 0.03f * currentScale,
                   ColorAlpha(col, 0.95f * currentScale));
      }
      if (activePortals[i].isGround)
        DrawCircleLines3D(activePortals[i].position, r * 1.25f,
                          ColorAlpha(col, 0.25f * currentScale));
    }
  }

#if HAS_SKILL_FIRE
  DrawFireSkill();
#endif
#if HAS_SKILL_FLUID
  DrawFluidSkill();
#endif
#if HAS_SKILL_TUBE
  DrawTubeSkill();
#endif
#if HAS_SKILL_WOOD
  DrawWoodSkill();
#endif
#if HAS_SKILL_ELECTRIC
  DrawElectricSkill();
#endif
#if HAS_SKILL_METAL
  DrawMetalSkill();
#endif
#if HAS_SKILL_WIND
  DrawWindSkill();
#endif
#if HAS_SKILL_SHIELD
  DrawShieldSkill(); // Vẽ khối cầu khiên nước
#endif

  // Draw any custom registered 3D skills in the 3D pass
  for (int i = 0; i < registeredSkillCount; i++)
  {
    if (skillRegistry[i].draw)
    {
      skillRegistry[i].draw();
    }
  }
}

void DrawSkillManagerOverlay(void)
{
  EnsureBuiltInRegistered();
  for (int i = 0; i < MAX_FLOATING_TEXTS; i++)
  {
    if (floatingTexts[i].active)
    {
      float alpha = floatingTexts[i].lifetime / floatingTexts[i].maxLifetime;
      Color col = ColorAlpha(floatingTexts[i].color, alpha);
      Vector2 screenPos = GetWorldToScreen(floatingTexts[i].position, camera);
      WuxiaUI_DrawTextTitle(floatingTexts[i].text, screenPos.x, screenPos.y,
                            floatingTexts[i].size, col);
    }
  }
}

void UnloadSkillManager(void)
{
  SkillManager_InvalidateShaderCache();
  EnsureBuiltInRegistered();
  for (int i = 0; i < registeredSkillCount; i++)
  {
    if (skillRegistry[i].unload)
      skillRegistry[i].unload();
  }
}

static bool s_freeCast = false; // net client VFX replay (see header)
void SkillManager_SetFreeCast(bool on) { s_freeCast = on; }
bool SkillManager_IsFreeCast(void) { return s_freeCast; }

bool CastSkill(int skillIndex, int agentId, Vector3 startPos, Vector3 target,
               SkillParams params)
{
  EnsureBuiltInRegistered();
  if (skillIndex < 0 || skillIndex >= registeredSkillCount || !skillRegistry[skillIndex].cast ||
      !SkillFinite3(startPos) || !SkillFinite3(target) || !isfinite(params.sizeScale) || !isfinite(params.damage) ||
      params.pathPointCount < 0 || params.pathPointCount > 32) return false;
  for (int i=0;i<params.pathPointCount;++i) if (!SkillFinite3(params.pathPoints[i])) return false;

  // Mana gate — real skills (fire/tube/glacial_cannon/stone_prison/...) cost
  // mana; basic attacks (entities/entities.h's Entity_ExecuteBasicAttack)
  // bypass CastSkill entirely via a separate input system, so they never hit
  // this. Abort the cast completely on insufficient mana — no VFX, no
  // cooldown trigger.
  float manaCost = Skill_GetManaCost(skillIndex);
  if (!s_freeCast && manaCost > 0.0f && !Entity_TrySpendMana(agentId, manaCost))
  {
    AddFloatingText(startPos, "Thiếu Chân Khí!", GRAY, 18.0f, 0.6f);
    return false;
  }

  if (skillRegistry[skillIndex].forcePathType != -1)
    params.pathType = (CastPathType)skillRegistry[skillIndex].forcePathType;
  if (skillRegistry[skillIndex].forceAnchorType != -1)
    params.anchorType =
        (CastAnchorType)skillRegistry[skillIndex].forceAnchorType;
  if (skillRegistry[skillIndex].forceQuantity != -1)
    params.quantity = skillRegistry[skillIndex].forceQuantity;
  if (isfinite(skillRegistry[skillIndex].forceSizeScale) && skillRegistry[skillIndex].forceSizeScale > 0.0f)
    params.sizeScale = skillRegistry[skillIndex].forceSizeScale;

  Vector3 adjustedStartPos = startPos;
  Vector3 adjustedTarget = target;
  Color skillColor = skillRegistry[skillIndex].color;

  // Real-world-scaled ÷100 (root CLAUDE.md "Standard coordinates & scale")
  // — was 25.0f/22.0f/35.0f/100.0f/348.0f pre-rescale. THIS is the actual
  // root cause of the whole "skill appears disconnected from the
  // character" investigation: this shared dispatcher (not any individual
  // skill) offsets every CAST_PATH_PROJECTILE cast's start position by a
  // "shoulder height" + "forward from shoulder" amount before handing off
  // to the skill's own Cast function — these two constants were missed in
  // the original rescale pass because they live here, not in a skill file.
  // At the old 1cm scale, +25/+22 units meant a reasonable ~25cm/22cm
  // adjustment; at the new 1-meter scale the same numbers meant a 25m/22m
  // displacement, which is why fire_ball, thunder_orb_skill, and a
  // brand-new from-scratch test skill ALL showed the identical symptom —
  // it was never in any of them.
  switch (params.pathType)
  {
  case CAST_PATH_PROJECTILE:
  {
    Vector3 shoulderPos = (Vector3){startPos.x, startPos.y + 0.25f, startPos.z};
    Vector3 aimDir = Vector3Normalize(Vector3Subtract(target, shoulderPos));
    adjustedStartPos = Vector3Add(shoulderPos, Vector3Scale(aimDir, 0.22f));
    adjustedTarget = target;
    break;
  }
  case CAST_PATH_UNDERGROUND:
  {
    if (params.anchorType == CAST_ANCHOR_CASTER)
    {
      Vector3 dir = Vector3Normalize(Vector3Subtract(target, startPos));
      adjustedStartPos = Vector3Add(startPos, Vector3Scale(dir, 0.35f));
      adjustedStartPos.y = MapManager_GetGroundHeightAt(adjustedStartPos.x, adjustedStartPos.z) + 0.02f;
      adjustedTarget = target;
      if (params.showPortal)
        AddCastPortal(adjustedStartPos, skillColor, CAST_PATH_UNDERGROUND,
                      params.sizeScale, target);
    }
    else
    {
      adjustedStartPos = target;
      adjustedStartPos.y = MapManager_GetGroundHeightAt(adjustedStartPos.x, adjustedStartPos.z) + 0.02f;
      adjustedTarget = (Vector3){target.x, target.y + 1.0f, target.z};
      if (params.showPortal)
        AddCastPortal(adjustedStartPos, skillColor, CAST_PATH_UNDERGROUND,
                      params.sizeScale, adjustedTarget);
    }
    break;
  }
  case CAST_PATH_SKY:
  {
    if (params.anchorType == CAST_ANCHOR_CASTER)
    {
      adjustedStartPos = (Vector3){startPos.x, startPos.y + 3.48f, startPos.z};
      adjustedTarget = target;
    }
    else
    {
      adjustedStartPos = (Vector3){target.x, target.y + 3.48f, target.z};
      adjustedTarget = target;
    }
    if (params.showPortal)
      AddCastPortal(adjustedStartPos, skillColor, CAST_PATH_SKY,
                    params.sizeScale, target);
    break;
  }
  default:
    break;
  }
  skillRegistry[skillIndex].cast(agentId, adjustedStartPos, adjustedTarget, params);
  return true;
}

bool IsEnemySlowed(void) { return slowTimer > 0.0f; }
bool IsEnemyBurning(void) { return burnTimer > 0.0f; }
bool IsEnemyRooted(void) { return rootTimer > 0.0f; }
bool IsAnySkillCoiling(void)
{
  if (rootTimer > 0.0f)
    return true;
#if HAS_SKILL_WOOD
  return IsWoodSkillCoiling();
#else
  return false;
#endif
}
bool IsAnySkillShocking(void)
{
#if HAS_SKILL_ELECTRIC
  return IsElectricSkillShocking();
#else
  return false;
#endif
}

void AddRootToEnemy(float duration)
{
  if (isfinite(duration) && duration > rootTimer)
  {
    rootTimer = duration;
  }
}

void AddSlowToEnemy(float duration)
{
  if (isfinite(duration) && duration > slowTimer)
  {
    slowTimer = duration;
  }
}

// --- IMPLEMENTATION CỦA CÁC SKILL WRAPPERS ---

#if HAS_SKILL_FLUID
static void CastWaterWrapper(int agentId, Vector3 startPos, Vector3 target,
                             SkillParams params)
{
  int qty = params.quantity > 0 ? params.quantity : 1;
  if (qty > 1)
  {
    for (int i = 0; i < qty; i++)
      CastFluidSkill(startPos, target,
                     ((float)i / (float)(qty - 1) - 0.5f) * (PI * 0.5f),
                     params.sizeScale);
  }
  else
    CastFluidSkill(startPos, target, -0.4f, params.sizeScale);
}
#endif

#if HAS_SKILL_TUBE
static void CastTubeWrapper(int agentId, Vector3 startPos, Vector3 target,
                            SkillParams params)
{
  int qty = params.quantity > 0 ? params.quantity : 1;
  if (qty > 1)
  {
    for (int i = 0; i < qty; i++)
      CastTubeSkill(agentId, startPos, target,
                    ((float)i / (float)(qty - 1) - 0.5f) * (PI * 0.6f),
                    params.sizeScale);
  }
  else
    CastTubeSkill(agentId, startPos, target, 0.0f, params.sizeScale);
}
#endif

#if HAS_SKILL_METAL
static void CastMetalWrapper(int agentId, Vector3 startPos, Vector3 target,
                             SkillParams params)
{
  CastMetalSkill(startPos, target, params);
}
#endif

#if HAS_SKILL_FIRE
static void CastFireWrapper(int agentId, Vector3 startPos, Vector3 target,
                            SkillParams params)
{
  int qty = params.quantity > 0 ? params.quantity : 1;
  if (qty > 1)
  {
    for (int i = 0; i < qty; i++)
      CastFireSkill(agentId, startPos, target,
                    ((float)i / (float)(qty - 1) - 0.5f) * (PI * 0.5f),
                    params.sizeScale);
  }
  else
    CastFireSkill(agentId, startPos, target, -0.4f, params.sizeScale);
}
#endif

#if HAS_SKILL_WOOD
static void CastWoodWrapper(int agentId, Vector3 startPos, Vector3 target,
                            SkillParams params)
{
  CastWoodSkill(startPos, target, params);
}
#endif

#if HAS_SKILL_ELECTRIC
static void CastElectricWrapper(int agentId, Vector3 startPos, Vector3 target,
                                SkillParams params)
{
  int qty = params.quantity > 0 ? params.quantity : 1;
  if (qty > 1)
  {
    for (int i = 0; i < qty; i++)
    {
      float angle = ((float)i / (float)(qty - 1) - 0.5f) * 0.35f;
      Vector3 dir = Vector3Normalize(Vector3Subtract(target, startPos));
      Vector3 offsetTarget = Vector3Add(
          target, Vector3Scale((Vector3){-dir.z, 0.0f, dir.x}, angle * 180.0f));
      CastElectricSkill(startPos, offsetTarget, params.sizeScale);
    }
  }
  else
    CastElectricSkill(startPos, target, params.sizeScale);
}
#endif

#if HAS_SKILL_WIND
static void CastWindWrapper(int agentId, Vector3 startPos, Vector3 target,
                            SkillParams params)
{
  CastWindSkill(startPos, target, params);
}
#endif

#if HAS_SKILL_SHIELD
static void CastShieldWrapper(int agentId, Vector3 startPos, Vector3 target,
                              SkillParams params)
{
  (void)target;
  float baseRadius = 30.0f;
  float duration = 5.0f;
  CastShieldSkill(startPos,
                  baseRadius *
                      (params.sizeScale > 0.0f ? params.sizeScale : 1.0f),
                  duration);
}
#endif

#if HAS_SKILL_FLUID
static void UpdateFluidSkillWrapper(float dt, Vector3 enemyPos,
                                    float enemyRadius)
{
  UpdateFluidSkill(dt);
  int numWater =
      GetFluidSkillProjectiles(tempProjectiles, MAX_TEMP_PROJECTILES);
  if (numWater > MAX_TEMP_PROJECTILES) numWater = MAX_TEMP_PROJECTILES;
  for (int i = numWater > 0 ? numWater - 1 : -1; i >= 0; i--)
  {
    if (tempProjectiles[i].active &&
        Vector3Distance(tempProjectiles[i].position, enemyPos) <
            (tempProjectiles[i].radius + enemyRadius))
    {
      DeactivateFluidProjectile(i);
      slowTimer = 3.0f;
      AddFloatingText(tempProjectiles[i].position, "15", BLUE, 22.0f, 0.7f);
      AddFloatingText(tempProjectiles[i].position, "SLOW!", SKYBLUE, 16.0f,
                      0.8f);

      Vector3 pushDir = Vector3Normalize(Vector3Subtract(enemyPos, tempProjectiles[i].position));
      pushDir.y = 0.0f;
      AddKnockbackToEnemy(Vector3Scale(pushDir, 1.0f));
    }
  }
}
#endif

#if HAS_SKILL_TUBE
static void UpdateTubeSkillWrapper(float dt, Vector3 enemyPos,
                                   float enemyRadius)
{
  UpdateTubeSkill(dt);
  int numTube = GetTubeSkillProjectiles(tempProjectiles, MAX_TEMP_PROJECTILES);
  if (numTube > MAX_TEMP_PROJECTILES) numTube = MAX_TEMP_PROJECTILES;
  for (int i = numTube > 0 ? numTube - 1 : -1; i >= 0; i--)
  {
    if (tempProjectiles[i].active &&
        Vector3Distance(tempProjectiles[i].position, enemyPos) <
            (tempProjectiles[i].radius + enemyRadius))
    {
      DeactivateTubeProjectile(i);
      slowTimer = 2.0f;
      AddFloatingText(tempProjectiles[i].position, "35", BLUE, 24.0f, 0.7f);
      AddFloatingText(tempProjectiles[i].position, "PIERCE!", SKYBLUE, 18.0f,
                      0.8f);

      Vector3 pushDir = Vector3Normalize(Vector3Subtract(enemyPos, tempProjectiles[i].position));
      pushDir.y = 0.0f;
      AddKnockbackToEnemy(Vector3Scale(pushDir, 1.8f));
    }
  }
}
#endif

#if HAS_SKILL_METAL
static void UpdateMetalSkillWrapper(float dt, Vector3 enemyPos,
                                    float enemyRadius)
{
  UpdateMetalSkill(dt);
  int numMetal =
      GetMetalSkillProjectiles(tempProjectiles, MAX_TEMP_PROJECTILES);
  if (numMetal > MAX_TEMP_PROJECTILES) numMetal = MAX_TEMP_PROJECTILES;
  for (int i = numMetal > 0 ? numMetal - 1 : -1; i >= 0; i--)
  {
    if (tempProjectiles[i].active &&
        Vector3Distance(tempProjectiles[i].position, enemyPos) <
            (tempProjectiles[i].radius + enemyRadius))
    {
      DeactivateMetalProjectile(i);
      if (GetRandomValue(1, 100) <= 30)
        AddFloatingText(tempProjectiles[i].position, "CRIT! 95", ORANGE, 28.0f,
                        1.0f);
      else
        AddFloatingText(tempProjectiles[i].position, "45", GOLD, 22.0f, 0.7f);

      Vector3 pushDir = Vector3Normalize(Vector3Subtract(enemyPos, tempProjectiles[i].position));
      pushDir.y = 0.0f;
      AddKnockbackToEnemy(Vector3Scale(pushDir, 2.5f));
    }
  }
}
#endif

#if HAS_SKILL_FIRE
static void UpdateFireSkillWrapper(float dt, Vector3 enemyPos,
                                   float enemyRadius)
{
  UpdateFireSkill(dt);
  int numFire = GetFireSkillProjectiles(tempProjectiles, MAX_TEMP_PROJECTILES);
  if (numFire > MAX_TEMP_PROJECTILES) numFire = MAX_TEMP_PROJECTILES;
  for (int i = numFire > 0 ? numFire - 1 : -1; i >= 0; i--)
  {
    if (tempProjectiles[i].active &&
        Vector3Distance(tempProjectiles[i].position, enemyPos) <
            (tempProjectiles[i].radius + enemyRadius))
    {
      DeactivateFireProjectile(i);
      burnTimer = 3.0f;
      burnTickAccumulator = 0.0f;
      AddFloatingText(tempProjectiles[i].position, "80", RED, 25.0f, 0.8f);
      AddFloatingText(tempProjectiles[i].position, "BURN!", ORANGE, 18.0f,
                      0.9f);

      Vector3 pushDir = Vector3Normalize(Vector3Subtract(enemyPos, tempProjectiles[i].position));
      pushDir.y = 0.0f;
      // Real launch (needs entities' gravity-integrated AGENT_JUMPING arc) —
      // legacy AddKnockbackToEnemy has no gravity, can't produce a real
      // airborne arc, see ENTITIES_API.md §12.
      int hitAgentId = SkillManager_GetEnemyAgentId();
      if (hitAgentId >= 0)
      {
        Entity_ApplyLaunch(hitAgentId, 5.5f, (Vector3){pushDir.x * 3.0f, 0.0f, pushDir.z * 3.0f});
      }
    }
  }
}
#endif

#if HAS_SKILL_WOOD
static void UpdateWoodSkillWrapper(float dt, Vector3 enemyPos,
                                   float enemyRadius)
{
  UpdateWoodSkill(dt);
  int numWood = GetWoodSkillProjectiles(tempProjectiles, MAX_TEMP_PROJECTILES);
  if (numWood > MAX_TEMP_PROJECTILES) numWood = MAX_TEMP_PROJECTILES;
  for (int i = numWood > 0 ? numWood - 1 : -1; i >= 0; i--)
  {
    if (tempProjectiles[i].active &&
        Vector3Distance(tempProjectiles[i].position, enemyPos) <
            (tempProjectiles[i].radius + enemyRadius))
    {
      DeactivateWoodProjectile(i);
      AddFloatingText(tempProjectiles[i].position, "30", LIME, 22.0f, 0.7f);
      AddFloatingText(tempProjectiles[i].position, "ROOTED!", GREEN, 18.0f,
                      0.8f);
    }
  }
}
#endif

#if HAS_SKILL_ELECTRIC
static void UpdateElectricSkillWrapper(float dt, Vector3 enemyPos,
                                       float enemyRadius)
{
  UpdateElectricSkill(dt);
  int numElectric =
      GetElectricSkillProjectiles(tempProjectiles, MAX_TEMP_PROJECTILES);
  if (numElectric > MAX_TEMP_PROJECTILES) numElectric = MAX_TEMP_PROJECTILES;
  for (int i = numElectric > 0 ? numElectric - 1 : -1; i >= 0; i--)
  {
    if (tempProjectiles[i].active &&
        Vector3Distance(tempProjectiles[i].position, enemyPos) <
            (tempProjectiles[i].radius + enemyRadius))
    {
      DeactivateElectricProjectile(i);
      AddFloatingText(tempProjectiles[i].position, "120", MAGENTA, 26.0f, 0.9f);
      AddFloatingText(tempProjectiles[i].position, "SHOCK!", PURPLE, 19.0f,
                      0.9f);

      Vector3 pushDir = Vector3Normalize(Vector3Subtract(enemyPos, tempProjectiles[i].position));
      pushDir.y = 0.0f;
      AddKnockbackToEnemy(Vector3Scale(pushDir, 0.4f));
    }
  }
}
#endif

#if HAS_SKILL_WIND
static void UpdateWindWrapper(float dt, Vector3 enemyPos, float enemyRadius)
{
  (void)enemyPos;
  (void)enemyRadius;
  UpdateWindSkill(dt);
}
#endif

ProjectedPoint ProjectPointCached(Vector3 worldPos, Camera3D cam)
{
  ProjectedPoint pt;
  Vector3 camDir = Vector3Subtract(cam.target, cam.position);
  pt.behindCamera =
      (Vector3DotProduct(camDir, Vector3Subtract(worldPos, cam.position)) <=
       0.0f);
  pt.screenPos = GetWorldToScreen(worldPos, cam);
  float factor=cam.projection == CAMERA_ORTHOGRAPHIC
      ? (float)GetScreenHeight()/fmaxf(cam.fovy,0.001f)
      : (((float)GetScreenHeight()*0.5f)/tanf(cam.fovy*0.5f*DEG2RAD))/(Vector3Distance(cam.position,worldPos)+0.1f);
  pt.depthFactor = isfinite(factor) ? Clamp(factor,0.2f,3.0f) : 1.0f;
  return pt;
}

typedef struct
{
  Vector3 center;
  float radius;
  float height;
} StaticOccluder;
static StaticOccluder staticOccluders[16];
static int staticOccluderCount = 0;

void RegisterStaticOccluder(Vector3 center, float radius, float height)
{
  if (!SkillFinite3(center) || !isfinite(radius) || !isfinite(height) || radius <= 0 || height <= 0) return;
  if (staticOccluderCount < 16)
    staticOccluders[staticOccluderCount++] =
        (StaticOccluder){center, radius, height};
}

void ClearStaticOccluders(void) { staticOccluderCount = 0; }

float GetLineOfSightVisibility(Vector3 viewPoint, Vector3 targetPoint)
{
  if (!SkillFinite3(viewPoint) || !SkillFinite3(targetPoint)) return 1.0f;
  const double dx=(double)targetPoint.x-viewPoint.x, dz=(double)targetPoint.z-viewPoint.z;
  const double dy=(double)targetPoint.y-viewPoint.y, a=dx*dx+dz*dz;
  for (int idx=0;idx<staticOccluderCount;++idx) {
    const StaticOccluder *oc=&staticOccluders[idx];
    double lo=0.0,hi=1.0, y=(double)viewPoint.y-oc->center.y;
    // Clip to the vertical slab first, including vertical rays.
    if (dy==0.0) { if(y<0.0 || y>oc->height) continue; }
    else {
      double t0=-y/dy,t1=((double)oc->height-y)/dy;
      lo=fmax(lo,fmin(t0,t1)); hi=fmin(hi,fmax(t0,t1));
      if(lo>hi) continue;
    }
    double x=(double)viewPoint.x-oc->center.x,z=(double)viewPoint.z-oc->center.z;
    // The nearest point on the clipped interval suffices: no quadratic root.
    double t=a>0.0 ? fmax(lo,fmin(hi,-(x*dx+z*dz)/a)) : lo;
    x+=t*dx; z+=t*dz;
    if(x*x+z*z <= (double)oc->radius*oc->radius) return 0.0f;
  }
  return 1.0f;
}

float Skill_CalculateDamage(SkillCategory cat, SkillParams params)
{
  float base = 50.0f + params.level * 10.0f;
  switch (cat)
  {
  case SKILL_CAT_MELEE:
    return base * 2.5f * params.sizeScale;
  case SKILL_CAT_PROJECTILE:
    return base * 0.8f * params.sizeScale;
  case SKILL_CAT_AOE_CONTROL:
    return base * 1.3f * params.sizeScale;
  case SKILL_CAT_TRAP_UTILITY:
    return base * 0.5f * params.sizeScale;
  case SKILL_CAT_BUFF_SUPPORT:
    return 0.0f;
  }
  return base;
}

float Skill_CalculateCooldown(SkillCategory cat, SkillParams params)
{
  (void)params;
  switch (cat)
  {
  case SKILL_CAT_PROJECTILE:
    return 0.15f; // Tầm xa: Spam liên hoàn như đạn bắn (Võ Lâm style)
  case SKILL_CAT_MELEE:
    return 0.25f; // Cận chiến: Chém liên hồi tốc độ cao
  case SKILL_CAT_AOE_CONTROL:
    return 1.50f; // Khống chế tầm trung: Hồi trung bình để tránh spam khống chế cứng
  case SKILL_CAT_TRAP_UTILITY:
    return 5.00f; // Bùa chú/Trận pháp bá đạo kiểm soát không gian: Hồi lâu
  case SKILL_CAT_BUFF_SUPPORT:
    return 8.00f; // Hộ thuẫn/Hồi phục: Hồi rất lâu để tránh bất tử
  }
  return 1.0f;
}

float Skill_CalculateManaCost(SkillCategory cat, SkillParams params)
{
  float base = 10.0f + params.level * 2.0f;
  switch (cat)
  {
  case SKILL_CAT_PROJECTILE:
    return base * 0.4f * params.quantity; // Đạn bắn lẻ tốn ít mana (ví dụ 4-6 mana)
  case SKILL_CAT_MELEE:
    return base * 0.8f; // Cận chiến tốn mana vừa phải (8-12)
  case SKILL_CAT_AOE_CONTROL:
    return base * 3.0f; // AoE/Khống chế tốn nhiều mana (30-45)
  case SKILL_CAT_TRAP_UTILITY:
    return base * 6.0f; // Bùa trận tốn lượng mana cực lớn (60-80)
  case SKILL_CAT_BUFF_SUPPORT:
    return base * 8.0f; // Khiên/Buff tốn gần cạn cột mana (80-100)
  }
  return base;
}

float Skill_CalculateKnockback(SkillCategory cat, SkillParams params)
{
  float base = 1.5f; // m/s knockback impulse — real-world-scaled (was 150.0f)
  switch (cat)
  {
  case SKILL_CAT_MELEE:
    return base * 1.6f * params.sizeScale;
  case SKILL_CAT_PROJECTILE:
    return base * 0.5f * params.sizeScale;
  case SKILL_CAT_AOE_CONTROL:
    return base * 1.0f * params.sizeScale;
  case SKILL_CAT_TRAP_UTILITY:
    return base * 0.8f * params.sizeScale;
  case SKILL_CAT_BUFF_SUPPORT:
    return 0.0f;
  }
  return base;
}

const char *Skill_GetCategoryName(SkillCategory cat)
{
  switch (cat)
  {
  case SKILL_CAT_PROJECTILE:
    return "PROJECTILE";
  case SKILL_CAT_AOE_CONTROL:
    return "AOE_CONTROL";
  case SKILL_CAT_MELEE:
    return "MELEE";
  case SKILL_CAT_TRAP_UTILITY:
    return "TRAP_UTILITY";
  case SKILL_CAT_BUFF_SUPPORT:
    return "BUFF_SUPPORT";
  }
  return "UNKNOWN";
}

static Vector3 accumulatedKnockback = {0};

void AddKnockbackToEnemy(Vector3 force)
{
  accumulatedKnockback = Vector3Add(accumulatedKnockback, force);
}

Vector3 GetAccumulatedKnockback(void)
{
  return accumulatedKnockback;
}

void ClearAccumulatedKnockback(void)
{
  accumulatedKnockback = (Vector3){0};
}

void ApplyAoEDamage(Vector3 position, float radius, float damage, float knockback)
{
  if (!SkillFinite3(position) || !isfinite(radius) || radius < 0 || !isfinite(damage) || !isfinite(knockback)) return;
  float dx = g_currentEnemyPos.x - position.x;
  float dz = g_currentEnemyPos.z - position.z;
  float distSq = dx * dx + dz * dz;
  float hitRad = radius + g_currentEnemyRadius;

  if (distSq <= hitRad * hitRad)
  {
    char dmgStr[32];
    int shownDamage = (double)damage >= INT_MAX ? INT_MAX : (double)damage <= INT_MIN ? INT_MIN : (int)damage;
    snprintf(dmgStr, sizeof(dmgStr), "%d", shownDamage);
    AddFloatingText(g_currentEnemyPos, dmgStr, RED, 26.0f, 0.7f);
    AddFloatingText(g_currentEnemyPos, "HIT!", ORANGE, 18.0f, 0.8f);

    Vector3 pushDir = {dx, 1.5f, dz};
    if (dx == 0.0f && dz == 0.0f)
    {
      pushDir.x = 1.0f;
    }
    pushDir = Vector3Normalize(pushDir);
    AddKnockbackToEnemy(Vector3Scale(pushDir, knockback));
  }
}

#define SKILL_SHADER_CACHE_SIZE 16
typedef struct { unsigned int id; const int *locs; int time,view,res,light,lightView,model; } SkillShaderCache;
static SkillShaderCache s_shaderCache[SKILL_SHADER_CACHE_SIZE];
static unsigned s_shaderCacheNext;
void SkillManager_InvalidateShaderCache(void)
{
  memset(s_shaderCache,0,sizeof(s_shaderCache)); s_shaderCacheNext=0;
}
static const SkillShaderCache *SkillShaderLocs(Shader shader)
{
  for(int i=0;i<SKILL_SHADER_CACHE_SIZE;++i)
    if(s_shaderCache[i].id==shader.id && s_shaderCache[i].locs==shader.locs) return &s_shaderCache[i];
  SkillShaderCache *c=&s_shaderCache[s_shaderCacheNext++%SKILL_SHADER_CACHE_SIZE];
  *c=(SkillShaderCache){shader.id,shader.locs,
    GetShaderLocation(shader,"u_time"),GetShaderLocation(shader,"viewPos"),
    GetShaderLocation(shader,"u_resolution"),GetShaderLocation(shader,"u_lightDir"),
    GetShaderLocation(shader,"u_lightDirView"),GetShaderLocation(shader,"matModel")};
  return c;
}

void SkillManager_BeginShader(Shader shader)
{
  if (shader.id == 0 || shader.locs == NULL)
    return; // guard: invalid shader → no-op
  const SkillShaderCache *locations=SkillShaderLocs(shader);
  int timeLoc = locations->time;
  if (timeLoc >= 0)
  {
    SetShaderValue(shader, timeLoc, &g_skillManagerTime, SHADER_UNIFORM_FLOAT);
  }

  int viewPosLoc = locations->view;
  if (viewPosLoc >= 0)
  {
    Vector3 viewPos = camera.position;
    SetShaderValue(shader, viewPosLoc, &viewPos, SHADER_UNIFORM_VEC3);
  }

  int resLoc = locations->res;
  if (resLoc >= 0)
  {
    /* The scene target, not the window: with an adaptive render scale the world
     * is shaded into a smaller buffer and upscaled by the post composite, and
     * any shader doing screen-space math must see the size it is actually
     * rasterised at. Equal to the window while the scale is 1.0. */
    Vector2 res = {(float)SceneTargets_GetWidth(), (float)SceneTargets_GetHeight()};
    SetShaderValue(shader, resLoc, &res, SHADER_UNIFORM_VEC2);
  }

  // u_lightDir: CORE_ISSUES.md Item 10. Environment_GetSunDirection() is the
  // direction light TRAVELS (used for shadow-skew math, Y is negative —
  // pointing down from sky to ground). Shaders' dot(normal, lightDir)
  // convention needs the opposite: direction FROM the surface TOWARD the
  // light (Y positive). Negate here once so no shader has to remember to.
  int lightDirLoc = locations->light;
  if (lightDirLoc >= 0)
  {
    Vector3 lightDir = Vector3Negate(Environment_GetSunDirection());
    SetShaderValue(shader, lightDirLoc, &lightDir, SHADER_UNIFORM_VEC3);
  }

  /* Opt-in view-space lighting contract. Keep u_lightDir world-space for all
   * legacy shaders; only shaders that explicitly declare this name adopt it. */
  int lightDirViewLoc = locations->lightView;
  if (lightDirViewLoc >= 0)
  {
    Vector3 lightDir = Vector3Negate(Environment_GetSunDirection());
    Matrix view = GetCameraMatrix(camera);
    Vector3 lightDirView = {
      view.m0*lightDir.x + view.m4*lightDir.y + view.m8*lightDir.z,
      view.m1*lightDir.x + view.m5*lightDir.y + view.m9*lightDir.z,
      view.m2*lightDir.x + view.m6*lightDir.y + view.m10*lightDir.z
    };
    lightDirView = Vector3Normalize(lightDirView);
    SetShaderValue(shader, lightDirViewLoc, &lightDirView, SHADER_UNIFORM_VEC3);
  }

  // matModel: Raylib chỉ upload matModel khi dùng DrawMesh/DrawModel.
  // Khi skill dùng rlgl immediate mode, matModel giữ giá trị 0 trên Android GLES 3.0
  // → normalize(mat4(0) * normal) = normalize(vec3(0)) = NaN → toàn màu trắng.
  // Đặt identity làm default an toàn; DrawMesh/DrawModel sẽ override sau nếu cần.
  //
  // shader.locs[SHADER_LOC_MATRIX_MODEL] KHÔNG được dùng trực tiếp: raylib's
  // LoadShaderFromMemory chỉ auto-bind 1 danh sách uniform mặc định cố định
  // (mvp, colDiffuse, texture0, vertex attribs...) — "matModel" không nằm
  // trong danh sách đó, nên slot này không bao giờ được ghi và vẫn giữ giá
  // trị 0 từ RL_CALLOC ban đầu. 0 vẫn pass điều kiện ">= 0" dù KHÔNG phải vị
  // trí thật của matModel → SetShaderValueMatrix ghi đè nhầm vào uniform khác
  // đang thực sự nằm ở location 0 (ví dụ texture0 sampler trong tsunami.fs,
  // gây vỡ FlowMap/texture binding → toàn bộ mesh hiện trắng dù vẫn đúng hình
  // dạng). Phải tra location bằng tên qua GetShaderLocation() để lấy -1 thật
  // khi uniform không tồn tại, thay vì tin vào slot mặc định chưa từng ghi.
  int matModelLoc = locations->model;
  if (matModelLoc >= 0)
  {
    Matrix identity = MatrixIdentity();
    SetShaderValueMatrix(shader, matModelLoc, identity);
  }

  BeginShaderMode(shader);
}

void SkillManager_EndShader(void)
{
  EndShaderMode();
}

// --- Item 16: cooldown/resource GATING STATE ---

bool SkillManager_CanCast(int skillIndex, int agentId)
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return false;
  if (agentId < 0 || agentId >= SKILL_MANAGER_MAX_AGENTS)
    return false;
  return skillCooldownRemaining[skillIndex][agentId] <= 0.0f;
}

float SkillManager_GetCooldownRemaining(int skillIndex, int agentId)
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return 0.0f;
  if (agentId < 0 || agentId >= SKILL_MANAGER_MAX_AGENTS)
    return 0.0f;
  float rem = skillCooldownRemaining[skillIndex][agentId];
  return (rem > 0.0f) ? rem : 0.0f;
}

void SkillManager_TriggerCooldown(int skillIndex, int agentId, float cooldownSeconds)
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return;
  if (agentId < 0 || agentId >= SKILL_MANAGER_MAX_AGENTS)
    return;
  if (!isfinite(cooldownSeconds)) return;
  SetCooldownValue(skillIndex, agentId, fmaxf(cooldownSeconds, 0.0f));
}

void SkillManager_ResetAgentCooldowns(int agentId)
{
  if (agentId < 0 || agentId >= SKILL_MANAGER_MAX_AGENTS)
    return;
  for (int s = 0; s < MAX_SKILLS; ++s)
    if (skillCooldownRemaining[s][agentId] > 0.0f) SetCooldownValue(s, agentId, 0.0f);
}

void SkillManager_ReduceAgentCooldowns(int agentId, float seconds)
{
  if (agentId < 0 || agentId >= SKILL_MANAGER_MAX_AGENTS || !isfinite(seconds) || seconds <= 0.0f) return;
  for (int s = 0; s < MAX_SKILLS; ++s)
    if (skillCooldownRemaining[s][agentId] > 0.0f)
      SetCooldownValue(s, agentId, fmaxf(0.0f, skillCooldownRemaining[s][agentId]-seconds));
}

// --- Item 14: optional abort/interrupt registration ---

void RegisterSkillAbort(int skillIndex, void (*abort)(int agentId))
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return;
  skillAbortCallback[skillIndex] = abort;
}

void AbortSkill(int skillIndex, int agentId)
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return;
  if (skillAbortCallback[skillIndex] == NULL)
  {
    TraceLog(LOG_WARNING,
             "[SkillManager] AbortSkill(%d) called but no abort callback "
             "registered for this skill (RegisterSkillAbort not called)",
             skillIndex);
    return;
  }
  skillAbortCallback[skillIndex](agentId);
}

// --- Item 13: optional lifecycle-end query registration ---

void RegisterSkillLifecycleQuery(int skillIndex, bool (*hasActiveInstance)(int agentId))
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return;
  skillLifecycleQuery[skillIndex] = hasActiveInstance;
}

bool Skill_HasActiveInstance(int skillIndex, int agentId)
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return false;
  if (skillLifecycleQuery[skillIndex] == NULL)
    return false;
  return skillLifecycleQuery[skillIndex](agentId);
}

// --- Optional per-skill tunable-parameter registration ---

void RegisterSkillTunables(int skillIndex, const SkillTunableEntry *entries, int count)
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return;
  if (!entries || count < 0) count = 0;
  if (count > MAX_SKILL_TUNABLES)
    count = MAX_SKILL_TUNABLES;
  for (int i = 0; i < count; i++)
    skillTunables[skillIndex][i] = entries[i];
  skillTunableCount[skillIndex] = count;
}

int Skill_GetTunables(int skillIndex, SkillTunableEntry *outEntries, int maxEntries)
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return 0;
  if (!outEntries || maxEntries <= 0) return 0;
  int count = skillTunableCount[skillIndex];
  if (count > maxEntries)
    count = maxEntries;
  for (int i = 0; i < count; i++)
    outEntries[i] = skillTunables[skillIndex][i];
  return count;
}

// --- Curve-capable flatten/unflatten (SkillTunableEntry <-> plain key=value) ---

int SkillTunables_Flatten(const SkillTunableEntry *entries, int count,
                          char outKeys[][TUNING_MAX_KEY_LEN], float *outValues,
                          int maxKeys)
{
  if (!entries || !outKeys || !outValues || count <= 0 || maxKeys <= 0) return 0;
  int n = 0;
  for (int i = 0; i < count; i++)
  {
    const SkillTunableEntry *e = &entries[i];
    if (e->curve != NULL)
    {
      for (int k = 0; k < SKILL_CURVE_KEYS; k++)
      {
        if (n >= maxKeys)
          return n;
        snprintf(outKeys[n], TUNING_MAX_KEY_LEN, "%s_t%d", e->label, k);
        outValues[n] = e->curve->stops[k].value;
        n++;
      }
    }
    else
    {
      if (n >= maxKeys)
        return n;
      snprintf(outKeys[n], TUNING_MAX_KEY_LEN, "%s", e->label);
      outValues[n] = (e->value != NULL) ? *e->value : e->defaultValue;
      n++;
    }
  }
  return n;
}

void SkillTunables_Unflatten(const SkillTunableEntry *entries, int count,
                             const char *const *keys, const float *values,
                             int keyCount)
{
  if (!entries || !keys || !values || count <= 0 || keyCount <= 0) return;
  for (int i = 0; i < count; i++)
  {
    const SkillTunableEntry *e = &entries[i];
    if (e->curve != NULL)
    {
      for (int k = 0; k < SKILL_CURVE_KEYS; k++)
      {
        char wantKey[TUNING_MAX_KEY_LEN];
        snprintf(wantKey, TUNING_MAX_KEY_LEN, "%s_t%d", e->label, k);
        for (int j = 0; j < keyCount; j++)
        {
          if (keys[j] && isfinite(values[j]) && strcmp(keys[j], wantKey) == 0)
          {
            e->curve->stops[k].value = values[j];
            break;
          }
        }
      }
    }
    else if (e->value != NULL)
    {
      for (int j = 0; j < keyCount; j++)
      {
        if (keys[j] && isfinite(values[j]) && strcmp(keys[j], e->label) == 0)
        {
          *e->value = values[j];
          break;
        }
      }
    }
  }
}

bool SkillTunables_LoadPersisted(const char *path, SkillTunableEntry *entries, int count)
{
  static char flatKeys[SKILL_TUNABLES_MAX_FLAT_KEYS][TUNING_MAX_KEY_LEN];
  static float flatValues[SKILL_TUNABLES_MAX_FLAT_KEYS];
  static const char *flatKeyPtrs[SKILL_TUNABLES_MAX_FLAT_KEYS];

  if (!path || !entries || count <= 0 || count > MAX_SKILL_TUNABLES) return false;
  int n = SkillTunables_Flatten(entries, count, flatKeys, flatValues, SKILL_TUNABLES_MAX_FLAT_KEYS);
  for (int i = 0; i < n; i++)
    flatKeyPtrs[i] = flatKeys[i];

  bool ok = Tuning_LoadFloatsFromPath(path, flatKeyPtrs, flatValues, n);
  if (ok) SkillTunables_Unflatten(entries, count, flatKeyPtrs, flatValues, n);
  return ok;
}

// Item 26: Agent position provider
static AgentPosProviderFn s_agentPosProvider = NULL;

void SkillManager_SetAgentPosProvider(AgentPosProviderFn fn)
{
  s_agentPosProvider = fn;
}

bool SkillManager_GetAgentPos(int agentId, Vector3 *outPos)
{
  if (!s_agentPosProvider || !outPos)
    return false;
  return s_agentPosProvider(agentId, outPos);
}

// Item 28: Nearby-targets provider
static NearbyTargetsProviderFn s_nearbyTargetsProvider = NULL;

void SkillManager_SetNearbyTargetsProvider(NearbyTargetsProviderFn fn)
{
  s_nearbyTargetsProvider = fn;
}

int SkillManager_GetNearbyTargets(Vector3 center, float radius,
                                  int *outIds, int maxIds)
{
  if (!s_nearbyTargetsProvider || !outIds || maxIds <= 0 || !SkillFinite3(center) || !isfinite(radius) || radius < 0)
    return 0;
  int n=s_nearbyTargetsProvider(center, radius, outIds, maxIds);
  return n < 0 ? 0 : (n > maxIds ? maxIds : n);
}

// The single legacy test "enemy"'s agentId (see skill_manager.h) — lets skill
// impact wrappers below call Entity_ApplyLaunch/Stun/Pull instead of the
// legacy singleton AddKnockbackToEnemy/AddRootToEnemy.
static int s_enemyAgentId = -1;

void SkillManager_SetEnemyAgentId(int agentId)
{
  s_enemyAgentId = agentId;
}

int SkillManager_GetEnemyAgentId(void)
{
  return s_enemyAgentId;
}

void SkillManager_RegisterWall(Vector3 position, int element, float radius, float refreshDuration)
{
  if (!SkillFinite3(position) || !isfinite(radius) || radius <= 0 || !isfinite(refreshDuration) || refreshDuration < 0) return;
  // Refresh an existing slot at ~the same spot (same skill instance
  // pinging again this tick) instead of always taking a new one.
  for (int i = 0; i < MAX_WALLS; i++)
  {
    if (s_walls[i].timer > 0.0f && Vector3Distance(s_walls[i].position, position) < 0.5f)
    {
      s_walls[i].position = position;
      s_walls[i].element = element;
      s_walls[i].radius = radius;
      s_walls[i].timer = refreshDuration;
      return;
    }
  }
  for (int i = 0; i < MAX_WALLS; i++)
  {
    if (s_walls[i].timer <= 0.0f)
    {
      s_walls[i] = (WallSlot){position, element, radius, refreshDuration};
      return;
    }
  }
  // Pool full — silently drop (minimal version, no eviction policy, same
  // pattern as Entity_AddModifier).
}

bool SkillManager_FindNearbyWall(Vector3 casterPos, float checkRadius, Vector3 *outWallPos, int *outElement)
{
  if (!SkillFinite3(casterPos) || !isfinite(checkRadius) || checkRadius < 0) return false;
  int best=-1; double bestD=INFINITY;
  for(int i=0;i<MAX_WALLS;++i) {
    if(s_walls[i].timer<=0.0f) continue;
    double x=(double)casterPos.x-s_walls[i].position.x,y=(double)casterPos.y-s_walls[i].position.y,z=(double)casterPos.z-s_walls[i].position.z;
    double d=x*x+y*y+z*z,r=(double)checkRadius+s_walls[i].radius;
    if(d<=r*r && d<bestD) {best=i;bestD=d;}
  }
  if(best<0) return false;
  if(outWallPos) *outWallPos=s_walls[best].position;
  if(outElement) *outElement=s_walls[best].element;
  return true;
}

void RegisterSkillManaCost(int skillIndex, float cost)
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return;
  if (!isfinite(cost) || cost < 0.0f) return;
  s_skillManaCost[skillIndex] = cost;
  s_skillManaCostSet[skillIndex] = true;
}

float Skill_GetManaCost(int skillIndex)
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return DEFAULT_MANA_COST;
  if (!s_skillManaCostSet[skillIndex])
    return DEFAULT_MANA_COST;
  return s_skillManaCost[skillIndex];
}

void RegisterSkillCooldown(int skillIndex, float seconds)
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return;
  if (!isfinite(seconds)) return;
  if (seconds < 0.0f) seconds = 0.0f;
  s_skillCooldown[skillIndex] = seconds;
  s_skillCooldownSet[skillIndex] = true;
}

float Skill_GetCooldown(int skillIndex)
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return DEFAULT_SKILL_COOLDOWN;
  if (!s_skillCooldownSet[skillIndex])
    return DEFAULT_SKILL_COOLDOWN;
  return s_skillCooldown[skillIndex];
}

void RegisterSkillCastAnimSeconds(int skillIndex, float seconds)
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return;
  if (!isfinite(seconds) || seconds < 0.0f) return;
  s_skillCastAnimSecs[skillIndex] = seconds;
  s_skillCastAnimSecsSet[skillIndex] = true;
}

float Skill_GetCastAnimSeconds(int skillIndex)
{
  if (skillIndex < 0 || skillIndex >= MAX_SKILLS)
    return DEFAULT_CAST_ANIM_SECONDS;
  if (!s_skillCastAnimSecsSet[skillIndex])
    return DEFAULT_CAST_ANIM_SECONDS;
  return s_skillCastAnimSecs[skillIndex];
}

#define MAX_SKILL_ANIM_TRIGGERS 16
typedef struct {
  bool pending;
  bool exact;
  int agentId;
  char clipName[64];
  float seconds;
} SkillAnimTriggerEntry;

static SkillAnimTriggerEntry s_animTriggers[MAX_SKILL_ANIM_TRIGGERS];

static void QueueSkillAnim(int agentId, const char *clipName, float seconds, bool exact)
{
  if (!isfinite(seconds) || seconds < 0.0f || !clipName || clipName[0] == '\0')
    return;
  // Overwrite any older pending trigger for the same agentId first, or pick a free slot
  int freeSlot = -1;
  for (int i = 0; i < MAX_SKILL_ANIM_TRIGGERS; i++) {
    if (s_animTriggers[i].pending && s_animTriggers[i].agentId == agentId) {
      freeSlot = i;
      break;
    }
    if (!s_animTriggers[i].pending && freeSlot < 0)
      freeSlot = i;
  }
  if (freeSlot < 0)
    freeSlot = 0;
  s_animTriggers[freeSlot].pending = true;
  s_animTriggers[freeSlot].exact = exact;
  s_animTriggers[freeSlot].agentId = agentId;
  snprintf(s_animTriggers[freeSlot].clipName, sizeof(s_animTriggers[freeSlot].clipName), "%s", clipName);
  s_animTriggers[freeSlot].seconds = seconds;
}

void Skill_RequestAnim(int agentId, const char *clipName, float seconds)
{
  QueueSkillAnim(agentId, clipName, seconds, false);
}

void Skill_RequestAnimExact(int agentId, const char *clipName, float seconds)
{
  QueueSkillAnim(agentId, clipName, seconds, true);
}

bool Skill_ConsumeAnimTrigger(int agentId, char *outClipName, int maxLen, float *outSeconds)
{
  return Skill_ConsumeAnimTriggerEx(agentId, outClipName, maxLen, outSeconds, NULL);
}

bool Skill_ConsumeAnimTriggerEx(int agentId, char *outClipName, int maxLen,
                                float *outSeconds, bool *outExact)
{
  if (!outClipName || maxLen <= 0)
    return false;
  for (int i = 0; i < MAX_SKILL_ANIM_TRIGGERS; i++) {
    if (s_animTriggers[i].pending && s_animTriggers[i].agentId == agentId) {
      s_animTriggers[i].pending = false;
      snprintf(outClipName, (size_t)maxLen, "%s", s_animTriggers[i].clipName);
      if (outSeconds)
        *outSeconds = s_animTriggers[i].seconds;
      if (outExact)
        *outExact = s_animTriggers[i].exact;
      return true;
    }
  }
  return false;
}

static AgentAnimProviderFn s_agentAnimProvider = NULL;

void SkillManager_SetAgentAnimProvider(AgentAnimProviderFn fn)
{
  s_agentAnimProvider = fn;
}

const struct CharacterAnimState* SkillManager_GetAgentAnim(int agentId)
{
  if (!s_agentAnimProvider)
    return NULL;
  return s_agentAnimProvider(agentId);
}

#define MAX_SKILL_POSE_OVERRIDES 256
static SkillAgentPoseOverride s_agentPoseOverrides[MAX_SKILL_POSE_OVERRIDES];

void Skill_SetAgentPoseOverride(int agentId, const SkillAgentPoseOverride *pose)
{
  if (agentId < 0 || agentId >= MAX_SKILL_POSE_OVERRIDES)
    return;
  if (!pose || !pose->active) {
    s_agentPoseOverrides[agentId] = (SkillAgentPoseOverride){ 0 };
    return;
  }
  s_agentPoseOverrides[agentId] = *pose;
  s_agentPoseOverrides[agentId].active = true;
}

void Skill_ClearAgentPoseOverride(int agentId)
{
  if (agentId < 0 || agentId >= MAX_SKILL_POSE_OVERRIDES)
    return;
  s_agentPoseOverrides[agentId] = (SkillAgentPoseOverride){ 0 };
}

bool Skill_GetAgentPoseOverride(int agentId, SkillAgentPoseOverride *outPose)
{
  if (agentId < 0 || agentId >= MAX_SKILL_POSE_OVERRIDES)
    return false;
  if (!s_agentPoseOverrides[agentId].active)
    return false;
  if (outPose)
    *outPose = s_agentPoseOverrides[agentId];
  return true;
}
