#ifndef VC_GUIDED_PARTICLE_PRESETS_INL
#define VC_GUIDED_PARTICLE_PRESETS_INL

/* Particle appearance presets for VFX_GuidedMotion.
 * Included in visual_composer.c after fire/flame_volume.inl so it can share
 * FVol_EnsureProceduralNoise() and FVol_RampLUT(mat) without duplicating assets. */

static SpriteAnim s_guidedFlipAnim[VFX_GUIDED_PARTICLE_STYLE_COUNT];
static Texture2D  s_guidedFlipBody[VFX_GUIDED_PARTICLE_STYLE_COUNT];
static Texture2D  s_guidedFlipNorm[VFX_GUIDED_PARTICLE_STYLE_COUNT];
static bool       s_guidedFlipReady[VFX_GUIDED_PARTICLE_STYLE_COUNT];

static const SkillCurve s_guidedFireFade = {
    .count = 5, .stops = {{0.00f, 0.00f}, {0.10f, 1.00f}, {0.52f, 0.92f}, {0.82f, 0.45f}, {1.00f, 0.00f}}
};
static const SkillCurve s_guidedFireGrow = {
    .count = 4, .stops = {{0.00f, 0.65f}, {0.22f, 1.08f}, {0.72f, 1.28f}, {1.00f, 0.85f}}
};
static const SkillCurve s_guidedFireCool = {
    .count = 4, .stops = {{0.00f, 1.00f}, {0.35f, 0.92f}, {0.75f, 0.58f}, {1.00f, 0.22f}}
};
static const SkillCurve s_guidedSmokeGrow = {
    .count = 4, .stops = {{0.00f, 0.60f}, {0.35f, 1.15f}, {0.80f, 1.55f}, {1.00f, 1.80f}}
};
static const SkillCurve s_guidedSmokeFade = {
    .count = 4, .stops = {{0.00f, 0.00f}, {0.16f, 0.88f}, {0.65f, 0.68f}, {1.00f, 0.00f}}
};
static const SkillCurve s_guidedSparkFade = {
    .count = 4, .stops = {{0.00f, 0.25f}, {0.12f, 1.00f}, {0.68f, 0.85f}, {1.00f, 0.00f}}
};

static void GuidedParticle_EnsureFlipbook(VFX_GuidedParticleStyle style, VFX_SurfaceId surfaceId, float playSecs)
{
    if (style <= VFX_GUIDED_PARTICLE_PLAIN || style >= VFX_GUIDED_PARTICLE_STYLE_COUNT) return;
    if (s_guidedFlipReady[style]) return;
    const VFX_SurfaceProfile *profile = VFX_SurfaceRegistry_Get(surfaceId);
    if (profile && profile->body.id != 0) {
        s_guidedFlipBody[style] = profile->body;
        s_guidedFlipNorm[style] = profile->normalMap;
        int cols = profile->flipbookColumns > 0 ? profile->flipbookColumns : 8;
        int rows = profile->flipbookRows > 0 ? profile->flipbookRows : 8;
        int frames = profile->flipbookFrames > 0 ? profile->flipbookFrames : (cols * rows);
        float dur = playSecs > 0.1f ? playSecs : 1.0f;
        SpriteAnim_Init(&s_guidedFlipAnim[style], cols, rows, frames, (float)frames / dur, ANIM_LOOP);
    }
    s_guidedFlipReady[style] = true;
}

