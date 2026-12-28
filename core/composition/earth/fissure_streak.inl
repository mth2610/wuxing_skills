void VFX_ComposeFissureStreak(Vector3 start, Vector3 end, float width, float progress, float time)
{
    // This is a ground streak. Elevation is sampled from the live terrain.
    start.y = end.y = 0.0f;
    float distance = Vector3Distance(start, end);
    if (distance < 0.05f || width <= 0.0f || progress <= 0.0f) return;

    int seed = (int)(start.x * 131.0f) + (int)(start.z * 977.0f)
             + (int)(end.x * 53.0f) + (int)(end.z * 197.0f);
    Vector3 path[] = {start, end};
    static FissureMeshData mesh;
    // BuildFissure is deterministic in (path, width, depth, jaggedness, seed):
    // cache it and reuse across frames instead of rebuilding per frame.
    // Depth scales with width so wide streaks read deeper.
    static Vector3 s_cacheStart, s_cacheEnd;
    static float s_cacheWidth = -1.0f;
    static int s_cacheSeed = 0;
    float depth = Clamp(width * 0.30f, 0.08f, 0.30f);
    if (s_cacheWidth != width || s_cacheSeed != seed ||
        s_cacheStart.x != start.x || s_cacheStart.z != start.z ||
        s_cacheEnd.x != end.x || s_cacheEnd.z != end.z) {
        ProceduralMesh_BuildFissure(&mesh, path, 2, width, depth, 0.75f, seed);
        s_cacheStart = start; s_cacheEnd = end;
        s_cacheWidth = width; s_cacheSeed = seed;
    }
    if (mesh.segments < 1) return;

    float reveal = Clamp(progress, 0.0f, 1.0f) * (float)mesh.segments;
    int slices = (int)ceilf(reveal);
    // Reuse each joint on both sides, including its current terrain height.
    // A fractional last slice closes to a point instead of fading a whole quad.
    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_ALPHA, false);
    if (!scope.active) return;
    Shader shader = EarthFracture_Shader();
    rlEnableDepthTest();
    rlDisableBackfaceCulling();
    rlSetTexture(0);
    bool shaded = shader.id && shader.id != rlGetShaderIdDefault();
    if (shaded) BeginShaderMode(shader);
    Vector3 row[2][FISSURE_CROSS_VERTS];
    Color tint[2][FISSURE_CROSS_VERTS];
    const Color stone = ColorLerp(DARKBROWN, LIGHTGRAY, 0.36f);
    const Color sunlit = ColorLerp(stone, BEIGE, 0.65f);
    const Color floor = ColorLerp(BLACK, DARKBROWN, 0.14f);
    float arcStep = distance / (float)mesh.segments;
    float pulse = 0.5f + 0.5f * sinf(time * 3.2f);

    rlCheckRenderBatchLimit(slices * (FISSURE_CROSS_VERTS - 1) * 4);
    rlColor4ub(255, 255, 255, 255);
    rlBegin(RL_QUADS);
    for (int i = 0; i <= slices; ++i) {
        int a = (i + 1) & 1, b = i & 1;
        float u = fminf((float)i, reveal);
        float behind = reveal - u;
        float open = fminf(1.0f, behind * 1.35f);
        float fresh = fmaxf(0.0f, 1.0f - behind * 0.32f) * (0.55f + 0.25f * pulse);
        tint[b][0] = tint[b][4] = ColorAlpha(stone, 0.0f);
        tint[b][1] = ColorLerp(sunlit, ELEMENT_COLOR_EARTH, fresh);
        tint[b][2] = floor;
        tint[b][3] = ColorLerp(DARKBROWN, stone, 0.48f + fresh * 0.5f);
        for (int j = 0; j < FISSURE_CROSS_VERTS; ++j) {
            Vector3 p = mesh.verts[i][j];
            if (j != 2) p = Vector3Lerp(mesh.verts[i][2], p, open);
            if (u < (float)i) p = Vector3Lerp(mesh.verts[i-1][2], p, u - (float)(i-1));
            // The baked shoulder depths supply a stable, asymmetric heave.
            float lip = (j == 1 || j == 3) ? fminf(-p.y, 0.035f) * open : 0.0f;
            p.y = MapManager_GetGroundHeightAt(p.x, p.z) + 0.006f + lip;
            row[b][j] = p;
        }
        if (i == 0) continue;
        float arcA = (float)(i-1) * arcStep, arcB = u * arcStep;
        for (int j = 0; j + 1 < FISSURE_CROSS_VERTS; ++j) {
            float side = (float)j * 0.5f - 1.0f;
            EarthFracture_Vertex(row[a][j],   tint[a][j],   side,        arcA);
            EarthFracture_Vertex(row[a][j+1], tint[a][j+1], side + 0.5f, arcA);
            EarthFracture_Vertex(row[b][j+1], tint[b][j+1], side + 0.5f, arcB);
            EarthFracture_Vertex(row[b][j],   tint[b][j],   side,        arcB);
        }
    }
    rlEnd();
    rlDrawRenderBatchActive();
    if (shaded) EndShaderMode();
    rlEnableBackfaceCulling();
    VFXRender_EndDraw(&scope);
}
