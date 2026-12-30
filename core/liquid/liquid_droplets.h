#ifndef CORE_LIQUID_DROPLETS_H
#define CORE_LIQUID_DROPLETS_H

#include "raylib.h"
#include "core/liquid/liquid_mesh.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* High-performance Ballistic Refracting Water Droplets, Spray & Mist engine
 * (core/liquid/ droplet branch).
 *
 * Uses a cache-hot compact swap-remove static pool (zero heap allocations,
 * frustum culling, descending-only terrain/water queries, O(1) per-frame wind
 * advection, optional solid-ground bounce, and map-water ripple triggers).
 * Renders convex-lens refracting aerodynamic teardrop water beads with
 * sun-tracked specular glints, organic backlit mist puffs, aerated whitewater
 * foam flecks, and high-speed motion streaks in a single batched pass. */

#define LIQUID_DROPLETS_MAX 4096

typedef enum {
    LIQUID_DROPLET_BEAD = 0,       /* Refracting aerodynamic water teardrop bead */
    LIQUID_DROPLET_MIST = 1,       /* Soft sunlit/backlit water-vapor spray cloud */
    LIQUID_DROPLET_FOAM_FLECK = 2, /* Frothy aerated whitewater sea-spray speck */
    LIQUID_DROPLET_STREAK = 3,     /* High-speed razor-thin water filament streak */
    LIQUID_DROPLET_GLINT = 2       /* Backwards-compatible alias for legacy callers */
} LiquidDropletStyle;

typedef enum {
    LIQUID_EMIT_POINT_BURST = 0, /* 360-degree spherical burst around origin */
    LIQUID_EMIT_CONE_SPRAY,      /* Directional cone along arbitrary 3D direction */
    LIQUID_EMIT_DISC_RING,       /* Radial sheet in any 3D plane defined by planeNormal */
    LIQUID_EMIT_ARC_FAN,         /* Planar sweeping fan/whip arc (roll + arcSpanRad) */
    LIQUID_EMIT_LINE_CURTAIN,    /* Curtain/drip line along tangent segment */
    LIQUID_EMIT_VORTEX_SWIRL     /* Helical tangential spray orbiting planeNormal */
} LiquidDropletEmitShape;

typedef struct {
    LiquidDropletEmitShape shape;
    Vector3 origin;
    Vector3 direction;       /* Primary forward/cone/tangent direction */
    Vector3 planeNormal;     /* Plane/surface normal (default +Y if zero) */
    float   rollRad;         /* Tilt plane around direction axis */
    float   arcSpanRad;      /* Angular span for ARC_FAN (radians, default PI) */
    float   spreadRad;       /* Cone/elevation spread half-angle (radians) */
    float   emitRadius;      /* Spawn disc/ring/vortex radius (meters) */
    float   lineLength;      /* Segment length for LINE_CURTAIN (meters) */
    int     count;           /* Bead count to emit (LOD-scaled) */
    float   speedMin;        /* Min initial speed (m/s) */
    float   speedMax;        /* Max initial speed (m/s) */
    float   liftSpeed;       /* Extra velocity along planeNormal (m/s) */
    float   sizeScale;       /* Droplet radius multiplier */
    float   lifetimeMin;     /* Min lifetime (s) */
    float   lifetimeMax;     /* Max lifetime (s) */
    float   gravity;         /* Downward gravity (m/s^2, <= 0 defaults to 9.81) */
    float   drag;            /* Air drag coefficient (<= 0 defaults to 0.72) */
    float   bounce;          /* Solid ground restitution (0..0.65; 0 = splash-die) */
    float   windInfluence;   /* 0..1 world wind drift multiplier */
    bool    includeMist;     /* Mix fine sunlit vapor mist puffs */
    bool    includeFoam;     /* Mix crisp aerated whitewater flecks */
    bool    includeStreaks;  /* Mix fast motion-blurred filament streaks */
    bool    rippleOnWater;   /* Trigger map-water ripples when landing in water */
} LiquidDropletEmitParams;

void LiquidDroplets_Init(void);
void LiquidDroplets_Unload(void);
void LiquidDroplets_Clear(void);
void LiquidDroplets_Update(float dt);
void LiquidDroplets_Draw(Camera3D cam);

bool LiquidDroplets_HasActive(void);
int  LiquidDroplets_GetActiveCount(void);

/* Spawns a single ballistic droplet/mist/fleck/streak into the compact pool. */
void LiquidDroplets_SpawnSingleEx(Vector3 pos, Vector3 vel, float radius,
                                  float alpha, float lifetime, float gravity,
                                  float drag, float bounce, float windInfluence,
                                  LiquidDropletStyle style, bool rippleOnWater);

/* Spawns a droplet that waits delaySec before detaching and flying ballistically. */
void LiquidDroplets_SpawnDelayedEx(Vector3 pos, Vector3 vel, float radius,
                                   float alpha, float delaySec, float lifetime,
                                   float gravity, float drag, float bounce,
                                   float windInfluence, LiquidDropletStyle style,
                                   bool rippleOnWater);

void LiquidDroplets_SpawnSingle(Vector3 pos, Vector3 vel, float radius,
                                float alpha, float lifetime, float gravity,
                                float drag, LiquidDropletStyle style,
                                bool rippleOnWater);

/* General-purpose arbitrary-angle 3D droplet emitter (supports all 6 shapes). */
void LiquidDroplets_SpawnOriented(const LiquidDropletEmitParams *params);

/* Thuy-Anh parent-sheet rim pinch-off emitter: samples the Lagrangian water sheet's
 * quantized Rayleigh-Taylor finger profiles so elongated ligaments, equal-and-opposite
 * daughter bead pairs (clamped so none cross back through the sheet), and 16-frame
 * expanding micro-spray clouds detach at exact parent position and velocity. */
void LiquidDroplets_SpawnFromSheet(const LiquidMeshSheetDesc *sheet, float now,
                                   int density, float amountScale,
                                   bool spawnMist, bool rippleOnWater);

/* Convenience emitters (kept 100% compatible with existing callers). */
void LiquidDroplets_SpawnBurst(Vector3 origin, Vector3 direction, int count,
                               float speedMin, float speedMax, float spreadRad,
                               float sizeScale, bool includeMist);

void LiquidDroplets_SpawnCrownSplash(Vector3 center, float radius, int count, float intensity);

void LiquidDroplets_SpawnStreamShed(Vector3 pos, Vector3 flowVel, float scatterRadius,
                                    int count, float sizeScale);

#ifdef __cplusplus
}
#endif

#endif /* CORE_LIQUID_DROPLETS_H */
