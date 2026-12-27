/* Headless contract + math verification for Volumetric Raymarched Qi Charge
 * and Volumetric Energy Burst VFX (shaders, surface contract, periodic 64^3
 * atlas borders, phase curves, and sandbox registration). */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_failures = 0;

static void Check(int cond, const char *msg)
{
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", msg);
        s_failures++;
    }
}

static char *ReadTextFile(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    char *buf = (char *)malloc((size_t)sz + 1u);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return NULL;
    }
    buf[sz] = '\0';
    fclose(f);
    return buf;
}

static uint32_t TestHash3Bits(int x, int y, int z, int seed)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u +
                 (uint32_t)z * 2147483647u + (uint32_t)seed * 1274126177u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static void VerifyPhaseCurves(void)
{
    /* Phase 1: Volumetric Qi Charge — shrinking pullR, rising corePower, positive tight bounds */
    float prevPullR = 1e9f;
    float prevCore  = -1.0f;
    for (int i = 0; i <= 20; i++) {
        float t = (float)i / 20.0f;
        float pullR = 2.55f * (1.0f - 0.78f * powf(t, 1.35f));
        float corePower = 0.25f + 1.35f * t * t;
        float maxRadius = fmaxf(1.15f, pullR * 1.18f + 0.35f * 1.25f);
        float shockR = fmaxf(0.55f, pullR * 0.92f);
        Check(pullR <= prevPullR + 1e-5f, "Qi Charge pullR must shrink monotonically");
        Check(corePower >= prevCore - 1e-5f, "Qi Charge corePower must rise monotonically");
        Check(shockR < maxRadius, "Qi Charge lensing sphere must stay inside maxRadius");
        prevPullR = pullR;
        prevCore = corePower;
    }

    /* Phase 2: Volumetric Energy Burst — expanding blastR & ringR, shockR inside maxRadius */
    float prevBlastR = -1.0f;
    float prevRingR  = -1.0f;
    for (int i = 0; i <= 20; i++) {
        float t = (float)i / 20.0f;
        float blastR = 0.24f + 2.25f * powf(t, 0.50f);
        float shellThick = 0.24f + 0.70f * powf(t, 0.72f);
        float ringR = 0.28f + 2.95f * powf(t, 0.54f);
        float maxRadius = fminf(4.95f, fmaxf(1.35f, blastR * 1.68f + 1.15f * 1.25f));
        float shockR = 0.45f + 3.85f * sqrtf(t);
        float pGrow = fminf(1.0f, t * 1.65f);
        float lobeOuter = blastR * (0.80f + 0.38f * 1.25f);
        float shellOuter = lobeOuter + shellThick * 1.40f + 0.32f;
        float jetOuter = (t < 0.87f) ? (lobeOuter + 0.70f * (0.95f + 1.55f * pGrow) * 1.25f * 1.79f + 0.24f) : 0.0f;
        float shellReach = (t < 0.87f) ? fmaxf(shellOuter, jetOuter) : 0.0f;
        float ringReach = (t < 0.945f) ? (ringR + 0.45f * 1.25f + (0.14f + 0.24f * t) * 2.25f) : 0.0f;
        float volRadius = fminf(maxRadius, fmaxf(0.85f, fmaxf(shellReach, ringReach)));
        Check(blastR >= prevBlastR - 1e-5f, "Energy Burst blastR must expand monotonically");
        Check(ringR >= prevRingR - 1e-5f, "Energy Burst ringR must expand monotonically");
        Check(shellThick > 0.20f, "Energy Burst shellThick must remain positive");
        Check(shockR < maxRadius, "Energy Burst shockwave sphere must stay inside maxRadius");
        Check(volRadius <= maxRadius + 1e-5f && volRadius >= 0.85f,
              "Energy Burst volRadius must stay bounded within [0.85, maxRadius]");
        if (t > 0.34f) {
            float innerHoleR = blastR * 0.34f - 0.32f;
            Check(innerHoleR < ringR - 0.88f,
                  "Energy Burst hollow-interior skip sphere must stay strictly inside equatorial ring hole");
        }
        prevBlastR = blastR;
        prevRingR = ringR;
    }

    /* Phase 3: Raymarch Shockwave — monotonic expansion & strictly valid hollow hole bounds */
    float prevWaveR = -1.0f;
    for (int i = 0; i <= 20; i++) {
        float t = (float)i / 20.0f;
        float waveR = 0.34f + 3.45f * powf(t, 0.56f);
        float ringThick = 0.22f + 0.42f * powf(t, 0.65f);
        float outerR = waveR + ringThick * (1.60f + 0.35f * 1.15f) + 0.22f;
        float domeWaveR = 0.35f + 3.15f * powf(t, 0.56f);
        float domeThick = 0.20f + 0.36f * powf(t, 0.65f);
        float domeOuter = domeWaveR + domeThick * (1.55f + 0.35f * 1.15f) + 0.22f;
        float domeHole  = fmaxf(0.0f, domeWaveR - domeThick * (2.25f + 0.30f * 1.15f) - 0.14f);
        Check(waveR >= prevWaveR - 1e-5f, "Raymarch Shockwave waveR must expand monotonically");
        Check(outerR > waveR + 0.20f, "Raymarch Shockwave outerR must enclose waveR");
        Check(domeHole < domeWaveR && domeWaveR < domeOuter,
              "Raymarch Shockwave dome hollow-interior radius must stay strictly inside shell");
        prevWaveR = waveR;
    }
}

