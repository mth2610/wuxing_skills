// ── VFX_ComposeTrail — THE trail composition ────────────────────────────────
//
// UNIFIED 10/08/2026 (was vc_ribbon_trail.inl; vc_strand_trail.inl folded in).
// There used to be two composers describing the same object with two private
// style tables, backed by two hand-written modes of one fragment shader. A trail
// is now DATA: a `TrailRecipe` (core/trails/trail_recipe.h) that says which
// sheet, how to warp its coordinate, how to sample it, what to mask, what
// colour, and how the BODY and EMISSION passes each resolve. `k_trailPresets[]`
// below is that data; adding a trail is a row, not a branch.
//
// The two bugs on 10/08/2026 are what made the case. A stale `strandtrail_style`
// in tuning.cfg swapped an entire style row without the trail's own description
// having any say — possible only because "which style" was a hidden global. And
// an emission weight was reused as alpha coverage in two duplicated layer loops,
// so the identical fix had to land twice. Both are shape problems, not value
// problems, and neither can recur against a recipe: the description travels with
// the trail, and there is one formula to fix.
//
// LOOK vs MOTION. `TrailRecipe` is look only. Motion — the aspect cap, the
// cloth, the strand count, the sample clock — is `k_trailMotion[]` here, because
// it is authoring too but it belongs to the simulation half of trail_system.c
// rather than to the surface. Keeping them as two tables is deliberate: they
// change for different reasons and are judged by different evidence (a headless
// number vs. an eyeball).
//
// PORTED ONTO core/trail_system.h, 29/07. The first version of this file grew
// its own history ring, its own fixed-rate sample clock, its own cloth
// simulation and its own layered draw — 849 lines of code — right next to a
// trail system with 18 public entry points and, after the F0 purge, zero
// consumers. H1 existed to BE that consumer and had quietly become a second
// implementation instead.
//
// Every mechanism it had is now in the engine, where the other three trail types
// get it too: `TrailConfig.layers`, `.uvMetresPerTile`, `.nodeHomeSpring`,
// `.nodeOrderFrac`, `.sampleHz`, `.teleportSpeed`, `.idleSpeed`. Three of those
// fixed bugs that had been sitting in `trail_system.c` the whole time — FOLLOWER
// laid one node per FRAME, had no constraint at all, and built its UV from
// `segRatio`, which both stretches with the trail's length and is anchored to
// the moving head.
//
// WHAT IS LEFT HERE IS AUTHORING, and it is why this is a composition and not
// "just call the trail system". The trail system takes a config and knows
// nothing about elements, the blend law, the tier budget or the aspect rule.
// Five decisions live here and cannot sensibly live in a caller:
//
//   1. THE PLANE. BLADE runs RIBBON_FIXED_NORMAL with the normal recomputed
//      every frame from the tip's own path. That is what makes it read as an
//      object rather than a decal.
//   2. THE ASPECT RATIO. Width is capped against the length the tip ACTUALLY
//      travelled, not against the caller's number (core/docs/LANDMINES.md,
//      "Thickness is a ratio against the thing's OWN length"). A slow weapon
//      gets a thin trail instead of a fat stub.
//   3. THE LAYER STACK. Three strips — wide soft glow, textured body, hot core —
//      with the structure in exactly ONE of them.
//   4. THE CLOTH. Per style: a blade's trail is struck, silk is draped.
//   5. THE TIER GATE. FILAMENT sheds strands below GFX_MED, and only ever
//      clamps DOWN.
//
// TWO THINGS WERE DROPPED IN THE PORT, both deliberately:
//
//   - The SCREEN-SPACE WIDTH FLOOR. It existed to stop the blade rendering as a
//     dotted line, and it never did. The dashing turned out to be the ribbon
//     FOLDING: an absolute deviation bound of 0.30 m against a 0.12 m node
//     spacing let a node pass its own neighbour. That is fixed at the source
//     (`nodeOrderFrac`), so the floor is a workaround for a bug that no longer
//     exists — and keeping it would drag a camera dependency into an update path
//     with no business knowing about one.
//   - The FILAMENT LAG SCHEDULE. Strands used to read one path at staggered
//     delays so they would not overlap. Each strand is now its own entity at its
//     own lateral offset, sampling the cloth field at its own position — so they
//     diverge because they are in different places in a moving air field, which
//     is what happens to a real bundle of threads, rather than because they are
//     copies of one path in the past.
//
// Managed archetype: private pool + VC_SweptTrail_Update/_Draw3D. That pair is
// how a stateful composition declares itself to scripts/sync_vfx_test.py, so the
// Draw3D half stays even though the trail system now does the drawing.

#include "core/tuning.h"
#include "core/trails/trail_recipe.h"
#include "core/uv/uv_fx.h"

#define SWEPT_MAX 8         // concurrent trails
#define SWEPT_STRANDS_MAX 5 // strands per trail (FILAMENT and multi-layer presets)
#define VFX_LEGACY_VOLUME_HANDLE_FLAG 0x40000000
#define SWEPT_SAMPLE_HZ 60.0f
#define SWEPT_IDLE_SPEED 0.12f  // m/s below which the tip counts as stationary
#define SWEPT_MIN_VERTEX 0.005f // metres; rejects exact duplicate nodes only
// A TELEPORT is not a fast swing. Above this the tip did not travel, it was
// moved — a respawn, a blink — and laying nodes along the gap draws a long
// straight streak BRIDGING two places, the one artefact in a trail that can
// never be mistaken for motion.
#define SWEPT_TELEPORT_SPEED 45.0f // m/s — well above any weapon tip
#define SWEPT_SPARK_RATE 26.0f     // sparks/sec shed along the ribbon
// How hard a node is held to the path it was laid on, and the ceiling on how far
// it may stray ACROSS that path. Deviation settles near force/spring: with the
// cloth forces below, a few centimetres of flutter.
#define SWEPT_HOME_SPRING 9.0f
#define SWEPT_HOME_MAX_DEV 0.30f
// ALONG the path, as a fraction of the node spacing. Must be < 0.5: both ends of
// a segment move, so 2x this is the most the gap can close, and anything >= 0.5
// lets neighbours swap places — a FOLD, which no distance constraint can undo.
#define SWEPT_ORDER_FRAC 0.45f
// The sheet TILES along the trail rather than stretching over it, so texel
// density stays constant however long the tail is, and it SCROLLS so the fibres
// flow. Metres per tile, and tiles per second OVER THE CLOTH — with the material
// UV that rate is exactly what it says, whatever the emitter is doing.
#define SWEPT_FLOW_TILE 1.10f
// Tiles per second over the cloth. 2.10 was bracketed on the flat RIBBON, where
// one tile is 1.10 m of a 3 m strip — under three tiles visible, so two a second
// crosses it quickly. A TUBE is longer and its texture wraps, so the same number
// reads as barely moving on it; the dial carries the difference rather than a
// second constant, but the base is raised so `swept_flow = 1` is already a flow
// rather than a drift.
#define SWEPT_FLOW_SPEED 3.60f
// Trails are tagged so a handle can be VALIDATED rather than trusted. Trail ids
// are recycled and the pool evicts by priority, so "our" id can silently become
// somebody else's entity — writing a thickness or a normal into that would
// corrupt an unrelated effect. With the tag an evicted strand is simply
// respawned, which makes eviction self-healing instead of fatal.
#define SWEPT_TAG_BASE 0x57540000 /* 'WT' */

typedef struct
{
    bool active;
    const Matrix *xf; // caller-owned; must outlive the handle
    VC_MaterialId matId;
    TrailPresetId kind;
    VFX_TrailSurface surface;
    bool hasSurface;
    TrailLayer layers[3]; // instance-owned: TrailEntity retains this pointer
    // Instance copy of the preset row. The renderer keeps a pointer to it for
    // the trail's whole life, so it must live in the pool, not in the shared
    // table (which a live tunable would otherwise edit for every trail at once).
    TrailRecipe recipe;
    TrailRecipe strandRecipe[SWEPT_STRANDS_MAX]; // per-strand recipe for multi-layer Xianxia trails
    float width;       // full width in metres, before the aspect cap
    float widthTarget; // 0..1, set by VFX_TrailSetWidth
    float widthLevel;  // what is actually drawn — ramps toward target
    float lifetime;    // tail memory, seconds
    int strandId[SWEPT_STRANDS_MAX];
    int strands;
    float sparkAcc;
    Vector3 normal; // the swing plane's normal (BLADE's fixedNormal)
    bool hasNormal;
    Vector3 lateralAxis; // `normal` with a CONTINUOUS sign (FILAMENT spread)
    bool hasLateral;
    // Slew-limited copy of lateralAxis, the one strand offsets are actually
    // built from (below). UpdateNormal SNAPS at inflections; applying the snap
    // directly whips each strand's tip across the bundle in one frame, over
    // the teleport threshold, so the trail cuts and restarts from a single
    // node over and over — perpetual stop-start facets ("fish bones" + "khựng").
    Vector3 lateralApplied;
    bool hasLateralApplied;
    bool wasFrozen;
    bool widthLogged;
} VC_SweptTrail;

static VC_SweptTrail s_swept[SWEPT_MAX];
static int s_sweptNextSerial = 0;
static bool s_sweptInit = false;
static Texture2D s_sweptBladeTex = {0}; // procedural streak sheet — the fallback
static Texture2D s_sweptHaloTex = {0};  // the SAME band with NO structure — glow pass
// Whichever of the two the dial selects. The layer table holds its ADDRESS, so
// swapping sheets is one assignment and takes effect on the next draw.
static Texture2D s_sweptBodyTex = {0};
// Registry-resolved sheet per preset, kept engine-owned (ResourceManager holds
// the texture; this is only a handle so a trail never owns a filename).
static Texture2D s_trailSheet[TRAIL_PRESET_COUNT] = {0};
// THE SAME FILAMENTS, SEAMLESS ACROSS u — for a swept TUBE.
//
// How much the ribbon behaves like cloth. BLADE is nearly a record (a sword's
// trail is struck, not draped); MAIN is silk; WISP is more controlled; and a
// BACKDROP stays broad, soft and close to the travelled path.
static ForceField s_sweptCloth[TRAIL_PRESET_COUNT];

// The dust's twinkle: three beats inside one life, so a mote pulses instead of
// fading flat. FLOAT_CURVE_MAX_STOPS is 8, which is exactly three peaks.
static SkillCurve s_sweptTwinkle;

static SkillCurve s_sweptWidthCurve[TRAIL_PRESET_COUNT];
static SkillCurve s_sweptAlphaCurve[TRAIL_PRESET_COUNT];

// Live-tunable: every one of these is a look decision, and the alternative to a
// tunable is a rebuild per guess (core/CLAUDE.md §5).
static float s_sweptWidthMul = 1.0f;  // x on the caller's width
static float s_sweptAspectMul = 1.0f; // x on the aspect cap (the 1:20 rule)
static float s_sweptSpread = 2.2f;    // x on the FILAMENT bundle's width
static float s_sweptSpark = 1.0f;     // x on the sparkle rate, 0 = none
static float s_sweptAlphaMul = 1.0f;  // x on the whole trail's opacity
// x on the flow rate. NEGATIVE by default, and that is the guide's rule, not a
// preference: "UV luôn chạy ngược chiều projectile" — the flow runs AGAINST the
// direction of travel, which is what reads as something being left behind rather
// than as a pattern being pushed along in front.
static float s_sweptFlow = -1.0f;
static float s_sweptSag = 1.0f;     // x on how much the ribbon sags
static float s_sweptCoreHot = 1.0f; // x on the white-hot head
// How much the swept trail OCCLUDES in the BLEND_ALPHA body pass. The layer
// stack above carries EMISSION weights (they sum as light); additive alone can
// only ADD, so over a bright destination it pushes toward white and the trail
// loses its hue — measured peak chroma 0.32 on a bright clear vs 0.61 on the
// night sky. This is the separately-authored coverage the body pass draws with
// instead (trail_system.h, TrailMaterialConfig::bodyOpacity).
//
// 1.0, and it is not "fully opaque": only layer 1 — the flow-sheet BODY layer —
// draws in the body pass at all (the halo and the hot core stay emission-only),
// and its coverage is still shaped by the sheet's own soft alpha, the width
// taper and the lifetime curve. 1.0 means "draw that layer at the alpha it was
// authored with", which is the whole point; anything less re-applies an
// emission weight as coverage, which is the bug this replaced. Measured peak
// chroma over a bright destination: 0.31 at 0.0 (the old behaviour), 0.40 at
// 0.55, 0.72 at 1.0 — against 0.61 over the night sky. Lower it per-effect for
// something that really is mostly glow (a spark wants 0).
static float s_sweptBodyOpacity = 1.0f;
// The procedural finite-streak sheet is the neutral default. The old authored
// `energy_flow.png` has a strong ornamental rhythm, so it is now opt-in only:
// it must be chosen intentionally by a look-dev dial or supplied per-instance
// through VFX_TrailSurface, never imposed on every element trail.
static float s_sweptTile = SWEPT_FLOW_TILE;
// Hold the shape still and let ONLY the flow move. The decisive instrument for
// "is the energy actually flowing": a moving shape with a moving texture and a
// moving shape with a painted-on one look exactly the same.
static float s_sweptFreeze = 0.0f;
// Uneven by design: evenly spaced strands of equal width read as a comb, no
// amount of colour fixes it, and the regularity is the thing the eye picks up.
static const float k_sweptSpread[SWEPT_STRANDS_MAX] = {-1.00f, -0.50f, 0.38f, 1.00f};

// ── The arithmetic, factored out so core/tests/swept_trail_test.c can mirror it ─

// Half-width allowed per metre the tip has travelled. THE RATIO IS THE POINT:
// a band's aspect against its OWN length is what decides whether it reads as a
// blade, a cloth or a thread — full width : travelled length is 1:20, 1:10 and
// 1:40 here (core/docs/LANDMINES.md, "Thickness is a ratio against the thing's
// OWN length"; the 1:20 blade figure is the one VFX_ComposeSweepSlash landed on).
// Half-width is half of that, hence 0.025 / 0.05 / 0.0125.
// ── THE MOTION TABLE ────────────────────────────────────────────────────────
// The simulation half of a preset's authoring, kept beside the recipe (the look
// half) but deliberately separate: these change for different reasons and are
// judged by different evidence — a headless number here, an eyeball there.
//
// This replaced five per-kind switch statements. Five switches over one enum is
// the same shape as the style tables this file exists to remove: adding a preset
// meant remembering all five, and a `default:` silently handed a new row some
// other preset's physics. A table cannot forget a column.
//
// aspectCap = false means the caller's width is used as-is. The swept presets
// cap width against the length the tip ACTUALLY travelled (see SweptTrail_HalfWidth
// and the "thickness is a ratio against the thing's OWN length" landmine); the
// two strand presets are authored at a fixed radius and must not be re-capped,
// which is exactly how they behaved as their own composer.
typedef struct {
    float aspectK;     // half-width : travelled length, when aspectCap
    bool  aspectCap;
    bool  cloth;       // build and attach a ForceField at all
    float sag;         // m/s^2 downward   \  cloth only — unread when !cloth
    float curl;        //                   |
    float drag;        // higher = stiffer  |
    float wind;        //                  /
    int   strands;     // before the tier gate
    // Whether s_sweptWidthCurve/s_sweptAlphaCurve carry stops for this preset.
    // ONLY the swept presets are authored with them; the strand presets shape
    // their width from the width ENVELOPE and their alpha from the sheet. This
    // is a flag rather than "just index the array" because an unpopulated
    // FloatCurve evaluates to ZERO, which silently collapses the strip to no
    // width and no alpha — the trail is still simulated, still has history and
    // still reports a healthy thickness, and draws nothing at all. That cost a
    // full bisection to find.
    bool  curves;
    // Whether the `swept_*` tuning knobs apply to this preset. A unified
    // composer inherits one family's GLOBAL multipliers, and applying them to a
    // family that never had them is the §1 bug wearing different clothes: a
    // stale `swept_width = 3.0` in tuning.cfg silently tripled the strand
    // presets' quad (0.45 m -> 1.35 m) and read as "the new composer got the
    // shape wrong". A global knob in a shared composer MUST name who it applies
    // to.
    bool  sweptKnobs;
    float sampleHz;
    float idleSpeed;
    float teleportSpeed;
    bool  smoothSpline;
    TrailWidthEnvelopeType widthEnvelope;
} TrailMotion;

static const TrailMotion k_trailMotion[TRAIL_PRESET_COUNT] = {
    // aspectK 0.055 (1:9 width:length), was 0.025 (the old 1:20). At 1:20 a
    // blade could not be broad however wide the caller asked: a 6 m sweep
    // capped the half-width at 0.15 m, so every larger value collapsed to the
    // same hairline and the width argument stopped meaning anything above it.
    // Measured, not guessed — at the bench's own 0.1 m call the cap never binds
    // and this changes nothing on screen; it raises a CEILING. Still tighter
    // than MAIN (0.0715) and BACKDROP (0.1): a blade is struck, not draped.
    [TRAIL_PRESET_BLADE]    = {0.0550f, true, true, 0.70f, 0.30f, 5.0f, 0.55f, 2, true, true,
                               SWEPT_SAMPLE_HZ, SWEPT_IDLE_SPEED, SWEPT_TELEPORT_SPEED,
                               true, TRAIL_WIDTH_ENVELOPE_TAPER_BOTH},
    [TRAIL_PRESET_MAIN]     = {0.0715f, true, true, 2.60f, 0.55f, 1.9f, 1.70f, 1, true, true,
                               SWEPT_SAMPLE_HZ, SWEPT_IDLE_SPEED, SWEPT_TELEPORT_SPEED,
                               true, TRAIL_WIDTH_ENVELOPE_TAPER_BOTH},
    [TRAIL_PRESET_WISP]     = {0.0125f, true, true, 0.90f, 0.40f, 3.0f, 1.10f, 2, true, true,
                               SWEPT_SAMPLE_HZ, SWEPT_IDLE_SPEED, SWEPT_TELEPORT_SPEED,
                               true, TRAIL_WIDTH_ENVELOPE_TAPER_BOTH},
    [TRAIL_PRESET_BACKDROP] = {0.1000f, true, true, 1.35f, 0.28f, 4.4f, 0.75f, 1, true, true,
                               SWEPT_SAMPLE_HZ, SWEPT_IDLE_SPEED, SWEPT_TELEPORT_SPEED,
                               true, TRAIL_WIDTH_ENVELOPE_TAPER_TAIL},
    // The two strand presets ran as plain followers with no cloth: their motion
    // is the wave field in the fragment stage, and adding a force field on top
    // fought it. Slower sample clock and a lower idle threshold than the swept
    // presets, exactly as they were authored.
    [TRAIL_PRESET_ENERGY]   = {0.0f, false, false, 0, 0, 0, 0, 1, false, false,
                               30.0f, 0.05f, 25.0f,
                               false, TRAIL_WIDTH_ENVELOPE_ENERGY_BLADE},
    [TRAIL_PRESET_SMOKE]    = {0.0f, false, false, 0, 0, 0, 0, 1, false, false,
                               30.0f, 0.05f, 25.0f,
                               false, TRAIL_WIDTH_ENVELOPE_SMOKE_WIDEN},
    // MAGIC is SMOKE's MOTION, byte for byte — same clock, same idle
    // threshold, same widening envelope. Copied deliberately rather than
    // retuned: the request was "the same plume, glowing", and motion is not
    // where glowing lives. Any difference here would make the two impossible
    // to compare on the bench, which is the only way to judge whether the
    // emission changes alone did the job.
    [TRAIL_PRESET_MAGIC]    = {0.0f, false, false, 0, 0, 0, 0, 1, false, false,
                               30.0f, 0.05f, 25.0f,
                               false, TRAIL_WIDTH_ENVELOPE_SMOKE_WIDEN},
    [TRAIL_PRESET_WATER]    = {0.0600f, true, true, 0.35f, 0.18f, 4.2f, 0.75f, 1, false, true,
                               SWEPT_SAMPLE_HZ, SWEPT_IDLE_SPEED, SWEPT_TELEPORT_SPEED,
                               true, TRAIL_WIDTH_ENVELOPE_TAPER_BOTH},
    [TRAIL_PRESET_SWORD_COMET] = {0.0f, false, false, 0, 0, 0, 0, 3, false, false,
                               SWEPT_SAMPLE_HZ, 0.05f, 25.0f,
                               true, TRAIL_WIDTH_ENVELOPE_ENERGY_BLADE},
    [TRAIL_PRESET_SILK]        = {0.0f, false, false, 0, 0, 0, 0, 3, false, false,
                               SWEPT_SAMPLE_HZ, 0.05f, 25.0f,
                               true, TRAIL_WIDTH_ENVELOPE_TAPER_TAIL},
    [TRAIL_PRESET_WOOD_SPIRAL] = {0.0f, false, false, 0, 0, 0, 0, 4, false, false,
                               SWEPT_SAMPLE_HZ, 0.05f, 25.0f,
                               true, TRAIL_WIDTH_ENVELOPE_ENERGY_BLADE},
    [TRAIL_PRESET_LIGHTNING]   = {0.0f, false, false, 0, 0, 0, 0, 4, false, false,
                               SWEPT_SAMPLE_HZ, 0.05f, 45.0f,
                               false, TRAIL_WIDTH_ENVELOPE_UNIFORM},
    [TRAIL_PRESET_FIRE_JET]    = {0.0f, false, false, 0, 0, 0, 0, 2, false, false,
                               SWEPT_SAMPLE_HZ, 0.05f, 25.0f,
                               true, TRAIL_WIDTH_ENVELOPE_SMOKE_WIDEN},
    [TRAIL_PRESET_DRAGON]      = {0.0f, false, false, 0, 0, 0, 0, 2, false, false,
                               SWEPT_SAMPLE_HZ, 0.05f, 25.0f,
                               true, TRAIL_WIDTH_ENVELOPE_ENERGY_BLADE},
    [TRAIL_PRESET_INK]         = {0.0f, false, false, 0, 0, 0, 0, 1, false, false,
                               SWEPT_SAMPLE_HZ, 0.05f, 25.0f,
                               true, TRAIL_WIDTH_ENVELOPE_TAPER_TAIL},
    [TRAIL_PRESET_TALISMAN]    = {0.0f, false, false, 0, 0, 0, 0, 1, false, false,
                               SWEPT_SAMPLE_HZ, 0.05f, 25.0f,
                               true, TRAIL_WIDTH_ENVELOPE_UNIFORM},
    [TRAIL_PRESET_ICE_SHARD]   = {0.0f, false, false, 0, 0, 0, 0, 2, false, false,
                               SWEPT_SAMPLE_HZ, 0.05f, 25.0f,
                               true, TRAIL_WIDTH_ENVELOPE_ENERGY_BLADE},
    [TRAIL_PRESET_WIND_BLADE]  = {0.0f, false, false, 0, 0, 0, 0, 4, false, false,
                               SWEPT_SAMPLE_HZ, 0.05f, 25.0f,
                               true, TRAIL_WIDTH_ENVELOPE_ENERGY_BLADE},
    [TRAIL_PRESET_CROSS_BEAM]  = {0.0f, false, false, 0, 0, 0, 0, 2, false, false,
                               SWEPT_SAMPLE_HZ, 0.05f, 25.0f,
                               true, TRAIL_WIDTH_ENVELOPE_UNIFORM},
    [TRAIL_PRESET_DEMONIC]     = {0.0f, false, false, 0, 0, 0, 0, 3, false, false,
                               SWEPT_SAMPLE_HZ, 0.05f, 25.0f,
                               true, TRAIL_WIDTH_ENVELOPE_SMOKE_WIDEN},
    [TRAIL_PRESET_TAIJI]       = {0.0f, false, false, 0, 0, 0, 0, 3, false, false,
                               SWEPT_SAMPLE_HZ, 0.05f, 25.0f,
                               true, TRAIL_WIDTH_ENVELOPE_ENERGY_BLADE},
    [TRAIL_PRESET_GALAXY]      = {0.0f, false, false, 0, 0, 0, 0, 2, false, false,
                               SWEPT_SAMPLE_HZ, 0.05f, 25.0f,
                               true, TRAIL_WIDTH_ENVELOPE_ENERGY_BLADE},
};

