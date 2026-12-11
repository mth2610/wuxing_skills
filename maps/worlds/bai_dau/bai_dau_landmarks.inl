// Village landmark trees use cached meshes. Their individual leaf polygons
// cast the same broken silhouettes seen in the main pass.
enum { LANDMARK_VERTEX_LIMIT = 52000 };
typedef struct {
    Mesh mesh;
    int vertices;
} LandmarkTreeBake;

static Model s_dinhBanyan;
static Model s_riverBanyan;
static Model s_guavaTree;

static void TreeVertex(LandmarkTreeBake *bake, Vector3 p, Color color)
{
    int i = bake->vertices++;
    bake->mesh.vertices[i*3] = p.x;
    bake->mesh.vertices[i*3 + 1] = p.y;
    bake->mesh.vertices[i*3 + 2] = p.z;
    bake->mesh.colors[i*4] = color.r;
    bake->mesh.colors[i*4 + 1] = color.g;
    bake->mesh.colors[i*4 + 2] = color.b;
    bake->mesh.colors[i*4 + 3] = 255;
}

static void TreeTriangle(LandmarkTreeBake *bake, Vector3 a, Vector3 b, Vector3 c, Color color)
{
    if (bake->vertices + 3 > LANDMARK_VERTEX_LIMIT) return;
    TreeVertex(bake, a, color);
    TreeVertex(bake, b, color);
    TreeVertex(bake, c, color);
}

static void TreeLimb(LandmarkTreeBake *bake, Vector3 a, Vector3 b, float ra, float rb, Color bark, uint32_t seed)
{
    const Vector3 axis = Vector3Normalize(Vector3Subtract(b, a));
    const Vector3 reference = fabsf(axis.y) > 0.9f ? (Vector3){1, 0, 0} : (Vector3){0, 1, 0};
    const Vector3 u = Vector3Normalize(Vector3CrossProduct(axis, reference));
    const Vector3 v = Vector3CrossProduct(axis, u);
    const int sides = ra > 0.23f ? 12 : 7;
    for (int i = 0; i < sides; ++i) {
        const float t0 = 2.0f * PI * i / sides, t1 = 2.0f * PI * (i + 1) / sides;
        const Vector3 d0 = Vector3Add(Vector3Scale(u, cosf(t0)), Vector3Scale(v, sinf(t0)));
        const Vector3 d1 = Vector3Add(Vector3Scale(u, cosf(t1)), Vector3Scale(v, sinf(t1)));
        const float k0 = 0.87f + 0.22f * UnitHash(seed + (uint32_t)i);
        const float k1 = 0.87f + 0.22f * UnitHash(seed + (uint32_t)((i + 1) % sides));
        const Vector3 p = Vector3Add(a, Vector3Scale(d0, ra * k0));
        const Vector3 q = Vector3Add(a, Vector3Scale(d1, ra * k1));
        const Vector3 r = Vector3Add(b, Vector3Scale(d1, rb * k1));
        const Vector3 s = Vector3Add(b, Vector3Scale(d0, rb * k0));
        const Color tint = ColorBrightness(bark, 0.10f * d0.x + 0.16f * (k0 - 1.0f) - 0.045f);
        TreeTriangle(bake, p, q, r, tint);
        TreeTriangle(bake, p, r, s, tint);
    }
}

