#include "mesh_adjacency.h"
#include "raymath.h"
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define WELD_DIST_SQ       0.00001f
#define WELD_INV_CELL      (1.0f / 0.0032f) // cellSize 0.0032m > sqrt(1e-5) = 0.0031623m
#define WELD_HASH_BUCKETS  16384u
#define WELD_HASH_MASK     (WELD_HASH_BUCKETS - 1u)
#define WELD_INVALID_INDEX 0xFFFFu

static inline uint32_t WeldCellHash(int cx, int cy, int cz) {
    uint32_t ux = (uint32_t)cx * 73856093u;
    uint32_t uy = (uint32_t)cy * 19349663u;
    uint32_t uz = (uint32_t)cz * 83492791u;
    return (ux ^ uy ^ uz) & WELD_HASH_MASK;
}

static inline void AddDirectedNeighbor(MeshAdjacency *out, int from, int to) {
    unsigned char cnt = out->neighborCount[from];
    unsigned short *nbrs = out->neighbors[from];
    for (unsigned char n = 0; n < cnt; ++n) {
        if (nbrs[n] == (unsigned short)to) return;
    }
    if (cnt < MAX_VERTEX_NEIGHBORS) {
        nbrs[cnt] = (unsigned short)to;
        out->neighborCount[from] = (unsigned char)(cnt + 1);
    }
}

static inline void AddUndirectedEdge(MeshAdjacency *out, int a, int b) {
    if (a == b || a < 0 || b < 0 || a >= out->count || b >= out->count) return;
    AddDirectedNeighbor(out, a, b);
    AddDirectedNeighbor(out, b, a);
}

static inline void AddTriangleEdges(MeshAdjacency *out, const unsigned short *weldMap,
                                    int limit, int i0, int i1, int i2) {
    if (i0 < 0 || i1 < 0 || i2 < 0 || i0 >= limit || i1 >= limit || i2 >= limit) return;
    unsigned short w0 = weldMap[i0];
    unsigned short w1 = weldMap[i1];
    unsigned short w2 = weldMap[i2];
    if (w0 == WELD_INVALID_INDEX || w1 == WELD_INVALID_INDEX || w2 == WELD_INVALID_INDEX) return;
    AddUndirectedEdge(out, (int)w0, (int)w1);
    AddUndirectedEdge(out, (int)w1, (int)w2);
    AddUndirectedEdge(out, (int)w2, (int)w0);
}

void MeshAdjacency_Build(MeshAdjacency *out, Mesh mesh) {
    if (!out) return;
    out->count = 0;
    memset(out->neighborCount, 0, sizeof(out->neighborCount));

    if (mesh.vertexCount <= 0 || mesh.vertexCount > INT_MAX / 3 || !mesh.vertices) return;

    int limit = mesh.vertexCount;
    if (limit > MAX_TOPOLOGY_VERTICES) limit = MAX_TOPOLOGY_VERTICES;

    unsigned short weldMap[MAX_TOPOLOGY_VERTICES];

    // O(V) 3D spatial-hash vertex welding (replaces O(V^2) scan, exact first-match tie-break).
    int *bucketHead = (int *)malloc(WELD_HASH_BUCKETS * sizeof(int));
    int *nextInBucket = (int *)malloc((size_t)limit * sizeof(int));
    bool useGrid = (bucketHead != NULL && nextInBucket != NULL);
    if (useGrid) {
        memset(bucketHead, -1, WELD_HASH_BUCKETS * sizeof(int));
    } else {
        free(bucketHead);
        free(nextInBucket);
        bucketHead = NULL;
        nextInBucket = NULL;
    }

    const float *verts = mesh.vertices;
    for (int i = 0; i < limit; ++i) {
        float x = verts[i * 3 + 0];
        float y = verts[i * 3 + 1];
        float z = verts[i * 3 + 2];
        if (!isfinite(x) || !isfinite(y) || !isfinite(z)) {
            weldMap[i] = WELD_INVALID_INDEX;
            continue;
        }

        int foundIdx = -1;
        if (useGrid) {
            int cx = (int)floorf(x * WELD_INV_CELL);
            int cy = (int)floorf(y * WELD_INV_CELL);
            int cz = (int)floorf(z * WELD_INV_CELL);
            for (int dz = -1; dz <= 1; ++dz) {
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        int idx = bucketHead[WeldCellHash(cx + dx, cy + dy, cz + dz)];
                        while (idx >= 0) {
                            if (foundIdx < 0 || idx < foundIdx) {
                                float rx = out->vertices[idx].x - x;
                                float ry = out->vertices[idx].y - y;
                                float rz = out->vertices[idx].z - z;
                                if (rx * rx + ry * ry + rz * rz < WELD_DIST_SQ) {
                                    foundIdx = idx;
                                }
                            }
                            idx = nextInBucket[idx];
                        }
                    }
                }
            }

            if (foundIdx >= 0) {
                weldMap[i] = (unsigned short)foundIdx;
            } else {
                int newIdx = out->count++;
                out->vertices[newIdx] = (Vector3){x, y, z};
                weldMap[i] = (unsigned short)newIdx;
                uint32_t b = WeldCellHash(cx, cy, cz);
                nextInBucket[newIdx] = bucketHead[b];
                bucketHead[b] = newIdx;
            }
        } else {
            for (int j = 0; j < out->count; ++j) {
                float rx = out->vertices[j].x - x;
                float ry = out->vertices[j].y - y;
                float rz = out->vertices[j].z - z;
                if (rx * rx + ry * ry + rz * rz < WELD_DIST_SQ) {
                    foundIdx = j;
                    break;
                }
            }
            if (foundIdx >= 0) {
                weldMap[i] = (unsigned short)foundIdx;
            } else {
                int newIdx = out->count++;
                out->vertices[newIdx] = (Vector3){x, y, z};
                weldMap[i] = (unsigned short)newIdx;
            }
        }
    }

    free(bucketHead);
    free(nextInBucket);

    // Populate undirected topology edges
    if (mesh.indices) {
        int triCount = mesh.triangleCount;
        if (triCount > 0 && triCount <= INT_MAX / 3) {
            const unsigned short *indices = mesh.indices;
            for (int t = 0; t < triCount; ++t) {
                AddTriangleEdges(out, weldMap, limit,
                                 (int)indices[t * 3 + 0],
                                 (int)indices[t * 3 + 1],
                                 (int)indices[t * 3 + 2]);
            }
        }
    } else {
        int triCount = limit / 3;
        for (int t = 0; t < triCount; ++t) {
            AddTriangleEdges(out, weldMap, limit, t * 3 + 0, t * 3 + 1, t * 3 + 2);
        }
    }
}

