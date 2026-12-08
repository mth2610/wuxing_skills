void VFX_ComposeFissureStreak(Vector3 start, Vector3 end, float width, float progress, float time)
{
    float distance = Vector3Distance(start, end);
    if (distance < 0.05f || width <= 0.0f || progress <= 0.0f) return;

    int seed = (int)(start.x * 131.0f) + (int)(start.z * 977.0f)
             + (int)(end.x * 53.0f) + (int)(end.z * 197.0f);
    Vector3 path[] = {start, end};
    static FissureMeshData mesh;
    ProceduralMesh_BuildFissure(&mesh, path, 2, width, 0.12f, 0.75f, seed);
    if (mesh.segments < 1) return;

    float reveal = Clamp(progress, 0.0f, 1.0f) * (float)mesh.segments;
    int slices = (int)ceilf(reveal);
    float pulse = 0.5f + 0.5f * sinf(time * 3.2f);
    Color cross[] = {
        {113, 94, 72, 0}, {109, 89, 67, 239},
        ColorLerp((Color){12, 9, 7, 255}, (Color){48, 24, 12, 255}, pulse),
        {69, 54, 43, 233}, {99, 83, 68, 0}
    };
    Shader fracture = EarthFracture_Begin();
    for (int i = 0; i < slices; i++) {
        float t = fminf(1.0f, reveal - (float)i);
        Vector3 slice[2][FISSURE_CROSS_VERTS];
        for (int j = 0; j < FISSURE_CROSS_VERTS; j++) {
            slice[0][j] = mesh.verts[i][j];
            slice[1][j] = Vector3Lerp(mesh.verts[i][j], mesh.verts[i + 1][j], t);
            for (int k = 0; k < 2; k++) {
                Vector3 *p = &slice[k][j];
                float lip = (j == 1 || j == 3) ? fminf(width * 0.18f, 0.035f) : 0.0f;
                p->y = MapManager_GetGroundHeightAt(p->x, p->z) + 0.006f + lip;
            }
        }
        float arcA = distance * (float)i / (float)mesh.segments;
        float arcB = distance * ((float)i + t) / (float)mesh.segments;
        rlCheckRenderBatchLimit((FISSURE_CROSS_VERTS - 1) * 4);
        rlBegin(RL_QUADS);
        for (int j = 0; j + 1 < FISSURE_CROSS_VERTS; j++) {
            float a = (float)j * 0.5f - 1.0f;
            float b = a + 0.5f;
            EarthFracture_Vertex(slice[0][j], cross[j], a, arcA);
            EarthFracture_Vertex(slice[0][j+1], cross[j+1], b, arcA);
            EarthFracture_Vertex(slice[1][j+1], Fade(cross[j+1], t), b, arcB);
            EarthFracture_Vertex(slice[1][j], Fade(cross[j], t), a, arcB);
        }
        rlEnd();
    }
    EarthFracture_End(fracture);
}
