/* Headless contract test: backend choice must stay per-emitter and must not
 * regress into graphics-capability queries in Update/Draw. Run standalone. */
#include <stdio.h>
#include <string.h>

static int Has(const char *path, const char *needle)
{
    FILE *f = fopen(path, "rb");
    char text[1024]; size_t used = 0, got;
    if (!f) return 0;
    while ((got = fread(text + used, 1, sizeof(text) - 1 - used, f)) != 0) {
        used += got; text[used] = '\0';
        if (strstr(text, needle)) { fclose(f); return 1; }
        /* Retain enough overlap for the longest tested token. */
        if (used > 256) { memmove(text, text + used - 256, 256); used = 256; }
    }
    fclose(f); return 0;
}

int main(void)
{
    int bad = 0;
    bad += !Has("core/particles/particle_manager.c", "ParticleManager_GPUCanRun");
    bad += !Has("core/particles/particle_manager.c", "PARTICLE_SIM_GPU_ONLY && !gpuOK");
    bad += !Has("core/particles/particle_manager.c", "ParticleManager_Update(float dt) { if (!s_initialized || !isfinite(dt) || dt < 0.0f) return; UpdateParticles(dt); GpuParticleSystem_Update(dt);");
    bad += !Has("core/particles/particle_manager.c", "void ParticleManager_DrawBody(Camera3D c, Texture2D t)");
    bad += !Has("core/particles/particle_manager.c", "void ParticleManager_DrawEmission(Camera3D c, Texture2D t)");
    bad += !Has("core/particles/particle_manager.c", "GpuParticleSystem_Draw(c, ParticleSystem_DefaultSprite());");
    bad += !Has("main.c", "VFXRender_BeginPass(VFX_RENDER_PASS_BODY);");
    bad += !Has("main.c", "VFXRender_BeginPass(VFX_RENDER_PASS_EMISSION);");
    bad += !Has("main.c", "ParticleManager_DrawBody(camera, particleTexture);");
    bad += !Has("main.c", "ParticleManager_DrawEmission(camera, particleTexture);");
    bad += !Has("core/particles/particle_system.c", "ParticleManager_SpawnCompatibility(config)");
    bad += !Has("core/particles/particle_manager.c", "ParticleMotion_RequiresCpuDynamics");
    bad += !Has("core/particles/particle_manager.c", "ParticleManager_RequiresCpuTexture");
    bad += !Has("core/particles/particle_manager.c", "particle->render.texture.id != ParticleSystem_DefaultSprite().id");
    bad += !Has("core/particles/particle_manager.c", "PARTICLE_EMITTER_UNSUPPORTED_MODULE");
    bad += !Has("core/particles/gpu/particle_gpu_backend.c", "SceneTargets_BindDepthForSoftParticles(drawShader, GPU_PARTICLE_SOFT_DEPTH_SLOT)");
    bad += !Has("core/particles/gpu/particle_gpu_backend.c", "rlDisableDepthMask();");
    bad += !Has("core/particles/gpu/particle_gpu_backend.c", "rlDisableDepthTest();");
    bad += !Has("core/particles/shaders/gpu/particle_gpu.fs", "SoftParticle_Factor(u_softFade)");
    bad += !Has("core/composition/fire/vc_surface_burn.inl", "FVol_EmitGuidedParticles(");
    bad += Has("core/composition/fire/vc_surface_burn.inl", "Burn_EmitQuad(");
    bad += !Has("core/composition/fire/flame_volume.inl", "ParticleManager_SpawnSurfaceOverlay(pc, surfaceOwner)");
    bad += !Has("core/particles/particle_system.c", "(p->renderMode == PS_SURFACE_OVERLAY) != (layerFilter >= PS_LAYER_OVERLAY)");
    bad += !Has("main.c", "ParticleManager_DrawSurfaceOverlays(camera, globalParticleTex)");
    printf("particle manager contract: %s\n", bad ? "FAIL" : "PASS");
    return bad ? 1 : 0;
}