static void TreeLeafCluster(LandmarkTreeBake *bake, Vector3 center, float radius,
                            int leaves, float leafLength, bool guava, uint32_t seed)
{
    const Color dark = guava ? (Color){70, 98, 42, 255} : (Color){43, 73, 38, 255};
    const Color light = guava ? (Color){135, 160, 73, 255} : (Color){107, 137, 62, 255};
    for (int i = 0; i < leaves; ++i) {
        const uint32_t h = seed + 37u * (uint32_t)i;
        const float azimuth = 2.0f * PI * UnitHash(h);
        const float y = 2.0f * UnitHash(h + 1u) - 1.0f;
        const float shell = radius * cbrtf(UnitHash(h + 2u));
        const float horizontal = shell * sqrtf(fmaxf(0.0f, 1.0f - y*y));
        const Vector3 at = Vector3Add(center, (Vector3){horizontal*cosf(azimuth), y*shell*0.48f, horizontal*sinf(azimuth)});
        const float heading = 2.0f * PI * UnitHash(h + 3u);
        const float length = leafLength * (0.64f + 0.69f * UnitHash(h + 4u));
        const Vector3 axis = {cosf(heading), 0.65f * (UnitHash(h + 5u) - 0.56f), sinf(heading)};
        const Vector3 cross = {-axis.z, 0.42f * (UnitHash(h + 6u) - 0.5f), axis.x};
        const Vector3 base = Vector3Subtract(at, Vector3Scale(axis, length * 0.50f));
        const Vector3 tip = Vector3Add(at, Vector3Scale(axis, length * 0.50f));
        const Vector3 left = Vector3Add(at, Vector3Scale(cross, length * 0.32f));
        const Vector3 right = Vector3Subtract(at, Vector3Scale(cross, length * 0.32f));
        const float variation = Clamp(0.32f + 0.34f * y + 0.47f * UnitHash(h + 7u), 0.0f, 1.0f);
        const Color top = ColorLerp(dark, light, variation);
        const Color back = ColorBrightness(top, -0.12f);
        TreeTriangle(bake, base, left, tip, top);
        TreeTriangle(bake, base, tip, right, ColorBrightness(top, -0.07f));
        TreeTriangle(bake, tip, left, base, back);
        TreeTriangle(bake, right, tip, base, back);
    }
}

static void TreeFruit(LandmarkTreeBake *bake, Vector3 center, float size, uint32_t seed)
{
    const Vector3 top = Vector3Add(center, (Vector3){0, size * 0.93f, 0});
    const Vector3 bottom = Vector3Add(center, (Vector3){0, -size * 1.12f, 0});
    const Color base = ColorLerp((Color){108, 132, 53, 255}, (Color){188, 174, 72, 255}, UnitHash(seed));
    for (int i = 0; i < 7; ++i) {
        const float a = 2.0f * PI * i / 7, b = 2.0f * PI * (i + 1) / 7;
        const Vector3 p = Vector3Add(center, (Vector3){size*cosf(a), 0, size*sinf(a)});
        const Vector3 q = Vector3Add(center, (Vector3){size*cosf(b), 0, size*sinf(b)});
        TreeTriangle(bake, top, q, p, ColorBrightness(base, 0.06f * cosf(a)));
        TreeTriangle(bake, bottom, p, q, ColorBrightness(base, -0.13f));
    }
}