static void VerifyShaderContracts(void)
{
    char *vs  = ReadTextFile("core/shaders/volumetric_raymarch.vs");
    char *cmn = ReadTextFile("core/shaders/common/volumetric_raymarch.glsl");
    char *qfs = ReadTextFile("core/shaders/volumetric_qi_charge.fs");
    char *bfs = ReadTextFile("core/shaders/volumetric_energy_burst.fs");
    char *rfs = ReadTextFile("core/shaders/volumetric_energy_burst_refract.fs");
    char *cfs = ReadTextFile("core/shaders/volumetric_energy_burst_composite.fs");
    char *sfs = ReadTextFile("core/shaders/raymarch_shockwave.fs");
    char *srfs = ReadTextFile("core/shaders/raymarch_shockwave_refract.fs");

    Check(vs != NULL,  "volumetric_raymarch.vs readable");
    Check(cmn != NULL, "common/volumetric_raymarch.glsl readable");
    Check(qfs != NULL, "volumetric_qi_charge.fs readable");
    Check(bfs != NULL, "volumetric_energy_burst.fs readable");
    Check(rfs != NULL, "volumetric_energy_burst_refract.fs readable");
    Check(cfs != NULL, "volumetric_energy_burst_composite.fs readable");
    Check(sfs != NULL, "raymarch_shockwave.fs readable");
    Check(srfs != NULL, "raymarch_shockwave_refract.fs readable");

    if (vs) {
        Check(strstr(vs, "VS_FinalOutput(vertexPosition)") != NULL,
              "VS must finish with VS_FinalOutput(vertexPosition)");
        Check(strstr(vs, "v_viewPos = vertexPosition") != NULL,
              "VS must forward view-space vertexPosition for ray reconstruction");
    }

    if (cmn) {
        Check(strstr(cmn, "fract(sin(") == NULL,
              "shared raymarch GLSL must never use Mali-unsafe fract(sin(...))");
        Check(strstr(cmn, "vr_ign(") != NULL,
              "shared raymarch GLSL must provide mobile-safe IGN jitter");
        Check(strstr(cmn, "vr_sampleNoise3D(") != NULL,
              "shared raymarch GLSL must provide 64^3 periodic atlas 3D sampler");
        Check(strstr(cmn, "VR_NOISE_INV_ATLAS = 1.0 / 528.0") != NULL,
              "shared atlas inverse size must match 8x66 = 528");
    }

    if (qfs) {
        Check(strstr(qfs, "VFX_ResolvePremultiplied(") != NULL,
              "volumetric_qi_charge.fs must output through VFX_ResolvePremultiplied");
        Check(strstr(qfs, "fract(sin(") == NULL,
              "volumetric_qi_charge.fs must not use fract(sin(...))");
        Check(strstr(qfs, "u_depthTex") != NULL && strstr(qfs, "u_sceneTex") != NULL,
              "volumetric_qi_charge.fs must bind both scene snapshot and linear depth");
        Check(strstr(qfs, "vr_sampleCharge(") != NULL,
              "volumetric_qi_charge.fs must implement Phase-1 charge sampler");
    }

    if (bfs) {
        Check(strstr(bfs, "VFX_ResolvePremultiplied(") != NULL,
              "volumetric_energy_burst.fs must output through VFX_ResolvePremultiplied");
        Check(strstr(bfs, "fract(sin(") == NULL,
              "volumetric_energy_burst.fs must not use fract(sin(...))");
        Check(strstr(bfs, "u_depthTex") != NULL && strstr(bfs, "u_sceneTex") != NULL,
              "volumetric_energy_burst.fs must bind both scene snapshot and linear depth");
        Check(strstr(bfs, "vr_sampleBurst(") != NULL,
              "volumetric_energy_burst.fs must implement Phase-2 burst sampler");
        Check(strstr(bfs, "clamp(u_styleParams.y, 0.0, 3.0)") != NULL,
              "volumetric_energy_burst.fs must allow smokeMul == 0.0 for zero-smoke fast path");
        Check(strstr(bfs, "bf.hasSmoke") != NULL,
              "volumetric_energy_burst.fs must gate smoke ALU behind hasSmoke");
    }

    if (rfs) {
        Check(strstr(rfs, "VFX_ResolvePremultiplied(") != NULL,
              "volumetric_energy_burst_refract.fs must resolve via VFX_ResolvePremultiplied");
        Check(strstr(rfs, "fract(sin(") == NULL,
              "volumetric_energy_burst_refract.fs must not use fract(sin(...))");
        Check(strstr(rfs, "uniform sampler2D texture0;") != NULL,
              "volumetric_energy_burst_refract.fs must bind primary sampler as texture0");
    }

    if (cfs) {
        Check(strstr(cfs, "uniform sampler2D texture0;") != NULL,
              "volumetric_energy_burst_composite.fs must bind half-res volume target as texture0");
        Check(strstr(cfs, "VFX_Finite3(") != NULL,
              "volumetric_energy_burst_composite.fs must sanitize HDR output via VFX_Finite3");
    }

    if (sfs) {
        Check(strstr(sfs, "VFX_ResolvePremultiplied(") != NULL,
              "raymarch_shockwave.fs must output through VFX_ResolvePremultiplied");
        Check(strstr(sfs, "fract(sin(") == NULL,
              "raymarch_shockwave.fs must not use fract(sin(...))");
        Check(strstr(sfs, "uniform sampler2D texture0;") != NULL &&
              strstr(sfs, "u_depthTex") != NULL && strstr(sfs, "u_sceneTex") != NULL,
              "raymarch_shockwave.fs must bind texture0, scene snapshot/luma, and linear depth");
        Check(strstr(sfs, "rsw_sampleWave(") != NULL,
              "raymarch_shockwave.fs must implement 3D volumetric shockwave sampler");
        Check(strstr(sfs, "clamp(u_styleParams.y, 0.0, 3.0)") != NULL,
              "raymarch_shockwave.fs must allow smokeMul == 0.0");
    }

    if (srfs) {
        Check(strstr(srfs, "VFX_ResolvePremultiplied(") != NULL,
              "raymarch_shockwave_refract.fs must output through VFX_ResolvePremultiplied");
        Check(strstr(srfs, "fract(sin(") == NULL,
              "raymarch_shockwave_refract.fs must not use fract(sin(...))");
        Check(strstr(srfs, "uniform sampler2D texture0;") != NULL,
              "raymarch_shockwave_refract.fs must bind primary sampler as texture0");
    }

    free(vs);
    free(cmn);
    free(qfs);
    free(bfs);
    free(rfs);
    free(cfs);
    free(sfs);
    free(srfs);
}

