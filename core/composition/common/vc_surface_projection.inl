// The camera sees the back faces of this volume. Surface shaders reconstruct
// the scene point from depth. U and V must form a right-handed XZ basis.
#ifndef VC_SURFACE_PROJECTION_INL
#define VC_SURFACE_PROJECTION_INL
static void VC_EmitSurfaceBox(float cx, float cz, Vector3 axisU, Vector3 axisV,
                              float halfU, float halfV, float y0, float y1)
{
    float ux = axisU.x * halfU, uz = axisU.z * halfU;
    float vx = axisV.x * halfV, vz = axisV.z * halfV;

    Vector3 p000 = { cx - ux - vx, y0, cz - uz - vz };
    Vector3 p100 = { cx + ux - vx, y0, cz + uz - vz };
    Vector3 p101 = { cx + ux + vx, y0, cz + uz + vz };
    Vector3 p001 = { cx - ux + vx, y0, cz - uz + vz };

    Vector3 p010 = { cx - ux - vx, y1, cz - uz - vz };
    Vector3 p110 = { cx + ux - vx, y1, cz + uz - vz };
    Vector3 p111 = { cx + ux + vx, y1, cz + uz + vz };
    Vector3 p011 = { cx - ux + vx, y1, cz - uz + vz };

    rlCheckRenderBatchLimit(24);
    rlBegin(RL_QUADS);
    rlColor4ub(255, 255, 255, 255);

    // +Y top (k x i = +j)
    rlVertex3f(p010.x, p010.y, p010.z);
    rlVertex3f(p011.x, p011.y, p011.z);
    rlVertex3f(p111.x, p111.y, p111.z);
    rlVertex3f(p110.x, p110.y, p110.z);

    // -Y bottom (i x k = -j)
    rlVertex3f(p000.x, p000.y, p000.z);
    rlVertex3f(p100.x, p100.y, p100.z);
    rlVertex3f(p101.x, p101.y, p101.z);
    rlVertex3f(p001.x, p001.y, p001.z);

    // +U face (j x k = +i)
    rlVertex3f(p100.x, p100.y, p100.z);
    rlVertex3f(p110.x, p110.y, p110.z);
    rlVertex3f(p111.x, p111.y, p111.z);
    rlVertex3f(p101.x, p101.y, p101.z);

    // -U face (k x j = -i)
    rlVertex3f(p000.x, p000.y, p000.z);
    rlVertex3f(p001.x, p001.y, p001.z);
    rlVertex3f(p011.x, p011.y, p011.z);
    rlVertex3f(p010.x, p010.y, p010.z);

    // +V face (i x j = +k)
    rlVertex3f(p001.x, p001.y, p001.z);
    rlVertex3f(p101.x, p101.y, p101.z);
    rlVertex3f(p111.x, p111.y, p111.z);
    rlVertex3f(p011.x, p011.y, p011.z);

    // -V face (j x i = -k)
    rlVertex3f(p000.x, p000.y, p000.z);
    rlVertex3f(p010.x, p010.y, p010.z);
    rlVertex3f(p110.x, p110.y, p110.z);
    rlVertex3f(p100.x, p100.y, p100.z);

    rlEnd();
}

#endif