static Model BakeLandmarkTree(Vector3 ground, float size, bool guava, uint32_t seed)
{
    LandmarkTreeBake tree = {0};
    tree.mesh.vertices = MemAlloc(LANDMARK_VERTEX_LIMIT * 3u * sizeof(float));
    tree.mesh.colors = MemAlloc(LANDMARK_VERTEX_LIMIT * 4u);
    if (!tree.mesh.vertices || !tree.mesh.colors) {
        MemFree(tree.mesh.vertices);
        MemFree(tree.mesh.colors);
        return (Model){0};
    }

    const Color bark = guava ? (Color){132, 121, 94, 255} : (Color){104, 92, 72, 255};
    const float forkY = (guava ? 1.85f : 3.35f) * size;
    const float trunk = (guava ? 0.40f : 0.90f) * size;
    const Vector3 foot = {ground.x, ground.y - 0.12f, ground.z};
    const Vector3 bend = Vector3Add(foot, (Vector3){-0.22f*size, forkY*0.53f, 0.18f*size});
    const Vector3 fork = Vector3Add(foot, (Vector3){0.12f*size, forkY, -0.17f*size});
    TreeLimb(&tree, foot, bend, trunk, trunk * 0.71f, bark, seed);
    TreeLimb(&tree, bend, fork, trunk * 0.72f, trunk * 0.48f, bark, seed + 12u);

    const int branches = guava ? 6 : 8;
    for (int i = 0; i < branches; ++i) {
        const uint32_t h = seed + 8017u * (uint32_t)(i + 1);
        const float angle = 2.0f * PI * (i + 0.32f * UnitHash(h)) / branches;
        const Vector3 direction = {cosf(angle), 0, sinf(angle)};
        const float reach = (guava ? 2.35f : 4.25f) * size * (0.78f + 0.40f * UnitHash(h + 1u));
        const Vector3 elbow = Vector3Add(Vector3Add(fork, Vector3Scale(direction, reach*0.53f)),
                                       (Vector3){0, size*(guava ? 0.78f : 1.22f), 0});
        const Vector3 tip = Vector3Add(Vector3Add(fork, Vector3Scale(direction, reach)),
                                     (Vector3){0, size*(1.55f + 1.30f*UnitHash(h + 2u)), 0});
        TreeLimb(&tree, fork, elbow, trunk*0.45f, trunk*0.26f, bark, h + 3u);
        TreeLimb(&tree, elbow, tip, trunk*0.27f, trunk*0.06f, bark, h + 4u);
        for (int sub = -1; sub <= 1; ++sub) {
            const Vector3 lateral = {-direction.z * sub, 0.42f + 0.11f*sub, direction.x * sub};
            const Vector3 crown = Vector3Add(Vector3Lerp(elbow, tip, sub ? 0.64f : 1.0f),
                                          Vector3Scale(lateral, size*(guava ? 0.75f : 1.34f)));
            TreeLimb(&tree, elbow, crown, trunk*0.13f, trunk*0.026f, bark, h + (uint32_t)(sub + 9));
            TreeLeafCluster(&tree, crown, size*(guava ? 0.92f : 1.50f), guava ? 91 : 145,
                            size*(guava ? 0.28f : 0.40f), guava, h + 1879u*(uint32_t)(sub + 2));
        }
        if (guava) {
            for (int fruit = 0; fruit < 3; ++fruit) {
                const uint32_t shade = h + 1217u*(uint32_t)(fruit + 1);
                const Vector3 at = Vector3Add(Vector3Lerp(elbow, tip, 0.69f + 0.12f*fruit),
                    (Vector3){size*(UnitHash(shade) - 0.5f), -0.20f*size, size*(UnitHash(shade + 1u) - 0.5f)});
                TreeFruit(&tree, at, size*(0.058f + 0.024f*UnitHash(shade + 2u)), shade);
            }
        } else {
            Vector3 root = Vector3Add(ground, Vector3Scale(direction, trunk * 2.05f));
            Vector3 rootGround = Grounded(root.x, root.z);
            rootGround.y -= 0.045f;
            TreeLimb(&tree, bend, rootGround, trunk*0.33f, trunk*0.08f, bark, h + 7u);
            for (int j = 0; j < 3; ++j) {
                const float u = 0.31f + 0.18f*j;
                const Vector3 top = Vector3Lerp(elbow, tip, u);
                Vector3 bottom = Vector3Add(top, (Vector3){size*(0.16f + 0.18f*j), -size*(1.75f + 0.38f*j), -size*0.16f});
                if (i % 3 == 0 && j == 1) bottom = Grounded(bottom.x, bottom.z);
                const Vector3 joint = Vector3Add(Vector3Lerp(top, bottom, 0.48f), (Vector3){-0.13f*size, 0, 0.10f*size});
                TreeLimb(&tree, top, joint, size*0.059f, size*0.041f, bark, h + 88u + (uint32_t)j);
                TreeLimb(&tree, joint, bottom, size*0.043f, size*0.021f, bark, h + 96u + (uint32_t)j);
            }
        }
    }
    const Vector3 tip = Vector3Add(fork, (Vector3){-0.24f*size, (guava ? 2.45f : 4.05f)*size, 0.48f*size});
    TreeLimb(&tree, fork, tip, trunk*0.47f, trunk*0.07f, bark, seed + 60u);
    TreeLeafCluster(&tree, tip, size*(guava ? 1.45f : 2.02f), guava ? 380 : 520,
                    size*(guava ? 0.28f : 0.40f), guava, seed + 79u);

    tree.mesh.vertexCount = tree.vertices;
    tree.mesh.triangleCount = tree.vertices / 3;
    UploadMesh(&tree.mesh, false);
    return LoadModelFromMesh(tree.mesh);
}
