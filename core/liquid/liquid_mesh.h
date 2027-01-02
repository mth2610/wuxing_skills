#ifndef CORE_LIQUID_MESH_H
#define CORE_LIQUID_MESH_H

#include "raylib.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Sculpted 3D Liquid Mesh branch of core/liquid/ (adapted from Thuy-Long-Tram WebGL2).
 * Renders refractive, wave-displaced 3D liquid tubes, Catmull-Rom strokes, ballistic
 * water jets, and torn radial splash crown skirts inside the world refraction pass
 * (after SceneTargets_SnapshotScene) using rlgl batched triangles with zero per-frame
 * heap allocations and zero mid-frame VBO stalls. */

typedef enum {
    LIQUID_MESH_KIND_WATER_BODY = 0,       /* Clear refractive flowing water body */
    LIQUID_MESH_KIND_FOAMY_CREST = 1,      /* Foamy mane, antlers, whiskers, peeling filaments */
    LIQUID_MESH_KIND_DARK_SOCKET = 2,      /* Dark aquatic eye socket / nostril / interior */
    LIQUID_MESH_KIND_GLOW_EYE = 3,         /* Incandescent golden dragon iris */
    LIQUID_MESH_KIND_CRYSTAL_FANG = 4,     /* Crystalline ice-white fangs / claws / glint */
    LIQUID_MESH_KIND_DARK_MAW = 5,         /* Deep aquatic mouth interior / tongue */
    LIQUID_MESH_KIND_TORN_CROWN = 6,       /* Radial splash skirt with noise-eroded jagged lip */
    LIQUID_MESH_KIND_LAGRANGIAN_SHEET = 7  /* Thuy-Anh Lagrangian ballistic water sheet with Jacobian thickness & rupture holes */
} LiquidMeshKind;

typedef enum {
    LIQUID_SHEET_RADIAL_CROWN = 0, /* Primary Worthington crown with Rayleigh-Taylor fingers */
    LIQUID_SHEET_REBOUND_JET  = 1, /* Delayed tall central rebound column */
    LIQUID_SHEET_OUTER_SPLASH = 2, /* Wide low-angle outer splash curtain */
    LIQUID_SHEET_WAKE_FAN     = 3, /* Directional V-wake spray curtain */
    LIQUID_SHEET_SLASH_LEFT   = 4, /* Sweeping water slash curtain (+side normal) */
    LIQUID_SHEET_SLASH_RIGHT  = 5  /* Sweeping water slash curtain (-side normal) */
} LiquidMeshSheetMode;

typedef struct {
    LiquidMeshSheetMode mode;
    Vector3 origin;        /* Center (radial/jet/wake) or cut start point (slash) */
    Vector3 forward;       /* Heading direction in surface plane */
    Vector3 surfaceNormal; /* Arbitrary 3D surface/plane normal (+Y for ground/pond) */
    float   rollRad;       /* Tilt around forward axis (radians) */
    float   radiusOrLen;   /* Initial radius (radial/jet/wake) or cut length (slash), meters */
    float   spreadSpeed;   /* Outward horizontal/in-plane speed (m/s) */
    float   upSpeed;       /* Lift speed along surfaceNormal (m/s) */
    float   arcSpanRad;    /* Angular span (2*PI full crown, <2*PI fan) or slash curvature turn (rad) */
    float   driftOrDur;    /* Drift speed (m/s for radial/wake) or sweep duration (s for slash) */
    float   gravity;       /* Downward/opposing gravity (m/s^2, <= 0 defaults to 9.81) */
    float   bornTime;      /* Sheet start age/time reference (seconds) */
    int     profileRow;    /* Deterministic launch profile row (0..63) */
} LiquidMeshSheetDesc;

typedef struct {
    Vector3 pos;
    Vector3 vel;
    float   born;
    float   flight;
    float   fingerL;
    float   weight;
    bool    live;
} LiquidMeshSheetSample;

typedef struct {
    Vector3 pos;
    float radiusX;
    float radiusY;
    float foam;
    float bank;
} LiquidMeshTubeSample;

typedef struct {
    Vector3 pos;
    float radiusX;
    float radiusY;
} LiquidMeshControlPt;

typedef LiquidMeshTubeSample (*LiquidMeshTubeEvalFn)(float u, void *userData);