static const TrailMotion *TrailMotionOf(TrailPresetId p)
{
    if (p < 0 || p >= TRAIL_PRESET_COUNT) p = TRAIL_PRESET_BLADE;
    return &k_trailMotion[p];
}

static float SweptTrail_AspectK(TrailPresetId kind)
{
    return TrailMotionOf(kind)->aspectK;
}

// The caller's width is a CEILING, not a value. Below the speed at which the
// requested width is in proportion, the travelled length wins — which is the
// whole fix for the classic failure this DoD names: on a hard turn the tail
// shortens, and a band that keeps its width through that becomes a blob.
static float SweptTrail_HalfWidth(float widthMetres, float level01,
                                  float travelLen, TrailPresetId kind)
{
    // A preset authored at a fixed radius uses that radius AS the half-width —
    // the strand presets size their quad so the waves have room to swing inside
    // it, and halving it (the swept convention, where the caller passes a full
    // width) shrinks the room the effect lives in.
    float want = TrailMotionOf(kind)->aspectCap ? widthMetres * 0.5f * level01
                                                : widthMetres * level01;
    if (want < 0.0f)
        want = 0.0f;
    // A preset authored at a fixed radius is NOT re-capped. The strand presets
    // size their quad so the waves have room to swing inside it — that width is
    // the effect, not a ceiling — and running them through the aspect rule with
    // an aspectK of 0 collapses the half-width to zero and renders nothing,
    // which on screen is indistinguishable from a broken shader.
    if (!TrailMotionOf(kind)->aspectCap)
        return want;
    float cap = travelLen * SweptTrail_AspectK(kind) * s_sweptAspectMul;
    return (cap < want) ? cap : want;
}

// How much the ribbon behaves like cloth. BLADE is nearly a record (a sword's
// trail is struck, not draped); RIBBON is silk and is allowed to sag, lag and
// overshoot; FILAMENT sits between.
// Higher drag = the node settles faster = stiffer. Low drag is what lets the
// tail keep travelling after the head has stopped.
static float SweptTrail_Sag(TrailPresetId kind) { return TrailMotionOf(kind)->sag; }
static float SweptTrail_Drag(TrailPresetId kind) { return TrailMotionOf(kind)->drag; }
static float SweptTrail_Wind(TrailPresetId kind) { return TrailMotionOf(kind)->wind; }

static int SweptTrail_StrandCount(TrailPresetId kind, bool lowTier)
{
    return lowTier ? 1 : TrailMotionOf(kind)->strands;
}

// Tail memory in seconds → nodes. The arithmetic moved to vc_common.inl when the
// volume trail became its second caller; the sample rate is still this file's.
// Nodes the tail window holds. MUST use the preset's OWN sample rate: sizing a
// 30 Hz trail's window with the 60 Hz constant keeps twice the intended history,
// which stretches the along-trail coordinate the tail fade is measured in and
// ends the strip on a hard square cut instead of a taper.
static int SweptTrail_MaxNodesFor(TrailPresetId kind, float lifetime)
{
    return VC_TrailNodesForLifetime(lifetime, TrailMotionOf(kind)->sampleHz);
}

// ── Shared authored state ────────────────────────────────────────────────────

// The trail's sheet — guide §3 "TEXTURE AND UV", which the first version simply
// did not have. It was a plain symmetric falloff: one soft band, no interior, so
// the strip could only ever be a smooth gradient. Every trail on the reference
// sheet has FIBRES running along it, and that interior structure is most of what
// separates "energy" from "a painted stroke".
//
// Two properties are load-bearing:
//   - SEAMLESS along v. The sheet is tiled and scrolled, so every term in v must
//     have an INTEGER period or the wrap shows as a repeating seam travelling
//     down the trail ("harsh edges and tiling textures", guide's mistake list).
//   - Nothing high-frequency ACROSS u. A band a few pixels wide cannot resolve
//     it, and unresolvable detail comes back as dashes (LANDMINES, 29/07).
// WHY STREAKS AND NOT LANES (owner, 29/07, and this is the exact diagnosis):
// "nó giống với việc bạn lôi 1 đồ thị hình sin đi, chứ ko phải dao động lên
// xuống của dây, tức texture này ko hợp" — it looks like a sine GRAPH being
// dragged along, not a cord oscillating.
//
// He was describing the maths precisely. The first sheet drew six CONTINUOUS
// lanes, `c = lane[f] + wob[f] * sin(2*PI*cyc[f]*v + phase[f])`, each running
// the full height of the sheet. Scrolling v then translates a rigid pattern:
// every feature is present at every moment, nothing begins, nothing ends, and
// the eye — which reads motion from things APPEARING and VANISHING far more
// readily than from a rigid shape sliding — calls it static. Three additive
// passes of that same rigid pattern at different scroll rates only made it
// worse: their sum is flatter than any one of them, which is why no scroll
// speed from 1.3 to 3.6 looked like it was moving.
//
// Energy flow is FINITE STREAKS. Each one occupies a bounded stretch of v with
// soft ends, so as the sheet scrolls a filament slides into view, brightens,
// stretches past and fades — motion the eye gets for free from the envelope,
// independent of the scroll rate.
#define SWEPT_STREAKS 16

static float SweptTrail_BandProfile(float u)
{
    float d = fabsf(u - 0.5f) * 2.0f; // 0 at the centre line, 1 at the edges
    float a = 1.0f - d * d;
    if (a < 0.0f)
        a = 0.0f;
    return powf(a, 1.35f); // soft shoulders, no hard rim
}

static void SweptTrail_BuildBladeMask(void)
{
    const int W = 128, H = 256; // H carries the streaks; must be seamless
    // One row per streak: where it sits across the band, where its middle sits
    // along it, its HALF-length in v, how tight it is across u, how bright, and
    // how far it drifts across the band over its own length (a streak that runs
    // dead straight down v reads as a printed line; a slight drift reads as
    // something being carried).
    //
    // Deliberately uneven in every column — evenly spaced streaks of equal
    // length and width resolve into a comb, which is the same failure the
    // filament spread had.
    static const float st_u[SWEPT_STREAKS] = {
        0.50f, 0.42f, 0.60f, 0.53f, 0.38f, 0.64f, 0.47f, 0.57f,
        0.35f, 0.50f, 0.62f, 0.44f, 0.55f, 0.40f, 0.66f, 0.48f};
    static const float st_v[SWEPT_STREAKS] = {
        0.05f, 0.19f, 0.13f, 0.31f, 0.40f, 0.36f, 0.52f, 0.61f,
        0.58f, 0.72f, 0.79f, 0.85f, 0.93f, 0.97f, 0.66f, 0.24f};
    static const float st_len[SWEPT_STREAKS] = {
        0.16f, 0.11f, 0.13f, 0.19f, 0.09f, 0.14f, 0.17f, 0.10f,
        0.12f, 0.20f, 0.11f, 0.15f, 0.12f, 0.10f, 0.08f, 0.09f};
    static const float st_wide[SWEPT_STREAKS] = {
        0.045f, 0.035f, 0.050f, 0.040f, 0.030f, 0.055f, 0.038f, 0.032f,
        0.048f, 0.042f, 0.036f, 0.052f, 0.034f, 0.044f, 0.030f, 0.028f};
    static const float st_amp[SWEPT_STREAKS] = {
        1.00f, 0.72f, 0.66f, 0.90f, 0.55f, 0.60f, 0.85f, 0.62f,
        0.48f, 0.95f, 0.58f, 0.68f, 0.74f, 0.50f, 0.44f, 0.52f};
    static const float st_slant[SWEPT_STREAKS] = {
        0.05f, -0.04f, 0.06f, -0.07f, 0.03f, -0.05f, 0.06f, -0.03f,
        0.05f, -0.06f, 0.04f, -0.05f, 0.03f, -0.04f, 0.05f, -0.03f};

    Image img = GenImageColor(W, H, BLANK);
    Image halo = GenImageColor(W, H, BLANK);
    for (int y = 0; y < H; y++)
    {
        float v = ((float)y + 0.5f) / (float)H;
        for (int x = 0; x < W; x++)
        {
            float u = ((float)x + 0.5f) / (float)W;
            // A dim base band so the fibres sit INSIDE something, rather than
            // floating as separate wires.
            float base = SweptTrail_BandProfile(u);
            float a = 0.30f * base;
            // Streaks are damped by the band profile SQUARED, so they live in the
            // middle of the strip and are gone well before its edge. A streak
            // drifts across u as it travels down v; near the edge that drift
            // modulates the alpha of the silhouette itself, and the band comes out
            // SCALLOPED — a regular sawtooth that reads as the ribbon being cut
            // into segments (owner's recording, 29/07). Damping is cheaper than
            // moving the streaks, and it keeps them free to drift in the middle
            // where the drift is the whole point.
            for (int f = 0; f < SWEPT_STREAKS; f++)
            {
                // CIRCULAR distance along v. The sheet is tiled and scrolled, so
                // a streak whose middle sits near v = 0 has to reach round to
                // v = 1 or the wrap shows as a seam travelling down the trail
                // ("harsh edges and tiling textures", the guide's mistake list).
                // Wrapping the distance is what makes the finite envelope legal
                // here at all — the old lanes bought seamlessness with integer
                // periods, which is exactly what forced them to be continuous.
                float dv = v - st_v[f];
                dv -= floorf(dv + 0.5f); // into [-0.5, 0.5)
                float t = dv / st_len[f];
                if (t <= -1.0f || t >= 1.0f)
                    continue;
                // Raised cosine: zero VALUE and zero SLOPE at both ends, so a
                // streak fades in and out instead of switching on at a hard edge.
                float env = 0.5f * (1.0f + cosf(PI * t));
                float c = st_u[f] + st_slant[f] * t;
                float d = (u - c) / st_wide[f];
                a += st_amp[f] * expf(-d * d) * env * base * base;
            }
            a = a < 0.0f ? 0.0f : (a > 1.0f ? 1.0f : a);
            ImageDrawPixel(&img, x, y, (Color){255, 255, 255, (unsigned char)(a * 255.0f)});

            // THE HALO SHEET: the same band with NO fibres at all.
            //
            // This is a lesson already written down in vc_sweep_slash.inl and
            // repeated here anyway: "the halo must not carry the rim". The glow
            // pass is 2.6x wider than the body, so any structure in its sheet is
            // thrown 2.6x further out — the fibre wander that is invisible at the
            // body's edge becomes long spikes at the halo's. A halo exists to put
            // light BEHIND the ribbon, not to be a second silhouette.
            float h = base * (0.90f + 0.10f * sinf(v * 2.0f * PI));
            h = h < 0.0f ? 0.0f : (h > 1.0f ? 1.0f : h);
            ImageDrawPixel(&halo, x, y, (Color){255, 255, 255, (unsigned char)(h * 255.0f)});
        }
    }
    s_sweptBladeTex = LoadTextureFromImage(img);
    s_sweptHaloTex = LoadTextureFromImage(halo);
    UnloadImage(img);
    UnloadImage(halo);
    if (s_sweptHaloTex.id != 0)
    {
        SetTextureFilter(s_sweptHaloTex, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(s_sweptHaloTex, TEXTURE_WRAP_REPEAT);
    }
    if (s_sweptBladeTex.id != 0)
    {
        SetTextureFilter(s_sweptBladeTex, TEXTURE_FILTER_BILINEAR);
        // REPEAT, not CLAMP: the sheet is TILED along the trail and scrolled, so
        // it must wrap. Harmless across u because the profile is zero at both
        // edges.
        SetTextureWrap(s_sweptBladeTex, TEXTURE_WRAP_REPEAT);
    }
}

// ── Sheet note: composition owns no filename ───────────────────────────────
//
// A legacy path here rebuilt a ribbon sheet from `energy_flow.png` by cropping
// and rotating it (it is authored sideways, and only its middle 40% carries
// anything). It was DELETED 10/08/2026, and not because the technique was
// wrong: it had been migrated to read whatever `VFX_SURFACE_ENERGY_RIBBON`
// holds, which is now `energy_wisp.png` — a different image, 512x512 and
// tiling, owned by the strand presets. So every crop constant was being applied
// to a sheet it did not describe, behind a `swept_sheet` knob that defaulted
// off. A branch nothing ships, measured against an asset it no longer loads, is
// not a fallback — it is a trap for the next reader.
//
// If that sheet is wanted back, register it as its own surface profile in
// `assets/vfx_surface_profiles.json` (channel grammar per assets/TEXTURE_PACKING.md)
// and point a preset's `recipe.surface` at it. Composition never owns a path.

static void SweptTrail_InitShared(void)
{
    if (s_sweptInit)
        return;

    SweptTrail_BuildBladeMask();

    FloatCurve_AddStop(&s_sweptTwinkle, 0.00f, 0.00f);
    FloatCurve_AddStop(&s_sweptTwinkle, 0.10f, 1.00f);
    FloatCurve_AddStop(&s_sweptTwinkle, 0.28f, 0.25f);
    FloatCurve_AddStop(&s_sweptTwinkle, 0.46f, 0.95f);
    FloatCurve_AddStop(&s_sweptTwinkle, 0.62f, 0.18f);
    FloatCurve_AddStop(&s_sweptTwinkle, 0.80f, 0.70f);
    FloatCurve_AddStop(&s_sweptTwinkle, 1.00f, 0.00f);

    // sag (m/s^2 down) · curl (the swirling air) · drag (how fast it settles).
    // Meter scale: real gravity is 9.81, so 2.6 is cloth that clearly has weight
    // without falling like a rock.
    // RETUNED 29/07 after the owner's "like grabbing a snake by the head and
    // swinging it". The first numbers let the forces DRIVE the shape: curl noise
    // accumulated over a node's whole life against nothing but a
    // distance-to-neighbour constraint, so the chain wandered wherever the air
    // took it and stopped reading as the trail OF anything. Cloth flutters
    // AROUND the path it was dragged along; it does not leave it. These are a
    // perturbation — see `nodeHomeSpring` in core/trail_system.c, which is what
    // actually bounds the deviation.
    // BLADE, MAIN, WISP, BACKDROP. A backdrop does not become a second main
    // tail: it settles quickly and only supplies soft mass behind the shape.
    static const float sag[4] = {0.40f, 0.95f, 0.55f, 0.65f};
    static const float curl[4] = {0.30f, 0.55f, 0.40f, 0.28f};
    static const float drag[4] = {5.50f, 3.40f, 4.20f, 5.10f};
    for (int st = 0; st < TRAIL_PRESET_COUNT; st++)
    {
        float s = (st < 4) ? sag[st] : k_trailMotion[st].sag;
        float c = (st < 4) ? curl[st] : k_trailMotion[st].curl;
        float d = (st < 4) ? drag[st] : k_trailMotion[st].drag;
        if (st >= 4 && !k_trailMotion[st].cloth) continue;
        ForceField_AddLayer(&s_sweptCloth[st], (ForceLayer){
                                                   .type = FORCE_GRAVITY_DIR,
                                                   .direction = {0.0f, -1.0f, 0.0f},
                                                   .strength = s,
                                               });
        ForceField_AddLayer(&s_sweptCloth[st], (ForceLayer){
                                                   .type = FORCE_NOISE_CURL,
                                                   .strength = c,
                                                   .noiseScale = 0.95f, // finer eddies: a flutter, not a swing
                                                   .noiseSpeed = 0.45f, // the air itself moves, slowly
                                               });
        // Drag is what makes the tail LAG rather than snap: it is the difference
        // between a node that keeps its momentum and one that is glued to the path.
        ForceField_AddLayer(&s_sweptCloth[st], (ForceLayer){
                                                   .type = FORCE_DRAG,
                                                   .strength = d,
                                               });
    }

    // Width along the strip. segRatio 1 = the HEAD (the newest node, where the
    // weapon is now); 0 = the tail. Derived, not guessed: the FOLLOWER draw path
    // walks h = 0..drawCount-1 with segRatio = 1 - h/(drawCount-1) and
    // GetHistoryNodeIndex maps i = historyCount-1 to historyHead
    // (trail_system.c:928 and :111).
    //
    // A blade trail is anchored at the head and dissipates behind it, so unlike
    // a free-flying element it is NOT a symmetric lens — it is full at the head
    // and pointed at the tail. The small step down in the last 6% keeps the
    // leading end from being a flat cap, which on a short strip is the flat base
    // of a triangle (core/docs/LANDMINES.md).
    // WIDTH OVER LENGTH — a LENS, per the guide's own diagram: thin at the head,
    // widest in the body, thin at the tail. The first version held 0.74 at the
    // head, which draws a band that simply STOPS: the owner's capture shows a
    // flat vertical edge where the trail ends, and "no taper" is item three on
    // the guide's list of common mistakes. A trail is emitted at a point, so its
    // newest end is a needle, not a wall.
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_BLADE], 0.00f, 0.00f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_BLADE], 0.25f, 0.55f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_BLADE], 0.60f, 1.00f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_BLADE], 0.88f, 0.72f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_BLADE], 1.00f, 0.18f);

    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_MAIN], 0.00f, 0.00f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_MAIN], 0.30f, 0.70f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_MAIN], 0.62f, 1.00f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_MAIN], 0.90f, 0.78f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_MAIN], 1.00f, 0.22f);

    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_WISP], 0.00f, 0.00f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_WISP], 0.22f, 0.78f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_WISP], 0.85f, 1.00f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_WISP], 1.00f, 0.20f);

    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_BACKDROP], 0.00f, 0.00f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_BACKDROP], 0.25f, 0.65f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_BACKDROP], 0.55f, 0.95f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_BACKDROP], 0.82f, 1.00f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_BACKDROP], 0.94f, 0.65f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_BACKDROP], 0.98f, 0.30f);
    FloatCurve_AddStop(&s_sweptWidthCurve[TRAIL_PRESET_BACKDROP], 1.00f, 0.00f);

    // Brightness rides toward the head, and — the rule that is not taste — the
    // tail's alpha must fall at least as fast as its width, or the last stretch
    // is sub-pixel while still visible and breaks into dashes (LANDMINES 29/07).
    FloatCurve_AddStop(&s_sweptAlphaCurve[TRAIL_PRESET_BLADE], 0.00f, 0.00f);
    FloatCurve_AddStop(&s_sweptAlphaCurve[TRAIL_PRESET_BLADE], 0.25f, 0.32f);
    FloatCurve_AddStop(&s_sweptAlphaCurve[TRAIL_PRESET_BLADE], 0.70f, 0.82f);
    FloatCurve_AddStop(&s_sweptAlphaCurve[TRAIL_PRESET_BLADE], 1.00f, 1.00f);

    FloatCurve_AddStop(&s_sweptAlphaCurve[TRAIL_PRESET_MAIN], 0.00f, 0.00f);
    FloatCurve_AddStop(&s_sweptAlphaCurve[TRAIL_PRESET_MAIN], 0.30f, 0.62f);
    FloatCurve_AddStop(&s_sweptAlphaCurve[TRAIL_PRESET_MAIN], 1.00f, 1.00f);

    FloatCurve_AddStop(&s_sweptAlphaCurve[TRAIL_PRESET_WISP], 0.00f, 0.00f);
    FloatCurve_AddStop(&s_sweptAlphaCurve[TRAIL_PRESET_WISP], 0.25f, 0.62f);
    FloatCurve_AddStop(&s_sweptAlphaCurve[TRAIL_PRESET_WISP], 1.00f, 0.90f);

    FloatCurve_AddStop(&s_sweptAlphaCurve[TRAIL_PRESET_BACKDROP], 0.00f, 0.00f);
    FloatCurve_AddStop(&s_sweptAlphaCurve[TRAIL_PRESET_BACKDROP], 0.25f, 0.45f);
    FloatCurve_AddStop(&s_sweptAlphaCurve[TRAIL_PRESET_BACKDROP], 0.65f, 0.85f);
    FloatCurve_AddStop(&s_sweptAlphaCurve[TRAIL_PRESET_BACKDROP], 1.00f, 1.00f);

    // Lazily, never from a subsystem Init — Tuning_Init runs after those and an
    // early registration silently keeps the default (core/docs/LANDMINES.md).
    // Nine, down from seventeen. `swept_lag`, `swept_minpx`, `swept_core`,
    // `swept_blade_flat` and `swept_camfacing` were all instruments for the
    // dashing, and the dashing was the ribbon FOLDING — fixed at the source, so
    // the instruments for it are dead weight. `swept_wind` and `swept_uvlog`
    // went with the hand-rolled simulation and the hand-rolled UV.
    Tuning_RegisterFloat("swept_width", &s_sweptWidthMul, 1.0f);
    Tuning_RegisterFloat("swept_aspect", &s_sweptAspectMul, 1.0f);
    Tuning_RegisterFloat("swept_spread", &s_sweptSpread, 2.2f);
    Tuning_RegisterFloat("swept_spark", &s_sweptSpark, 1.0f);
    Tuning_RegisterFloat("swept_alpha", &s_sweptAlphaMul, 1.0f);
    Tuning_RegisterFloat("swept_flow", &s_sweptFlow, -1.0f);
    Tuning_RegisterFloat("swept_sag", &s_sweptSag, 1.0f);
    Tuning_RegisterFloat("swept_corehot", &s_sweptCoreHot, 1.0f);
    Tuning_RegisterFloat("swept_body", &s_sweptBodyOpacity, 1.0f);
    Tuning_RegisterFloat("swept_tile", &s_sweptTile, SWEPT_FLOW_TILE);
    Tuning_RegisterFloat("swept_freeze", &s_sweptFreeze, 0.0f);
    s_sweptInit = true;
}
// ── The layer stack ─────────────────────────────────────────────────────────
//
// What makes a trail read as beautiful, from the owner's reference sheet: every
// trail on it is FOUR LAYERS — a wide soft glow, a textured body, a hot near-
// white core, and sparkle points along the way. A single strip with a mask is a
// line, however good the mask is.
//
// The ratios are VFX_ComposeSweepSlash's, the one multi-pass effect in the tree
// that has never been objected to. 1.55 for the halo, not the 2.6 this shipped
// with: the halo multiplies a width that is itself earned from the path length,
// so on a 6 m ribbon 2.6x meant a band over two metres across, and additive
// light that wide through E1's bloom stops being a glow behind the ribbon and
// becomes a coarse slab around it.
//
// ONLY THE BODY IS TEXTURED, and this is the rule, not a preference: three
// additive copies of the same quasi-periodic pattern at three phases SUM TO
// SOMETHING FLAT — averaging shifted copies of a pattern is how you remove it —
// and the wider layers throw the sheet's edge detail outward as spikes. The halo
// and the core are lit SHAPES.
//
// Not const: `swept_corehot` scales the core's alpha per frame, and the body's
// texture pointer follows the sheet dial.
// THE ALPHA BUDGET, and it is arithmetic, not taste. These layers are ADDITIVE
// and they overlap: the core sits inside the body, which sits inside the halo,
// so what the frame buffer sees is their SUM. The first version summed to 2.01
// at the head and 1.85 wherever body and core overlap — where 1.00 is already
// full white. Every texel in that region clipped, so the sheet's filaments were
// mathematically unrecoverable however good the sheet was.
//
// That was true of the hand-rolled version too, and it went unnoticed for a
// reason worth writing down: the ribbon was FOLDING, and the fold carved dark
// notches across the band. Those notches were read as detail. Fixing the fold
// removed the only structure that was surviving the clipping, which is why "it
// works now" and "it is blown out" arrived in the same frame.
//
// The budget: BELOW 1.0 along the body, so the texture survives, and over it only
// at the head, which is the one place a trail is supposed to blow out.
//
// HALVED AGAIN after the owner ran it: 0.14/0.62/0.55 summed to 0.86 through the
// body — under 1.0 by the arithmetic — and still burned out on screen, and
// `swept_alpha = 0.5` was what looked right. The arithmetic was not wrong, the
// CEILING was: E1's streak bloom lifts anything near the threshold, so the
// effective saturation point is well under 1.0 and a "safe" 0.86 is not safe at
// all. These are the owner's 0.5 folded in, so the default ships correct instead
// of relying on a tuning.cfg override.
static const TrailLayer k_sweptLayers[TRAIL_PRESET_COUNT][3] = {
    [TRAIL_PRESET_BLADE] = {
        {.widthMul = 1.30f, .alphaMul = 0.07f, .whiten = 0.00f, .scrollMul = 0.50f, .headAlphaPow = 0.0f, .texture = NULL},
        {.widthMul = 1.00f, .alphaMul = 0.28f, .whiten = 0.06f, .scrollMul = 1.05f, .headAlphaPow = 0.0f, .texture = NULL},
        {.widthMul = 0.20f, .alphaMul = 0.22f, .whiten = 0.18f, .scrollMul = 1.60f, .headAlphaPow = 3.4f, .texture = NULL},
    },
    [TRAIL_PRESET_MAIN] = {
        {.widthMul = 1.55f, .alphaMul = 0.10f, .whiten = 0.00f, .scrollMul = 0.50f, .headAlphaPow = 0.0f, .texture = NULL},
        {.widthMul = 1.00f, .alphaMul = 0.36f, .whiten = 0.06f, .scrollMul = 1.05f, .headAlphaPow = 0.0f, .texture = NULL},
        {.widthMul = 0.26f, .alphaMul = 0.30f, .whiten = 0.20f, .scrollMul = 1.60f, .headAlphaPow = 3.4f, .texture = NULL},
    },
    [TRAIL_PRESET_WISP] = {
        {.widthMul = 1.30f, .alphaMul = 0.035f, .whiten = 0.00f, .scrollMul = 0.55f, .headAlphaPow = 0.0f, .texture = NULL},
        {.widthMul = 1.00f, .alphaMul = 0.19f, .whiten = 0.04f, .scrollMul = 1.10f, .headAlphaPow = 0.0f, .texture = NULL},
        // A wisp has a CONTINUOUS inner core. It is thinner and dimmer than
        // MAIN, but never gated by a head-only exponent or broken texture.
        {.widthMul = 0.18f, .alphaMul = 0.17f, .whiten = 0.12f, .scrollMul = 1.35f, .headAlphaPow = 0.0f, .texture = NULL},
    },
    // BACKDROP sits BEHIND another trail, with a wide body and smooth emission
    [TRAIL_PRESET_BACKDROP] = {
        {.widthMul = 1.45f, .alphaMul = 0.09f, .whiten = 0.00f, .scrollMul = 0.45f, .headAlphaPow = 0.0f, .texture = NULL},
        {.widthMul = 1.00f, .alphaMul = 0.22f, .whiten = 0.02f, .scrollMul = 0.85f, .headAlphaPow = 0.0f, .texture = NULL},
        {0},
    },
    // The strand presets are ONE quad: their waves swing inside it and the edge
    // mask is the silhouette, so there is no wider halo to stack.
    [TRAIL_PRESET_ENERGY] = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_SMOKE]  = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_MAGIC]  = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_WATER]  = {
        {.widthMul = 1.32f, .alphaMul = 0.08f, .whiten = 0.00f, .scrollMul = 0.42f, .headAlphaPow = 0.0f, .texture = NULL},
        {.widthMul = 1.00f, .alphaMul = 0.42f, .whiten = 0.00f, .scrollMul = 0.86f, .headAlphaPow = 0.0f, .texture = NULL},
        {.widthMul = 0.18f, .alphaMul = 0.12f, .whiten = 0.04f, .scrollMul = 1.25f, .headAlphaPow = 3.8f, .texture = NULL},
    },
    [TRAIL_PRESET_SWORD_COMET] = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_SILK]        = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_WOOD_SPIRAL] = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_LIGHTNING]   = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_FIRE_JET]    = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_DRAGON]      = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_INK]         = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_TALISMAN]    = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_ICE_SHARD]   = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_WIND_BLADE]  = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_CROSS_BEAM]  = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_DEMONIC]     = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_TAIJI]       = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
    [TRAIL_PRESET_GALAXY]      = {{.widthMul = 1.0f, .alphaMul = 1.0f, .scrollMul = 1.0f, .texture = NULL}, {0}, {0}},
};

