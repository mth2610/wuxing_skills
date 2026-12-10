// ============================================================================
// vc_ice_sword_array.inl — Primary VFX: Thiên Sương Kiếm Trận (Refractive Ice Swords)
// ============================================================================
// Rebuilt from scratch with hero-scale sculpted 3D crystalline Wuxia Jian
// geometry (2.25m total height, tip at y=0.0, crossguard at y=1.68, pommel at
// y=2.25) and true 2-pass dielectric CrystalMaterial refraction (`crystal.fs` +
// `VFX_Compose_DrawRefraction`).
//
// Formation hierarchy:
//   - Sword 0: Sovereign Central Ice Great-Sword (1.30x scale) plunging dead-center
//   - Swords 1..N-1: Symmetrical Lotus Ring of angled glacial swords (14 deg cant)
//   - ONE unified domain frost crust (never 8 dark muddy patches)
//   - Plunge embeds tip 0.32m into earth so 1.4m+ of translucent diamond blade,
//     swept lotus crossguard, and pommel stand tall like a Wuxia Sword Tomb!
//   - Synchronized `DetonateAll` shatters all blades into refractive crystal shards
//     + Frost Crystal starburst + genuine `FROST_SHARD_BLIZZARD` snowstorm.
// Zero malloc/free; static pools & static mesh buffers.
// Included once by core/composition/water/water.inl (after common/vc_crystal.inl).
// ============================================================================

#ifndef VC_ICE_SWORD_ARRAY_INL
#define VC_ICE_SWORD_ARRAY_INL

#include <math.h>
#include <string.h>

#define VC_ICE_SWORD_MAX_ARRAYS    4
#define VC_ICE_SWORD_MAX_PER_ARRAY 10
#define ICE_JIAN_MAX_TRIS          320

typedef enum {
    ICE_SWORD_PHASE_EMERGE = 0,
    ICE_SWORD_PHASE_PLUNGE,
    ICE_SWORD_PHASE_EMBEDDED,
    ICE_SWORD_PHASE_DONE
} IceSwordPhase;

typedef struct {
    bool          active;
    IceSwordPhase phase;
    Vector3       tipPos;       /* World position of the blade's needle tip (local y = 0) */
    Vector3       startTipPos;
    Vector3       targetTipPos;
    Vector3       ringTipPos;   /* LOTUS_WHEEL: slot on the target ring after the summon flight */
    Vector3       launchUpAxis; /* LOTUS_WHEEL flight: tip->pommel while flying in from the caster */
    Vector3       ringUpAxis;   /* LOTUS_WHEEL flight: tip->pommel once docked on the wheel */
    Vector3       upAxis;       /* Direction from tip -> pommel (+Y in local mesh space) */
    float         emerge01;
    float         plungeDelay;
    float         plungeElapsed;
    float         plungeDuration;
    float         scale;
    float         rollDeg;
    float         phaseOffset;
    Matrix        trailXf;
    int           trailHandle;
} VC_IceSwordNode;

typedef struct {
    bool                    active;
    int                     id;
    VFX_IceSwordArrayConfig cfg;
    float                   age;
    float                   orbitAngle;
    bool                    plungeTriggered;
    bool                    detonated;
    int                     domainInkHandle;
    VC_IceSwordNode         swords[VC_ICE_SWORD_MAX_PER_ARRAY];
} VC_IceSwordArrayInst;

static VC_IceSwordArrayInst    s_iceSwordArrays[VC_ICE_SWORD_MAX_ARRAYS];
static int                     s_iceSwordNextId = 1;
static VFX_IceSwordArrayConfig s_iceSwordLiveCfg;
static bool                    s_iceSwordLiveInit = false;

static float s_ijVerts[ICE_JIAN_MAX_TRIS * 9];
static float s_ijNorms[ICE_JIAN_MAX_TRIS * 9];
static float s_ijUVs[ICE_JIAN_MAX_TRIS * 6];
static int   s_ijTriCount = 0;
static Mesh  s_ijMesh     = {0};
static bool  s_ijMeshInit = false;

static CrystalMaterial s_ijMat         = {0};
static bool            s_ijMatInit     = false;
static int             s_ijSceneLoc    = -1;
static int             s_ijHasSceneLoc = -1;
static int             s_ijBackFaceLoc = -1;

static void IceJian_EmitTri(Vector3 a, Vector3 b, Vector3 c,
                            Vector2 ua, Vector2 ub, Vector2 uc)
{
    if (s_ijTriCount >= ICE_JIAN_MAX_TRIS) return;
    Vector3 e1 = Vector3Subtract(b, a);
    Vector3 e2 = Vector3Subtract(c, a);
    Vector3 n  = Vector3CrossProduct(e1, e2);
    if (Vector3LengthSqr(n) > 1e-10f) n = Vector3Normalize(n);
    else n = (Vector3){ 0.0f, 1.0f, 0.0f };

    int base = s_ijTriCount * 3;
    Vector3 pts[3] = { a, b, c };
    Vector2 uvs[3] = { ua, ub, uc };
    for (int k = 0; k < 3; k++) {
        int vi = base + k;
        s_ijVerts[vi * 3 + 0] = pts[k].x;
        s_ijVerts[vi * 3 + 1] = pts[k].y;
        s_ijVerts[vi * 3 + 2] = pts[k].z;
        s_ijNorms[vi * 3 + 0] = n.x;
        s_ijNorms[vi * 3 + 1] = n.y;
        s_ijNorms[vi * 3 + 2] = n.z;
        s_ijUVs[vi * 2 + 0]   = uvs[k].x;
        s_ijUVs[vi * 2 + 1]   = uvs[k].y;
    }
    s_ijTriCount++;
}

static void IceJian_EmitQuad(Vector3 a, Vector3 b, Vector3 c, Vector3 d,
                             Vector2 ua, Vector2 ub, Vector2 uc, Vector2 ud)
{
    IceJian_EmitTri(a, b, c, ua, ub, uc);
    IceJian_EmitTri(a, c, d, ua, uc, ud);
}

/* Builds a 2.25m sculpted crystalline Wuxia Jian along +Y:
 *   y = 0.00m : needle tip (pierces ground on embed)
 *   y = 1.68m : swept-wing crystalline lotus crossguard
 *   y = 2.25m : diamond crystal pommel
 * Per-face UV.x in [0..1] gives razor frosted bevel ridges on every diamond edge! */