void LiquidMesh_Init(void);
/* Borrow the initialized shader for scene pipeline prewarming. */
Shader LiquidMesh_GetShader(void);
void LiquidMesh_Unload(void);

/* Shared 256x256 tileable 6-octave wave normal/height/hash texture (R=dH/dx, G=dH/dz, B=H, A=hash). */
Texture2D LiquidMesh_GetWaveTexture(void);

/* Bracket one or more sculpted liquid draws inside VFX_Compose_DrawRefraction(cam).
 * Defaults to clear photorealistic dielectric water (transmission=0.92, roughness=0.055,
 * ior=1.333, emission=0.0). Call LiquidMesh_SetMaterialParams() after Begin for non-water
 * media (poison, mud, lava, liquid metal). */
bool LiquidMesh_Begin(Camera3D cam, float time, Color deepColor, Color shallowColor, Color foamColor);
void LiquidMesh_SetMaterialParams(float transmission, float roughness, float ior, float emission);
void LiquidMesh_End(void);

/* Parallel-Transport (Bishop) framed tapered elliptical water tube with traveling surface waves. */
void LiquidMesh_DrawTube(int steps, int rings, LiquidMeshTubeEvalFn evalFn, void *userData,
                         LiquidMeshKind kind, float rough, Vector3 refUp, float time, float fade);

/* Catmull-Rom sculpted water stroke (tendrils, horns, fins, whiskers, splashes). */
void LiquidMesh_DrawStroke(const LiquidMeshControlPt *pts, int count, int detail, int rings,
                           LiquidMeshKind kind, float foam, float rough, Vector3 refUp,
                           float time, float fade);

/* Arching parabolic ballistic water jet/tongue driven by gravity & velocity drag. */
void LiquidMesh_DrawBallisticJet(Vector3 origin, Vector3 initVel, float gravity,
                                 float age, float life, float width0, float aspectY,
                                 int steps, int rings, LiquidMeshKind kind,
                                 float phaseSeed, float time, float fade);

/* Expanding torn radial water splash crown skirt on horizontal ground (+Y). */
void LiquidMesh_DrawTornCrown(Vector3 center, float age, float duration,
                              float baseRadius, float expandSpeed, float peakHeight,
                              int cells, int layers, float phaseOffset, float time, float fade);

/* Arbitrary-angle 3D splash crown / directional wave fan aligned to any surfaceNormal
 * (ground, sloped rock, vertical wall, shield). arcSpanRad >= 2*PI renders a full 360-deg
 * crown; smaller spans render a smooth tapered directional splash fan centered on forwardHint. */
void LiquidMesh_DrawOrientedCrown(Vector3 center, Vector3 surfaceNormal, Vector3 forwardHint,
                                  float arcSpanRad, float age, float duration,
                                  float baseRadius, float expandSpeed, float peakHeight,
                                  int cells, int layers, float phaseOffset, float time, float fade);

/* Sculpted 3D double-curved refractive water-slash wave blade sweeping along any 3D plane
 * defined by (forward, planeNormal). Has true volumetric wave thickness and curling crest so
 * it reads convincingly from every camera angle (top-down, isometric, side-on, front-on). */
void LiquidMesh_DrawSlashArc(Vector3 center, Vector3 forward, Vector3 planeNormal,
                             float radius, float arcSpanRad, float bladeWidth,
                             float thickness, float sweepProgress, float curlAmount,
                             int arcSteps, int crossSteps, float time, float fade);

/* Exact CPU reference evaluator for Thuy-Anh Lagrangian ballistic water sheets.
 * Shared with LiquidDroplets_SpawnFromSheet() so daughter droplets detach at the exact
 * parent sheet finger position and velocity at pinch-off time. */
LiquidMeshSheetSample LiquidMesh_EvalSheetPoint(const LiquidMeshSheetDesc *desc,
                                                float u, float v, float now);

/* Renders a Lagrangian ballistic water sheet (radial crown, rebound jet, wake fan, or
 * dual-side sweeping water slash) along any 3D surfaceNormal/roll with screen-space
 * Jacobian thickness (h = dV/dA) and material-coordinate rupture holes. */
void LiquidMesh_DrawLagrangianSheet(const LiquidMeshSheetDesc *desc, float now,
                                    int cols, int rows, float fade);

#ifdef __cplusplus
}
#endif

#endif /* CORE_LIQUID_MESH_H */
