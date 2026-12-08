void VFX_ComposeStonePillar(Vector3 basePos, float progress)
{
    if (progress <= 0.0f) return;

    static EarthSubSpike pillar;
    static VFX_EarthSpikeConfig config;
    if (pillar.mesh.faceCount == 0) {
        config = VFX_EarthSpike_DefaultConfig();
        pillar.height = 1.8f;
        pillar.baseRadius = 0.35f;
        pillar.topRadius = pillar.baseRadius * 0.55f;
        config.jaggedness = 0.22f;
        EarthSpike_BuildMesh(&pillar.mesh, &config, pillar.height, pillar.baseRadius,
                             pillar.topRadius, 97);
    }

    float t = Clamp(progress, 0.0f, 1.0f);
    float rise = t * t * (3.0f - 2.0f * t);
    EarthStone_Begin(camera, config.baseColor, config.accentColor, config.ambientGain,
                     config.specularGain, 0.16f, 0.82f);
    rlPushMatrix();
    rlTranslatef(basePos.x, basePos.y - pillar.height * (1.0f - rise), basePos.z);
    EarthSpike_DrawMesh(&pillar, false, 0.0f);
    rlPopMatrix();
    EarthStone_End();
}