static void IceSword_InitResources(void)
{
    if (!s_ijMeshInit) {
        s_ijTriCount = 0;

        typedef struct { float y, halfW, halfT, uvY; } JianStation;
        static const JianStation st[6] = {
            { 0.00f, 0.000f, 0.000f, 1.00f }, /* Needle tip (frosted bright apex) */
            { 0.24f, 0.062f, 0.022f, 0.86f }, /* Tip bevel */
            { 0.56f, 0.096f, 0.032f, 0.68f }, /* Mid-blade bevel shoulder */
            { 1.15f, 0.108f, 0.036f, 0.40f }, /* Broad heroic fuller */
            { 1.56f, 0.098f, 0.038f, 0.16f }, /* Waist */
            { 1.68f, 0.114f, 0.042f, 0.06f }, /* Ricasso collar */
        };

        /* 1. 4-Plane Diamond Crystal Blade (Tip -> Ricasso) */
        for (int i = 0; i < 5; i++) {
            const JianStation *s0 = &st[i];
            const JianStation *s1 = &st[i + 1];
            /* 4 cardinal vertices per ring: +X (right edge), +Z (front ridge), -X (left edge), -Z (back ridge) */
            Vector3 r0[4] = {
                {  s0->halfW, s0->y,  0.0f      },
                {  0.0f,      s0->y,  s0->halfT },
                { -s0->halfW, s0->y,  0.0f      },
                {  0.0f,      s0->y, -s0->halfT }
            };
            Vector3 r1[4] = {
                {  s1->halfW, s1->y,  0.0f      },
                {  0.0f,      s1->y,  s1->halfT },
                { -s1->halfW, s1->y,  0.0f      },
                {  0.0f,      s1->y, -s1->halfT }
            };
            Vector3 tip = { 0.0f, s0->y, 0.0f };

            for (int f = 0; f < 4; f++) {
                int fn = (f + 1) % 4;
                if (i == 0) {
                    /* CCW outward: tip -> r1[fn] -> r1[f] */
                    IceJian_EmitTri(tip, r1[fn], r1[f],
                                    (Vector2){ 0.5f, s0->uvY },
                                    (Vector2){ 1.0f, s1->uvY },
                                    (Vector2){ 0.0f, s1->uvY });
                } else {
                    /* CCW outward: r0[f] -> r0[fn] -> r1[fn] -> r1[f] */
                    IceJian_EmitQuad(r0[f], r0[fn], r1[fn], r1[f],
                                     (Vector2){ 0.0f, s0->uvY },
                                     (Vector2){ 1.0f, s0->uvY },
                                     (Vector2){ 1.0f, s1->uvY },
                                     (Vector2){ 0.0f, s1->uvY });
                }
            }
        }

        /* 2. Sculpted Swept-Wing Crystalline Lotus Crossguard (y = 1.60 .. 1.78m) */
        for (int sx = -1; sx <= 1; sx += 2) {
            Vector3 hubT  = { 0.0f,        1.78f,  0.0f   };
            Vector3 hubB  = { 0.0f,        1.64f,  0.0f   };
            Vector3 midF  = { sx * 0.15f,  1.72f,  0.056f };
            Vector3 midBk = { sx * 0.15f,  1.72f, -0.056f };
            Vector3 wing  = { sx * 0.36f,  1.54f,  0.0f   }; /* Sweeps down toward blade like Wuxia lotus wings */

            if (sx > 0) {
                IceJian_EmitTri(hubT, midF,  wing,  (Vector2){0.0f,0.75f}, (Vector2){0.5f,0.85f}, (Vector2){1.0f,0.95f});
                IceJian_EmitTri(hubB, wing,  midF,  (Vector2){0.0f,0.60f}, (Vector2){1.0f,0.95f}, (Vector2){0.5f,0.85f});
                IceJian_EmitTri(hubT, wing,  midBk, (Vector2){0.0f,0.75f}, (Vector2){1.0f,0.95f}, (Vector2){0.5f,0.85f});
                IceJian_EmitTri(hubB, midBk, wing,  (Vector2){0.0f,0.60f}, (Vector2){0.5f,0.85f}, (Vector2){1.0f,0.95f});
                IceJian_EmitTri(hubT, hubB,  midF,  (Vector2){0.0f,0.75f}, (Vector2){0.0f,0.60f}, (Vector2){1.0f,0.85f});
                IceJian_EmitTri(hubT, midBk, hubB,  (Vector2){0.0f,0.75f}, (Vector2){1.0f,0.85f}, (Vector2){0.0f,0.60f});
            } else {
                IceJian_EmitTri(hubT, wing,  midF,  (Vector2){0.0f,0.75f}, (Vector2){1.0f,0.95f}, (Vector2){0.5f,0.85f});
                IceJian_EmitTri(hubB, midF,  wing,  (Vector2){0.0f,0.60f}, (Vector2){0.5f,0.85f}, (Vector2){1.0f,0.95f});
                IceJian_EmitTri(hubT, midBk, wing,  (Vector2){0.0f,0.75f}, (Vector2){0.5f,0.85f}, (Vector2){1.0f,0.95f});
                IceJian_EmitTri(hubB, wing,  midBk, (Vector2){0.0f,0.60f}, (Vector2){1.0f,0.95f}, (Vector2){0.5f,0.85f});
                IceJian_EmitTri(hubT, midF,  hubB,  (Vector2){0.0f,0.75f}, (Vector2){1.0f,0.85f}, (Vector2){0.0f,0.60f});
                IceJian_EmitTri(hubT, hubB,  midBk, (Vector2){0.0f,0.75f}, (Vector2){0.0f,0.60f}, (Vector2){1.0f,0.85f});
            }
        }

        /* 3. Faceted Hexagonal Crystal Grip + Teardrop Crystal Pommel (y = 1.75 .. 2.28m) */
        const int gSides = 6;
        Vector3 g0[6], g1[6], pMid[6];
        Vector3 pApex = { 0.0f, 2.28f, 0.0f };
        for (int j = 0; j < gSides; j++) {
            float a = ((float)j / (float)gSides) * 2.0f * PI;
            float ca = cosf(a), sa = sinf(a);
            g0[j]   = (Vector3){ ca * 0.030f, 1.75f, sa * 0.024f };
            g1[j]   = (Vector3){ ca * 0.026f, 2.10f, sa * 0.021f };
            pMid[j] = (Vector3){ ca * 0.052f, 2.17f, sa * 0.044f };
        }
        for (int j = 0; j < gSides; j++) {
            int jn = (j + 1) % gSides;
            IceJian_EmitQuad(g0[j], g0[jn], g1[jn], g1[j],
                             (Vector2){0.0f,0.20f}, (Vector2){1.0f,0.20f}, (Vector2){1.0f,0.55f}, (Vector2){0.0f,0.55f});
            IceJian_EmitQuad(g1[j], g1[jn], pMid[jn], pMid[j],
                             (Vector2){0.0f,0.55f}, (Vector2){1.0f,0.55f}, (Vector2){1.0f,0.78f}, (Vector2){0.0f,0.78f});
            IceJian_EmitTri(pMid[j], pMid[jn], pApex,
                            (Vector2){0.0f,0.78f}, (Vector2){1.0f,0.78f}, (Vector2){0.5f,1.00f});
        }

        s_ijMesh.vertexCount   = s_ijTriCount * 3;
        s_ijMesh.triangleCount = s_ijTriCount;
        s_ijMesh.vertices      = s_ijVerts;
        s_ijMesh.normals       = s_ijNorms;
        s_ijMesh.texcoords     = s_ijUVs;
        UploadMesh(&s_ijMesh, false);
        s_ijMeshInit = true;
    }

    if (!s_ijMatInit) {
        CrystalMaterialParams p = {0};
        p.baseColor      = (Color){ 10, 48, 134, 198 };
        p.edgeColor      = (Color){ 218, 250, 255, 255 };
        p.roughness      = 0.07f;
        p.fresnel        = 0.94f;
        p.refraction     = 0.26f;
        p.sparkle        = 0.46f;
        p.crack          = 0.54f;
        p.emission       = 0.20f;
        p.thickness      = 1.85f;
        p.metallic       = 0.00f;
        p.facetSharpness = 0.97f;
        CrystalMaterial_Load(&s_ijMat, &p);
        s_ijSceneLoc    = GetShaderLocation(s_ijMat.shader, "u_sceneTex");
        s_ijHasSceneLoc = GetShaderLocation(s_ijMat.shader, "u_hasScene");
        s_ijBackFaceLoc = GetShaderLocation(s_ijMat.shader, "u_isBackFace");
        s_ijMatInit = true;
    }
}

