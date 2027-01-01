#include "maps/toolkit/prop_lit.h"
#include "maps/toolkit/map_shadow.h"
#include "core/resource_manager.h"
#include "post_process/camera_context.h"
#include "core/vfx_light.h"
#include "core/ibl_system.h"
#include "core/clustered_lights.h"
#include "core/gfx_debug.h"
#include "environment/environment_system.h"
#include "raymath.h"
#include "rlgl.h"
#include <stddef.h>
#include <stdint.h>

static unsigned int s_cachedShaderId = 0;
static uintptr_t s_cachedLocsKey = 0;
static int s_cachedModelLocation = -1;
static int s_locCloudWorldFromShader = -1;
static int s_locLightDir = -1;
static int s_locLightColor = -1;
static int s_locAmbientColor = -1;
static int s_locViewPos = -1;
static int s_locRockAridMode = -1;
static int s_locRockVolcanicMode = -1;
static int s_locRockAlpineMode = -1;
static int s_locRockMetallicMode = -1;
static int s_locGfxDebugView = -1;
static float s_rockAridMode = 0.0f;
static float s_rockVolcanicMode = 0.0f;
static float s_rockAlpineMode = 0.0f;
static float s_rockMetallicMode = 0.0f;

Shader PropLit_GetShader(void)
{
  Shader shader = ResourceManager_LoadShader("maps/toolkit/shaders/prop_lit.vs",
                                             "maps/toolkit/shaders/prop_lit.fs");

  // CORE_ISSUES.md Item 36 gotcha: LoadShaderFromMemory (what
  // ResourceManager_LoadShader wraps) only auto-binds a small fixed set of
  // default uniform/attribute names, and "matModel" is confirmed NOT among
  // them. Track by shader.id so hot-reloads or shader recreations re-bind
  // all attribute, sampler, and cached uniform locations cleanly.
  if (!shader.id || !shader.locs || shader.id == rlGetShaderIdDefault())
  {
    s_cachedShaderId = 0;
    return (Shader){0};
  }
  // An optimized-out matModel (-1) is a valid lookup result.
  if (s_cachedShaderId != shader.id || s_cachedLocsKey != (uintptr_t)shader.locs ||
      shader.locs[SHADER_LOC_MATRIX_MODEL] != s_cachedModelLocation)
  {
    shader.locs[SHADER_LOC_VERTEX_POSITION] =
        GetShaderLocationAttrib(shader, "vertexPosition");
    shader.locs[SHADER_LOC_VERTEX_NORMAL] =
        GetShaderLocationAttrib(shader, "vertexNormal");

    shader.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(shader, "mvp");
    shader.locs[SHADER_LOC_MATRIX_MODEL] =
        GetShaderLocation(shader, "matModel");
    shader.locs[SHADER_LOC_COLOR_DIFFUSE] =
        GetShaderLocation(shader, "colDiffuse");
    shader.locs[SHADER_LOC_MAP_DIFFUSE] =
        GetShaderLocation(shader, "texture0");
    shader.locs[SHADER_LOC_MAP_NORMAL] =
        GetShaderLocation(shader, "texture2");
    shader.locs[SHADER_LOC_MAP_ROUGHNESS] =
        GetShaderLocation(shader, "texture3");
    shader.locs[SHADER_LOC_MAP_METALNESS] =
        GetShaderLocation(shader, "u_cloudNoise");

    s_locCloudWorldFromShader = GetShaderLocation(shader, "u_cloudWorldFromShader");
    s_locLightDir = GetShaderLocation(shader, "u_lightDir");
    s_locLightColor = GetShaderLocation(shader, "u_lightColor");
    s_locAmbientColor = GetShaderLocation(shader, "u_ambientColor");
    s_locViewPos = GetShaderLocation(shader, "u_viewPos");
    s_locRockAridMode = GetShaderLocation(shader, "u_rockAridMode");
    s_locRockVolcanicMode = GetShaderLocation(shader, "u_rockVolcanicMode");
    s_locRockAlpineMode = GetShaderLocation(shader, "u_rockAlpineMode");
    s_locRockMetallicMode = GetShaderLocation(shader, "u_rockMetallicMode");
    s_locGfxDebugView = GetShaderLocation(shader, "u_gfxDebugView");

    MapShadow_ConfigureShader(shader);

    // Đợt E / E2 — opt into the VFX point-light pool.
    VFXLight_RegisterShader(shader);

    s_cachedShaderId = shader.id;
    s_cachedLocsKey = (uintptr_t)shader.locs;
    s_cachedModelLocation = shader.locs[SHADER_LOC_MATRIX_MODEL];
  }
  return shader;
}

