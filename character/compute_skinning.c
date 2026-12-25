#include "character/compute_skinning.h"
#include "rlgl.h"
#include <stddef.h>

#if defined(__GNUC__) || defined(__clang__)
extern void rlvkShaderBuffersPrepareWrite(const unsigned int *ids, unsigned int count) __attribute__((weak));
#endif

static unsigned int s_skinComp = 0;
static unsigned int s_boneSsbo = 0;
static bool s_ready = false;

void ComputeSkinning_Init(void)
{
    ComputeSkinning_Shutdown();
#if defined(GRAPHICS_API_VULKAN)
    char *code = LoadFileText("character/shaders/skin_morph.comp");
    if (!code) return;
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs) return;
    s_skinComp = rlLoadShaderProgramCompute(cs);
    if (!s_skinComp) return;
    s_boneSsbo = rlLoadShaderBuffer(COMPUTE_SKIN_MAX_BONES * 3 * sizeof(Vector4), NULL, RL_DYNAMIC_DRAW);
    if (!s_boneSsbo) {
        rlUnloadShaderProgram(s_skinComp);
        s_skinComp = 0;
        return;
    }
    s_ready = true;
    TraceLog(LOG_INFO, "COMPUTE_SKINNING: GPU morph+skinning compute pipeline ready");
#endif
}

void ComputeSkinning_Shutdown(void)
{
    if (s_boneSsbo) { rlUnloadShaderBuffer(s_boneSsbo); s_boneSsbo = 0; }
    if (s_skinComp) { rlUnloadShaderProgram(s_skinComp); s_skinComp = 0; }
    s_ready = false;
}

bool ComputeSkinning_IsAvailable(void) { return s_ready; }

void ComputeSkinning_Dispatch(ComputeSkinMesh *mesh, const Vector4 *boneRows, int boneCount,
                              float morphWeight0, float morphWeight1)
{
#if defined(GRAPHICS_API_VULKAN)
    if (!s_ready || !mesh || !mesh->ready || !boneRows || boneCount <= 0 || mesh->vertexCount <= 0)
        return;
    if (boneCount > COMPUTE_SKIN_MAX_BONES) boneCount = COMPUTE_SKIN_MAX_BONES;

    int nextSlot = 1 - mesh->currSlot;
    unsigned int prep[2] = { s_boneSsbo, mesh->outVertSsbo[nextSlot] };
    if (rlvkShaderBuffersPrepareWrite) rlvkShaderBuffersPrepareWrite(prep, 2);
    rlUpdateShaderBuffer(s_boneSsbo, boneRows, (unsigned int)(boneCount * 3 * sizeof(Vector4)), 0);

    float weights[4] = { morphWeight0, morphWeight1, (float)mesh->vertexCount, (float)boneCount };
    rlEnableShader(s_skinComp);
    int locParams = rlGetLocationUniform(s_skinComp, "u_skinParams");
    if (locParams >= 0) rlSetUniform(locParams, weights, RL_SHADER_UNIFORM_VEC4, 1);

    rlBindShaderBuffer(mesh->baseVertSsbo, 0);
    rlBindShaderBuffer(s_boneSsbo, 1);
    rlBindShaderBuffer(mesh->outVertSsbo[nextSlot], 2);
    if (mesh->morphDeltaSsbo) rlBindShaderBuffer(mesh->morphDeltaSsbo, 3);

    rlComputeShaderDispatch((unsigned int)((mesh->vertexCount + 63) / 64), 1, 1);
    rlDisableShader();
    mesh->currSlot = nextSlot;
#else
    (void)mesh; (void)boneRows; (void)boneCount; (void)morphWeight0; (void)morphWeight1;
#endif
}
