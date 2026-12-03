// Qi compresses at contact and spreads into a low fan above the ground.
enum {
    PALM_QI_STEPS_PER_SECOND = 48,
    PALM_QI_FAN_STEPS = 12,
    PALM_QI_FAN_SOURCES = 13,
};

static const float kPalmQiLifetime = 0.96f;
static const float kPalmQiFadeDuration = 0.36f;
static const float kPalmQiFanRadius = 1.52f;

typedef struct {
    GasVolumeHandle handle;
    Vector3 impact;
    Vector3 forward;
    Vector3 side;
    double elapsed;
    int nextStep;
} PalmQiImpact;

static PalmQiImpact s_palmQiImpact;

static void PalmQi_EmitContact(const PalmQiImpact *cast)
{
    GasInjection compression = {
        .position = Vector3Add(cast->impact, (Vector3){0.0f, 0.18f, 0.0f}),
        .radius = 0.27f,
        .velocity = Vector3Add(Vector3Scale(cast->forward, 0.65f),
                               (Vector3){0.0f, 1.05f, 0.0f}),
        .density = 1.15f,
        .temperature = 0.8f,
        .reaction = 1.20f,
    };
    VolumetricGas_Inject(cast->handle, &compression);
}

static void PalmQi_EmitFan(const PalmQiImpact *cast, int step)
{
    float progress = (float)step / PALM_QI_FAN_STEPS;
    float front = 0.19f + (kPalmQiFanRadius - 0.19f) * progress;
    float envelope = 1.0f - 0.66f * progress;
    for (int i = 0; i < PALM_QI_FAN_SOURCES; ++i) {
        float angle = PI * 0.62f * (2.0f * (float)i / (PALM_QI_FAN_SOURCES - 1) - 1.0f);
        float cosine = cosf(angle);
        float sine = sinf(angle);
        Vector3 outward = Vector3Add(Vector3Scale(cast->forward, cosine),
                                    Vector3Scale(cast->side, sine));
        // Forward momentum pushes two uneven shoulders ahead of the rim.
        float shoulder = sinf(2.25f * angle + 0.32f * progress);
        float lobe = shoulder * shoulder * (0.72f + 0.20f * sine);
        float taper = 1.0f - 0.72f * fabsf(angle) / (PI * 0.62f);
        float radius = front * (0.70f + 0.27f * fmaxf(cosine, 0.0f) + 0.17f * lobe);
        Vector3 position = Vector3Add(cast->impact, Vector3Scale(outward, radius));
        position.y += 0.16f + 0.20f * lobe + 0.06f * progress;
        Vector3 velocity = Vector3Scale(outward, 1.95f - 0.65f * progress);
        velocity.y = 0.16f + 0.80f * lobe;
        GasInjection injection = {
            .position = position,
            .radius = 0.18f + 0.07f * lobe,
            .velocity = velocity,
            .density = (0.62f + 0.76f * lobe) * taper * envelope,
            .temperature = 0.36f * envelope,
            .reaction = (0.16f + 0.67f * lobe) * taper * envelope,
        };
        VolumetricGas_Inject(cast->handle, &injection);
    }
}

int VFX_ComposePalmQiImpact(Vector3 impact, Vector3 direction, VC_MaterialId material,
                            GasPriority priority)
{
    if (!isfinite(impact.x) || !isfinite(impact.y) || !isfinite(impact.z))
        return GAS_VOLUME_INVALID;

    Vector3 forward = {direction.x, 0.0f, direction.z};
    float horizontalLengthSq = Vector3LengthSqr(forward);
    forward = isfinite(horizontalLengthSq) && horizontalLengthSq > 1e-6f
        ? Vector3Scale(forward, 1.0f / sqrtf(horizontalLengthSq))
        : (Vector3){1.0f, 0.0f, 0.0f};

    const VFX_ElementMaterial *element = VFX_Material(material);
    GasVolumeDesc volume = VolumetricGas_Preset(GAS_ENERGY);
    volume.priority = priority;
    float diameter = 2.0f * (kPalmQiFanRadius + 0.66f);
    volume.center = Vector3Add(impact, (Vector3){0.0f, 0.80f, 0.0f});
    volume.size = (Vector3){diameter, 1.80f, diameter};
    volume.lifetime = kPalmQiLifetime;
    volume.bodyColor = element->body;
    volume.emissionColor = VC_Whiten(element->glow, 0.18f);
    volume.densityScale = 3.15f;
    volume.emissionGain = 2.95f;
    volume.buoyancy = 0.24f;
    volume.turbulence = 3.0f;
    volume.densityDissipation = 1.40f;
    volume.temperatureDissipation = 3.0f;
    volume.reactionDissipation = 4.4f;
    volume.residualSmoke = 0.54f;
    volume.detailStrength = 1.24f;
    volume.backgroundAdapt = 1.0f;

    GasVolumeHandle handle = VolumetricGas_Create(&volume);
    if (handle == GAS_VOLUME_INVALID) return handle;
    s_palmQiImpact = (PalmQiImpact){
        .handle = handle,
        .impact = impact,
        .forward = forward,
        .side = {-forward.z, 0.0f, forward.x},
        .nextStep = 1,
    };
    PalmQi_EmitContact(&s_palmQiImpact);
    return handle;
}

void VFX_KillPalmQiImpact(int handle)
{
    if (handle != GAS_VOLUME_INVALID && handle == s_palmQiImpact.handle) {
        VolumetricGas_Destroy(handle);
        s_palmQiImpact = (PalmQiImpact){0};
    }
}

static void VC_PalmQiImpact_Update(float dt)
{
    PalmQiImpact *cast = &s_palmQiImpact;
    if (cast->handle == GAS_VOLUME_INVALID || !isfinite(dt) || dt <= 0.0f) return;
    cast->elapsed += fminf(dt, 0.25f);
    if (!VolumetricGas_IsAlive(cast->handle) || cast->elapsed >= kPalmQiLifetime) {
        VFX_KillPalmQiImpact(cast->handle);
        return;
    }

    // Events use their own times so late frames preserve the fan positions.
    int due = (int)(cast->elapsed * PALM_QI_STEPS_PER_SECOND);
    while (cast->nextStep <= due && cast->nextStep <= PALM_QI_FAN_STEPS)
        PalmQi_EmitFan(cast, cast->nextStep++);

    float remaining = kPalmQiLifetime - (float)cast->elapsed;
    if (remaining < kPalmQiFadeDuration) {
        float visibility = remaining / kPalmQiFadeDuration;
        VolumetricGas_SetVisibility(cast->handle, visibility * visibility * (3.0f - 2.0f * visibility));
    }
}

// The shared volumetric pass renders the cast after scene depth is available.
static void VC_PalmQiImpact_Draw3D(Camera3D camera)
{
    (void)camera;
}