VFX_IceSwordArrayConfig VFX_IceSwordArray_DefaultConfig(void)
{
    VFX_IceSwordArrayConfig cfg = {0};
    cfg.mode              = VFX_ICE_SWORD_CANOPY_RAIN;
    cfg.swordCount        = 8;
    cfg.swordScale        = 1.00f;
    cfg.canopyRadius      = 2.65f;
    cfg.canopyHeight      = 4.20f;
    cfg.emergeDuration    = 0.24f;
    cfg.plungeSpeed       = 28.0f;
    cfg.holdEmbedSecs     = 0.95f;
    cfg.autoPlungeDelay   = 0.0f;
    cfg.autoDetonateDelay = 0.0f;
    cfg.bladeColor        = (Color){ 22, 92, 172, 148 };
    cfg.rimColor          = (Color){ 215, 250, 255, 255 };
    return cfg;
}

VFX_IceSwordArrayConfig *VFX_IceSwordArray_GetLiveConfig(void)
{
    if (!s_iceSwordLiveInit) {
        s_iceSwordLiveCfg = VFX_IceSwordArray_DefaultConfig();
        s_iceSwordLiveCfg.autoPlungeDelay   = 0.30f;
        s_iceSwordLiveCfg.autoDetonateDelay = 1.40f;
        s_iceSwordLiveInit = true;
    }
    return &s_iceSwordLiveCfg;
}

int VFX_IceSwordArray_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_IceSwordArrayConfig *c = (VFX_IceSwordArrayConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){ "Sword Count", "Ice Swords", VFX_PARAM_INT, &c->swordCount, 3, VC_ICE_SWORD_MAX_PER_ARRAY, 0, 0, 0, NULL, 0 };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){ "Sword Scale", "Ice Swords", VFX_PARAM_FLOAT, &c->swordScale, 0, 0, 0.6f, 2.0f, 0.05f, NULL, 0 };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){ "Canopy Radius m", "Ice Swords", VFX_PARAM_FLOAT, &c->canopyRadius, 0, 0, 1.2f, 5.0f, 0.1f, NULL, 0 };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){ "Canopy Height m", "Ice Swords", VFX_PARAM_FLOAT, &c->canopyHeight, 0, 0, 2.0f, 6.5f, 0.1f, NULL, 0 };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){ "Plunge Speed m/s", "Ice Swords", VFX_PARAM_FLOAT, &c->plungeSpeed, 0, 0, 12.0f, 42.0f, 1.0f, NULL, 0 };
    return n;
}

static VC_IceSwordArrayInst *IceSwordArray_Find(int handle)
{
    if (handle <= 0) return NULL;
    for (int i = 0; i < VC_ICE_SWORD_MAX_ARRAYS; i++) {
        if (s_iceSwordArrays[i].active && s_iceSwordArrays[i].id == handle) return &s_iceSwordArrays[i];
    }
    return NULL;
}

/* Aligns local +Y (tip->pommel) to `upAxis` and places local origin (tip) at `tipPos` */
static Matrix IceSword_BuildMatrix(Vector3 tipPos, Vector3 upAxis, float rollDeg, float scale)
{
    Vector3 u = (Vector3LengthSqr(upAxis) > 1e-5f) ? Vector3Normalize(upAxis) : (Vector3){ 0.0f, 1.0f, 0.0f };
    Quaternion qAlign = QuaternionFromVector3ToVector3((Vector3){ 0.0f, 1.0f, 0.0f }, u);
    Quaternion qRoll  = QuaternionFromAxisAngle((Vector3){ 0.0f, 1.0f, 0.0f }, rollDeg * DEG2RAD);
    Matrix R = QuaternionToMatrix(QuaternionMultiply(qAlign, qRoll));
    Matrix S = MatrixScale(scale, scale, scale);
    Matrix T = MatrixTranslate(tipPos.x, tipPos.y, tipPos.z);
    return MatrixMultiply(MatrixMultiply(S, R), T);
}