Material PropLit_MakeMaterial(Texture2D diffuse, Texture2D normal,
                              Texture2D roughness)
{
  Material mat = LoadMaterialDefault();
  if (!mat.maps) return mat;
  const Shader custom = PropLit_GetShader();
  if (custom.id) mat.shader = custom;

  if (diffuse.id != 0)
    mat.maps[MATERIAL_MAP_DIFFUSE].texture = diffuse;
  mat.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;

  if (normal.id != 0)
    mat.maps[MATERIAL_MAP_NORMAL].texture = normal;
  if (roughness.id != 0)
    mat.maps[MATERIAL_MAP_ROUGHNESS].texture = roughness;

  Texture2D cloudNoise = Environment_GetCloudShadowFrame().noiseTexture;
  if (cloudNoise.id != 0)
    mat.maps[MATERIAL_MAP_METALNESS].texture = cloudNoise;

  MapShadow_AttachMaterial(&mat);

  return mat;
}

void PropLit_UpdateLighting(void)
{
  Shader shader = PropLit_GetShader();
  if (shader.id == 0)
    return;

  rlDrawRenderBatchActive();
  BeginShaderMode(shader);
  Environment_BindCloudShadowShader(shader);

  Matrix shaderFromWorld = rlGetMatrixTransform();
  if (s_locCloudWorldFromShader >= 0)
  {
    SetShaderValueMatrix(shader, s_locCloudWorldFromShader,
                         MatrixInvert(shaderFromWorld));
  }

  if (s_locLightDir >= 0)
  {
    // Environment_GetSunDirection() is the direction light TRAVELS (sky->ground);
    // dot(normal, lightDir) requires the surface->light direction.
    Vector3 lightDir = Vector3Negate(Environment_GetSunDirection());
    // Transform direction vector by upper-left 3x3 of shaderFromWorld without translation
    Vector3 viewLightDir = {
        shaderFromWorld.m0 * lightDir.x + shaderFromWorld.m4 * lightDir.y + shaderFromWorld.m8 * lightDir.z,
        shaderFromWorld.m1 * lightDir.x + shaderFromWorld.m5 * lightDir.y + shaderFromWorld.m9 * lightDir.z,
        shaderFromWorld.m2 * lightDir.x + shaderFromWorld.m6 * lightDir.y + shaderFromWorld.m10 * lightDir.z};
    viewLightDir = Vector3Normalize(viewLightDir);
    SetShaderValue(shader, s_locLightDir, &viewLightDir, SHADER_UNIFORM_VEC3);
  }

  if (s_locLightColor >= 0)
  {
    Vector4 c = ColorNormalize(Environment_GetSunColor());
    Vector3 rgb = Vector3Scale((Vector3){c.x, c.y, c.z}, Environment_GetSunIntensity());
    SetShaderValue(shader, s_locLightColor, &rgb, SHADER_UNIFORM_VEC3);
  }

  if (s_locAmbientColor >= 0)
  {
    Vector4 c = ColorNormalize(Environment_GetAmbientColor());
    Vector3 rgb = {c.x, c.y, c.z};
    SetShaderValue(shader, s_locAmbientColor, &rgb, SHADER_UNIFORM_VEC3);
  }

  if (s_locViewPos >= 0)
  {
    Vector3 viewPos = Vector3Transform(camera.position, shaderFromWorld);
    SetShaderValue(shader, s_locViewPos, &viewPos, SHADER_UNIFORM_VEC3);
  }

  if (s_locRockAridMode >= 0)
  {
    SetShaderValue(shader, s_locRockAridMode, &s_rockAridMode, SHADER_UNIFORM_FLOAT);
  }
  if (s_locRockVolcanicMode >= 0)
  {
    SetShaderValue(shader, s_locRockVolcanicMode, &s_rockVolcanicMode, SHADER_UNIFORM_FLOAT);
  }
  if (s_locRockAlpineMode >= 0)
  {
    SetShaderValue(shader, s_locRockAlpineMode, &s_rockAlpineMode, SHADER_UNIFORM_FLOAT);
  }
  if (s_locRockMetallicMode >= 0)
  {
    SetShaderValue(shader, s_locRockMetallicMode, &s_rockMetallicMode, SHADER_UNIFORM_FLOAT);
  }
  if (s_locGfxDebugView >= 0)
  {
    int dbgView = (int)GfxDebug_GetView();
    SetShaderValue(shader, s_locGfxDebugView, &dbgView, SHADER_UNIFORM_INT);
  }

  MapShadow_UpdateShader(shader);
  IBL_BindSHOnly(shader);
  ClusteredLights_BindUniforms(shader);
  EndShaderMode();
}

void MapProp_SetRockAridMode(float aridMode)
{
  s_rockAridMode = aridMode;
}

void MapProp_SetRockVolcanicMode(float volcanicMode)
{
  s_rockVolcanicMode = volcanicMode;
}

void MapProp_SetRockAlpineMode(float alpineMode)
{
  s_rockAlpineMode = alpineMode;
}

void MapProp_SetRockMetallicMode(float metallicMode)
{
  s_rockMetallicMode = metallicMode;
}

bool PropLit_IsVolcanicMode(void)
{
  return s_rockVolcanicMode > 0.5f;
}