static void VerifyHostAndSandboxWiring(void)
{
    char *shared = ReadTextFile("core/composition/common/vc_volumetric_raymarch_shared.inl");
    char *charge = ReadTextFile("core/composition/common/vc_volumetric_qi_charge.inl");
    char *burst  = ReadTextFile("core/composition/common/vc_volumetric_energy_burst.inl");
    char *shock  = ReadTextFile("core/composition/common/vc_raymarch_shockwave.inl");
    char *vc     = ReadTextFile("core/composition/visual_composer.c");
    char *testc  = ReadTextFile("sandbox/vfx_test.c");

    Check(shared != NULL, "vc_volumetric_raymarch_shared.inl readable");
    Check(charge != NULL, "vc_volumetric_qi_charge.inl readable");
    Check(burst != NULL,  "vc_volumetric_energy_burst.inl readable");
    Check(shock != NULL,  "vc_raymarch_shockwave.inl readable");
    Check(vc != NULL,     "visual_composer.c readable");
    Check(testc != NULL,  "sandbox/vfx_test.c readable");

    if (shared) {
        Check(strstr(shared, "malloc") == NULL && strstr(shared, "calloc") == NULL,
              "shared volumetric raymarch helper must use zero heap allocations");
        Check(strstr(shared, "VR_ATLAS_RES") != NULL,
              "shared helper must define 528x528 padded 64^3 noise atlas");
    }
    if (charge) {
        Check(strstr(charge, "VFX_SURFACE_PREMULTIPLIED") != NULL,
              "Qi Charge must bind VFX_SURFACE_PREMULTIPLIED matching its shader");
        Check(strstr(charge, "CameraFX_Shake") == NULL,
              "Qi Charge must not trigger camera shake");
        Check(strstr(charge, "VFX_VolumetricQiCharge_GetParams") != NULL,
              "Qi Charge must expose universal VFX_ParamDef parameters");
    }
    if (burst) {
        Check(strstr(burst, "VFX_SURFACE_PREMULTIPLIED") != NULL,
              "Energy Burst must bind VFX_SURFACE_PREMULTIPLIED matching its shader");
        Check(strstr(burst, "CameraFX_Shake") == NULL,
              "Energy Burst must not trigger camera shake");
        Check(strstr(burst, "VFX_VolumetricEnergyBurst_GetParams") != NULL,
              "Energy Burst must expose universal VFX_ParamDef parameters");
        Check(strstr(burst, ".smokeDensity       = 0.0f") != NULL,
              "Energy Burst default config must have smokeDensity = 0.0f (no smoke by default)");
        Check(strstr(burst, "Clamp(cfg.smokeDensity, 0.0f, 3.00f)") != NULL,
              "Energy Burst compose clamp must permit 0.0f smokeDensity");
        Check(strstr(burst, "SceneTargets_RequestFullResolutionDepth") == NULL,
              "Energy Burst must not force expensive full-resolution R32F depth copies");
        Check(strstr(burst, "VC_VolumetricEnergyBurst_Prepare") != NULL,
              "Energy Burst must provide half-res offscreen Prepare pass");
    }
    if (shock) {
        Check(strstr(shock, "VFX_SURFACE_PREMULTIPLIED") != NULL,
              "Raymarch Shockwave must bind VFX_SURFACE_PREMULTIPLIED matching its shader");
        Check(strstr(shock, "CameraFX_Shake") == NULL,
              "Raymarch Shockwave must not trigger camera shake");
        Check(strstr(shock, "VFX_RaymarchShockwave_GetParams") != NULL,
              "Raymarch Shockwave must expose universal VFX_ParamDef parameters");
        Check(strstr(shock, ".smokeDensity       = 0.0f") != NULL,
              "Raymarch Shockwave default config must have smokeDensity = 0.0f");
        Check(strstr(shock, "SceneTargets_RequestFullResolutionDepth") == NULL,
              "Raymarch Shockwave must not force full-resolution R32F depth copies");
        Check(strstr(shock, "VC_RaymarchShockwave_Prepare") != NULL,
              "Raymarch Shockwave must provide half-res offscreen Prepare pass");
    }
    if (vc) {
        Check(strstr(vc, "VC_VolumetricQiCharge_DrawRefraction(cam);") != NULL,
              "visual_composer.c must draw Qi Charge in world refraction pass");
        Check(strstr(vc, "VC_VolumetricEnergyBurst_DrawRefraction(cam);") != NULL,
              "visual_composer.c must draw Energy Burst in world refraction pass");
        Check(strstr(vc, "VC_VolumetricEnergyBurst_Prepare(cam);") != NULL,
              "visual_composer.c must prepare Energy Burst half-res pass");
        Check(strstr(vc, "VC_RaymarchShockwave_DrawRefraction(cam);") != NULL,
              "visual_composer.c must draw Raymarch Shockwave in world refraction pass");
        Check(strstr(vc, "VC_RaymarchShockwave_Prepare(cam);") != NULL,
              "visual_composer.c must prepare Raymarch Shockwave half-res pass");
    }
    if (testc) {
        Check(strstr(testc, "\"VOLUMETRIC QI CHARGE\"") != NULL,
              "sandbox/vfx_test.c must register VOLUMETRIC QI CHARGE fixture");
        Check(strstr(testc, "\"VOLUMETRIC ENERGY BURST\"") != NULL,
              "sandbox/vfx_test.c must register VOLUMETRIC ENERGY BURST fixture");
        Check(strstr(testc, "\"RAYMARCH SHOCKWAVE\"") != NULL,
              "sandbox/vfx_test.c must register RAYMARCH SHOCKWAVE fixture");
    }

    free(shared);
    free(charge);
    free(burst);
    free(shock);
    free(vc);
    free(testc);
}

int main(void)
{
    Check(TestHash3Bits(1, 2, 3, 11) != TestHash3Bits(1, 2, 4, 11),
          "3D periodic noise hash must decorrelate neighboring lattice points");
    VerifyPhaseCurves();
    VerifyShaderContracts();
    VerifyHostAndSandboxWiring();

    if (s_failures == 0) {
        puts("volumetric raymarch VFX tests passed");
        return 0;
    }
    fprintf(stderr, "%d volumetric raymarch VFX test(s) failed\n", s_failures);
    return 1;
}