Vector3 MeshAdjacency_SampleVertex(const MeshAdjacency *adj) {
    if (!adj || adj->count <= 0 || adj->count > MAX_TOPOLOGY_VERTICES) return (Vector3){0};
    int rIdx = GetRandomValue(0, adj->count - 1);
    return adj->vertices[rIdx];
}

Vector3 MeshAdjacency_SampleEdge(const MeshAdjacency *adj) {
    if (!adj || adj->count <= 0 || adj->count > MAX_TOPOLOGY_VERTICES) return (Vector3){0};
    int v0 = GetRandomValue(0, adj->count - 1);
    int nCnt = (int)adj->neighborCount[v0];
    if (nCnt <= 0) return adj->vertices[v0];
    if (nCnt > MAX_VERTEX_NEIGHBORS) nCnt = MAX_VERTEX_NEIGHBORS;
    int nIdx = GetRandomValue(0, nCnt - 1);
    int v1 = (int)adj->neighbors[v0][nIdx];
    if (v1 < 0 || v1 >= adj->count) return adj->vertices[v0];
    float t = (float)GetRandomValue(0, 1000) * 0.001f;
    return Vector3Lerp(adj->vertices[v0], adj->vertices[v1], t);
}

int MeshAdjacency_GeneratePath(const MeshAdjacency *adj, int startVertex, int length, Vector3 *outPath) {
    if (!adj || adj->count <= 0 || adj->count > MAX_TOPOLOGY_VERTICES || length <= 0 || !outPath) return 0;

    int current = startVertex;
    if (current < 0 || current >= adj->count) {
        current = GetRandomValue(0, adj->count - 1);
    }

    outPath[0] = adj->vertices[current];
    int pathLength = 1;
    int prev = -1;

    for (int i = 1; i < length; ++i) {
        int nCnt = (int)adj->neighborCount[current];
        if (nCnt <= 0) break;
        if (nCnt > MAX_VERTEX_NEIGHBORS) nCnt = MAX_VERTEX_NEIGHBORS;

        int next = -1;
        // Non-backtracking random selection when alternative neighbors exist
        if (nCnt > 1 && prev != -1) {
            int eligible[MAX_VERTEX_NEIGHBORS];
            int eligibleCount = 0;
            for (int n = 0; n < nCnt; ++n) {
                int neighbor = (int)adj->neighbors[current][n];
                if (neighbor >= 0 && neighbor < adj->count && neighbor != prev) {
                    eligible[eligibleCount++] = neighbor;
                }
            }
            if (eligibleCount > 0) {
                next = eligible[GetRandomValue(0, eligibleCount - 1)];
            }
        }

        if (next < 0) {
            int cand = (int)adj->neighbors[current][GetRandomValue(0, nCnt - 1)];
            if (cand < 0 || cand >= adj->count) break;
            next = cand;
        }

        prev = current;
        current = next;
        outPath[pathLength++] = adj->vertices[current];
    }

    return pathLength;
}