// ── THE RECIPE TABLE — what each preset LOOKS like ──────────────────────────
//
// This is the whole point of the file. Six trails, one struct, no branches: what
// used to be `VFX_RIBBON_*` in one style table and `VFX_STRAND_*` in another,
// backed by two hand-written shader modes, is now six rows read by one formula.
//
// The two families differ in exactly two fields — `topology` and whether they
// carry deform layers — and that difference is real rather than incidental: a
// swept ribbon gets its shape from CLOTH (CPU nodes moving in a force field)
// and wears a painted sheet, while a strand trail is geometrically a straight
// strip whose shape is entirely the wave field in UV. SUMMED warps one
// coordinate; PARALLEL gives each wave layer its own sample and combines with
// MAX, because the gaps between the bundles ARE the effect.
static TrailRecipe k_trailPresets[TRAIL_PRESET_COUNT];
static TrailRecipe k_trailStrands[TRAIL_PRESET_COUNT][SWEPT_STRANDS_MAX];
static bool s_trailPresetsBuilt = false;

static void InitMistLayer(TrailRecipe *r, Color c0, Color c1, Color c2, Color c3, float width, float alpha)
{
    r->topology = TRAIL_SAMPLE_PARALLEL;
    r->surface = VFX_SURFACE_ENERGY_RIBBON;
    r->radiusDefault = width;
    r->additive = true;
    r->hdrGain = 1.6f;
    r->bodyOpacity = 0.5f;
    r->tintAlpha = (unsigned char)(255.0f * alpha);
    r->style = 13.0f;
    r->cap = (Vector2){1.0f, 0.7f};
    r->widthProf = (Vector4){0.3f, 0.25f, 1.4f, 0.0f};
    r->drift = (Vector3){0.0f, 0.0f, 0.0f};
    r->noise = (Vector4){0.05f, 1.6f, 0.6f, 1.1f};
    r->wave = (Vector4){0.04f, 3.0f, 2.0f, 1.0f};
    r->rollRate = 0.0f;
    r->rollSpeed = 0.0f;
    r->helix = (Vector4){0.0f, 0.0f, 0.0f, 0.0f};
    r->jitter = (Vector4){0.0f, 0.0f, 0.0f, 0.0f};
    r->lane = (Vector4){0.0f, 0.0f, 0.0f, 0.0f};
    r->shard = (Vector2){0.0f, 0.0f};
    r->p0 = (Vector4){0.9f, 1.2f, 2.5f, 0.9f};
    r->p1 = (Vector4){0.3f, 1.2f, 1.2f, 0.3f};
    r->p2 = (Vector4){0.35f, 0.5f, 0.3f, 0.0f};
    r->seed = 0.5f;
    r->colRamp[0] = c0;
    r->colRamp[1] = c1;
    r->colRamp[2] = c2;
    r->colRamp[3] = c3;
    r->add = 1.0f;
    r->alpha = alpha;
}

