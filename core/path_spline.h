#ifndef PATH_SPLINE_H
#define PATH_SPLINE_H

#include "raylib.h"
#include <stdbool.h>

// Cubic Bezier. Finite t outside [0,1] extrapolates as before.
// Invalid inputs or an unrepresentable result return (0,0,0).
Vector3 GetBezierPoint(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t);

// Unit tangent; returns +X for a stationary derivative or invalid input.
Vector3 GetBezierTangent(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 target, float t);

// Prepared centripetal Catmull-Rom span. Treat fields as read-only after preparation.
// Reuse for multiple t samples (ribbons, trails, paths); no heap allocation.
typedef struct {
    Vector3 start, end;
    Vector3 a, b, c; // Horner coefficients, relative to start
    bool linear;
} PathSplineSpan;

PathSplineSpan PathSpline_PrepareCentripetal(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3);
Vector3 PathSpline_Evaluate(const PathSplineSpan *span, float t);

// Centripetal Catmull-Rom (alpha=0.5), from p1 to p2; clamps t to [0,1].
// Repeated outer points use extrapolated endpoint tangents; near-zero central
// span uses linear interpolation. NaN t selects start. Invalid outer points
// fall back to a line; invalid central points return zero for interior samples.
// Centripetal parameterization reduces local cusp/loop risk, not global
// self-intersection or all geometric overshoot.
Vector3 CatmullRom_Centripetal(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t);

// Equal arc-distance samples along a polyline, including the start, not forcing
// the final endpoint. Buffers must not overlap; output capacity is maxSegments.
// Returns 0 for invalid arguments/spacing; a nonfinite point later in the path
// stops sampling and returns the valid prefix. Zero-length edges are skipped.
int SamplePath(const Vector3 *path, int pathCount, float spacing,
               Vector3 *outSegments, int maxSegments);

#endif // PATH_SPLINE_H