int VFX_IceSwordArray_Spawn(Vector3 origin, Vector3 targetCenter, const VFX_IceSwordArrayConfig *cfgIn)
{
    IceSword_InitResources();

    int slot = -1;
    for (int i = 0; i < VC_ICE_SWORD_MAX_ARRAYS; i++) {
        if (!s_iceSwordArrays[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        VFX_IceSwordArray_Kill(s_iceSwordArrays[0].id);
    }

    VFX_IceSwordArrayConfig cfg = cfgIn ? *cfgIn : VFX_IceSwordArray_DefaultConfig();
    if (cfg.swordCount < 1) cfg.swordCount = 1;
    if (cfg.swordCount > VC_ICE_SWORD_MAX_PER_ARRAY) cfg.swordCount = VC_ICE_SWORD_MAX_PER_ARRAY;
    if (cfg.swordScale < 0.3f) cfg.swordScale = 1.00f;
    if (cfg.canopyRadius < 0.4f) cfg.canopyRadius = 2.65f;
    if (cfg.canopyHeight < 0.5f) cfg.canopyHeight = 4.20f;
    if (cfg.plungeSpeed < 8.0f) cfg.plungeSpeed = 28.0f;

    Vector3 groundCenter = {
        targetCenter.x,
        VFX_GroundHeightFromMap(targetCenter.x, targetCenter.z, NULL),
        targetCenter.z
    };

    VC_IceSwordArrayInst *arr = &s_iceSwordArrays[slot];
    memset(arr, 0, sizeof(*arr));
    arr->active           = true;
    arr->id               = s_iceSwordNextId++;
    if (s_iceSwordNextId <= 0) s_iceSwordNextId = 1;
    arr->cfg              = cfg;
    arr->cfg.origin       = origin;
    arr->cfg.targetCenter = (cfg.mode == VFX_ICE_SWORD_ORBIT_GUARD) ? targetCenter : groundCenter;

    if (!cfg.noGroundInk && (cfg.mode == VFX_ICE_SWORD_CANOPY_RAIN || cfg.mode == VFX_ICE_SWORD_HALO_VOLLEY)) {
        /* ONE cohesive glacial domain floor for canopy ult */
        VFX_InkSpreadConfig ic = VFX_InkSpread_DefaultConfig();
        ic.variant  = VFX_INK_GLACIAL_FROST;
        ic.radius   = cfg.canopyRadius * 1.28f;
        ic.density  = 0.85f;
        ic.emission = 1.30f;
        arr->domainInkHandle = VFX_InkSpread_SpawnEx(groundCenter, &ic, cfg.emergeDuration + cfg.holdEmbedSecs + 0.8f);
    }

    if (cfg.mode == VFX_ICE_SWORD_LOTUS_WHEEL) {
        /* Horizontal 6-sword spinning guillotine wheel hovering around target.
         * wheelFlightSecs > 0 summons the blades around `origin` (the caster),
         * then flies them tip-first to the wheel ring before the spin engages. */
        float flightSecs = Clamp(cfg.wheelFlightSecs, 0.0f, 1.5f);
        /* Summon formation frame: a fan of blades hovering just behind the caster,
         * tips already aimed down-range, so nothing clips through the body. */
        Vector3 toTarget = { groundCenter.x - origin.x, 0.0f, groundCenter.z - origin.z };
        float   toTargetLen = Vector3Length(toTarget);
        Vector3 fwd  = (toTargetLen > 0.05f) ? Vector3Scale(toTarget, 1.0f / toTargetLen)
                                             : (Vector3){ 0.0f, 0.0f, 1.0f };
        Vector3 side = { -fwd.z, 0.0f, fwd.x };
        for (int i = 0; i < cfg.swordCount; i++) {
            VC_IceSwordNode *sw = &arr->swords[i];
            float ang = ((float)i / (float)cfg.swordCount) * 2.0f * PI;
            Vector3 radial = { cosf(ang), 0.0f, sinf(ang) };
            Vector3 tang   = { -radial.z, 0.0f, radial.x };
            sw->active      = true;
            sw->phase       = ICE_SWORD_PHASE_EMERGE;
            sw->phaseOffset = ang;
            sw->trailHandle = -1;
            sw->scale       = cfg.swordScale;
            sw->ringTipPos  = (Vector3){
                groundCenter.x + radial.x * (cfg.canopyRadius * 0.72f),
                groundCenter.y + 0.72f,
                groundCenter.z + radial.z * (cfg.canopyRadius * 0.72f)
            };
            /* Tip points inward toward center (upAxis = tip->pommel points radially outward + slight tangent sweep) */
            sw->ringUpAxis = Vector3Normalize(Vector3Add(Vector3Scale(radial, 0.92f), Vector3Scale(tang, 0.36f)));
            if (flightSecs > 0.0f) {
                /* 3-wide x 2-high fan, 0.55 m behind the caster */
                float lateral = ((float)(i % 3) - 1.0f) * 0.72f;
                float height  = 0.95f + (float)(i / 3) * 0.60f;
                Vector3 launchTip = {
                    origin.x - fwd.x * 0.55f + side.x * lateral,
                    origin.y + height,
                    origin.z - fwd.z * 0.55f + side.z * lateral
                };
                sw->tipPos       = launchTip;
                sw->startTipPos  = launchTip;
                /* Pommel trails behind the flight path, so the blade flies tip-first */
                sw->launchUpAxis = Vector3Normalize(Vector3Subtract(launchTip, sw->ringTipPos));
                sw->trailXf      = IceSword_BuildMatrix(sw->tipPos, sw->launchUpAxis, 0.0f, 1.0f);
                sw->trailHandle  = VFX_ComposeTrailEx(&sw->trailXf, VC_MAT_ICE,
                                                      0.16f * sw->scale, 0.18f,
                                                      TRAIL_PRESET_ICE_SHARD, NULL);
            } else {
                sw->tipPos       = sw->ringTipPos;
                sw->startTipPos  = sw->ringTipPos;
                sw->launchUpAxis = sw->ringUpAxis;
            }
            sw->targetTipPos = (Vector3){ groundCenter.x, groundCenter.y + 0.72f, groundCenter.z };
            sw->upAxis   = sw->launchUpAxis;
            sw->rollDeg  = 0.0f;
            sw->plungeDelay = 0.0f;
        }
    } else if (cfg.mode == VFX_ICE_SWORD_ORBIT_GUARD) {
        /* Floating mirror-blades continuously orbiting around caster */
        for (int i = 0; i < cfg.swordCount; i++) {
            VC_IceSwordNode *sw = &arr->swords[i];
            float ang = ((float)i / (float)cfg.swordCount) * 2.0f * PI;
            Vector3 radial = { cosf(ang), 0.0f, sinf(ang) };
            sw->active      = true;
            sw->phase       = ICE_SWORD_PHASE_EMERGE;
            sw->phaseOffset = ang;
            sw->trailHandle = -1;
            sw->scale       = cfg.swordScale;
            sw->tipPos      = (Vector3){
                targetCenter.x + radial.x * cfg.canopyRadius,
                targetCenter.y + 0.38f,
                targetCenter.z + radial.z * cfg.canopyRadius
            };
            sw->startTipPos  = sw->tipPos;
            sw->targetTipPos = sw->tipPos;
            sw->upAxis       = Vector3Normalize((Vector3){ radial.x * 0.16f, 1.0f, radial.z * 0.16f });
            sw->rollDeg      = ang * RAD2DEG + 90.0f;
        }
    } else if (cfg.mode == VFX_ICE_SWORD_SOLO_PLANT) {
        /* Single tall upright Sovereign Crystal Jian planted directly in the earth */
        arr->cfg.swordCount = 1;
        VC_IceSwordNode *sw = &arr->swords[0];
        sw->active       = true;
        sw->phase        = ICE_SWORD_PHASE_EMBEDDED;
        sw->emerge01     = 0.05f;
        sw->trailHandle  = -1;
        sw->scale        = cfg.swordScale * 1.32f;
        sw->upAxis       = Vector3Normalize((Vector3){ 0.04f, 1.0f, -0.03f });
        sw->targetTipPos = groundCenter;
        sw->tipPos       = Vector3Subtract(groundCenter, Vector3Scale(sw->upAxis, 0.28f * sw->scale));
        sw->startTipPos  = sw->tipPos;
        sw->rollDeg      = 24.0f;
        VFX_SpawnShockRing(groundCenter, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_ICE, 1.15f, 0.28f);
    } else {
        /* Sword 0 = Sovereign Central Ice Great-Sword; Swords 1..N-1 = Symmetrical Lotus Ring */
        int ringCount = cfg.swordCount - 1;
        if (ringCount < 1) ringCount = 1;
        for (int i = 0; i < cfg.swordCount; i++) {
            VC_IceSwordNode *sw = &arr->swords[i];
            sw->active      = true;
            sw->phase       = ICE_SWORD_PHASE_EMERGE;
            sw->phaseOffset = (float)i * 0.9f;
            sw->trailHandle = -1;

            if (i == 0) {
                /* Central Sovereign Great-Sword: 1.48x scale, towering hero centerpiece */
                Vector3 tp = groundCenter;
                Vector3 up = Vector3Normalize((Vector3){ 0.07f, 1.0f, -0.05f });
                Vector3 sp = Vector3Add(tp, Vector3Scale(up, cfg.canopyHeight + 0.70f));
                sw->startTipPos  = sp;
                sw->tipPos       = sp;
                sw->targetTipPos = tp;
                sw->upAxis       = up;
                sw->scale        = cfg.swordScale * 1.48f;
                sw->rollDeg      = 25.0f;
                sw->plungeDelay  = 0.032f * (float)ringCount;
            } else {
                int ri = i - 1;
                float ang = ((float)ri / (float)ringCount) * 2.0f * PI + 0.22f;
                Vector3 radial = { cosf(ang), 0.0f, sinf(ang) };
                float rEmbed = cfg.canopyRadius * ((ri % 2 == 0) ? 0.95f : 0.78f);

                Vector3 tp = {
                    groundCenter.x + radial.x * rEmbed,
                    VFX_GroundHeightFromMap(groundCenter.x + radial.x * rEmbed,
                                            groundCenter.z + radial.z * rEmbed, NULL),
                    groundCenter.z + radial.z * rEmbed
                };
                float cant = 0.26f;
                Vector3 up = Vector3Normalize((Vector3){ radial.x * cant, 1.0f, radial.z * cant });
                float hOff = cfg.canopyHeight + ((ri % 2 == 0) ? 0.25f : -0.20f);
                Vector3 sp = Vector3Add(tp, Vector3Scale(up, hOff));

                sw->startTipPos  = sp;
                sw->tipPos       = sp;
                sw->targetTipPos = tp;
                sw->upAxis       = up;
                sw->scale        = cfg.swordScale * ((ri % 2 == 0) ? 1.08f : 0.94f);
                sw->rollDeg      = ang * RAD2DEG + 90.0f;
                sw->plungeDelay  = 0.022f * (float)ri;
            }

            VFX_SpawnShockRing(sw->startTipPos, sw->upAxis, VC_MAT_ICE, 0.60f * sw->scale, 0.24f);
        }
    }

    return arr->id;
}

void VFX_IceSwordArray_SetAnchor(int handle, Vector3 anchorPos)
{
    VC_IceSwordArrayInst *arr = IceSwordArray_Find(handle);
    if (!arr) return;
    arr->cfg.targetCenter = anchorPos;
}

void VFX_IceSwordArray_TriggerPlunge(int handle, Vector3 targetCenter)
{
    VC_IceSwordArrayInst *arr = IceSwordArray_Find(handle);
    if (!arr || arr->plungeTriggered) return;
    arr->plungeTriggered = true;
    (void)targetCenter;

    for (int i = 0; i < arr->cfg.swordCount; i++) {
        VC_IceSwordNode *sw = &arr->swords[i];
        if (!sw->active || sw->phase != ICE_SWORD_PHASE_EMERGE) continue;
        sw->phase = ICE_SWORD_PHASE_PLUNGE;
        sw->startTipPos = sw->tipPos;
        float dist = Vector3Distance(sw->startTipPos, sw->targetTipPos);
        sw->plungeDuration = fmaxf(dist / arr->cfg.plungeSpeed, 0.07f);
        sw->plungeElapsed  = 0.0f;
        sw->trailXf = IceSword_BuildMatrix(sw->tipPos, sw->upAxis, sw->rollDeg, 1.0f);
        sw->trailHandle = VFX_ComposeTrailEx(&sw->trailXf, VC_MAT_ICE,
                                             0.20f * sw->scale, 0.20f,
                                             TRAIL_PRESET_ICE_SHARD, NULL);
    }
}

void VFX_IceSwordArray_DetonateAll(int handle)
{
    VC_IceSwordArrayInst *arr = IceSwordArray_Find(handle);
    if (!arr || arr->detonated) return;
    arr->detonated = true;

    if (arr->domainInkHandle > 0) {
        VFX_InkSpread_Kill(arr->domainInkHandle);
        arr->domainInkHandle = 0;
    }

    for (int i = 0; i < arr->cfg.swordCount; i++) {
        VC_IceSwordNode *sw = &arr->swords[i];
        if (!sw->active) continue;
        if (sw->trailHandle >= 0) {
            VFX_TrailSetWidth(sw->trailHandle, 0.0f);
            VFX_KillTrail(sw->trailHandle);
            sw->trailHandle = -1;
        }
        /* Burst along the mid-blade body (above ground) into tumbling refractive shards */
        Vector3 midBlade = Vector3Add(sw->tipPos, Vector3Scale(sw->upAxis, 0.95f * sw->scale));
        VFX_CrystalShatter_Spawn(midBlade, sw->upAxis,
                                 5.2f, (i == 0) ? 14 : 7, 0.14f * sw->scale, VFX_CRYSTAL_STYLE_ICE);
        sw->active = false;
        sw->phase  = ICE_SWORD_PHASE_DONE;
    }

    VFX_ComposeNeedleBurst(
        (Vector3){ arr->cfg.targetCenter.x, arr->cfg.targetCenter.y + 0.08f, arr->cfg.targetCenter.z },
        (Vector3){ 0.0f, 1.0f, 0.0f },
        arr->cfg.canopyRadius * 1.25f, 0.34f, VFX_NEEDLE_FROST_CRYSTAL);
    VFX_SpawnShockRing(arr->cfg.targetCenter, (Vector3){ 0.0f, 1.0f, 0.0f },
                       VC_MAT_ICE, arr->cfg.canopyRadius * 1.20f, 0.34f);

    /* Genuine snow & ice shard blizzard — FREE AIRBORNE (no DEM bed): the
     * detonation must read as a burst of airborne snow, never a ring of
     * grains left resting on the ground (the DEM blizzard preset laid a
     * 3 m bed under every sword cage). */
    VFX_GranularSandConfig gcfg = VFX_GranularSand_DefaultConfig();
    VFX_GranularSand_ApplyPreset(&gcfg, VFX_GRANULAR_PRESET_FROST_SNOW_FREE_DRIFT);
    gcfg.grainCount     = 480;
    gcfg.spreadRadius   = arr->cfg.canopyRadius * 0.90f;
    gcfg.bedRadius      = 0.0f;
    gcfg.chargeDuration = 0.0f;
    gcfg.launchSpeed    = 7.8f;
    gcfg.swirlSpeed     = 7.2f;
    gcfg.lifetime       = 1.60f;
    VFX_ComposeGranularSandEx(arr->cfg.targetCenter,
                              Vector3Add(arr->cfg.targetCenter, (Vector3){ 0.0f, 2.4f, 0.0f }),
                              &gcfg);

    arr->active = false;
}

void VFX_IceSwordArray_Kill(int handle)
{
    VC_IceSwordArrayInst *arr = IceSwordArray_Find(handle);
    if (!arr) return;
    if (arr->domainInkHandle > 0) {
        VFX_InkSpread_Kill(arr->domainInkHandle);
        arr->domainInkHandle = 0;
    }
    for (int i = 0; i < arr->cfg.swordCount; i++) {
        if (arr->swords[i].trailHandle >= 0) {
            VFX_KillTrail(arr->swords[i].trailHandle);
            arr->swords[i].trailHandle = -1;
        }
        arr->swords[i].active = false;
    }
    arr->active = false;
}

void VC_IceSwordArray_Update(float dt)
{
    bool anyActive = false;
    for (int a = 0; a < VC_ICE_SWORD_MAX_ARRAYS; a++) {
        VC_IceSwordArrayInst *arr = &s_iceSwordArrays[a];
        if (!arr->active) continue;

        arr->age += dt;
        if (arr->cfg.mode == VFX_ICE_SWORD_LOTUS_WHEEL) {
            /* Summon flight first, THEN accelerate the wheel spin during the
             * telegraph; snap radially inward on TriggerPlunge. */
            float flightSecs = Clamp(arr->cfg.wheelFlightSecs, 0.0f, 1.5f);
            if (arr->age > flightSecs) {
                float wheelAge = arr->age - flightSecs;
                float spinRate = arr->plungeTriggered ? 1.4f : (2.4f + Clamp(wheelAge / 0.65f, 0.0f, 1.0f) * 5.2f);
                spinRate *= Clamp(wheelAge / 0.18f, 0.0f, 1.0f); /* soft spin-up, no snap from a dead stop */
                arr->orbitAngle += spinRate * dt;
            }
        } else if (arr->cfg.mode == VFX_ICE_SWORD_ORBIT_GUARD) {
            arr->orbitAngle += 3.1f * dt;
            if (arr->cfg.holdEmbedSecs > 0.0f && arr->age >= arr->cfg.holdEmbedSecs) {
                VFX_IceSwordArray_Kill(arr->id);
                continue;
            }
        } else if (arr->cfg.mode == VFX_ICE_SWORD_SOLO_PLANT) {
            if (arr->cfg.holdEmbedSecs > 0.0f && arr->age >= arr->cfg.holdEmbedSecs) {
                VFX_IceSwordArray_DetonateAll(arr->id);
                continue;
            }
        }

        if (arr->cfg.autoPlungeDelay > 0.0f && !arr->plungeTriggered && arr->age >= arr->cfg.autoPlungeDelay) {
            VFX_IceSwordArray_TriggerPlunge(arr->id, arr->cfg.targetCenter);
        }
        if (arr->cfg.autoDetonateDelay > 0.0f && !arr->detonated && arr->age >= arr->cfg.autoDetonateDelay) {
            VFX_IceSwordArray_DetonateAll(arr->id);
            continue;
        }

        int aliveCount = 0;
        for (int i = 0; i < arr->cfg.swordCount; i++) {
            VC_IceSwordNode *sw = &arr->swords[i];
            if (!sw->active) continue;
            aliveCount++;

            float emT = fmaxf(arr->cfg.emergeDuration, 0.04f);
            sw->emerge01 = Clamp((arr->age - (float)i * 0.015f) / emT, 0.0f, 1.0f);

            if (arr->cfg.mode == VFX_ICE_SWORD_LOTUS_WHEEL) {
                float flightSecs = Clamp(arr->cfg.wheelFlightSecs, 0.0f, 1.5f);
                if (flightSecs > 0.0f && arr->age < flightSecs &&
                    sw->phase == ICE_SWORD_PHASE_EMERGE && !arr->plungeTriggered) {
                    /* Summoned at the caster: tip-first arc to the wheel slot */
                    float t = Clamp(arr->age / flightSecs, 0.0f, 1.0f);
                    float e = t * t * (3.0f - 2.0f * t);
                    sw->tipPos = Vector3Lerp(sw->startTipPos, sw->ringTipPos, e);
                    sw->tipPos.y += sinf(t * PI) * 0.85f;
                    sw->upAxis = Vector3Normalize(Vector3Lerp(sw->launchUpAxis, sw->ringUpAxis, e));
                    sw->trailXf = IceSword_BuildMatrix(sw->tipPos, sw->upAxis, sw->rollDeg, 1.0f);
                    continue;
                }
                float ang = sw->phaseOffset + arr->orbitAngle;
                Vector3 radial = { cosf(ang), 0.0f, sinf(ang) };
                Vector3 tang   = { -radial.z, 0.0f, radial.x };
                if (sw->phase == ICE_SWORD_PHASE_EMERGE) {
                    if (sw->trailHandle >= 0) {
                        /* Flight done: retire the summon trail; the plunge re-arms its own */
                        VFX_TrailSetWidth(sw->trailHandle, 0.0f);
                        VFX_KillTrail(sw->trailHandle);
                        sw->trailHandle = -1;
                    }
                    float r = arr->cfg.canopyRadius * 0.72f;
                    sw->tipPos = (Vector3){
                        arr->cfg.targetCenter.x + radial.x * r,
                        arr->cfg.targetCenter.y + 0.76f,
                        arr->cfg.targetCenter.z + radial.z * r
                    };
                    sw->startTipPos = sw->tipPos;
                    sw->upAxis = Vector3Normalize(Vector3Add(Vector3Scale(radial, 0.86f), Vector3Scale(tang, 0.50f)));
                } else if (sw->phase == ICE_SWORD_PHASE_PLUNGE) {
                    sw->plungeElapsed += dt;
                    float u = Clamp(sw->plungeElapsed / 0.14f, 0.0f, 1.0f);
                    float ease = u * u * (3.0f - 2.0f * u);
                    float r = arr->cfg.canopyRadius * (0.72f * (1.0f - ease) - 0.18f * ease);
                    sw->tipPos = (Vector3){
                        arr->cfg.targetCenter.x + radial.x * r,
                        arr->cfg.targetCenter.y + 0.76f,
                        arr->cfg.targetCenter.z + radial.z * r
                    };
                    sw->upAxis  = radial; /* Point straight inward through center like a guillotine */
                    sw->trailXf = IceSword_BuildMatrix(sw->tipPos, sw->upAxis, sw->rollDeg, 1.0f);
                    if (u >= 1.0f) {
                        sw->phase = ICE_SWORD_PHASE_EMBEDDED;
                        if (sw->trailHandle >= 0) {
                            VFX_TrailSetWidth(sw->trailHandle, 0.0f);
                            VFX_KillTrail(sw->trailHandle);
                            sw->trailHandle = -1;
                        }
                    }
                }
            } else if (arr->cfg.mode == VFX_ICE_SWORD_ORBIT_GUARD) {
                float ang = sw->phaseOffset + arr->orbitAngle;
                Vector3 radial = { cosf(ang), 0.0f, sinf(ang) };
                float bob = sinf(arr->age * 4.2f + sw->phaseOffset) * 0.09f;
                sw->tipPos = (Vector3){
                    arr->cfg.targetCenter.x + radial.x * arr->cfg.canopyRadius,
                    arr->cfg.targetCenter.y + 0.34f + bob,
                    arr->cfg.targetCenter.z + radial.z * arr->cfg.canopyRadius
                };
                sw->targetTipPos = sw->tipPos;
                sw->upAxis  = Vector3Normalize((Vector3){ radial.x * 0.18f, 1.0f, radial.z * 0.18f });
                sw->rollDeg = ang * RAD2DEG + 90.0f;
            } else if (arr->cfg.mode == VFX_ICE_SWORD_SOLO_PLANT) {
                /* Upright planted Jian — emerges smoothly from the frost mandala */
                sw->emerge01 = Clamp(arr->age / fmaxf(arr->cfg.emergeDuration, 0.16f), 0.05f, 1.0f);
            } else if (sw->phase == ICE_SWORD_PHASE_EMERGE) {
                float bob = sinf(arr->age * 3.6f + sw->phaseOffset) * 0.07f;
                sw->tipPos = Vector3Add(sw->startTipPos, Vector3Scale(sw->upAxis, bob));
            } else if (sw->phase == ICE_SWORD_PHASE_PLUNGE) {
                if (sw->plungeDelay > 0.0f) {
                    sw->plungeDelay -= dt;
                } else {
                    sw->plungeElapsed += dt;
                    float u = Clamp(sw->plungeElapsed / sw->plungeDuration, 0.0f, 1.0f);
                    /* Embed tip 0.34m below ground so 1.4m+ of gleaming diamond blade + guard + pommel tower above earth */
                    Vector3 embedTip = Vector3Subtract(sw->targetTipPos, Vector3Scale(sw->upAxis, 0.34f * sw->scale));
                    sw->tipPos = Vector3Lerp(sw->startTipPos, embedTip, u);
                    Vector3 midPos = Vector3Add(sw->tipPos, Vector3Scale(sw->upAxis, 1.0f * sw->scale));
                    sw->trailXf = IceSword_BuildMatrix(midPos, sw->upAxis, sw->rollDeg, 1.0f);

                    if (u >= 1.0f) {
                        sw->phase  = ICE_SWORD_PHASE_EMBEDDED;
                        sw->tipPos = embedTip;
                        if (sw->trailHandle >= 0) {
                            VFX_TrailSetWidth(sw->trailHandle, 0.0f);
                            VFX_KillTrail(sw->trailHandle);
                            sw->trailHandle = -1;
                        }
                        if (i == 0) {
                            /* Sovereign central sword lands with crisp frost starburst */
                            VFX_ComposeNeedleBurst(
                                (Vector3){ sw->targetTipPos.x, sw->targetTipPos.y + 0.06f, sw->targetTipPos.z },
                                (Vector3){ 0.0f, 1.0f, 0.0f },
                                arr->cfg.canopyRadius * 0.85f, 0.26f, VFX_NEEDLE_FROST_CRYSTAL);
                            VFX_SpawnShockRing(sw->targetTipPos, (Vector3){ 0.0f, 1.0f, 0.0f },
                                               VC_MAT_ICE, arr->cfg.canopyRadius * 0.90f, 0.26f);
                        } else {
                            VFX_CrystalShatter_Spawn(sw->targetTipPos, (Vector3){ 0.0f, 1.0f, 0.0f },
                                                     2.8f, 3, 0.07f * sw->scale, VFX_CRYSTAL_STYLE_ICE);
                        }
                    }
                }
            }
        }

        if (aliveCount == 0 && arr->age > 0.3f) {
            arr->active = false;
        } else if (aliveCount > 0) {
            anyActive = true;
        }
    }

    if (anyActive) {
        SceneTargets_RequestSceneSnapshot();
    }
}

void VC_IceSwordArray_DrawShadowPass(void)
{
    IceSword_InitResources();
    Shader depthShader = EnvShadow_GetDepthShader();
    if (depthShader.id == 0 || s_ijMesh.vertexCount == 0) return;
    Material passMat = ProceduralMesh_GetPassthroughMaterial(depthShader);

    for (int a = 0; a < VC_ICE_SWORD_MAX_ARRAYS; a++) {
        const VC_IceSwordArrayInst *arr = &s_iceSwordArrays[a];
        if (!arr->active) continue;
        for (int i = 0; i < arr->cfg.swordCount; i++) {
            const VC_IceSwordNode *sw = &arr->swords[i];
            if (!sw->active || sw->emerge01 <= 0.05f) continue;
            Matrix m = IceSword_BuildMatrix(sw->tipPos, sw->upAxis, sw->rollDeg, sw->scale * sw->emerge01);
            DrawMesh(s_ijMesh, passMat, m);
        }
    }
}

void VC_IceSwordArray_Draw3D(Camera3D cam)
{
    (void)cam;
    bool any = false;
    for (int a = 0; a < VC_ICE_SWORD_MAX_ARRAYS; a++) {
        if (s_iceSwordArrays[a].active) { any = true; break; }
    }
    if (!any) return;

    Environment_BeginShadowBatch();
    for (int a = 0; a < VC_ICE_SWORD_MAX_ARRAYS; a++) {
        const VC_IceSwordArrayInst *arr = &s_iceSwordArrays[a];
        if (!arr->active) continue;
        for (int i = 0; i < arr->cfg.swordCount; i++) {
            const VC_IceSwordNode *sw = &arr->swords[i];
            if (!sw->active || sw->emerge01 <= 0.05f) continue;
            float s = 0.32f * sw->scale * sw->emerge01;
            Environment_DrawSmartShadow(sw->targetTipPos, ENV_SHAPE_SPHERE, s, s * 1.4f);
        }
    }
    Environment_EndShadowBatch();
}

void VC_IceSwordArray_DrawRefraction(Camera3D cam)
{
    (void)cam;
    bool any = false;
    for (int a = 0; a < VC_ICE_SWORD_MAX_ARRAYS; a++) {
        if (s_iceSwordArrays[a].active) { any = true; break; }
    }
    if (!any) return;

    IceSword_InitResources();
    if (s_ijMesh.vertexCount == 0 || s_ijMat.shader.id == 0) return;

    Texture2D sceneTex = SceneTargets_GetSceneSnapshotTexture();
    Material passMat   = ProceduralMesh_GetPassthroughMaterial(s_ijMat.shader);

    for (int pass = 0; pass < 2; pass++) {
        bool isBack = (pass == 0);
        VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_ALPHA, !isBack);
        rlSetCullFace(isBack ? RL_CULL_FACE_FRONT : RL_CULL_FACE_BACK);
        CrystalMaterial_Begin(s_ijMat);
        CrystalMaterial_SetGrowProgress(s_ijMat, 1.0f);

        int hasScene = (!isBack && sceneTex.id != 0) ? 1 : 0;
        float backF  = isBack ? 1.0f : 0.0f;
        if (s_ijHasSceneLoc >= 0) SetShaderValue(s_ijMat.shader, s_ijHasSceneLoc, &hasScene, SHADER_UNIFORM_INT);
        if (s_ijBackFaceLoc >= 0) SetShaderValue(s_ijMat.shader, s_ijBackFaceLoc, &backF, SHADER_UNIFORM_FLOAT);
        if (hasScene && s_ijSceneLoc >= 0) SetShaderValueTexture(s_ijMat.shader, s_ijSceneLoc, sceneTex);

        for (int a = 0; a < VC_ICE_SWORD_MAX_ARRAYS; a++) {
            const VC_IceSwordArrayInst *arr = &s_iceSwordArrays[a];
            if (!arr->active) continue;
            for (int i = 0; i < arr->cfg.swordCount; i++) {
                const VC_IceSwordNode *sw = &arr->swords[i];
                if (!sw->active || sw->emerge01 <= 0.05f) continue;
                Matrix m = IceSword_BuildMatrix(sw->tipPos, sw->upAxis, sw->rollDeg, sw->scale * sw->emerge01);
                DrawMesh(s_ijMesh, passMat, m);
            }
        }

        CrystalMaterial_End();
        rlSetCullFace(RL_CULL_FACE_BACK);
        VFXRender_EndDraw(&scope);
    }
}

#endif /* VC_ICE_SWORD_ARRAY_INL */