// Built rather than declared: UVDeformField/SurfaceFlow are layer stacks with
// their own constructors, and a designated-initializer wall for four wave layers
// x three presets is exactly the unreadable table this refactor is removing.
static void TrailPresets_Build(void)
{
    if (s_trailPresetsBuilt) return;
    s_trailPresetsBuilt = true;

    for (int p = 0; p < TRAIL_PRESET_COUNT; p++)
    {
        TrailRecipe *r = &k_trailPresets[p];
        *r = (TrailRecipe){0};
        r->ribbonMode = (p == TRAIL_PRESET_BLADE) ? RIBBON_FIXED_NORMAL
                                                  : RIBBON_CAMERA_FACING;
        r->fixedNormal = (Vector3){0.0f, 1.0f, 0.0f};
        r->colour.contrast = VFX_CONTRAST_ENERGY;
        r->additive = true;
        r->tintAlpha = 255;
        r->hdrGain = 1.0f;
        // Today's measured default. An emission weight reused as coverage caps
        // the body at ~0.36 and the trail cannot hold hue over a bright
        // destination; 1.0 means "draw the sheet at the alpha it was authored
        // with", still shaped by the sheet's soft alpha and the width taper.
        r->bodyOpacity = 1.0f;
        // A filament default, so a recipe that forgets to author its archetype
        // still renders SOMETHING recognisable. `gain` at 0 would otherwise
        // clamp to 0.05 in the shader and blow every sample to solid white,
        // which is the failure a zeroed struct must not be able to produce.
        r->strand = (TrailStrandConfig){.bundleWidth = 0.34f, .gain = 1.35f,
                                        .fineMix = 0.70f, .thirdWeight = 0.80f,
                                        .flowDistort = 0.55f};
        UVDeform_Clear(&r->deform);
        SurfaceFlow_Clear(&r->flow);
    }

    // ── The four SWEPT presets ──────────────────────────────────────────────
    // MIGRATED onto the strand material 10/08/2026. They used to run the
    // shader's PASSTHROUGH branch wearing a mask generated at runtime — a sheet
    // the code itself calls a fallback, worn permanently because the authored
    // path was deleted for pointing at the wrong image. Passthrough now belongs
    // to trails with no recipe at all, and every preset shares ONE material.
    //
    // Their shape still comes from the CLOTH: the deform layers here are small,
    // and they exist to give the sheet's filaments something to swim along, not
    // to bend the ribbon. That is the split the recipe is for — motion is the
    // motion table's business, surface is this one's.
    // THE ARCHETYPE IS `gain` AND `bundle`, NOT THE IMAGE. All four wear
    // `energy_wisp.png`, and a sweep on 10/08/2026 established that blade,
    // cloth and mass are all reachable from it — `gain` below 1 lifts the gaps
    // between the authored hairs until they merge into a body, above 1 pushes
    // them apart into separate filaments, and `bundle` says how much of the
    // quad that body is allowed to occupy. Three extra sheets were scoped for
    // this (§9.1); the measurement says they are not needed.
    //
    // `bundle` was authored here from the start and then DISCARDED — the bridge
    // recomputed it as `amp * 0.85`, so every preset was pinned under a quarter
    // of its own quad and read as a hairline at any radius. It is read now.
    static const struct { float amp, freq, travel, bundle, gain, edge, dissolve; int layers; }
    k_sweptStrand[TRAIL_PRESET_COUNT] = {
        // BLADE — an OBJECT, not energy: filled body, hard outer edge, tight
        // swim. gain well under 1 is what stops it reading as loose hairs.
        [TRAIL_PRESET_BLADE]    = {0.14f, 0.90f, 1.20f, 0.36f, 0.34f, 0.06f, 0.42f, 3},
        // MAIN — cloth: broad, slow, folds you can follow along its length.
        [TRAIL_PRESET_MAIN]     = {0.22f, 0.55f, 0.80f, 0.65f, 0.61f, 0.32f, 0.42f, 3},
        // WISP — the one that stays filaments (gain > 1). Widened only enough
        // that a thread is a thread rather than a single-pixel scratch.
        [TRAIL_PRESET_WISP]     = {0.12f, 0.70f, 1.00f, 0.22f, 1.35f, 0.14f, 0.42f, 3},
        // BACKDROP — mass: it sits BEHIND another trail, so detail here fights
        // the trail in front. Nearly the whole quad, gaps filled flat, very soft
        // edges, and a low dissolve so it stays one body instead of islands.
        [TRAIL_PRESET_BACKDROP] = {0.26f, 0.35f, 0.45f, 0.95f, 0.19f, 0.75f, 0.17f, 2},
    };
    for (int p = TRAIL_PRESET_BLADE; p <= TRAIL_PRESET_BACKDROP; p++)
    {
        TrailRecipe *r = &k_trailPresets[p];
        const float amp = k_sweptStrand[p].amp;
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON; // resolved through the registry
        r->sheetOverride = NULL;                // no runtime-generated mask
        r->layers = k_sweptLayers[p];
        r->layerCount = k_sweptStrand[p].layers;
        r->colour.useElementRamp = true;      // the element's authored N-stop ramp
        // 0.18, NOT the 0.16 this line carried until 27/08/2026: nothing read
        // the field, and trail_deform.fs hardcoded 0.18. Writing the shipped
        // number in is what makes wiring the field a no-op here.
        r->colour.coreWidth = (p == TRAIL_PRESET_BACKDROP) ? 0.0f : 0.18f;
        r->colour.coreIntensity = (p == TRAIL_PRESET_BACKDROP) ? 0.0f : 0.55f;
        r->hdrGain = 1.0f;
        r->strand.bundleWidth = k_sweptStrand[p].bundle;
        r->strand.gain = k_sweptStrand[p].gain;
        r->strand.fineMix = 0.70f;
        r->strand.thirdWeight = 0.81f;
        r->strand.flowDistort = 0.63f;
        r->mask.edgeSoft = k_sweptStrand[p].edge;
        r->mask.dissolve = k_sweptStrand[p].dissolve;
        r->mask.dissolveSoft = 0.30f;
        r->mask.tailFadeA = 0.78f;
        r->mask.tailFadeB = 1.0f;
        r->mask.tailStagger = 0.15f;
        r->mask.tailDissolve = 0.22f;
        r->mask.tailNarrow = 0.60f;
        r->radiusDefault = 0.10f;
        for (int i = 0; i < 3; i++)
        {
            float detune = 1.0f + (float)i * 0.70f;
            UVDeform_AddLayer(&r->deform, (UVDeformLayer){
                .kind = UV_DEFORM_SINE, .driveAxis = 0, .outAxis = 0,
                .amplitude = amp, .frequency = k_sweptStrand[p].freq * detune,
                .speed = k_sweptStrand[p].travel, .phase = 0.0f,
                .param = (float)(i + 1),
                .env = UV_ENV_HEAD_WELD, .envAxis = 1,
                .envStart = 0.0f, .envEnd = 0.10f});
        }
        SurfaceFlow_AddLayer(&r->flow, (SurfaceFlowLayer){
            .tiling = {1.0f, 0.65f}, .pan = {0.0f, 0.30f},
            .blend = SURFACE_FLOW_MAX, .env = UV_ENV_NONE});
        r->colour.tailDarken = 0.40f;
    }

    // ── ENERGY — braided hot filaments with a gold core ─────────────────────
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_ENERGY];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON;
        r->layers = k_sweptLayers[TRAIL_PRESET_ENERGY];
        r->layerCount = 1;
        r->radiusDefault = 0.45f;
        r->hdrGain = 1.85f;
        r->tintSource = TRAIL_TINT_GLOW;
        r->additive = true;
        // Three wave fields, detuned so they braid instead of stacking into one
        // thick bundle. Arc-anchored (cycles per METRE): the crests stand on the
        // laid path and only time moves them, which is what separates flowing
        // energy from a rigid swinging rope.
        for (int i = 0; i < 3; i++)
        {
            float detune = 1.0f + (float)i * 0.65f;
            UVDeform_AddLayer(&r->deform, (UVDeformLayer){
                .kind = UV_DEFORM_SINE, .driveAxis = 1, .outAxis = 0,
                .amplitude = 0.40f, .frequency = 0.55f * detune,
                .speed = 0.85f, .phase = 0.0f, .param = (float)(i + 1),
                .env = UV_ENV_HEAD_WELD, .envAxis = 1,
                .envStart = 0.0f, .envEnd = 0.10f});
        }
        SurfaceFlow_AddLayer(&r->flow, (SurfaceFlowLayer){
            .tiling = {1.0f, 0.65f}, .pan = {0.0f, 0.35f},
            .blend = SURFACE_FLOW_MAX, .env = UV_ENV_NONE});
        // Unchanged numbers, now written down instead of inferred: ENERGY is
        // the one preset the owner has approved on screen, so the migration off
        // the derived values must leave it bit-for-bit where it was.
        r->strand = (TrailStrandConfig){.bundleWidth = 0.34f, .gain = 1.35f,
                                        .fineMix = 0.70f, .thirdWeight = 0.80f,
                                        .flowDistort = 0.55f};
        r->mask.edgeSoft = 0.18f;
        r->mask.dissolve = 0.55f;
        r->mask.dissolveSoft = 0.22f;
        r->mask.tailFadeA = 0.72f;
        r->mask.tailFadeB = 1.0f;
        r->mask.tailStagger = 0.13f;
        r->mask.tailDissolve = 0.20f;
        r->mask.tailNarrow = 0.55f;
        r->colour.coreWidth = 0.18f;
        r->colour.coreIntensity = 0.72f;  // was hotWhiten
        r->colour.tailDarken = 0.45f;
        r->colour.contrast = VFX_CONTRAST_ENERGY;
        r->bodyOpacity = 0.90f;
    }

    // ── SMOKE — many faint strands piling into occluding mass ───────────────
    // additive OFF with bodyOpacity near 1: smoke must hide what is behind it.
    // An additive plume is a glow whatever colour you give it.
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_SMOKE];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_SMOKE_STRAND;
        r->layers = k_sweptLayers[TRAIL_PRESET_SMOKE];
        r->layerCount = 1;
        r->radiusDefault = 0.70f;
        r->hdrGain = 1.0f;
        r->tintSource = TRAIL_TINT_NEUTRAL; // a plume carries no element identity
        r->additive = false;
        r->tintAlpha = 205;
        for (int i = 0; i < 3; i++)
        {
            float detune = 1.0f + (float)i * 0.85f;
            UVDeform_AddLayer(&r->deform, (UVDeformLayer){
                .kind = UV_DEFORM_SINE, .driveAxis = 1, .outAxis = 0,
                .amplitude = 0.30f, .frequency = 0.35f * detune,
                .speed = 0.30f, .phase = 0.0f, .param = (float)(i + 1),
                .env = UV_ENV_HEAD_WELD, .envAxis = 1,
                .envStart = 0.0f, .envEnd = 0.06f});
        }
        SurfaceFlow_AddLayer(&r->flow, (SurfaceFlowLayer){
            .tiling = {1.0f, 0.30f}, .pan = {0.0f, 0.12f},
            .blend = SURFACE_FLOW_MAX, .env = UV_ENV_NONE});
        // Also unchanged, also now written down. Smoke's `gain` is already
        // under 1 — a plume has no separate hairs — which is the same knob that
        // turns BACKDROP into mass, from the other direction.
        r->strand = (TrailStrandConfig){.bundleWidth = 0.26f, .gain = 0.75f,
                                        .fineMix = 0.70f, .thirdWeight = 0.85f,
                                        .flowDistort = 0.78f};
        r->mask.edgeSoft = 0.34f;
        r->mask.dissolve = 0.40f;
        r->mask.dissolveSoft = 0.45f;
        // The sheet already tapers both ends, so the material ramp only takes
        // the very tip — fading twice thins the plume to nothing.
        r->mask.tailFadeA = 0.94f;
        r->mask.tailFadeB = 1.0f;
        r->mask.tailStagger = 0.22f;
        r->mask.tailDissolve = 0.40f;
        r->mask.tailNarrow = 0.78f;
        r->colour.coreWidth = 0.0f;   // no hot core in smoke
        r->colour.coreIntensity = 0.0f;
        r->colour.tailDarken = 0.35f;
        // White at the head, cooling to a neutral grey. No element hue either
        // end: what tints a plume is the light on it, not what burned.
        r->colour.tail = (Color){112, 112, 120, 255};
        r->colour.contrast = VFX_CONTRAST_SMOKE;
        r->bodyOpacity = 0.96f;
        // smoke_strand.png is ONE complete streak with its taper painted in,
        // stretched once over the trail. Tiling a shape sheet gives a rope of
        // identical segments; the authoring decides this, not taste.
        UVFx_SyncStretch(&r->deform, &r->flow, true);

        r->style = 13.0f;
        r->cap = (Vector2){1.0f, 0.7f};
        r->widthProf = (Vector4){0.2f, 0.3f, 3.2f, 0.0f};
        r->drift = (Vector3){0.0f, 0.8f, 0.0f};
        r->noise = (Vector4){0.42f, 1.3f, 0.5f, 1.1f};
        r->wave = (Vector4){0.1f, 3.0f, 2.0f, 1.0f};
        r->p0 = (Vector4){0.9f, 1.2f, 2.5f, 0.9f};
        r->p1 = (Vector4){0.26f, 1.0f, 1.0f, 0.3f};
        r->p2 = (Vector4){0.35f, 0.5f, 0.3f, 0.0f};
        r->colRamp[0] = (Color){93, 102, 128, 255};
        r->colRamp[1] = (Color){154, 164, 189, 255};
        r->colRamp[2] = (Color){216, 222, 240, 255};
        r->colRamp[3] = (Color){255, 255, 255, 255};
        r->add = 0.0f;
        r->alpha = 0.9f;
    }

    // ── MAGIC — SMOKE's plume, lit from inside ─────────────────────────────
    //
    // AUTHORED AS A DIFF AGAINST SMOKE, and the diff is the whole point. Sheet,
    // topology, strand read, wave field, flow pan, mask and stretch mode are
    // COPIED from the block above without a single number changed, so this is
    // demonstrably the same material moving the same way; only the six fields
    // that decide "does this surface emit" are different. Retuning anything
    // else would have made the pair uncomparable on the bench and turned the
    // one question that matters — did emission alone do it — into a guess.
    //
    // WHY THE SAME SHEET, not a new energy one. smoke_strand.png's authored
    // hairs and its baked taper ARE the flow the request asked to keep, and
    // core/vfx_surface_registry.h's own note on ENERGY_RIBBON says the two
    // strand styles ("many thin faint hairs" vs "few strong ones") are not
    // interchangeable on one sheet. Swapping to ENERGY_RIBBON would have
    // changed the structure, which is exactly what was to stay.
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_MAGIC];
        TrailRecipe *src = &k_trailPresets[TRAIL_PRESET_SMOKE];
        // Struct copy first, THEN the diff. Field-by-field re-listing is how
        // the two rows drift apart the first time someone tunes SMOKE and
        // forgets this one — the copy makes divergence impossible except where
        // it is written below. Safe because every pointer in the recipe
        // (`layers`, `sheetOverride`) is either NULL or into a static table,
        // and `deform`/`flow` are by-value layer stacks.
        *r = *src;
        r->layers = k_sweptLayers[TRAIL_PRESET_MAGIC];

        // 1. IT CARRIES THE ELEMENT. SMOKE is NEUTRAL on purpose — a
        //    combustion product has no element identity, so tinting it made
        //    fire's smoke red. Conjured energy is the opposite case: the
        //    element IS what is glowing, so it takes the hot tone.
        r->tintSource = TRAIL_TINT_GLOW;
        // SMOKE's 205 lets the grey plume sit back; magic reads as a body of
        // light and wants its coverage at full strength before bodyOpacity
        // scales it.
        r->tintAlpha = 235;

        // 2. IT EMITS. `additive` selects BLEND_ALPHA_PREMULTIPLY at the spawn
        //    site below — NOT plain additive, and the distinction is the whole
        //    reason this preset can exist without failing the bright-background
        //    spec. Pure additive over a near-white background has nothing left
        //    to say (measured 0.0% darkening for MAIN/ENERGY/WISP on white);
        //    premultiplied cuts a silhouette where coverage is high and still
        //    adds light where it is low, from one draw.
        r->additive = true;
        //    1.90, and the CEILING here is §5.7, not taste. The project ships
        //    `bloomIntensity = 0.12` (main.c), so a visible halo wants gain
        //    well clear of the 1.25 bright-pass threshold — but emission that
        //    clears it too far swamps the body pass and the effect stops
        //    attenuating the background at all, the exact failure
        //    BRIGHT_BACKGROUND_VFX_SPEC §5.7 exists to catch. Measured,
        //    warmup 90, darken% on white / warm:
        //        gain 1.70 -> 86.5% / 74.1%   occludes most, least structure
        //             1.90 -> 81.0% / 39.6%   <- shipped
        //             2.05 -> 62.4% /  8.7%
        //             2.20 -> 30.5% /  0.0%
        //             2.60 ->  0-7% /  0.0%   pure light, fails §5.7
        //    1.70 scores better on darken and worse where it matters more
        //    here: its absvar on white falls to 5.1 against 1.90's 8.6, i.e.
        //    the filaments stop being separable on bright scenery, which is
        //    the whole subject of this preset. 1.90 is the most emission that
        //    keeps both.
        //    The thin core above is what makes even 1.90 read as a glow: the
        //    same energy over a filament is a halo, over the whole body a veil.
        r->hdrGain = 1.90f;
        // 3. IT OCCLUDES NEARLY AS HARD AS SMOKE, and that is what pays for
        //    the emission. This field was DEAD until the sweptKnobs gate went
        //    into SweptTrail_ConfigureLayers on the same day — `swept_body`
        //    defaults to 1.0 and overwrote it — so EVERY number in this block
        //    was measured after that fix. Anything measured before it was
        //    measured against a forced 1.0 and does not mean what it says;
        //    one such reading briefly made "lower bodyOpacity occludes MORE"
        //    look like a real effect, and it was an artefact of comparing a
        //    pre-fix run against a post-fix one.
        //
        //    Measured post-fix, warmup 90, darken% white / warm:
        //        gain 1.90, 0.62 -> 45.5% /  3.3%
        //        gain 1.90, 0.80 -> 72.9% / 19.5%
        //        gain 1.90, 0.92 -> 81.0% / 39.6%   <- shipped
        //    More body coverage means more occlusion, in the ordinary
        //    direction. The premultiplied law is what keeps 0.92 from reading
        //    as a wall the way SMOKE's 0.96 does: coverage pulls toward `src`
        //    where the plume is dense and decays to `src + dst` at the soft
        //    edges, so it buys a silhouette without closing the fringes.
        r->bodyOpacity = 0.92f;

        // 4. IT HAS A WHITE CORE. SMOKE zeroes these ("no hot core in smoke").
        //    `hot` is the load-bearing one and it is why the first cut read as
        //    a flat saturated orange: without it the centre lerps toward the
        //    MATERIAL's hot gradient, and Fire's is gold ({255,180,50}), so
        //    the "hot" centre came out at {255,135,35} — another orange. There
        //    was no white anywhere in the effect to find. White here says the
        //    centre is hotter than the element's own palette goes, which is
        //    what conjured light looks like and what an element's authored
        //    ramp can never express.
        r->colour.hot = (Color){255, 255, 255, 255};

        //    THE CORE IS A FILAMENT, AND THAT TOOK THREE FIELDS, NOT ONE.
        //    `coreIntensity` alone cannot make one: it sets how WHITE the hot
        //    colour is, never how much surface wears it. Pushed to 0.85 against
        //    a white target it whitened the plume's entire packed body and read
        //    as a slab, because the shader's other route to hot —
        //    `smoothstep(gate, 1.0, inten)` — took every fragment denser than
        //    the gate, and a plume read with a gap-filling `strand.gain` of
        //    0.75 is dense almost everywhere. That route is right for a braided
        //    filament, whose density peaks ARE its strands; it is exactly wrong
        //    here.
        //
        //    So the gate goes UP and the geometric centreline goes NARROW, and
        //    only then can `coreIntensity` go to nearly pure white without
        //    blowing out: the white now lands on a thin thread inside a broad
        //    soft body instead of on the body itself.
        //
        //    `strand.gain` is the obvious-looking alternative and is the wrong
        //    one — measured: 0.75 -> 1.35 thinned the WHOLE trail (lit area
        //    17.2k -> 13.5k px) while the white stayed at ~2.6k, so the core's
        //    SHARE went up, and it changed the plume's fill, the one thing this
        //    preset exists to keep identical to SMOKE.
        r->colour.coreWidth = 0.055f;      // vs 0.18 everywhere else
        r->colour.coreDensityGate = 0.85f; // vs the shader's old 0.45
        r->colour.coreIntensity = 0.95f;   // safe to near-white once it is thin
        // 5. IT COOLS TOWARD THE ELEMENT, NOT TOWARD GREY. SMOKE ramps to a
        //    neutral {112,112,120} because what tints a plume is the light on
        //    it. A self-lit plume has no such excuse: the far end is the same
        //    light, dimmer. Zeroing `tail` hands the ramp to `tailDarken`,
        //    which cools toward the material's OWN dark tone.
        r->colour.tail = (Color){0, 0, 0, 0};
        r->colour.tailDarken = 0.42f;
        // 6. ITS CONTRAST POLICY IS MAGIC, not SMOKE. The profile is what
        //    resolves body vs emission for bloom (core/vfx_contrast.h); left
        //    on SMOKE the emission half is authored for something that does
        //    not emit.
        r->colour.contrast = VFX_CONTRAST_MAGIC;
    }

    /* WATER is a separate material family, not MAIN with a blue argument:
     * the body carries the readable cyan stream while emission is a restrained
     * narrow core.  It intentionally has no spark shower (water sheds drops,
     * not embers); a later droplet module may supply those as a water-specific
     * secondary without corrupting this ribbon's colour contract. */
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_WATER];
        *r = k_trailPresets[TRAIL_PRESET_MAIN];
        r->layers = k_sweptLayers[TRAIL_PRESET_WATER];
        r->layerCount = 3;
        r->radiusDefault = 0.16f;
        r->tintSource = TRAIL_TINT_BODY;
        r->additive = true;
        r->hdrGain = 1.18f;
        r->bodyOpacity = 0.82f;
        r->colour.tail = (Color){42, 112, 178, 255};
        r->colour.coreWidth = 0.12f;
        r->colour.coreIntensity = 0.24f;
        r->colour.tailDarken = 0.0f;
        r->colour.contrast = VFX_CONTRAST_ENERGY;
        SurfaceFlow_Clear(&r->flow);
        SurfaceFlow_AddLayer(&r->flow, (SurfaceFlowLayer){
            .tiling = {0.75f, 0.90f}, .pan = {0.0f, 0.55f},
            .blend = SURFACE_FLOW_MAX, .env = UV_ENV_NONE});
    }

    // Set style 1 for BLADE (Kiếm Khí)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_BLADE];
        r->style = 1.0f;
        r->layerCount = 1;
        r->hdrGain = 2.4f;
        r->bodyOpacity = 0.75f;
        r->colRamp[0] = (Color){10, 28, 110, 255};
        r->colRamp[1] = (Color){42, 140, 255, 255};
        r->colRamp[2] = (Color){159, 232, 255, 255};
        r->colRamp[3] = (Color){255, 255, 255, 255};
        r->widthProf = (Vector4){0.45f, 0.22f, 0.0f, 0.15f};
        r->cap = (Vector2){0.6f, 1.0f};
        r->noise = (Vector4){0.05f, 3.5f, 2.0f, 1.2f};
        r->wave = (Vector4){0.05f, 5.0f, 6.0f, 1.2f};
        r->p0 = (Vector4){0.9f, 3.0f, 6.0f, 2.2f};
        r->p1 = (Vector4){1.1f, 0.0f, 0.0f, 0.0f};
        r->add = 1.0f;
        r->alpha = 1.0f;
    }

    // Set style 2 for ENERGY (Phi Kiếm / Sword Streak)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_ENERGY];
        r->style = 2.0f;
        r->layerCount = 1;
        r->hdrGain = 2.4f;
        r->bodyOpacity = 0.85f;
        r->colRamp[0] = (Color){90, 58, 5, 255};
        r->colRamp[1] = (Color){224, 160, 32, 255};
        r->colRamp[2] = (Color){255, 224, 138, 255};
        r->colRamp[3] = (Color){255, 248, 224, 255};
        r->widthProf = (Vector4){1.2f, 0.4f, 0.0f, 0.0f};
        r->cap = (Vector2){0.0f, 1.0f};
        r->wave = (Vector4){0.05f, 6.0f, 8.0f, 1.0f};
        r->noise = (Vector4){0.05f, 2.5f, 1.2f, 1.0f};
        r->p0 = (Vector4){1.4f, 3.5f, 3.0f, 7.0f};
        r->p1 = (Vector4){5.0f, 1.4f, 1.4f, 1.0f};
        r->p2 = (Vector4){10.0f, 1.0f, 1.0f, 1.0f};
        r->add = 1.0f;
        r->alpha = 1.0f;
    }

    // ── XIANXIA MOTION TRAIL PRESETS 8..21 (WebGL Reference) ─────────────────
    // 8: Phi Kiếm (Sword Comet)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_SWORD_COMET];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON;
        r->layers = k_sweptLayers[TRAIL_PRESET_SWORD_COMET];
        r->layerCount = 1;
        r->radiusDefault = 0.22f;
        r->additive = true;
        r->hdrGain = 2.5f;
        r->bodyOpacity = 0.85f;
        r->tintAlpha = 255;
        r->style = 2.0f;
        r->widthProf = (Vector4){1.2f, 0.4f, 0.0f, 0.0f};
        r->cap = (Vector2){0.0f, 1.0f};
        r->wave = (Vector4){0.05f, 6.0f, 8.0f, 1.0f};
        r->noise = (Vector4){0.05f, 2.5f, 1.2f, 1.0f};
        r->p0 = (Vector4){1.4f, 3.5f, 3.0f, 7.0f};
        r->p1 = (Vector4){5.0f, 1.4f, 1.4f, 1.0f};
        r->p2 = (Vector4){10.0f, 1.0f, 1.0f, 1.0f};
        r->colRamp[0] = (Color){90, 58, 5, 255};
        r->colRamp[1] = (Color){224, 160, 32, 255};
        r->colRamp[2] = (Color){255, 224, 138, 255};
        r->colRamp[3] = (Color){255, 248, 224, 255};
        r->add = 1.0f;
        r->alpha = 1.0f;
    }

    // 9: Tiên Đới (Celestial Silk)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_SILK];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON;
        r->layers = k_sweptLayers[TRAIL_PRESET_SILK];
        r->layerCount = 1;
        r->radiusDefault = 0.28f;
        r->additive = true;
        r->hdrGain = 1.25f;
        r->bodyOpacity = 0.92f;
        r->tintAlpha = 240;
        r->style = 3.0f;
        r->cap = (Vector2){0.5f, 1.0f};
        r->widthProf = (Vector4){0.35f, 0.4f, 0.25f, 0.0f};
        r->wave = (Vector4){0.2f, 4.5f, 3.0f, 1.1f};
        r->rollRate = 1.1f;
        r->rollSpeed = 0.0f;
        r->p0 = (Vector4){34.0f, 2.2f, 1.6f, 1.0f};
        r->p1 = (Vector4){0.8f, 1.0f, 1.0f, 1.0f};
        r->colRamp[0] = (Color){160, 44, 90, 255};
        r->colRamp[1] = (Color){240, 138, 176, 255};
        r->colRamp[2] = (Color){255, 217, 230, 255};
        r->colRamp[3] = (Color){255, 255, 255, 255};
        r->add = 0.0f;
        r->alpha = 1.0f;
    }

    // 10: Linh Toàn (Wood Spiral Qi)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_WOOD_SPIRAL];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON;
        r->layers = k_sweptLayers[TRAIL_PRESET_WOOD_SPIRAL];
        r->layerCount = 1;
        r->radiusDefault = 0.24f;
        r->additive = true;
        r->hdrGain = 1.8f;
        r->bodyOpacity = 0.82f;
        r->tintAlpha = 255;
        r->style = 4.0f;
        r->cap = (Vector2){0.6f, 1.0f};
        r->widthProf = (Vector4){0.8f, 0.25f, 0.0f, 0.0f};
        r->helix = (Vector4){0.24f, 6.5f, 5.5f, 0.0f};
        r->rollRate = 2.5f;
        r->rollSpeed = 4.0f;
        r->p0 = (Vector4){3.2f, 4.0f, 0.0f, 0.0f};
        r->p1 = (Vector4){3.0f, 1.2f, 1.0f, 1.0f};
        r->colRamp[0] = (Color){10, 74, 42, 255};
        r->colRamp[1] = (Color){47, 208, 112, 255};
        r->colRamp[2] = (Color){166, 255, 200, 255};
        r->colRamp[3] = (Color){240, 255, 244, 255};
        r->add = 1.0f;
        r->alpha = 1.0f;
    }

    // 11: Lôi Điện (Lightning Strike)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_LIGHTNING];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON;
        r->layers = k_sweptLayers[TRAIL_PRESET_LIGHTNING];
        r->layerCount = 1;
        r->radiusDefault = 0.16f;
        r->additive = true;
        r->hdrGain = 2.4f;
        r->bodyOpacity = 0.75f;
        r->tintAlpha = 255;
        r->style = 5.0f;
        r->cap = (Vector2){0.0f, 1.0f};
        r->widthProf = (Vector4){0.4f, 0.12f, 0.0f, 0.0f};
        r->jitter = (Vector4){0.1f, 6.0f, 18.0f, 0.15f};
        r->p0 = (Vector4){24.0f, 8.0f, 2.0f, 1.0f};
        r->p1 = (Vector4){1.1f, 1.0f, 1.0f, 1.0f};
        r->colRamp[0] = (Color){58, 16, 128, 255};
        r->colRamp[1] = (Color){138, 92, 255, 255};
        r->colRamp[2] = (Color){208, 184, 255, 255};
        r->colRamp[3] = (Color){255, 255, 255, 255};
        r->add = 1.0f;
        r->alpha = 1.0f;
    }

    // 12: Hỏa Diễm (Fire Jet)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_FIRE_JET];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON;
        r->layers = k_sweptLayers[TRAIL_PRESET_FIRE_JET];
        r->layerCount = 1;
        r->radiusDefault = 0.30f;
        r->additive = true;
        r->hdrGain = 1.9f;
        r->bodyOpacity = 0.88f;
        r->tintAlpha = 255;
        r->style = 6.0f;
        r->cap = (Vector2){0.8f, 0.6f};
        r->widthProf = (Vector4){0.9f, 0.5f, 0.5f, 0.6f};
        r->drift = (Vector3){0.0f, 0.9f, 0.0f};
        r->noise = (Vector4){0.16f, 2.2f, 1.5f, 1.0f};
        r->p0 = (Vector4){1.1f, 2.5f, 3.0f, 0.8f};
        r->p1 = (Vector4){0.8f, 0.9f, 1.0f, 1.0f};
        r->colRamp[0] = (Color){48, 4, 0, 255};
        r->colRamp[1] = (Color){208, 42, 0, 255};
        r->colRamp[2] = (Color){255, 154, 26, 255};
        r->colRamp[3] = (Color){255, 243, 176, 255};
        r->add = 1.0f;
        r->alpha = 1.0f;
    }

    // 13: Long Khí (Dragon Qi)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_DRAGON];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON;
        r->layers = k_sweptLayers[TRAIL_PRESET_DRAGON];
        r->layerCount = 1;
        r->radiusDefault = 0.22f;
        r->additive = true;
        r->hdrGain = 2.2f;
        r->bodyOpacity = 0.84f;
        r->tintAlpha = 255;
        r->style = 7.0f;
        r->cap = (Vector2){1.0f, 1.0f};
        r->widthProf = (Vector4){0.7f, 0.55f, 0.0f, 0.55f};
        r->wave = (Vector4){0.11f, 3.2f, 4.5f, 1.15f};
        r->noise = (Vector4){0.025f, 2.0f, 1.2f, 1.2f};
        r->rollRate = 0.5f;
        r->rollSpeed = 0.8f;
        r->p0 = (Vector4){5.0f, 1.5f, 8.0f, 1.0f};
        r->p1 = (Vector4){2.2f, 1.1f, 3.0f, 1.0f};
        r->colRamp[0] = (Color){138, 108, 28, 255};
        r->colRamp[1] = (Color){224, 188, 84, 255};
        r->colRamp[2] = (Color){255, 238, 156, 255};
        r->colRamp[3] = (Color){255, 252, 228, 255};
        r->add = 1.0f;
        r->alpha = 1.0f;
    }

    // 14: Mặc Tích (Ink Brush)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_INK];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON;
        r->layers = k_sweptLayers[TRAIL_PRESET_INK];
        r->layerCount = 1;
        r->radiusDefault = 0.20f;
        r->additive = true;
        r->hdrGain = 1.0f;
        r->bodyOpacity = 0.98f;
        r->tintAlpha = 250;
        r->style = 8.0f;
        r->cap = (Vector2){0.7f, 1.0f};
        r->widthProf = (Vector4){0.45f, 0.5f, 0.12f, 0.0f};
        r->colRamp[0] = (Color){10, 10, 12, 255};
        r->colRamp[1] = (Color){58, 62, 68, 255};
        r->colRamp[2] = (Color){112, 112, 120, 255};
        r->colRamp[3] = (Color){192, 184, 160, 255};
        r->add = 0.0f;
        r->alpha = 1.0f;
    }

    // 15: Phù Văn (Talisman Runes)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_TALISMAN];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON;
        r->layers = k_sweptLayers[TRAIL_PRESET_TALISMAN];
        r->layerCount = 1;
        r->radiusDefault = 0.28f;
        r->additive = true;
        r->hdrGain = 1.7f;
        r->bodyOpacity = 0.85f;
        r->tintAlpha = 255;
        r->style = 9.0f;
        r->cap = (Vector2){0.6f, 1.0f};
        r->widthProf = (Vector4){0.3f, 0.2f, 0.0f, 0.0f};
        r->p0 = (Vector4){2.1f, 0.3f, 1.0f, 1.0f};
        r->p1 = (Vector4){0.8f, 1.0f, 1.0f, 1.0f};
        r->colRamp[0] = (Color){10, 79, 90, 255};
        r->colRamp[1] = (Color){37, 192, 208, 255};
        r->colRamp[2] = (Color){154, 240, 255, 255};
        r->colRamp[3] = (Color){255, 255, 255, 255};
        r->add = 1.0f;
        r->alpha = 1.0f;
    }

    // 16: Hàn Băng (Ice Shards)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_ICE_SHARD];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON;
        r->layers = k_sweptLayers[TRAIL_PRESET_ICE_SHARD];
        r->layerCount = 1;
        r->radiusDefault = 0.26f;
        r->additive = true;
        r->hdrGain = 1.9f;
        r->bodyOpacity = 0.88f;
        r->tintAlpha = 255;
        r->style = 10.0f;
        r->cap = (Vector2){0.0f, 1.0f};
        r->widthProf = (Vector4){0.7f, 0.25f, 0.0f, 0.0f};
        r->shard = (Vector2){3.2f, 0.75f};
        r->p0 = (Vector4){6.0f, 3.0f, 1.0f, 1.0f};
        r->p1 = (Vector4){1.2f, 1.0f, 1.0f, 1.0f};
        r->colRamp[0] = (Color){26, 58, 122, 255};
        r->colRamp[1] = (Color){90, 168, 255, 255};
        r->colRamp[2] = (Color){191, 232, 255, 255};
        r->colRamp[3] = (Color){255, 255, 255, 255};
        r->add = 1.0f;
        r->alpha = 1.0f;
    }

    // 17: Phong Nhận (Wind Blade)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_WIND_BLADE];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON;
        r->layers = k_sweptLayers[TRAIL_PRESET_WIND_BLADE];
        r->layerCount = 1;
        r->radiusDefault = 0.22f;
        r->additive = true;
        r->hdrGain = 1.6f;
        r->bodyOpacity = 0.82f;
        r->tintAlpha = 255;
        r->style = 11.0f;
        r->cap = (Vector2){0.0f, 1.0f};
        r->widthProf = (Vector4){0.7f, 0.2f, 0.0f, 0.0f};
        r->lane = (Vector4){1.0f, 0.3f, 2.2f, 0.0f};
        r->noise = (Vector4){0.05f, 3.0f, 2.0f, 1.0f};
        r->rollRate = 1.5f;
        r->rollSpeed = 2.0f;
        r->p0 = (Vector4){1.3f, 6.0f, 3.0f, 1.0f};
        r->p1 = (Vector4){1.1f, 1.0f, 1.0f, 1.0f};
        r->colRamp[0] = (Color){11, 74, 74, 255};
        r->colRamp[1] = (Color){79, 214, 200, 255};
        r->colRamp[2] = (Color){200, 255, 244, 255};
        r->colRamp[3] = (Color){255, 255, 255, 255};
        r->add = 1.0f;
        r->alpha = 1.0f;
    }

    // 18: Thập Tự Quang (Cross Beam)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_CROSS_BEAM];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON;
        r->layers = k_sweptLayers[TRAIL_PRESET_CROSS_BEAM];
        r->layerCount = 1;
        r->radiusDefault = 0.26f;
        r->additive = true;
        r->hdrGain = 2.2f;
        r->bodyOpacity = 0.85f;
        r->tintAlpha = 255;
        r->style = 12.0f;
        r->cap = (Vector2){0.3f, 1.0f};
        r->widthProf = (Vector4){0.9f, 0.3f, 0.0f, 0.0f};
        r->wave = (Vector4){0.1f, 4.0f, 3.0f, 1.0f};
        r->rollRate = 2.4f;
        r->rollSpeed = 3.2f;
        r->p0 = (Vector4){1.5f, 4.0f, 10.0f, 8.0f};
        r->p1 = (Vector4){4.0f, 1.3f, 1.4f, 1.0f};
        r->colRamp[0] = (Color){74, 10, 96, 255};
        r->colRamp[1] = (Color){208, 48, 216, 255};
        r->colRamp[2] = (Color){255, 154, 240, 255};
        r->colRamp[3] = (Color){255, 255, 255, 255};
        r->add = 1.0f;
        r->alpha = 1.0f;
    }

    // 19: Ma Khí (Demonic Smoke / Contour)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_DEMONIC];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_SMOKE_STRAND;
        r->layers = k_sweptLayers[TRAIL_PRESET_DEMONIC];
        r->layerCount = 1;
        r->radiusDefault = 0.35f;
        r->additive = true;
        r->hdrGain = 1.7f;
        r->bodyOpacity = 0.95f;
        r->tintAlpha = 245;
        r->style = 13.0f;
        r->cap = (Vector2){1.0f, 0.7f};
        r->widthProf = (Vector4){0.2f, 0.3f, 3.2f, 0.0f};
        r->drift = (Vector3){0.0f, 0.8f, 0.0f};
        r->noise = (Vector4){0.42f, 1.3f, 0.5f, 1.1f};
        r->wave = (Vector4){0.1f, 3.0f, 2.0f, 1.0f};
        r->p0 = (Vector4){0.9f, 1.2f, 2.5f, 0.9f};
        r->p1 = (Vector4){0.26f, 1.0f, 1.0f, 0.3f};
        r->p2 = (Vector4){0.35f, 0.5f, 0.3f, 1.0f};
        r->colRamp[0] = (Color){48, 0, 4, 255};
        r->colRamp[1] = (Color){192, 16, 42, 255};
        r->colRamp[2] = (Color){255, 90, 48, 255};
        r->colRamp[3] = (Color){255, 208, 160, 255};
        r->add = 1.0f;
        r->alpha = 1.0f;
    }

    // 20: Thái Cực (Taiji)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_TAIJI];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON;
        r->layers = k_sweptLayers[TRAIL_PRESET_TAIJI];
        r->layerCount = 1;
        r->radiusDefault = 0.25f;
        r->additive = true;
        r->hdrGain = 2.4f;
        r->bodyOpacity = 0.85f;
        r->tintAlpha = 255;
        r->style = 15.0f;
        r->cap = (Vector2){1.0f, 1.0f};
        r->widthProf = (Vector4){0.8f, 0.25f, 0.0f, 0.0f};
        r->helix = (Vector4){0.24f, 5.0f, 3.2f, 0.0f};
        r->rollRate = 1.8f;
        r->rollSpeed = 2.5f;
        r->p0 = (Vector4){2.5f, 2.0f, 0.0f, 0.0f};
        r->p1 = (Vector4){0.9f, 1.0f, 1.0f, 1.0f};
        r->colRamp[0] = (Color){5, 5, 5, 255};
        r->colRamp[1] = (Color){122, 144, 255, 255};
        r->colRamp[2] = (Color){255, 217, 138, 255};
        r->colRamp[3] = (Color){255, 255, 255, 255};
        r->add = 0.0f;
        r->alpha = 1.0f;
    }

    // 21: Tinh Hà (Galaxy Nebula)
    {
        TrailRecipe *r = &k_trailPresets[TRAIL_PRESET_GALAXY];
        r->topology = TRAIL_SAMPLE_PARALLEL;
        r->surface = VFX_SURFACE_ENERGY_RIBBON;
        r->layers = k_sweptLayers[TRAIL_PRESET_GALAXY];
        r->layerCount = 1;
        r->radiusDefault = 0.32f;
        r->additive = true;
        r->hdrGain = 2.1f;
        r->bodyOpacity = 0.82f;
        r->tintAlpha = 255;
        r->style = 14.0f;
        r->cap = (Vector2){0.6f, 1.0f};
        r->widthProf = (Vector4){0.45f, 0.4f, 0.2f, 0.0f};
        r->wave = (Vector4){0.12f, 3.0f, 1.5f, 1.0f};
        r->noise = (Vector4){0.08f, 1.5f, 0.4f, 1.0f};
        r->p0 = (Vector4){1.1f, 1.2f, 3.0f, 14.0f};
        r->p1 = (Vector4){1.3f, 1.0f, 1.0f, 1.0f};
        r->colRamp[0] = (Color){20, 16, 74, 255};
        r->colRamp[1] = (Color){90, 58, 208, 255};
        r->colRamp[2] = (Color){224, 138, 224, 255};
        r->colRamp[3] = (Color){255, 240, 255, 255};
        r->add = 1.0f;
        r->alpha = 1.0f;
    }

    // Initialize all strands from primary preset recipes
    for (int p = 0; p < TRAIL_PRESET_COUNT; p++)
    {
        for (int c = 0; c < SWEPT_STRANDS_MAX; c++)
        {
            k_trailStrands[p][c] = k_trailPresets[p];
        }
    }

    // --- Preset-Specific Companion Layers (Strands) from WebGL trail.html ---

    // 1. Tiên Đới (Celestial Silk): Pink Silk (c=0) + Gold Reverse-Roll Silk (c=1) + Mist Shroud (c=2)
    {
        TrailRecipe *s1 = &k_trailStrands[TRAIL_PRESET_SILK][1];
        *s1 = k_trailPresets[TRAIL_PRESET_SILK];
        s1->radiusDefault = 0.15f;
        s1->seed = 0.4f;
        s1->widthProf = (Vector4){0.4f, 0.4f, 0.2f, 0.0f};
        s1->wave = (Vector4){0.28f, 3.5f, 2.4f, 1.3f};
        s1->rollRate = -0.9f;
        s1->p0 = (Vector4){26.0f, 1.7f, 1.2f, 1.0f};
        s1->p1 = (Vector4){0.9f, 1.0f, 1.0f, 1.0f};
        s1->colRamp[0] = (Color){106, 80, 24, 255};
        s1->colRamp[1] = (Color){232, 192, 112, 255};
        s1->colRamp[2] = (Color){255, 240, 200, 255};
        s1->colRamp[3] = (Color){255, 255, 255, 255};
        s1->add = 0.0f;

        InitMistLayer(&k_trailStrands[TRAIL_PRESET_SILK][2],
                      (Color){106, 32, 64, 255}, (Color){224, 112, 160, 255},
                      (Color){255, 208, 228, 255}, (Color){255, 255, 255, 255},
                      0.40f, 0.30f);
    }

    // 2. Tinh Hà (Galaxy Nebula): Galaxy Nebula Core (c=0) + Cosmic Mist Shroud (c=1)
    {
        InitMistLayer(&k_trailStrands[TRAIL_PRESET_GALAXY][1],
                      (Color){16, 16, 80, 255}, (Color){74, 58, 192, 255},
                      (Color){176, 128, 240, 255}, (Color){255, 255, 255, 255},
                      0.50f, 0.25f);
    }

    // 3. Phi Kiếm (Flying Sword Comet): Streak Glow (c=0) + Hot Core (c=1) + Golden Mist (c=2)
    {
        TrailRecipe *s1 = &k_trailStrands[TRAIL_PRESET_SWORD_COMET][1];
        *s1 = k_trailPresets[TRAIL_PRESET_SWORD_COMET];
        s1->radiusDefault = 0.05f;
        s1->widthProf = (Vector4){1.0f, 0.3f, 0.0f, 0.0f};
        s1->p0 = (Vector4){2.0f, 4.0f, 3.0f, 9.0f};
        s1->p1 = (Vector4){3.0f, 1.2f, 1.2f, 1.0f};
        s1->p2 = (Vector4){14.0f, 1.0f, 1.0f, 1.0f};
        s1->colRamp[0] = (Color){128, 80, 16, 255};
        s1->colRamp[1] = (Color){255, 208, 96, 255};
        s1->colRamp[2] = (Color){255, 242, 192, 255};
        s1->colRamp[3] = (Color){255, 255, 255, 255};

        InitMistLayer(&k_trailStrands[TRAIL_PRESET_SWORD_COMET][2],
                      (Color){90, 58, 5, 255}, (Color){224, 160, 32, 255},
                      (Color){255, 232, 168, 255}, (Color){255, 248, 224, 255},
                      0.34f, 0.50f);
    }

    // 4. Linh Toàn (Wood Spiral Qi): Core (c=0) + Helical Dash 1 (c=1) + Helical Dash 2 (c=2) + Green Mist (c=3)
    {
        k_trailStrands[TRAIL_PRESET_WOOD_SPIRAL][0].style = 2.0f;
        k_trailStrands[TRAIL_PRESET_WOOD_SPIRAL][0].radiusDefault = 0.08f;
        k_trailStrands[TRAIL_PRESET_WOOD_SPIRAL][0].helix = (Vector4){0.0f, 0.0f, 0.0f, 0.0f};
        k_trailStrands[TRAIL_PRESET_WOOD_SPIRAL][0].rollRate = 0.0f;
        k_trailStrands[TRAIL_PRESET_WOOD_SPIRAL][0].rollSpeed = 0.0f;
        k_trailStrands[TRAIL_PRESET_WOOD_SPIRAL][0].p0 = (Vector4){2.0f, 4.0f, 3.0f, 6.0f};
        k_trailStrands[TRAIL_PRESET_WOOD_SPIRAL][0].p1 = (Vector4){3.0f, 1.5f, 1.4f, 1.0f};
        k_trailStrands[TRAIL_PRESET_WOOD_SPIRAL][0].p2 = (Vector4){8.0f, 1.0f, 1.0f, 1.0f};

        TrailRecipe *s1 = &k_trailStrands[TRAIL_PRESET_WOOD_SPIRAL][1];
        *s1 = k_trailPresets[TRAIL_PRESET_WOOD_SPIRAL];
        s1->style = 4.0f;
        s1->radiusDefault = 0.065f;
        s1->rollRate = 0.0f;
        s1->rollSpeed = 0.0f;
        s1->helix = (Vector4){0.18f, 6.0f, 5.5f, 0.0f};

        TrailRecipe *s2 = &k_trailStrands[TRAIL_PRESET_WOOD_SPIRAL][2];
        *s2 = k_trailPresets[TRAIL_PRESET_WOOD_SPIRAL];
        s2->style = 4.0f;
        s2->radiusDefault = 0.065f;
        s2->rollRate = 0.0f;
        s2->rollSpeed = 0.0f;
        s2->helix = (Vector4){0.18f, 6.0f, 5.5f, 3.14159f};

        InitMistLayer(&k_trailStrands[TRAIL_PRESET_WOOD_SPIRAL][3],
                      (Color){10, 74, 42, 255}, (Color){47, 208, 112, 255},
                      (Color){166, 255, 200, 255}, (Color){240, 255, 244, 255},
                      0.40f, 0.40f);
    }

    // 5. Lôi Điện (Lightning Strike): Main Bolt (c=0) + Core Bolt (c=1) + Branch 1 (c=2) + Branch 2 (c=3)
    {
        k_trailStrands[TRAIL_PRESET_LIGHTNING][0].radiusDefault = 0.16f;

        TrailRecipe *s1 = &k_trailStrands[TRAIL_PRESET_LIGHTNING][1];
        *s1 = k_trailPresets[TRAIL_PRESET_LIGHTNING];
        s1->radiusDefault = 0.04f;
        s1->p0 = (Vector4){24.0f, 14.0f, 3.0f, 1.0f};

        TrailRecipe *s2 = &k_trailStrands[TRAIL_PRESET_LIGHTNING][2];
        *s2 = k_trailPresets[TRAIL_PRESET_LIGHTNING];
        s2->radiusDefault = 0.035f;
        s2->seed = 1.0f;
        s2->maxDist = 0.9f;
        s2->jitter = (Vector4){0.25f, 4.0f, 18.0f, 0.15f};

        TrailRecipe *s3 = &k_trailStrands[TRAIL_PRESET_LIGHTNING][3];
        *s3 = k_trailPresets[TRAIL_PRESET_LIGHTNING];
        s3->radiusDefault = 0.03f;
        s3->seed = 2.0f;
        s3->maxDist = 0.6f;
        s3->jitter = (Vector4){0.30f, 3.5f, 18.0f, 0.15f};
    }

    // 6. Hỏa Diễm (Fire Jet): Outer (c=0) + Core (c=1)
    {
        k_trailStrands[TRAIL_PRESET_FIRE_JET][0].radiusDefault = 0.30f;

        TrailRecipe *s1 = &k_trailStrands[TRAIL_PRESET_FIRE_JET][1];
        *s1 = k_trailPresets[TRAIL_PRESET_FIRE_JET];
        s1->radiusDefault = 0.15f;
        s1->seed = 0.3f;
        s1->widthProf = (Vector4){1.1f, 0.5f, 0.3f, 0.4f};
        s1->p0 = (Vector4){1.4f, 2.5f, 4.0f, 0.8f};
        s1->p1 = (Vector4){0.9f, 0.7f, 1.0f, 1.0f};
        s1->colRamp[0] = (Color){208, 42, 0, 255};
        s1->colRamp[1] = (Color){255, 154, 26, 255};
        s1->colRamp[2] = (Color){255, 243, 176, 255};
        s1->colRamp[3] = (Color){255, 255, 255, 255};
    }

    // 7. Hàn Băng (Ice Shard): Shards (c=0) + Core (c=1)
    {
        k_trailStrands[TRAIL_PRESET_ICE_SHARD][0].radiusDefault = 0.26f;

        TrailRecipe *s1 = &k_trailStrands[TRAIL_PRESET_ICE_SHARD][1];
        *s1 = k_trailPresets[TRAIL_PRESET_ICE_SHARD];
        s1->style = 2.0f;
        s1->radiusDefault = 0.035f;
        s1->widthProf = (Vector4){1.0f, 0.3f, 0.0f, 0.0f};
        s1->p0 = (Vector4){2.0f, 3.0f, 3.0f, 8.0f};
        s1->p1 = (Vector4){3.0f, 1.2f, 1.2f, 1.0f};
        s1->p2 = (Vector4){10.0f, 1.0f, 1.0f, 1.0f};
    }

    // 8. Phong Nhận (Wind Blade): 4 Lanes
    {
        for (int l = 0; l < 4; l++)
        {
            float laneK = (float)(l - 1.5f);
            TrailRecipe *sl = &k_trailStrands[TRAIL_PRESET_WIND_BLADE][l];
            *sl = k_trailPresets[TRAIL_PRESET_WIND_BLADE];
            sl->seed = (float)l + 1.0f;
            sl->lane = (Vector4){laneK * 0.33f, 0.3f, 2.2f, 0.0f};
            sl->radiusDefault = 0.06f;
        }
    }

    // 8b. Long Khí (Dragon Qi): Dragon Body (c=0) + Golden Dragon Aura Mist (c=1)
    {
        k_trailStrands[TRAIL_PRESET_DRAGON][0].radiusDefault = 0.22f;

        InitMistLayer(&k_trailStrands[TRAIL_PRESET_DRAGON][1],
                      (Color){74, 40, 0, 255}, (Color){208, 128, 16, 255},
                      (Color){255, 208, 96, 255}, (Color){255, 250, 224, 255},
                      0.38f, 0.35f);
    }

    // 9. Thập Tự Quang (Cross Radiant Beam): Beam (c=0) + Magenta Mist (c=1)
    {
        k_trailStrands[TRAIL_PRESET_CROSS_BEAM][0].radiusDefault = 0.26f;

        InitMistLayer(&k_trailStrands[TRAIL_PRESET_CROSS_BEAM][1],
                      (Color){58, 10, 80, 255}, (Color){176, 48, 192, 255},
                      (Color){255, 154, 240, 255}, (Color){255, 255, 255, 255},
                      0.42f, 0.35f);
    }

    // 10. Ma Khí (Demonic): Dark Smoke (c=0) + Ember Contour (c=1) + Secondary Smoke (c=2)
    {
        k_trailStrands[TRAIL_PRESET_DEMONIC][0].colRamp[0] = (Color){6, 2, 10, 255};
        k_trailStrands[TRAIL_PRESET_DEMONIC][0].colRamp[1] = (Color){21, 10, 34, 255};
        k_trailStrands[TRAIL_PRESET_DEMONIC][0].colRamp[2] = (Color){42, 18, 56, 255};
        k_trailStrands[TRAIL_PRESET_DEMONIC][0].colRamp[3] = (Color){58, 26, 74, 255};

        TrailRecipe *s1 = &k_trailStrands[TRAIL_PRESET_DEMONIC][1];
        *s1 = k_trailPresets[TRAIL_PRESET_DEMONIC];
        s1->radiusDefault = 0.35f;
        s1->p2.w = 1.0f; // contour highlight!
        s1->colRamp[0] = (Color){48, 0, 4, 255};
        s1->colRamp[1] = (Color){192, 16, 42, 255};
        s1->colRamp[2] = (Color){255, 90, 48, 255};
        s1->colRamp[3] = (Color){255, 208, 160, 255};

        TrailRecipe *s2 = &k_trailStrands[TRAIL_PRESET_DEMONIC][2];
        *s2 = k_trailPresets[TRAIL_PRESET_DEMONIC];
        s2->seed = 2.3f;
        s2->radiusDefault = 0.20f;
    }

    // 11. Thái Cực (Twin Yin-Yang): Mist (c=0) + Yin Helix (c=1) + Yang Helix (c=2)
    {
        InitMistLayer(&k_trailStrands[TRAIL_PRESET_TAIJI][0],
                      (Color){96, 112, 160, 255}, (Color){160, 180, 224, 255},
                      (Color){232, 238, 255, 255}, (Color){255, 255, 255, 255},
                      0.30f, 0.30f);

        TrailRecipe *s1 = &k_trailStrands[TRAIL_PRESET_TAIJI][1];
        *s1 = k_trailPresets[TRAIL_PRESET_TAIJI];
        s1->style = 15.0f;
        s1->radiusDefault = 0.075f;
        s1->helix = (Vector4){0.24f, 5.0f, 3.2f, 3.14159f};
        s1->colRamp[0] = (Color){5, 5, 5, 255};
        s1->colRamp[1] = (Color){122, 144, 255, 255};
        s1->colRamp[2] = (Color){0, 0, 0, 255};
        s1->colRamp[3] = (Color){0, 0, 0, 255};
        s1->add = 0.0f;

        TrailRecipe *s2 = &k_trailStrands[TRAIL_PRESET_TAIJI][2];
        *s2 = k_trailPresets[TRAIL_PRESET_TAIJI];
        s2->style = 15.0f;
        s2->radiusDefault = 0.075f;
        s2->helix = (Vector4){0.24f, 5.0f, 3.2f, 0.0f};
        s2->colRamp[0] = (Color){255, 255, 255, 255};
        s2->colRamp[1] = (Color){255, 217, 138, 255};
        s2->colRamp[2] = (Color){0, 0, 0, 255};
        s2->colRamp[3] = (Color){0, 0, 0, 255};
        s2->add = 0.0f;
    }

    // 12. Kiếm Khí (Blade): Slash (c=0) + Blue Mist (c=1)
    {
        k_trailStrands[TRAIL_PRESET_BLADE][0].radiusDefault = 1.0f;

        InitMistLayer(&k_trailStrands[TRAIL_PRESET_BLADE][1],
                      (Color){10, 42, 106, 255}, (Color){58, 140, 255, 255},
                      (Color){160, 224, 255, 255}, (Color){255, 255, 255, 255},
                      1.0f, 0.35f);
    }
}

