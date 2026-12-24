// maps/toolkit/map_earthwork.h
// Reusable Polyline Earthen Rampart, Bastion, Gate & Water-Moat Toolkit.
// Shared single-source math for terrain height shaping, moat bathymetry,
// foliage exclusion, walk-height queries, and VillageBake stratified geometry
// (steep outer battered scarp with basal stone toe + ceramic-sherd courses,
// cambered compacted crest, gentle walkable inner ramp, and timber-cribbed gates).
// Map-agnostic: usable by any ancient earthen citadel, hillfort, or dike map.
#ifndef MAP_EARTHWORK_H
#define MAP_EARTHWORK_H

#include "maps/toolkit/map_bridge.h"
#include "raylib.h"
#include <stdbool.h>
#include <stdint.h>

typedef float (*MapEarthworkBaseHeightFn)(float x, float z, void *ctx);

typedef struct {
    int   edgeIndex;       // polyline edge index [0 .. pointCount-1]
    float tCenter;         // normalized position along edge [0..1]
    float clearWidth;      // full walkable opening width in metres
    bool  hasMoatBridge;   // emit a timber bridge deck across the exterior moat
    bool  hasTimberPortal; // emit timber cribbing cheeks & low watch lintel
    float bridgeWidth;     // deck width in metres (<=0 uses clearWidth * 0.58)
    float bridgeRise;      // gentle bridge camber in metres
} MapEarthworkGate;

typedef struct {
    int   edgeIndex;       // polyline edge index
    float tCenter;         // normalized position along edge [0..1]
    float width;           // lateral width along the wall in metres
    float projection;      // outward protrusion beyond outer slope toe in metres
    float extraHeight;     // additional crest elevation above ring height in metres
} MapEarthworkBastion;

typedef struct {
    Color stoneCol;    // basal stone revetment, bastion piers & gate sills
    Color ramCol;      // primary rammed-earth strata tint
    Color sherdCol;    // ceramic-sherd/tile stabilizing course tint
    Color crestCol;    // compacted crest path tint
    Color turfOuter;   // outer shoulder bevel tint
    Color turfInner;   // inner slope turf tint
    Color bastionCap;  // bastion top cap tint
    Color timberDark;  // gate cribbing / bridge pile timber
    Color timberLight; // bridge rail / bracing timber
    Color cheekEarth;  // cut earthen gate cheek tint
    bool  bronzeTrim;  // aged cast-bronze tie bands & gate-beam clamps
    bool  lateriteParapet; // faced scarp, capped merlons and dressed coping
} MapEarthworkStyle;

typedef struct {
    const Vector2             *points;          // XZ vertices of the ring centerline
    int                        pointCount;      // >= 3 for closed, >= 2 for open
    bool                       closed;
    float                      outwardSign;     // 0 = auto from winding, +1/-1 override
    float                      height;          // crest height above base ground (m)
    float                      crestWidth;      // flat/cambered top width (m)
    float                      outerSlopeWidth; // steep outer battered scarp run (m)
    float                      innerSlopeWidth; // gentle walkable inner ramp run (m)
    float                      footStoneHeight; // basal stone-toe revetment height (m)
    float                      moatOffset;      // gap from outer slope toe to moat near edge (m)
    float                      moatWidth;       // exterior moat channel width (m), 0 disables moat
    float                      moatDepth;       // carved bed depth below base ground (m)
    float                      undulationAmp;   // subtle deterministic crest height variation (m)
    const MapEarthworkGate    *gates;
    int                        gateCount;
    const MapEarthworkBastion *bastions;
    int                        bastionCount;
    unsigned int               seed;
    const MapEarthworkStyle   *style;           // optional palette/trim override (NULL = delta moss default)
} MapEarthworkRing;

typedef struct {
    float   signedDist;   // +outside, -inside from rampart centerline (m)
    float   edgeT;        // [0..1] along nearest edge
    float   arcMeters;    // cumulative distance along polyline to nearest point
    int     edgeIndex;
    Vector2 closest;      // closest point on centerline
    Vector2 tangent;      // unit edge direction (a -> b)
    Vector2 outward;      // unit outward normal perpendicular to tangent
    float   gateMask;     // 0 = solid wall, 1 = fully open gate passage
    float   moatMask;     // 0 = outside moat, 1 = full moat bed
    float   rampartMask;  // 0 = natural plain, 1 = full crest
} MapEarthworkSample;

// --- Pure Geometry / Query Helpers (safe without GPU/VillageKit) ---
float MapEarthwork_SignedArea(const Vector2 *points, int count);
float MapEarthwork_ResolveOutwardSign(const MapEarthworkRing *ring);
bool  MapEarthwork_Query(const MapEarthworkRing *ring, float x, float z, MapEarthworkSample *out);

// Shapes underlying terrain mesh: raises earthen core slightly inset beneath
// the dressed rampart shell (avoids Z-fighting) and carves the exterior moat.
float MapEarthwork_ShapeTerrain(const MapEarthworkRing *ring, float x, float z, float baseY);

// Returns true when (x,z) lies inside a raised rampart crest or inner/outer slope
// and writes the exact finished walking elevation (matching rendered geometry).
bool  MapEarthwork_SampleWalkHeight(const MapEarthworkRing *ring, float x, float z,
                                    float baseY, float *outY);

// Returns true when (x,z) lies inside the carved exterior moat water channel.
bool  MapEarthwork_SampleMoat(const MapEarthworkRing *ring, float x, float z,
                              float baseY, float waterY,
                              float *outSurfaceY, float *outDepth);

// Keeps trees/tall meadow grass off steep scarps, gates, crest paths, and moats.
bool  MapEarthwork_IsFoliageExcluded(const MapEarthworkRing *ring, float x, float z, float margin);

// Computes world gate center, unit tangent & unit outward vector.
bool  MapEarthwork_GetGateFrame(const MapEarthworkRing *ring, int gateIndex,
                                Vector2 *outCenter, Vector2 *outTangent, Vector2 *outOutward);

// Y of the timber watch deck above a gate with hasTimberPortal.
float MapEarthwork_GateDeckY(const MapEarthworkRing *ring, float baseY);

// Builds the MapBridge descriptor matching a gate's moat crossing.
bool  MapEarthwork_GetGateBridge(const MapEarthworkRing *ring, int gateIndex,
                                 float baseY, MapBridge *outBridge);

// --- VillageBake-Compatible Rendering ---
// Emits stratified rammed-earth outer scarp, basal stone footing toe, mid-face
// ceramic-sherd stabilizing courses, compacted earth crest, gentle inner ramp,
// gate cut faces and protruding earthen bastions. Safe in shadow passes.
void  MapEarthwork_DrawRampart(const MapEarthworkRing *ring, float baseY,
                               MapEarthworkBaseHeightFn baseFn, void *ctx, Color tint);

// Emits timber retaining posts, watch decks with beams and moat bridges.
void  MapEarthwork_DrawGates(const MapEarthworkRing *ring, float baseY,
                             MapEarthworkBaseHeightFn baseFn, void *ctx, Color tint);

#endif // MAP_EARTHWORK_H