bool VFX_GuidedParticleApplyStyle(ParticleConfig *p, VFX_GuidedParticleStyle style, VC_MaterialId mat)
{
    if (!p || style < VFX_GUIDED_PARTICLE_PLAIN || style >= VFX_GUIDED_PARTICLE_STYLE_COUNT)
        return false;
    if (style == VFX_GUIDED_PARTICLE_PLAIN)
        return true;

    const VFX_ElementMaterial *m = VFX_Material(mat);
    Color bodyCol = m ? m->body : (Color){240, 110, 32, 255};
    Color glowCol = m ? m->glow : (Color){255, 220, 120, 255};

    switch (style) {
    case VFX_GUIDED_PARTICLE_FLAME_TONGUE_SHADER:
    case VFX_GUIDED_PARTICLE_FLAME_PUFF_SHADER: {
        FVol_EnsureProceduralNoise();
        Texture2D ramp = FVol_RampLUT(mat);
        bool tongue = (style == VFX_GUIDED_PARTICLE_FLAME_TONGUE_SHADER);
        p->colorStart = (Color){215, 0, 128, 255};
        p->colorEnd   = (Color){90, 0, 128, 0};
        p->alphaCurve    = &s_guidedFireFade;
        p->radiusCurve   = &s_guidedFireGrow;
        p->emissiveCurve = &s_guidedFireCool;
        p->facingAspect  = tongue ? 1.65f : 1.0f;
        p->render.facingAspect = p->facingAspect;
        p->render.volumeSheet  = tongue ? 5 : 6;
        p->render.texture      = s_fvolProceduralNoiseTex;
        p->render.rampLUT      = ramp;
        p->render.heatGain     = tongue ? 1.85f : 1.55f;
        p->render.smokeGain    = tongue ? 0.45f : 0.50f;
        p->render.emissiveBoost = tongue ? 1.75f : 1.55f;
        p->render.motionWarpScale = 0.42f;
        p->render.blendMode    = VFX_BLEND_PREMULTIPLIED;
        p->render.unlit        = 0;
        return true;
    }

    case VFX_GUIDED_PARTICLE_FIRE_ROIL_FLIPBOOK:
    case VFX_GUIDED_PARTICLE_FIRE_TONGUE_FLIPBOOK:
    case VFX_GUIDED_PARTICLE_FIREBALL_FLIPBOOK: {
        VFX_SurfaceId surf = (style == VFX_GUIDED_PARTICLE_FIRE_TONGUE_FLIPBOOK)
            ? VFX_SURFACE_FIRE_TONGUE_01
            : (style == VFX_GUIDED_PARTICLE_FIREBALL_FLIPBOOK)
                ? VFX_SURFACE_FIREBALL_NIAGARA
                : VFX_SURFACE_FIRE_ROIL_NIAGARA;
        GuidedParticle_EnsureFlipbook(style, surf, 0.95f);
        Texture2D ramp = FVol_RampLUT(mat);
        p->colorStart    = (Color){255, 255, 255, 232};
        p->colorEnd      = (Color){180, 180, 180, 0};
        p->alphaCurve    = &s_guidedFireFade;
        p->radiusCurve   = &s_guidedFireGrow;
        p->emissiveCurve = &s_guidedFireCool;
        p->facingAspect  = (style == VFX_GUIDED_PARTICLE_FIRE_TONGUE_FLIPBOOK) ? 1.32f : 1.0f;
        p->render.facingAspect = p->facingAspect;
        p->render.volumeSheet  = 4;
        p->render.texture      = s_guidedFlipBody[style];
        p->render.normalTex    = s_guidedFlipNorm[style];
        p->render.rampLUT      = ramp;
        p->render.heatGain     = 1.42f;
        p->render.smokeTint    = (Color){44, 24, 18, 255};
        p->render.emissiveBoost = 1.55f;
        p->render.blendMode    = VFX_BLEND_PREMULTIPLIED;
        p->render.unlit        = 0;
        if (s_guidedFlipAnim[style].frameCount > 0) {
            p->spriteAnim = &s_guidedFlipAnim[style];
            p->animation.spriteAnim = p->spriteAnim;
        }
        return true;
    }

    case VFX_GUIDED_PARTICLE_EMBER_SPARK: {
        p->colorStart    = VC_WithAlpha(ColorLerp(glowCol, WHITE, 0.25f), 255);
        p->colorEnd      = VC_WithAlpha(bodyCol, 0);
        p->alphaCurve    = &s_guidedSparkFade;
        p->stretchStrength = 0.26f;
        p->stretchMinSpeed = 0.80f;
        p->render.stretchStrength = 0.26f;
        p->render.stretchMinSpeed = 0.80f;
        p->render.texture      = ParticleSystem_ElementSparkSprite();
        p->render.blendMode    = VFX_BLEND_PREMULTIPLIED;
        p->render.unlit        = 1;
        p->render.emissiveBoost = 2.40f;
        p->render.volumeSheet  = 0;
        return true;
    }

    case VFX_GUIDED_PARTICLE_PLASMA_WISP: {
        GuidedParticle_EnsureFlipbook(style, VFX_SURFACE_PLASMA_WISPS_VORTEX, 0.85f);
        p->colorStart    = VC_WithAlpha(ColorLerp(bodyCol, glowCol, 0.55f), 235);
        p->colorEnd      = VC_WithAlpha(bodyCol, 0);
        p->alphaCurve    = &s_guidedFireFade;
        p->radiusCurve   = &s_guidedFireGrow;
        p->render.texture      = s_guidedFlipBody[style];
        p->render.blendMode    = VFX_BLEND_PREMULTIPLIED;
        p->render.unlit        = 1;
        p->render.emissiveBoost = 1.85f;
        p->render.volumeSheet  = 0;
        if (s_guidedFlipAnim[style].frameCount > 0) {
            p->spriteAnim = &s_guidedFlipAnim[style];
            p->animation.spriteAnim = p->spriteAnim;
        }
        return true;
    }

    case VFX_GUIDED_PARTICLE_SMOKE_DENSE: {
        GuidedParticle_EnsureFlipbook(style, VFX_SURFACE_SMOKE_PUFF_DENSE, 1.35f);
        p->colorStart    = (Color){74, 66, 62, 215};
        p->colorEnd      = (Color){48, 44, 42, 0};
        p->alphaCurve    = &s_guidedSmokeFade;
        p->radiusCurve   = &s_guidedSmokeGrow;
        p->render.volumeSheet  = 3;
        p->render.texture      = s_guidedFlipBody[style];
        p->render.normalTex    = s_guidedFlipNorm[style];
        p->render.blendMode    = VFX_BLEND_ALPHA;
        p->render.unlit        = 0;
        p->render.emissiveBoost = 1.0f;
        if (s_guidedFlipAnim[style].frameCount > 0) {
            p->spriteAnim = &s_guidedFlipAnim[style];
            p->animation.spriteAnim = p->spriteAnim;
        }
        return true;
    }

    case VFX_GUIDED_PARTICLE_DUST_CLOUD_SHADER: {
        Color tint = ColorLerp((Color){176, 154, 126, 175}, VC_WithAlpha(bodyCol, 175), 0.35f);
        p->colorStart    = tint;
        p->colorEnd      = VC_WithAlpha(tint, 0);
        p->alphaCurve    = &s_guidedSmokeFade;
        p->radiusCurve   = &s_guidedSmokeGrow;
        p->render.volumeSheet  = 7;
        p->render.blendMode    = VFX_BLEND_ALPHA;
        p->render.unlit        = 0;
        p->render.emissiveBoost = 1.0f;
        return true;
    }

    default:
        return false;
    }
}

#endif // VC_GUIDED_PARTICLE_PRESETS_INL