// ── RECIPE → the fragment shader's current uniform set ──────────────────────
//
// TEMPORARY BRIDGE, and deliberately the only one. `trail_deform.fs` still
// carries the hand-written mode-2 formula, whose parameters the strand composer
// used to set field by field. Collapsing that shader to read the packed
// `u_uvField`/`u_flowLayer` blocks directly is the next step (core/docs/PROGRESS.md);
// until it lands, this function is where a recipe becomes those uniforms.
//
// Why a bridge rather than finishing the shader in the same change: the mode-2
// formula is ~150 lines the owner has already signed off on visually, and
// rewriting it in the same pass as the composer would leave no way to tell a
// composer regression from a shader regression if the result looked wrong.
// ONE translation point is also the whole property being bought here — the bug
// this refactor exists to prevent was the same fix having to land in three
// places, and a single function is not three.
//
// Deleting this is the definition of done for the shader step: when
// trail_deform.fs reads the packed blocks, this function and every
// `cfg.material.<mode-2 field>` line below go together.
static void TrailRecipe_ToLegacyMaterial(const TrailRecipe *r,
                                         const VFX_ElementMaterial *m,
                                         Color base, TrailMaterialConfig *out,
                                         TrailDeformConfig *outDeform)
{
    // The VERTEX deform stays off — every version of this effect that displaced
    // the vertices read as a rigid rope. But envHead/envTail/phase are still
    // read by the FRAGMENT stage (the disorder ramp and the per-spawn phase),
    // so they have to be filled even though mode is 0. Leaving envHead at 0
    // collapses the head-weld window, the ramp saturates at the first segment,
    // and the dissolve then bites from the head instead of the tail.
    outDeform->mode = 0.0f;
    outDeform->envHead = (r->deform.layerCount > 0)
                             ? r->deform.layers[0].envEnd : 0.10f;
    outDeform->envTail = 0.99f;
    outDeform->phase = Random01() * 10.0f; // no two casts read identical
    outDeform->rollRate = r->rollRate;
    outDeform->rollSpeed = r->rollSpeed;
    outDeform->drift = r->drift;
    outDeform->jitter = r->jitter;
    outDeform->widthProf = r->widthProf;
    outDeform->shard = r->shard;
    outDeform->wave = r->wave;
    outDeform->noise = r->noise;
    outDeform->helix = r->helix;
    outDeform->lane = r->lane;
    outDeform->cap = r->cap;

    out->style = r->style;
    out->colRamp[0] = r->colRamp[0];
    out->colRamp[1] = r->colRamp[1];
    out->colRamp[2] = r->colRamp[2];
    out->colRamp[3] = r->colRamp[3];
    out->p0 = r->p0;
    out->p1 = r->p1;
    out->p2 = r->p2;
    out->uvScale = r->uvScale;
    out->seed = r->seed;
    out->maxDist = r->maxDist;
    out->add = r->add;
    out->alpha = r->alpha;

    // Mode 2 IS "PARALLEL topology over a strand-grammar sheet". A SUMMED preset
    // has no wave layers and wants the plain textured path, which is mode 0 —
    // the swept presets' layer stack draws through the body shader instead.
    out->mode = (r->topology == TRAIL_SAMPLE_PARALLEL) ? 2.0f : 0.0f;
    if (r->style > 0.5f) out->mode = 2.0f;
    if (out->mode < 1.5f)
        return;

    // The three wave layers were authored as one amplitude/frequency with a
    // per-layer detune; recover the pair the shader still expects.
    const UVDeformLayer *L0 = (r->deform.layerCount > 0) ? &r->deform.layers[0] : NULL;
    out->waveAmp = L0 ? L0->amplitude : 0.0f;
    out->waveFreq = L0 ? L0->frequency : 0.0f;
    out->waveTravel = L0 ? L0->speed : 0.0f;
    // detune of layer 1 over layer 0 — the "spread" between the fields
    out->waveSpread = (r->deform.layerCount > 1 && L0 && L0->frequency > 0.0f)
                          ? (r->deform.layers[1].frequency / L0->frequency) - 1.0f
                          : 0.0f;
    // AUTHORED, not inferred. This used to be `amplitude * 0.85`, which ties
    // how WIDE a bundle is to how far it SWINGS — two independent things, and
    // the tie is what capped every swept preset at a quarter of its own quad
    // (a hairline however large the radius). See TrailStrandConfig.
    out->bundleWidth = r->strand.bundleWidth;
    out->edgeSoft = r->mask.edgeSoft;
    out->hdrGain = r->hdrGain;
    out->stretchUV = r->deform.stretchUV ? 1.0f : 0.0f;

    const SurfaceFlowLayer *F0 = (r->flow.layerCount > 0) ? &r->flow.layers[0] : NULL;
    out->tilingX = F0 ? F0->tiling.y : 1.0f;
    out->tilingY = 1.0f;
    out->panCoarse = F0 ? F0->pan.y : 0.3f;
    out->panFine = F0 ? F0->pan.y * 2.0f : 0.6f;

    out->dissolve = r->mask.dissolve;
    out->dissolveSoft = r->mask.dissolveSoft;
    out->tailFadeA = r->mask.tailFadeA;
    out->tailFadeB = r->mask.tailFadeB;
    out->tailStagger = r->mask.tailStagger;
    out->tailDissolve = r->mask.tailDissolve;
    out->tailNarrow = r->mask.tailNarrow;

    // The core colour comes from the material's authored hot gradient. For Fire
    // this moves orange-red toward gold instead of toward pink-white, which is
    // what whitening a red glow directly produced.
    //
    // AN AUTHORED `colour.hot` WINS — same rule, same reason, as the tail
    // below, and `hot` existed as a documented field with NO reader until
    // 26/08/2026: every preset assigned it and nothing consumed it, so the
    // header's "the hot centre" described a value that could not reach the
    // shader. Gated on alpha exactly like `tail`, so the four presets that
    // leave it zeroed keep the material-derived colour byte for byte.
    //
    // What it is FOR: the gradient route walks toward the element's own hot
    // tone, which for Fire is gold ({255,180,50} at 0.20) — an element that
    // burns hotter than its own palette has no way to say so. Conjured light
    // is that case: its centre is white, not a deeper shade of its hue.
    Color hotTarget = (r->colour.hot.a > 0)
                          ? r->colour.hot
                          : ColorGradient_Sample(m->hotGrad, 0.20f);
    out->hotColor = ColorLerp(base, hotTarget, r->colour.coreIntensity);
    out->hotColor.a = 255;
    // An AUTHORED tail wins. The computed blend walks `base` toward `m->body`,
    // so a preset whose head already IS `m->body` blends a colour toward itself
    // and the ramp silently becomes a no-op — head and tail identical, which is
    // one flat hue down the whole trail. `colour.tail` exists for that case.
    if (r->colour.tail.a > 0)
    {
        out->tailColor = r->colour.tail;
        out->tailColor.a = 255;
    }
    else
    {
        out->tailColor = (Color){
            (unsigned char)(base.r * (1.0f - r->colour.tailDarken) + m->body.r * r->colour.tailDarken),
            (unsigned char)(base.g * (1.0f - r->colour.tailDarken) + m->body.g * r->colour.tailDarken),
            (unsigned char)(base.b * (1.0f - r->colour.tailDarken) + m->body.b * r->colour.tailDarken), 255};
    }

    // The archetype, straight off the recipe. These were derived from unrelated
    // mask/colour fields so that no constant had to be written down; the result
    // was that editing a tail knob re-sampled the surface. TrailStrandConfig.
    // WHERE THE CORE IS, both halves. Zero means "unset" on each and the
    // shader falls back to its own former hardcode, so a preset that authors
    // neither is bit-identical to before they existed.
    out->coreHalfWidth = r->colour.coreWidth;
    out->coreDensityGate = r->colour.coreDensityGate;
    out->wispMix = r->strand.fineMix;
    out->strandGain = r->strand.gain;
    out->flowStrength = r->strand.flowDistort;
    out->bundleWeight = r->strand.thirdWeight;
}

