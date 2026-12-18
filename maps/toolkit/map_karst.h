#ifndef MAP_KARST_H
#define MAP_KARST_H

#include "raylib.h"

// Straight passage axis in XZ (unit vector), local transverse axis (-axis.y,axis.x).
// Center is on the walkable floor. Leave a flat strip under the passage.
typedef struct {
    Vector3 center;
    Vector2 axis;
    float length, height, ridgeRadius;
} MapKarst;

Vector3 MapKarst_Point(const MapKarst *cave, float along, float across, float elevation);
// Lower wall only (0..2.24 m). Side is +/-1, inset points into the passage.
Vector3 MapKarst_WallPoint(const MapKarst *cave, float along, int side, float h, float inset);
// Weathered limestone block. Base is the bottom centre. Size is full XYZ extent.
void MapKarst_Outcrop(Vector3 base, Vector3 size, float phase, Color tint);
void MapKarst_Draw(const MapKarst *cave, Color tint, bool proxy);
void MapKarst_Resolve(const MapKarst *cave, Vector3 *position, float radius);

#endif