const TrailRecipe *VFX_TrailGetPresetRecipe(TrailPresetId p)
{
    TrailPresets_Build();
    if (p < 0 || p >= TRAIL_PRESET_COUNT) p = TRAIL_PRESET_BLADE;
    return &k_trailPresets[p];
}

static const TrailRecipe *TrailPresetRecipe(TrailPresetId p)
{
    return VFX_TrailGetPresetRecipe(p);
}

void VFX_TrailApplyMotionConfig(const VFX_MotionRibbonConfig *cfg)
{
    if (!cfg || cfg->preset < 0 || cfg->preset >= TRAIL_PRESET_COUNT) return;
    TrailPresets_Build();
    TrailRecipe *r = &k_trailPresets[cfg->preset];
    if (cfg->hdrGain > 0.0f) r->hdrGain = cfg->hdrGain;
    if (cfg->bodyOpacity >= 0.0f) r->bodyOpacity = cfg->bodyOpacity;
    if (cfg->rollRate != 0.0f) r->rollRate = cfg->rollRate;
    if (cfg->rollSpeed != 0.0f) r->rollSpeed = cfg->rollSpeed;
    if (cfg->driftY != 0.0f) r->drift.y = cfg->driftY;
    if (cfg->jitterAmp > 0.0f) r->jitter.x = cfg->jitterAmp;
    if (cfg->widthTaper > 0.0f) r->widthProf.x = cfg->widthTaper;
}

static int SweptTrail_LayerCount(TrailPresetId kind)
{
    return TrailPresetRecipe(kind)->layerCount;
}

// The recipe is COPIED into the pool slot, not pointed at: the renderer holds a
// pointer to it for the trail's whole life, and a per-instance sheet or a live
// tunable has to be able to move without editing the shared preset row. Same
// lifetime contract as `layers` — pool storage, never a caller's stack.
static void SweptTrail_ConfigureLayers(VC_SweptTrail *s)
{
    int count = SweptTrail_LayerCount(s->kind);
    for (int L = 0; L < count; L++)
        s->layers[L] = k_sweptLayers[s->kind][L];

    int strandLim = (s->strands > 0) ? s->strands : 1;
    if (strandLim > SWEPT_STRANDS_MAX)
        strandLim = SWEPT_STRANDS_MAX;
    for (int c = 0; c < strandLim; c++)
    {
        s->strandRecipe[c] = k_trailStrands[s->kind][c];
        s->strandRecipe[c].layers = s->layers;
        s->strandRecipe[c].layerCount = count;
        if (TrailMotionOf(s->kind)->sweptKnobs)
            s->strandRecipe[c].bodyOpacity = s_sweptBodyOpacity;
    }
    s->recipe = s->strandRecipe[0];
    s->recipe.layers = s->layers;

    // WHERE THE SHEET COMES FROM, in priority order: a per-instance surface, the
    // preset's runtime-generated sheet, or the registry profile it names.
    const Texture2D *body = NULL;
    if (s->hasSurface && s->surface.texture.id != 0)
        body = &s->surface.texture;
    else if (s->recipe.sheetOverride != NULL)
        body = s->recipe.sheetOverride;
    else
    {
        const VFX_SurfaceProfile *prof = VFX_SurfaceRegistry_Get(s->recipe.surface);
        if (prof != NULL && prof->body.id > 0)
        {
            s_trailSheet[s->kind] = prof->body;
            SetTextureFilter(s_trailSheet[s->kind], TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(s_trailSheet[s->kind], TEXTURE_WRAP_REPEAT);
            body = &s_trailSheet[s->kind];
        }
        else
        {
            body = &s_sweptBodyTex;
        }
    }
    s->recipe.sheetOverride = body;
    for (int c = 0; c < s->strands && c < SWEPT_STRANDS_MAX; c++)
        s->strandRecipe[c].sheetOverride = body;

    s->layers[count > 1 ? 1 : 0].texture = body;
    if (count >= 2)
        s->layers[0].texture = (s_sweptHaloTex.id != 0) ? &s_sweptHaloTex : NULL;
    if (count == 3)
    {
        s->layers[2].texture = s->layers[0].texture;
        s->layers[2].alphaMul *= s_sweptCoreHot;
    }
}

// The tail→head colour ramp, one per material, built on first use.
static const ColorGradient *SweptTrail_Gradient(VC_MaterialId mat)
{
    return VC_ElementRamp(mat);
}

static TrailLayer s_trailPresetLayers[TRAIL_PRESET_COUNT][3];
static bool s_trailPresetLayersReady[TRAIL_PRESET_COUNT];

const char *VFX_TrailPreset_Name(TrailPresetId preset)
{
    static const char *const names[TRAIL_PRESET_COUNT] = {
        "Blade (Kiem Khi)", "Main Energy", "Wisp", "Backdrop",
        "Energy Silk", "Smoke (Yen Vu)", "Magic Plume", "Water Stream",
        "Sword Comet (Phi Kiem)", "Silk (Tien Doi)", "Wood Spiral (Linh Toan)",
        "Lightning (Loi Dien)", "Fire Jet (Hoa Diem)", "Dragon (Long Khi)",
        "Ink (Mac Tich)", "Talisman (Phu Van)", "Ice Shard (Han Bang)",
        "Wind Blade (Phong Nhan)", "Cross Beam (Thap Tu)", "Demonic (Ma Khi)",
        "Taiji (Thai Cuc)", "Galaxy (Tinh Ha)"
    };
    if (preset < 0 || preset >= TRAIL_PRESET_COUNT) return names[TRAIL_PRESET_BLADE];
    return names[preset];
}

int VFX_TrailPresetStrandCount(TrailPresetId preset)
{
    if (preset < 0 || preset >= TRAIL_PRESET_COUNT) return 1;
    return SweptTrail_StrandCount(preset, false);
}

bool VFX_TrailConfigApplyStrandPreset(TrailConfig *cfg, TrailPresetId preset, int strand, VC_MaterialId mat)
{
    if (!cfg) return false;
    if (preset < 0 || preset >= TRAIL_PRESET_COUNT) preset = TRAIL_PRESET_WISP;
    SweptTrail_InitShared();
    TrailPresets_Build();
    int count = SweptTrail_StrandCount(preset, false);
    if (strand < 0) strand = 0;
    if (strand >= count) strand = count - 1;

    const TrailRecipe *r = &k_trailStrands[preset][strand];
    int layerCount = r->layerCount;
    if (layerCount < 1) layerCount = 1;
    if (layerCount > 3) layerCount = 3;

    if (!s_trailPresetLayersReady[preset]) {
        for (int L = 0; L < layerCount; L++)
            s_trailPresetLayers[preset][L] = k_sweptLayers[preset][L];
        const Texture2D *body = NULL;
        if (r->sheetOverride != NULL) {
            body = r->sheetOverride;
        } else {
            const VFX_SurfaceProfile *prof = VFX_SurfaceRegistry_Get(r->surface);
            if (prof != NULL && prof->body.id > 0) {
                s_trailSheet[preset] = prof->body;
                SetTextureFilter(s_trailSheet[preset], TEXTURE_FILTER_BILINEAR);
                SetTextureWrap(s_trailSheet[preset], TEXTURE_WRAP_REPEAT);
                body = &s_trailSheet[preset];
            } else {
                body = &s_sweptBladeTex;
            }
        }
        s_trailPresetLayers[preset][layerCount > 1 ? 1 : 0].texture = body;
        if (layerCount >= 2)
            s_trailPresetLayers[preset][0].texture = (s_sweptHaloTex.id != 0) ? &s_sweptHaloTex : NULL;
        if (layerCount == 3)
            s_trailPresetLayers[preset][2].texture = s_trailPresetLayers[preset][0].texture;
        s_trailPresetLayersReady[preset] = true;
    }

    bool hasExplicitMat = (mat >= 0 && mat < VC_MAT_COUNT);
    VC_MaterialId effMat = hasExplicitMat ? mat : VC_MAT_FIRE;
    const VFX_ElementMaterial *m = VFX_Material(effMat);
    Color base = r->tintSource == TRAIL_TINT_NEUTRAL ? (Color){236, 236, 240, 255} :
                 r->tintSource == TRAIL_TINT_BODY ? m->body : m->glow;

    cfg->material.recipe = r;
    cfg->material.contrastProfile = r->colour.contrast;
    cfg->material.bodyOpacity = r->bodyOpacity;
    TrailRecipe_ToLegacyMaterial(r, m, base, &cfg->material, &cfg->deform);
    if (hasExplicitMat && r->style > 0.5f && preset != TRAIL_PRESET_SMOKE) {
        cfg->material.colRamp[0] = VC_MixColor(m->soft, (Color){12, 14, 20, 255}, 0.55f);
        cfg->material.colRamp[1] = m->body;
        cfg->material.colRamp[2] = m->glow;
        cfg->material.colRamp[3] = VC_Whiten(m->glow, 0.72f);
    }

    cfg->layers = s_trailPresetLayers[preset];
    cfg->layerCount = layerCount;
    const Texture2D *primaryTex = s_trailPresetLayers[preset][layerCount > 1 ? 1 : 0].texture;
    cfg->tex = primaryTex ? *primaryTex : (Texture2D){0};

    const TrailMotion *motion = TrailMotionOf(preset);
    cfg->widthEnvelope = motion->widthEnvelope;
    cfg->widthCurve = motion->curves ? &s_sweptWidthCurve[preset] : NULL;
    cfg->alphaCurve = motion->curves ? &s_sweptAlphaCurve[preset] : NULL;
    cfg->gradient = r->colour.useElementRamp ? SweptTrail_Gradient(effMat) : NULL;
    cfg->tint = VC_WithAlpha(base, r->tintAlpha);
    cfg->ribbonMode = (RibbonMode)r->ribbonMode;
    cfg->fixedNormal = r->fixedNormal;
    cfg->blendMode = r->additive ? BLEND_ALPHA_PREMULTIPLY : BLEND_ALPHA;
    cfg->useCustomBlendMode = true;
    cfg->disableInnerCore = true;
    cfg->smoothSpline = true;
    return true;
}

bool VFX_TrailConfigApplyPreset(TrailConfig *cfg, TrailPresetId preset, VC_MaterialId mat)
{
    return VFX_TrailConfigApplyStrandPreset(cfg, preset, 0, mat);
}

bool VFX_TrailRibbonApplyStrandPreset(TrailRibbonConfig *config, TrailPresetId preset, int strand, VC_MaterialId mat)
{
    if(!config || preset < 0 || preset >= TRAIL_PRESET_COUNT) return false;
    SweptTrail_InitShared();
    int count = SweptTrail_StrandCount(preset, false);
    if(strand < 0) strand = 0;
    if(strand >= count) strand = count - 1;

    VC_SweptTrail surface = {0};
    surface.kind = preset;
    surface.matId = mat;
    surface.strands = count;
    SweptTrail_ConfigureLayers(&surface);
    const TrailRecipe *r = &surface.strandRecipe[strand];
    const VFX_ElementMaterial *m = VFX_Material(mat);
    Color base = r->tintSource == TRAIL_TINT_NEUTRAL ? (Color){236, 236, 240, 255} :
                 r->tintSource == TRAIL_TINT_BODY ? m->body : m->glow;
    TrailRibbonAppearance *a = &config->appearance;
    memset(a, 0, sizeof(*a));
    a->enabled = true;
    a->material.recipe = &k_trailStrands[preset][strand];
    a->material.contrastProfile = r->colour.contrast;
    a->material.bodyOpacity = r->bodyOpacity;
    TrailRecipe_ToLegacyMaterial(r, m, base, &a->material, &a->deform);
    a->deform.mode = 0; /* World-space geometry belongs to Motion. */
    a->layerCount = r->layerCount;
    for(int i = 0; i < a->layerCount; i++) a->layers[i] = surface.layers[i];
    const TrailMotion *motion = TrailMotionOf(preset);
    a->widthEnvelope = motion->widthEnvelope;
    a->widthCurve = motion->curves ? &s_sweptWidthCurve[preset] : NULL;
    a->alphaCurve = motion->curves ? &s_sweptAlphaCurve[preset] : NULL;
    a->gradient = r->colour.useElementRamp ? SweptTrail_Gradient(mat) : NULL;
    a->ribbonMode = r->ribbonMode;
    a->fixedNormal = r->fixedNormal;
    a->blendMode = (r->add > 0.5f || r->additive) ? BLEND_ALPHA_PREMULTIPLY : BLEND_ALPHA;
    config->color = VC_WithAlpha(base, r->tintAlpha);
    config->texture = r->sheetOverride ? *r->sheetOverride : (Texture2D){0};
    if (r->radiusDefault > 0.001f && k_trailPresets[preset].radiusDefault > 0.001f) {
        config->widthM *= (r->radiusDefault / k_trailPresets[preset].radiusDefault);
    }
    config->backend = TRAIL_RIBBON_CPU_ONLY;
    return true;
}

bool VFX_TrailRibbonApplyPreset(TrailRibbonConfig *config, TrailPresetId preset, VC_MaterialId mat)
{
    return VFX_TrailRibbonApplyStrandPreset(config, preset, 0, mat);
}

// ── Strand plumbing ─────────────────────────────────────────────────────────

static TrailEntity *SweptTrail_Strand(const VC_SweptTrail *s, int slot, int strand)
{
    int id = s->strandId[strand];
    if (id < 0)
        return NULL;
    TrailEntity *t = GetTrail(id);
    if (!t || !t->active || t->ownerTag != (SWEPT_TAG_BASE | (slot << 4) | strand))
        return NULL;
    return t;
}

static void SweptTrail_SetAnchoredHelix(int handle, Vector3 axis, float radius,
                                        float turns, float phase)
{
    if (handle < 0 || handle >= SWEPT_MAX || !s_swept[handle].active)
        return;

    VC_SweptTrail *s = &s_swept[handle];
    for (int strand = 0; strand < s->strands; strand++)
    {
        TrailEntity *t = SweptTrail_Strand(s, handle, strand);
        if (!t)
            continue;
        t->helixAxis = axis;
        t->helixRadius = radius;
        t->helixTurns = turns;
        t->helixPhase = phase;
    }
}

static int SweptTrail_SpawnStrand(const VC_SweptTrail *s, int slot, int strand)
{
    const VFX_ElementMaterial *m = VFX_Material(s->matId);
    TrailConfig cfg = {0};
    cfg.type = TRAIL_TYPE_FOLLOWER;
    cfg.pos = Vector3Transform((Vector3){0.0f, 0.0f, 0.0f}, *s->xf);
    cfg.life = 1.0e6f;
    const TrailRecipe *rec = (strand >= 0 && strand < s->strands) ? &s->strandRecipe[strand] : &s->recipe;
    cfg.thick = rec->radiusDefault > 0.001f ? rec->radiusDefault : 0.05f;
    cfg.tint = WHITE;
    const TrailMotion *mot = TrailMotionOf(s->kind);
    // Two encodings of the along-trail ramp, one concept. The swept presets take
    // the element's authored N-stop gradient; the strand presets cool toward a
    // tone computed from the material, which is what `tailDarken` is for.
    if (rec->colour.useElementRamp)
        cfg.gradient = SweptTrail_Gradient(s->matId);
    // An unpopulated curve evaluates to 0, not to 1 — passing one a preset never
    // authored zeroes the strip's width and alpha while every other symptom
    // (history, thickness, texture, material mode) still looks healthy.
    cfg.widthCurve = mot->curves ? &s_sweptWidthCurve[s->kind] : NULL;
    cfg.alphaCurve = mot->curves ? &s_sweptAlphaCurve[s->kind] : NULL;
    cfg.widthEnvelope = mot->widthEnvelope;
    cfg.forceField = mot->cloth ? &s_sweptCloth[s->kind] : NULL;
    cfg.ownerTag = SWEPT_TAG_BASE | (slot << 4) | strand;
    cfg.priority = VFX_PRIORITY_LOW;
    // PREMULTIPLIED, not additive, for every emitting preset (19-20/08/2026).
    // The predicate is unchanged — what it SELECTS changed. Additive can only
    // add, so on a background already near 1.0 an emitting trail has nothing
    // left to say: measured at warmup 90 on white, MAIN / ENERGY / WISP each
    // darkened 0.0% of their own footprint, i.e. they were pure light on a
    // surface that was already full. §5.2's law does both jobs from one draw —
    // high coverage pulls toward `src` (it cuts a silhouette), coverage near 0
    // decays to `src + dst` (it still adds light). SMOKE keeps BLEND_ALPHA: it
    // does not emit, and the policy puts non-emitting effects on alpha.
    cfg.blendMode = rec->additive ? BLEND_ALPHA_PREMULTIPLY : BLEND_ALPHA;
    // BLEND_ALPHA is enum value 0, so without this flag the legacy fallback
    // reads zero as "unspecified" and silently draws additive — which for the
    // smoke preset turns an occluding plume back into a glow.
    cfg.useCustomBlendMode = true;
    cfg.minVertexDistance = SWEPT_MIN_VERTEX;
    /* Spawn-per-unit is the generic ribbon contract.  This retains the small
     * remainder in TrailEntity history, so 20/60/240 FPS lay the same strip. */
    cfg.spacingMeters = (mot->sampleHz > 0.0f) ? 0.10f : 0.10f;
    // BLADE lies in the plane of the swing — a broad sheet from the front and a
    // thin edge from the side, which IS the sense of a real object moving. The
    // other two are camera-facing, the mode that never pinches on a curve.
    cfg.ribbonMode = rec->ribbonMode;
    cfg.fixedNormal = rec->fixedNormal;
    cfg.disableInnerCore = true; // superseded by the layer stack / the hot core
    // ── THE WHOLE MATERIAL, in one assignment ───────────────────────────────
    // Everything the fragment stage needs now travels as the recipe. The
    // per-mode field bags this replaced are what let a fix land in one of three
    // copies; there is nothing left here to forget to set.
    cfg.material.recipe = rec;
    cfg.material.contrastProfile = rec->colour.contrast;
    cfg.material.bodyOpacity = rec->bodyOpacity;
    {
        const VFX_ElementMaterial *em = VFX_Material(s->matId);
        Color base;
        switch (rec->tintSource)
        {
        case TRAIL_TINT_NEUTRAL: base = (Color){236, 236, 240, 255}; break;
        case TRAIL_TINT_BODY:    base = em->body; break;
        default:                 base = em->glow; break;
        }
        cfg.tint = VC_WithAlpha(base, rec->tintAlpha);
        TrailRecipe_ToLegacyMaterial(rec, em, base, &cfg.material, &cfg.deform);
    }
    cfg.layers = s->layers;
    cfg.layerCount = rec->layerCount;
    if (mot->sweptKnobs)
    {
        cfg.uvMetresPerTile = (s_sweptTile > 0.05f) ? s_sweptTile : 0.05f;
        cfg.uvScrollSpeed = SWEPT_FLOW_SPEED * s_sweptFlow;
    }
    // Node CONSTRAINTS belong to the cloth simulation, not to every trail. A
    // strand preset's shape is the wave field in UV; pulling its nodes back
    // toward a home position and re-ordering them bends the laid path the waves
    // are anchored to, which shows up as a bulge at the head rather than as the
    // even braid the sheet was authored for.
    cfg.nodeHomeSpring = mot->cloth ? SWEPT_HOME_SPRING : 0.0f;
    cfg.nodeHomeMaxDev = mot->cloth ? SWEPT_HOME_MAX_DEV : 0.0f;
    cfg.nodeOrderFrac = mot->cloth ? SWEPT_ORDER_FRAC : 0.0f;
    cfg.sampleHz = 0.0f; /* spacingMeters, not a clock, owns node density */
    cfg.teleportSpeed = mot->teleportSpeed;
    cfg.idleSpeed = mot->idleSpeed;
    /* All Motion Ribbon presets share the Catmull-Rom ribbon draw path. Keep
     * its minimum 30-point subdivision enabled for longer paths so 10 cm
     * simulation spacing does not become visible as a faceted silhouette.
     * Render density is a ribbon geometry requirement, not a style choice. */
    cfg.smoothSpline = true;
    cfg.trailLength = (float)SweptTrail_MaxNodesFor(s->kind, s->lifetime);
    cfg.useFlowMap = s->hasSurface && s->surface.flowMap.id != 0;
    cfg.flowMap = cfg.useFlowMap ? &s->surface.flowMap : NULL;
    cfg.flowSpeed = s->hasSurface ? s->surface.flowSpeed : 0.0f;
    cfg.flowStrength = s->hasSurface ? s->surface.flowStrength : 0.0f;
    cfg.flowTiling = (s->hasSurface && s->surface.flowTiling > 0.0f)
                         ? s->surface.flowTiling : 1.0f;
    cfg.noiseMask = (s->hasSurface && s->surface.noiseMask.id != 0)
                        ? &s->surface.noiseMask : NULL;
    cfg.dissolve = s->hasSurface ? s->surface.dissolve : 0.0f;
    cfg.maskTiling = (s->hasSurface && s->surface.maskTiling > 0.0f)
                         ? s->surface.maskTiling : 1.0f;
    (void)m;
    int id = SpawnTrailEntity(cfg);
    if (id >= 0)
        Trail_AttachToTransform(id, s->xf, (Vector3){0.0f, 0.0f, 0.0f});
    // ONE LINE PER STRAND, unconditional. "It looks the same as before" and "the
    // new path is not running" are indistinguishable on screen, and three rounds
    // have now been spent reading code to tell them apart. This says which.
    TraceLog(LOG_INFO,
             "VFX_SWEPT: slot %d strand %d — style %d, shape %s, radial %d, "
             "tier %d, requested width %.2f m",
             slot, strand, (int)s->kind,
             "ribbon",
             cfg.tubeRadialSegs, (int)GfxQuality_Get(), s->width);
    return id;
}

// ── Public API ───────────────────────────────────────────────────────────────

int VFX_ComposeTrailEx(const Matrix *followTransform, VC_MaterialId mat,
                             float width, float lifetime, TrailPresetId kind,
                             const VFX_TrailSurface *surface)
{
    SweptTrail_InitShared();
    if (!followTransform)
    {
        TraceLog(LOG_WARNING, "VFX_SWEPT: NULL transform — no trail created");
        return -1;
    }
    if (kind < TRAIL_PRESET_BLADE || kind >= TRAIL_PRESET_COUNT)
    {
        TraceLog(LOG_WARNING,
                 "VFX_TRAIL: preset %d is out of range — clamped to BLADE.",
                 (int)kind);
        kind = TRAIL_PRESET_BLADE;
    }
    // A preset's authored radius when the caller does not care. The strand
    // presets are authored at a fixed half-width (their waves swing inside it),
    // which is why they carry a bigger default than the swept ones.
    if (width <= 0.0f)
        width = TrailPresetRecipe(kind)->radiusDefault > 0.0f
                    ? TrailPresetRecipe(kind)->radiusDefault : 0.22f;
    if (lifetime <= 0.0f)
        lifetime = 0.5f;

    int slot = -1;
    for (int i = 0; i < SWEPT_MAX; i++)
    {
        if (!s_swept[i].active)
        {
            slot = i;
            break;
        }
    }
    if (slot < 0)
    {
        // Announced: a trail that never appears and a trail that was never
        // requested look identical on screen (core/CLAUDE.md §4).
        slot = s_sweptNextSerial % SWEPT_MAX;
        TraceLog(LOG_WARNING, "VFX_SWEPT: pool full (%d) — recycling slot %d",
                 SWEPT_MAX, slot);
        VFX_KillTrail(slot);
    }
    s_sweptNextSerial++;

    VC_SweptTrail *s = &s_swept[slot];
    s->active = true;
    s->xf = followTransform;
    s->matId = mat;
    s->kind = kind;
    s->hasSurface = (surface != NULL);
    s->surface = surface ? *surface : (VFX_TrailSurface){0};
    s->width = width;
    s->lifetime = lifetime;
    s->widthTarget = 1.0f;
    s->widthLevel = 1.0f;
    s->sparkAcc = 0.0f;
    s->normal = (Vector3){0.0f, 1.0f, 0.0f};
    s->hasNormal = false;
    s->lateralAxis = (Vector3){0.0f, 1.0f, 0.0f};
    s->hasLateral = false;
    s->hasLateralApplied = false;
    s->wasFrozen = false;
    s->widthLogged = false;
    s->strands = SweptTrail_StrandCount(kind, GfxQuality_Get() < GFX_MED);
    SweptTrail_ConfigureLayers(s);
    for (int k = 0; k < SWEPT_STRANDS_MAX; k++)
        s->strandId[k] = -1;
    for (int k = 0; k < s->strands; k++)
        s->strandId[k] = SweptTrail_SpawnStrand(s, slot, k);
    return slot;
}

int VFX_ComposeTrail(const Matrix *followTransform, VC_MaterialId mat,
                           float width, float lifetime, TrailPresetId kind)
{
    return VFX_ComposeTrailEx(followTransform, mat, width, lifetime, kind, NULL);
}

// Per-instance EMISSION lift. `hdrGain` is the recipe field bloom actually
// catches (> 1 is what clears the bright pass's threshold), and every trail
// carries its OWN copy of the row — so this brightens one ribbon without
// touching the preset, which several other effects are measured against.
//
// It exists because BACKDROP is authored as a wide DIM underlay meant to sit
// behind another trail, and the charge converge wants that same broad soft shape
// as the visible thing: bright and blooming, alone. Raising the shared row would
// have taken the fixtures that measure BACKDROP's darkening with it.
void VFX_TrailSetHdrGain(int handle, float gain)
{
    if (handle < 0 || handle >= SWEPT_MAX || !s_swept[handle].active)
        return;
    if (gain < 0.0f) gain = 0.0f;
    if (gain > 12.0f) gain = 12.0f;   // past the tone map's white-hot band
    VC_SweptTrail *s = &s_swept[handle];
    s->recipe.hdrGain = gain;
    // The recipe copy alone is not enough: every strand ENTITY took its own copy
    // of the material when it was created, and that copy is what the draw reads.
    for (int c = 0; c < s->strands; c++)
        if (s->strandId[c] >= 0) Trail_SetHdrGain(s->strandId[c], gain);
}

void VFX_TrailSetWidth(int handle, float width01)
{
    if (handle < 0 || handle >= SWEPT_MAX || !s_swept[handle].active)
        return;
    if (width01 < 0.0f)
        width01 = 0.0f;
    if (width01 > 1.0f)
        width01 = 1.0f;
    // Only the TARGET moves; Update ramps toward it. Assigning straight through
    // is what makes a wind-down pop.
    s_swept[handle].widthTarget = width01;
}

// Ends emission while PRESERVING the laid ribbon, so it drifts and dissolves on
// its own instead of popping out of existence. Detaching keeps the history;
// VFX_KillTrail() is the immediate cut.
void VFX_Trail_Stop(int trailId)
{
    if (trailId < 0 || trailId >= SWEPT_MAX || !s_swept[trailId].active)
        return;
    VC_SweptTrail *s = &s_swept[trailId];
    for (int c = 0; c < s->strands; c++)
    {
        if (s->strandId[c] >= 0)
            Trail_AttachToTransform(s->strandId[c], NULL, (Vector3){0.0f, 0.0f, 0.0f});
    }
    s->active = false;
    s->xf = NULL;
}

// IMMEDIATE CUT — the ribbon is GONE this frame, history and all.
//
// Stop and Kill both DETACH and let the strip drain, because a weapon trail that
// vanished mid-swing would pop. An ABSORBED ribbon is the opposite case: the
// charge converge's streamers are drawn into a ball and are supposed to end
// there, and a strip that keeps drifting and fading in open space after its head
// arrived is exactly the "lượn lờ" the effect exists not to do.
//
// Pair it with a width ramp to nothing over the last stretch (VFX_TrailSetWidth)
// — cutting a full-width strip is still a pop; cutting one that has already
// tapered to a thread is not.
void VFX_Trail_Extinguish(int handle)
{
    if (handle < 0 || handle >= SWEPT_MAX)
        return;
    VC_SweptTrail *s = &s_swept[handle];
    for (int k = 0; k < SWEPT_STRANDS_MAX; k++)
    {
        if (s->strandId[k] >= 0)
        {
            // Detach FIRST: the entity holds the caller's Matrix, and killing it
            // while still attached leaves one frame where the pool entry is read
            // with a pointer the caller may already have dropped.
            Trail_AttachToTransform(s->strandId[k], NULL, (Vector3){0.0f, 0.0f, 0.0f});
            KillTrail(s->strandId[k]);
        }
        s->strandId[k] = -1;
    }
    s->active = false;
    s->xf = NULL;
}

void VFX_KillTrail(int handle)
{
    if (handle < 0 || handle >= SWEPT_MAX)
        return;
    VC_SweptTrail *s = &s_swept[handle];
    // DETACH rather than kill. Cutting a ribbon out of existence mid-swing is a
    // pop; detaching stops the feed, and the strands then drain their own
    // history and fade — the wind-down the caller wanted.
    //
    // And detaching is not optional. The entity holds the CALLER'S Matrix, so a
    // strand still attached after the caller's storage goes out of scope is a
    // read after free every frame until the idle fade finishes.
    for (int k = 0; k < SWEPT_STRANDS_MAX; k++)
    {
        TrailEntity *t = SweptTrail_Strand(s, handle, k);
        if (t)
            Trail_AttachToTransform(s->strandId[k], NULL, (Vector3){0.0f, 0.0f, 0.0f});
        s->strandId[k] = -1;
    }
    s->active = false;
    s->xf = NULL;
}

// ── Per-frame ────────────────────────────────────────────────────────────────

// Metres of tip path currently inside the tail window, walked from the entity's
// own history. This is what the aspect cap is measured against — the length the
// tip ACTUALLY travelled, not the caller's idea of it.
static float SweptTrail_TravelLength(const TrailEntity *t)
{
    if (t->historyCount < 2)
        return 0.0f;
    float total = 0.0f;
    int i = t->historyHead;
    for (int n = 0; n < t->historyCount - 1; n++)
    {
        int prev = (i - 1 + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT;
        total += Vector3Distance(t->history[i], t->history[prev]);
        i = prev;
    }
    return total;
}

// The swing plane. Three samples spanning the tail give two chords; their cross
// product is along the axis the tip is turning about.
//
// WHICH SIDE OF THE STRIP THIS PUTS u = 0 ON, and it is not a matter of taste.
// The ribbon strip emits u = 0 at center + side*halfWidth with
// side = normalize(cross(tangent, normal)). For a tip turning at angular
// velocity w about a radius r, tangent = w x r and normal here is along w, so
//     side = (w x r) x ŵ = r(w·ŵ) - w(r·ŵ) = |w| r     for r ⊥ w,
// i.e. side points radially OUTWARD — u = 0 is the outer edge of the swing, the
// line the blade itself traced.
//
// Sign: cross(chord1, chord2) already carries the turn's handedness, so it is
// used unflipped. At an inflection (the crossing of a figure-eight) the plane
// genuinely reverses; the normal is SNAPPED there rather than interpolated,
// because lerping across a sign change passes through a degenerate normal and
// the strip would collapse for a few frames. Curvature is ~0 at an inflection,
// so the snap is invisible.
static void SweptTrail_UpdateNormal(VC_SweptTrail *s, const TrailEntity *t)
{
    int span = t->historyCount - 1;
    if (span < 2)
        return;
    int half = span / 2;
    Vector3 c = t->history[t->historyHead];
    Vector3 b = t->history[(t->historyHead - half + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT];
    Vector3 a = t->history[(t->historyHead - span + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT];
    Vector3 n = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, b));
    if (Vector3LengthSqr(n) < 1e-10f)
        return; // straight line: keep the last plane
    n = Vector3Normalize(n);
    if (!s->hasNormal || Vector3DotProduct(n, s->normal) < 0.0f)
    {
        s->normal = n; // first sample, or an inflection
        s->hasNormal = true;
    }
    else
    {
        s->normal = Vector3Normalize(Vector3Lerp(s->normal, n, 0.25f));
    }

    // The SAME axis, sign-stabilised, and the two must not be conflated.
    // `normal` carries the true handedness of the turn, which is what BLADE's
    // masked strip needs. FILAMENT uses this axis to spread its strands, and
    // there the sign flip at an inflection is a BUG: the offsets jump from +o to
    // -o in one frame, every strand's newest node teleports across the bundle,
    // and the threads knot together at the head.
    Vector3 lat = s->normal;
    if (s->hasLateral && Vector3DotProduct(lat, s->lateralAxis) < 0.0f)
        lat = Vector3Negate(lat);
    s->lateralAxis = lat;
    s->hasLateral = true;
}

static void VC_SweptTrail_Update(float dt)
{
    if (dt <= 0.0f)
        return;

    // The procedural streak sheet is the swept presets' body. The strand presets
    // name a registry surface instead and resolve it per preset at spawn, so
    // this is a fallback, not a global override.
    s_sweptBodyTex = s_sweptBladeTex;

    for (int i = 0; i < SWEPT_MAX; i++)
    {
        VC_SweptTrail *s = &s_swept[i];
        if (!s->active)
            continue;
        SweptTrail_ConfigureLayers(s);

        // Ramped width — never popped.
        float k = 1.0f - expf(-dt * 6.0f);
        s->widthLevel += (s->widthTarget - s->widthLevel) * k;

        bool frozen = false;
        const TrailEntity *lead = NULL;

        const TrailMotion *mot = TrailMotionOf(s->kind);
        for (int c = 0; c < s->strands; c++)
        {
            TrailEntity *t = SweptTrail_Strand(s, i, c);
            if (!t)
            {
                // Evicted or recycled under us. Respawning is why the tag
                // exists: eviction becomes self-healing instead of fatal.
                s->strandId[c] = SweptTrail_SpawnStrand(s, i, c);
                continue;
            }
            if (c == 0)
                lead = t;

            // Re-pushed every frame, not baked at spawn: bodyOpacity is a
            // tunable, and a long-lived trail (cfg.life = 1e6) would otherwise
            // hold the value it was born with — the sweep would move nothing
            // until something respawned, which reads as "the knob is dead".
            // SAME sweptKnobs GATE as SweptTrail_ConfigureLayers: without it
            // this line re-killed the authored value once per frame, so even
            // fixing the spawn path alone would have changed nothing.
            if (TrailMotionOf(s->kind)->sweptKnobs)
                t->material.bodyOpacity = s_sweptBodyOpacity;

            // FREEZE, and it fills first: freezing a trail with one node holds
            // an EMPTY ribbon, and a dial that shows nothing reads as broken.
            frozen = (s_sweptFreeze >= 0.5f) &&
                     (t->historyCount >= SweptTrail_MaxNodesFor(s->kind, s->lifetime));
            Trail_SetFrozen(s->strandId[c], frozen);

            // Width from the length the tip ACTUALLY travelled, with the
            // caller's width as a ceiling.
            // The swept family's global knobs, or neutral 1.0 for a preset
            // that never had them. See TrailMotion::sweptKnobs.
            const float knobW = mot->sweptKnobs ? s_sweptWidthMul : 1.0f;
            const float knobA = mot->sweptKnobs ? s_sweptAlphaMul : 1.0f;
            float travel = SweptTrail_TravelLength(t);
            float strandRadius = (c < SWEPT_STRANDS_MAX && s->strandRecipe[c].radiusDefault > 0.001f)
                                     ? s->strandRecipe[c].radiusDefault
                                     : k_trailPresets[s->kind].radiusDefault;
            float refRadius = k_trailPresets[s->kind].radiusDefault > 0.001f
                                  ? k_trailPresets[s->kind].radiusDefault
                                  : 0.25f;
            float strandWidth = s->width * knobW * (strandRadius / refRadius);
            t->thickness = SweptTrail_HalfWidth(strandWidth,
                                                s->widthLevel, travel, s->kind);
            if (c < SWEPT_STRANDS_MAX && s->strandRecipe[c].style > 0.5f)
            {
                TrailRecipe_ToLegacyMaterial(&s->strandRecipe[c], VFX_Material(s->matId), WHITE, &t->material, &t->deform);
            }
            // THE NUMBER THAT DECIDES WHETHER ANY OF THIS IS VISIBLE. The width
            // is EARNED from the length the tip travelled, so a trail can be
            // configured perfectly and still draw as a hairline if the aspect
            // cap is holding it down. Reported once, when the history is full.
            if (!s->widthLogged && t->historyCount >= SweptTrail_MaxNodesFor(s->kind, s->lifetime))
            {
                TraceLog(LOG_INFO,
                         "VFX_SWEPT: slot %d strand %d — travelled %.2f m -> "
                         "radius %.3f m (%.2f m across). Ceiling was %.2f m.",
                         i, c, travel, t->thickness, t->thickness * 2.0f,
                         s->width * knobW * 0.5f);
                s->widthLogged = true;
            }
            // WHITE only where a GRADIENT carries the colour. A preset whose
            // colour lives in the tint (useElementRamp = false) would be bleached
            // to white every frame by this — the swept convention is
            // `cfg.tint = WHITE` precisely because its gradient owns the hue.
            if (s->recipe.colour.useElementRamp)
                t->tint = VC_WithAlpha(WHITE, (unsigned char)(255.0f * Clamp(knobA, 0.0f, 1.0f)));
            else
                t->tint.a = (unsigned char)((float)s->recipe.tintAlpha *
                                            Clamp(knobA, 0.0f, 1.0f));
            if (mot->sweptKnobs)
            {
                t->uvMetresPerTile = (s_sweptTile > 0.05f) ? s_sweptTile : 0.05f;
                t->uvScrollSpeed = SWEPT_FLOW_SPEED * s_sweptFlow;
            }
            t->flowSpeed = s->hasSurface ? s->surface.flowSpeed : 0.0f;
            t->flowStrength = s->hasSurface ? s->surface.flowStrength : 0.0f;
            t->flowTiling = (s->hasSurface && s->surface.flowTiling > 0.0f)
                                ? s->surface.flowTiling : 1.0f;
            t->dissolve = s->hasSurface ? s->surface.dissolve : 0.0f;
            t->maskTiling = (s->hasSurface && s->surface.maskTiling > 0.0f)
                                ? s->surface.maskTiling : 1.0f;

            if (c == 0)
            {
                SweptTrail_UpdateNormal(s, t);
                // SLEW the spread axis toward its target instead of applying
                // UpdateNormal's output directly. The target SNAPS at
                // inflections (see UpdateNormal), and a snapped axis whips
                // each strand's lateral tip across the bundle in ONE frame —
                // up to ~0.5 m, over the teleport threshold — so the trail
                // cuts and restarts from a single node over and over:
                // perpetual stop-start facets plus a stalled head. Slewing
                // turns the snap into a fast sweep: no cut, no kink node.
                // 9 rad/s keeps any lateral tip under ~7 m/s (cut is 25) while
                // tracking every sustained swing with only phase lag.
                if (s->hasLateral)
                {
                    if (!s->hasLateralApplied)
                    {
                        s->lateralApplied = s->lateralAxis;
                        s->hasLateralApplied = true;
                    }
                    else
                    {
                        Vector3 cur = Vector3Normalize(s->lateralApplied);
                        Vector3 want = Vector3Normalize(s->lateralAxis);
                        float d = Vector3DotProduct(cur, want);
                        d = (d < -1.0f) ? -1.0f : ((d > 1.0f) ? 1.0f : d);
                        if (d > 0.9999f)
                            s->lateralApplied = s->lateralAxis;
                        else
                        {
                            float maxStep = 9.0f * dt;
                            if (acosf(d) <= maxStep)
                                s->lateralApplied = s->lateralAxis;
                            else
                            {
                                float f = maxStep / acosf(d);
                                Vector3 mid = Vector3Add(Vector3Scale(cur, 1.0f - f),
                                                         Vector3Scale(want, f));
                                s->lateralApplied = (Vector3LengthSqr(mid) > 1e-10f)
                                                        ? Vector3Normalize(mid) : cur;
                            }
                        }
                    }
                }
            }
            if (s->kind == TRAIL_PRESET_BLADE)
                t->fixedNormal = s->normal;

            // FILAMENT's strands are spread along the swing-plane axis. Not a
            // fixed local offset: the axis is derived from the path the trail
            // has already travelled, so it only exists here and has to be
            // pushed in each frame.
            if (s->recipe.style <= 0.5f && s->strands > 1 && s->hasLateral)
                Trail_SetLateralOffset(s->strandId[c],
                                       Vector3Scale(s->hasLateralApplied ? s->lateralApplied : s->lateralAxis,
                                                    k_sweptSpread[c] * t->thickness *
                                                        s_sweptSpread));
        }

        if (frozen != s->wasFrozen)
        {
            TraceLog(LOG_INFO,
                     "VFX_SWEPT: slot %d %s — flow %.2f tiles/s still running",
                     i, frozen ? "FROZEN, only the flow moves" : "released",
                     SWEPT_FLOW_SPEED * s_sweptFlow);
            s->wasFrozen = frozen;
        }
        if (frozen || !lead)
            continue;

        // SPARKLE — the fourth layer of the reference sheet, and the only one
        // that is not geometry. A RATE, carried between frames.
        s->sparkAcc += dt * SWEPT_SPARK_RATE * s_sweptSpark;
        int sparks = (int)s->sparkAcc;
        if (sparks > 3)
            sparks = 3;
        s->sparkAcc -= (float)sparks;
        if (s->kind != TRAIL_PRESET_WATER && s_sweptSpark > 0.01f &&
            GfxQuality_Get() >= GFX_MED && lead->historyCount > 1)
        {
            const VFX_ElementMaterial *sm = VFX_Material(s->matId);
            for (int k2 = 0; k2 < sparks; k2++)
            {
                Vector3 jit = {(Random01() - 0.5f), (Random01() - 0.5f), (Random01() - 0.5f)};
                // ALONG the ribbon, not only off the head. Biased toward the
                // head (sqrt) so the shower is densest where the energy is,
                // without the tail going bare.
                int span = lead->historyCount - 1;
                int back = (int)(sqrtf(Random01()) * (float)span);
                Vector3 born = lead->history[(lead->historyHead - back + TRAIL_HISTORY_COUNT) %
                                             TRAIL_HISTORY_COUNT];
                ParticleConfig mote = {
                    .position = Vector3Add(born, Vector3Scale(jit, 0.09f)),
                    // MAGIC DUST, not sparks: "born, stay where they are, drift
                    // gently, then go." A spark thrown at a quarter of the tip's
                    // speed is grit leaving a grinder; dust hangs in the air the
                    // ribbon passed through. So the velocity is almost nothing
                    // and there is no stretch at all — a streaked dust mote is a
                    // contradiction.
                    .velocity = Vector3Scale(jit, 0.11f),
                    // Small and VERY bright: the sparkle comes from luminance,
                    // not from area. emissiveBoost pushes it over the bloom
                    // threshold, which turns a 1 cm dot into a star.
                    .radius = Math_Mix(0.006f, 0.013f, Random01()),
                    .lifetime = Math_Mix(0.55f, 1.40f, Random01()),
                    /* The fallback sprite owns an orange rim unless a gradient
                     * is explicit. Shed motes use one element hue, rather than
                     * the ribbon's body-to-head ramp: a loose particle changing
                     * violet to cyan reads as two mixed elements. */
                    .gradient = VC_ElementMoteRamp(s->matId),
                    /* The default spark's baked orange rim is not an element
                     * palette. This neutral structured twin keeps the bright
                     * core and soft rim, while the material alone supplies hue. */
                    .render.texture = ParticleSystem_ElementSparkSprite(),
                    .colorStart = VC_WithAlpha(VC_Whiten(sm->glow, 0.75f), 255),
                    .colorEnd = VC_WithAlpha(VC_Whiten(sm->glow, 0.30f), 0),
                    // The TWINKLE. One shared curve would pulse every mote in
                    // lockstep, so each gets a random lifetime instead and the
                    // curve's three beats land at different wall-clock moments.
                    .alphaCurve = &s_sweptTwinkle,
                    .render.blendMode = VFX_BLEND_ADDITIVE,
                    .render.unlit = 1,
                    .render.emissiveBoost = 1.9f,
                };
                /* One particle cannot use a texture as both a colour-neutral
                 * element rim and an untinted white core. Layer a compact
                 * DefaultSprite core over the element-coloured structured rim:
                 * its baked white-hot centre survives, while its tiny orange
                 * edge remains inside the larger element-coloured rim. */
                SpawnParticle(mote);
                mote.gradient = NULL;
                mote.colorStart = WHITE;
                mote.colorEnd = (Color){255, 255, 255, 0};
                mote.radius *= 0.38f;
                mote.render.texture = ParticleSystem_DefaultSprite();
                mote.render.emissiveBoost = 2.35f;
                SpawnParticle(mote);
            }
        }
    }
}

// Nothing to draw. DrawTrailEntities owns the ribbon now, and the sparkles
// belong to the particle system — which is the whole point of the port.
//
// The function stays because the Update/Draw3D PAIR is how a stateful
// composition declares itself to scripts/sync_vfx_test.py; without it the
// generator would not emit the update dispatch either, and the trail would
// silently never be fed.
static void VC_SweptTrail_Draw3D(Camera3D cam)
{
    (void)cam;
}

VFX_MotionRibbonConfig VFX_MotionRibbon_DefaultConfig(void)
{
    VFX_MotionRibbonConfig cfg = {0};
    cfg.preset = (int)TRAIL_PRESET_SWORD_COMET;
    cfg.material = (int)VC_MAT_WATER;
    cfg.width = 0.22f;
    cfg.lifetime = 2.0f;
    cfg.nodeCount = 32;
    cfg.fieldSpeed = 4.0f;
    cfg.swirlSpeed = 1.5f;
    cfg.turbulenceSpeed = 0.8f;
    cfg.fieldRadius = 2.5f;
    cfg.gravityScale = 0.05f;
    cfg.hdrGain = 1.8f;
    cfg.bodyOpacity = 0.85f;
    cfg.rollRate = 0.0f;
    cfg.rollSpeed = 0.0f;
    cfg.driftY = 0.0f;
    cfg.jitterAmp = 0.0f;
    cfg.widthTaper = 1.0f;
    return cfg;
}

int VFX_MotionRibbon_GetParams(VFX_MotionRibbonConfig *cfg, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfg || !outParams || maxParams <= 0) return 0;
    int n = 0;
    static const char * const presetNames[] = {
        "Blade (Kiem Khi)", "Main Energy", "Wisp", "Backdrop",
        "Energy Silk", "Smoke (Yen Vu)", "Magic Plume", "Water Stream",
        "Sword Comet (Phi Kiem)", "Silk (Tien Doi)", "Wood Spiral (Linh Toan)",
        "Lightning (Loi Dien)", "Fire Jet (Hoa Diem)", "Dragon (Long Khi)",
        "Ink (Mac Tich)", "Talisman (Phu Van)", "Ice Shard (Han Bang)",
        "Wind Blade (Phong Nhan)", "Cross Beam (Thap Tu)", "Demonic (Ma Khi)",
        "Taiji (Thai Cuc)", "Galaxy (Tinh Ha)"
    };
    static const char * const materialNames[] = {
        "Earth", "Fire", "Wood", "Metal", "Water", "Lightning"
    };

    #define RIBBON_PARAM_FLOAT(lbl, grp, field, lo, hi, step) \
        do { if (n < maxParams) outParams[n++] = (VFX_ParamDef){ \
            .name = lbl, .group = grp, .type = VFX_PARAM_FLOAT, \
            .valPtr = &cfg->field, .minFloat = lo, .maxFloat = hi, .stepFloat = step \
        }; } while (0)

    #define RIBBON_PARAM_INT(lbl, grp, field, lo, hi) \
        do { if (n < maxParams) outParams[n++] = (VFX_ParamDef){ \
            .name = lbl, .group = grp, .type = VFX_PARAM_INT, \
            .valPtr = &cfg->field, .minInt = lo, .maxInt = hi \
        }; } while (0)

    #define RIBBON_PARAM_ENUM(lbl, grp, field, lo, hi, names, count) \
        do { if (n < maxParams) outParams[n++] = (VFX_ParamDef){ \
            .name = lbl, .group = grp, .type = VFX_PARAM_ENUM, \
            .valPtr = &cfg->field, .minInt = lo, .maxInt = hi, \
            .enumNames = names, .enumCount = count \
        }; } while (0)

    RIBBON_PARAM_ENUM("Preset Style", "Preset", preset, 0, TRAIL_PRESET_COUNT - 1, presetNames, TRAIL_PRESET_COUNT);
    RIBBON_PARAM_ENUM("Element Material", "Preset", material, 0, 5, materialNames, 6);

    RIBBON_PARAM_FLOAT("Width (m)", "Geometry", width, 0.02f, 2.0f, 0.02f);
    RIBBON_PARAM_FLOAT("Lifetime (s)", "Geometry", lifetime, 0.2f, 8.0f, 0.1f);
    RIBBON_PARAM_INT("Nodes", "Geometry", nodeCount, 8, 128);

    RIBBON_PARAM_FLOAT("Field Speed", "MotionField", fieldSpeed, 0.0f, 20.0f, 0.5f);
    RIBBON_PARAM_FLOAT("Swirl Speed", "MotionField", swirlSpeed, -15.0f, 15.0f, 0.5f);
    RIBBON_PARAM_FLOAT("Turbulence", "MotionField", turbulenceSpeed, 0.0f, 10.0f, 0.2f);
    RIBBON_PARAM_FLOAT("Radius (m)", "MotionField", fieldRadius, 0.2f, 10.0f, 0.2f);
    RIBBON_PARAM_FLOAT("Gravity Scale", "MotionField", gravityScale, -2.0f, 2.0f, 0.05f);

    RIBBON_PARAM_FLOAT("HDR Gain", "Shading", hdrGain, 0.2f, 5.0f, 0.1f);
    RIBBON_PARAM_FLOAT("Body Opacity", "Shading", bodyOpacity, 0.0f, 1.0f, 0.05f);
    RIBBON_PARAM_FLOAT("Roll Rate", "Deform", rollRate, -10.0f, 10.0f, 0.2f);
    RIBBON_PARAM_FLOAT("Roll Speed", "Deform", rollSpeed, -20.0f, 20.0f, 0.5f);
    RIBBON_PARAM_FLOAT("Drift Y", "Deform", driftY, -5.0f, 5.0f, 0.1f);
    RIBBON_PARAM_FLOAT("Jitter Amp", "Deform", jitterAmp, 0.0f, 1.0f, 0.02f);
    RIBBON_PARAM_FLOAT("Width Taper", "Deform", widthTaper, 0.1f, 3.0f, 0.1f);

    #undef RIBBON_PARAM_FLOAT
    #undef RIBBON_PARAM_INT
    #undef RIBBON_PARAM_ENUM

    return n;
}
