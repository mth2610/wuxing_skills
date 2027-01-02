// Water Surface System (Terrain water, lake, strip, spline, wave field solver, dynamic ripples, and caustics).
// Split from map_props_nature.inl for clean modular domain separation.

static int s_bedLocBankPass = -1;
static unsigned int s_bedBankPassShaderId = 0;

typedef struct WaterShadowSpotState
{
    Vector3 worldPos;
    float radius;
    float opacity;
    double stampSec;
} WaterShadowSpotState;

static WaterShadowSpotState s_waterShadowSpots[MAX_WATER_SHADOW_SPOTS];

#define WATER_MAX_PENDING_IMPULSES 96
typedef struct WaterPendingImpulse
{
    bool active;
    Vector3 position;
    float radius;
    float ringRadius;
    float velocity;
    float height;
    float foam;
    double triggerSec;
} WaterPendingImpulse;

static WaterPendingImpulse s_waterPendingImpulses[WATER_MAX_PENDING_IMPULSES];
static int s_waterPendingWriteCursor = 0;

typedef struct GlobalWaterInteractorState
{
    Vector3 pos;
    Vector3 vel;
    float radius;
    float submerged;
    double stampSec;
} GlobalWaterInteractorState;
#define WATER_GLOBAL_SWE_N     128
#define WATER_GLOBAL_SWE_CELLS (WATER_GLOBAL_SWE_N * WATER_GLOBAL_SWE_N)
#define WATER_GLOBAL_SWE_HALF  12.0f
#define WATER_GLOBAL_SWE_DX    ((2.0f * WATER_GLOBAL_SWE_HALF) / (float)WATER_GLOBAL_SWE_N)

static GlobalWaterInteractorState s_globalWaterInteractor = {0};

/* Global sliding player-centered 128x128 2D Shallow-Water Equation (SWE) wave heightfield
 * (ported from Thuy-Anh.html solve()). Drives real physical height displacement, wave slope
 * normals, shoreline wave reflections, and advected breaking foam on EVERY water surface in
 * every map (ponds, rivers, moats, paddies, baths, coastal seas) with zero fake streaks. */
static float s_sweH[WATER_GLOBAL_SWE_CELLS];
static float s_sweV[WATER_GLOBAL_SWE_CELLS];
static float s_sweFoam[WATER_GLOBAL_SWE_CELLS];
static float s_sweFoamTmp[WATER_GLOBAL_SWE_CELLS];
static float s_sweChop[WATER_GLOBAL_SWE_CELLS];
static unsigned char s_sweSolid[WATER_GLOBAL_SWE_CELLS];
static unsigned char s_swePixels[WATER_GLOBAL_SWE_CELLS * 4];
static Texture2D s_globalSweTex = {0};
static float s_sweCenterX = 0.0f;
static float s_sweCenterZ = 0.0f;
static float s_sweAccum = 0.0f;
static bool s_sweInit = false;
static bool s_sweActive = false;
static bool s_sweDirtyUpload = false;

static inline unsigned char Water_EncodeUnorm8(float v)
{
    v = (v > 0.0f) ? ((v < 1.0f) ? v : 1.0f) : 0.0f;
    return (unsigned char)(v * 255.0f + 0.5f);
}

static inline float Water_Hash01(uint32_t i)
{
    uint32_t h = (i + 657u) * 0x2a7f149bu;
    h = (h ^ (h >> 13)) * 0x45d9f3bu;
    h = (h ^ (h >> 15)) * 0x7feb352du;
    return (float)(h ^ (h >> 16)) * (1.0f / 4294967296.0f);
}

static void Water_SweFillNeutral(void)
{
    for (int i = 0; i < WATER_GLOBAL_SWE_CELLS; i++)
    {
        s_swePixels[i * 4 + 0] = 128;
        s_swePixels[i * 4 + 1] = 128;
        s_swePixels[i * 4 + 2] = 128;
        s_swePixels[i * 4 + 3] = 0;
    }
    s_sweDirtyUpload = true;
}

static void Water_SweEnsureTexture(void)
{
    if (s_globalSweTex.id != 0)
        return;
    Water_SweFillNeutral();
    Image img = {
        .data = s_swePixels,
        .width = WATER_GLOBAL_SWE_N,
        .height = WATER_GLOBAL_SWE_N,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    s_globalSweTex = LoadTextureFromImage(img);
    if (s_globalSweTex.id > 0)
    {
        SetTextureFilter(s_globalSweTex, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(s_globalSweTex, TEXTURE_WRAP_CLAMP);
    }
    s_sweDirtyUpload = false;
}

static void Water_SweShiftFloat(float *field, int shiftX, int shiftZ)
{
    const int n = WATER_GLOBAL_SWE_N;
    if ((shiftX == 0 && shiftZ == 0) || abs(shiftX) >= n || abs(shiftZ) >= n)
        return;
    const int offset = shiftZ * n + shiftX;
    const int src = offset > 0 ? offset : 0;
    const int dst = offset < 0 ? -offset : 0;
    memmove(field + dst, field + src, (size_t)(n * n - abs(offset)) * sizeof(float));
    const int firstRow = shiftZ < 0 ? -shiftZ : 0;
    const int endRow = shiftZ > 0 ? n - shiftZ : n;
    const int exposedRow = shiftZ > 0 ? endRow : 0;
    const int exposedEnd = (exposedRow + abs(shiftZ)) * n;
    for (int i = exposedRow * n; i < exposedEnd; i++)
        field[i] = 0.0f;
    if (shiftX != 0)
    {
        const int edge = shiftX > 0 ? n - shiftX : 0;
        const int width = abs(shiftX);
        for (int z = firstRow; z < endRow; z++)
            memset(field + z * n + edge, 0, (size_t)width * sizeof(float));
    }
}

static void Water_SweShiftU8(unsigned char *field, int shiftX, int shiftZ)
{
    const int n = WATER_GLOBAL_SWE_N;
    if ((shiftX == 0 && shiftZ == 0) || abs(shiftX) >= n || abs(shiftZ) >= n)
        return;
    const int offset = shiftZ * n + shiftX;
    const int src = offset > 0 ? offset : 0;
    const int dst = offset < 0 ? -offset : 0;
    memmove(field + dst, field + src, (size_t)(n * n - abs(offset)));
}

static void Water_SweRefreshSolidRect(int x0, int x1, int z0, int z1)
{
    const int n = WATER_GLOBAL_SWE_N;
    if (x0 < 0) x0 = 0;
    if (z0 < 0) z0 = 0;
    if (x1 > n) x1 = n;
    if (z1 > n) z1 = n;
    const float originX = s_sweCenterX - WATER_GLOBAL_SWE_HALF;
    const float originZ = s_sweCenterZ - WATER_GLOBAL_SWE_HALF;
    for (int z = z0; z < z1; z++)
    {
        const float wz = originZ + ((float)z + 0.5f) * WATER_GLOBAL_SWE_DX;
        const int row = z * n;
        for (int x = x0; x < x1; x++)
        {
            const float wx = originX + ((float)x + 0.5f) * WATER_GLOBAL_SWE_DX;
            float sy = 0.0f, depth = 0.0f;
            bool wet = MapManager_GetWaterInfoAt(wx, wz, &sy, &depth) && (depth > 0.01f);
            s_sweSolid[row + x] = wet ? 0u : 1u;
        }
    }
}

static void Water_SweRecenter(float fx, float fz, bool forceReset)
{
    const int n = WATER_GLOBAL_SWE_N;
    const float dx = WATER_GLOBAL_SWE_DX;
    if (!s_sweInit || forceReset)
    {
        s_sweCenterX = floorf(fx / dx + 0.5f) * dx;
        s_sweCenterZ = floorf(fz / dx + 0.5f) * dx;
        memset(s_sweH, 0, sizeof(s_sweH));
        memset(s_sweV, 0, sizeof(s_sweV));
        memset(s_sweFoam, 0, sizeof(s_sweFoam));
        memset(s_sweChop, 0, sizeof(s_sweChop));
        Water_SweRefreshSolidRect(0, n, 0, n);
        Water_SweFillNeutral();
        s_sweInit = true;
        return;
    }

    const int shiftX = (int)roundf((fx - s_sweCenterX) / dx);
    const int shiftZ = (int)roundf((fz - s_sweCenterZ) / dx);
    if (shiftX == 0 && shiftZ == 0)
        return;

    if (abs(shiftX) >= n / 2 || abs(shiftZ) >= n / 2)
    {
        Water_SweRecenter(fx, fz, true);
        return;
    }

    Water_SweShiftFloat(s_sweH, shiftX, shiftZ);
    Water_SweShiftFloat(s_sweV, shiftX, shiftZ);
    Water_SweShiftFloat(s_sweFoam, shiftX, shiftZ);
    Water_SweShiftFloat(s_sweChop, shiftX, shiftZ);
    Water_SweShiftU8(s_sweSolid, shiftX, shiftZ);
    s_sweCenterX += (float)shiftX * dx;
    s_sweCenterZ += (float)shiftZ * dx;

    if (shiftX > 0)      Water_SweRefreshSolidRect(n - shiftX, n, 0, n);
    else if (shiftX < 0) Water_SweRefreshSolidRect(0, -shiftX, 0, n);
    if (shiftZ > 0)      Water_SweRefreshSolidRect(0, n, n - shiftZ, n);
    else if (shiftZ < 0) Water_SweRefreshSolidRect(0, n, 0, -shiftZ);
}

static bool Water_SweInjectImpulse(const WaterPendingImpulse *imp)
{
    const int n = WATER_GLOBAL_SWE_N;
    const float dx = WATER_GLOBAL_SWE_DX;
    const float sigma = fmaxf(dx * 0.92f, imp->radius);
    const float rMax = imp->ringRadius + 3.0f * sigma;
    if (fabsf(imp->position.x - s_sweCenterX) > WATER_GLOBAL_SWE_HALF + rMax ||
        fabsf(imp->position.z - s_sweCenterZ) > WATER_GLOBAL_SWE_HALF + rMax)
        return false;

    const float originX = s_sweCenterX - WATER_GLOBAL_SWE_HALF;
    const float originZ = s_sweCenterZ - WATER_GLOBAL_SWE_HALF;
    const int cx = (int)floorf((imp->position.x - originX) / dx);
    const int cz = (int)floorf((imp->position.z - originZ) / dx);
    const int reach = (int)ceilf(rMax / dx) + 1;
    const int minX = (cx - reach > 1) ? (cx - reach) : 1;
    const int maxX = (cx + reach < n - 2) ? (cx + reach) : (n - 2);
    const int minZ = (cz - reach > 1) ? (cz - reach) : 1;
    const int maxZ = (cz + reach < n - 2) ? (cz + reach) : (n - 2);
    const float rMaxSq = rMax * rMax;
    const float mexicanK = (imp->ringRadius > 0.001f) ? 1.93f : 1.0f;
    const float chopAmt = fminf(1.0f, fabsf(imp->velocity) * 0.55f);

    bool hitAny = false;
    for (int z = minZ; z <= maxZ; z++)
    {
        const float wz = originZ + ((float)z + 0.5f) * dx;
        const float dz = wz - imp->position.z;
        const float dzSq = dz * dz;
        const int row = z * n;
        for (int x = minX; x <= maxX; x++)
        {
            const int idx = row + x;
            if (s_sweSolid[idx])
                continue;
            const float wx = originX + ((float)x + 0.5f) * dx;
            const float dxp = wx - imp->position.x;
            const float distSq = dxp * dxp + dzSq;
            if (distSq > rMaxSq)
                continue;

            const float dist = sqrtf(distSq);
            const float j = Water_Hash01((uint32_t)(z * 73856093u ^ x * 19349663u)) - 0.5f;
            const float m = (dist - imp->ringRadius) / sigma + j * 0.44f;
            const float m2 = m * m;
            if (m2 > 7.5f)
                continue;

            /* Exact Thuy-Anh volume-conserving Mexican-hat wavelet impulse */
            const float shape = expf(-m2);
            const float wavelet = shape * (1.0f - mexicanK * m2);
            s_sweV[idx] = fmaxf(-4.7f, fminf(4.7f, s_sweV[idx] + imp->velocity * wavelet));
            s_sweH[idx] = fmaxf(-0.32f, fminf(0.32f, s_sweH[idx] + imp->height * wavelet));
            if (imp->foam > 0.001f)
            {
                float f = s_sweFoam[idx] + shape * imp->foam * fmaxf(0.0f, 0.62f + j * 1.22f);
                s_sweFoam[idx] = (f > 1.0f) ? 1.0f : f;
            }
            float ch = s_sweChop[idx] + shape * chopAmt;
            s_sweChop[idx] = (ch > 1.0f) ? 1.0f : ch;
            hitAny = true;
        }
    }
    return hitAny;
}

void MapProp_UpdateGlobalWaterSWE(float dt)
{
    if (!(dt > 0.0f) || !isfinite(dt))
        return;
    if (dt > 0.05f)
        dt = 0.05f;

    const double now = TimeFX_Elapsed();
    bool hasPending = false;
    bool hasFocus = false;
    float focusX = s_sweCenterX;
    float focusZ = s_sweCenterZ;

    if (now - s_globalWaterInteractor.stampSec <= 0.6)
    {
        focusX = s_globalWaterInteractor.pos.x;
        focusZ = s_globalWaterInteractor.pos.z;
        hasFocus = true;
    }

    for (int i = 0; i < WATER_MAX_PENDING_IMPULSES; i++)
    {
        if (!s_waterPendingImpulses[i].active)
            continue;
        hasPending = true;
        if (!hasFocus && now >= s_waterPendingImpulses[i].triggerSec)
        {
            focusX = s_waterPendingImpulses[i].position.x;
            focusZ = s_waterPendingImpulses[i].position.z;
            hasFocus = true;
        }
    }

    if (!s_sweActive && !hasPending)
    {
        if (hasFocus && s_sweInit)
        {
            /* Keep center gently synced so the first splash hits inside the grid */
            const float dx = WATER_GLOBAL_SWE_DX;
            if (fabsf(focusX - s_sweCenterX) > 4.0f || fabsf(focusZ - s_sweCenterZ) > 4.0f)
                Water_SweRecenter(focusX, focusZ, true);
        }
        return;
    }

    if (hasFocus)
        Water_SweRecenter(focusX, focusZ, false);

    /* Drain due Mexican-hat impulses into the 128x128 heightfield */
    bool anyInjected = false;
    for (int i = 0; i < WATER_MAX_PENDING_IMPULSES; i++)
    {
        WaterPendingImpulse *imp = &s_waterPendingImpulses[i];
        if (!imp->active || now < imp->triggerSec)
            continue;
        if (!s_sweInit)
            Water_SweRecenter(imp->position.x, imp->position.z, true);
        if (Water_SweInjectImpulse(imp))
            anyInjected = true;
        imp->active = false;
    }

    if (anyInjected)
        s_sweActive = true;
    if (!s_sweActive)
        return;

    const int n = WATER_GLOBAL_SWE_N;
    const float dx = WATER_GLOBAL_SWE_DX;
    const float step = 1.0f / 60.0f;
    const float waveSpeed = 2.65f; /* Realistic shallow-water gravity wave speed (c*dt/dx = 0.235 <= 0.707) */
    const float stiffness = (waveSpeed * waveSpeed / (dx * dx)) * step;
    const float velDamp = 1.0f - step * 1.29f;
    const float foamDecay = 1.0f - step * 0.78f;
    const float foamSub = 0.067f * step;
    const float chopDecay = 1.0f - step * 3.65f;
    const float chopSub = 0.08f * step;
    const float invN = 1.0f / (float)n;

    s_sweAccum = fminf(s_sweAccum + dt, 2.0f * step);
    if (s_sweAccum < step)
        return;

    float maxEnergy = 0.0f;
    while (s_sweAccum >= step)
    {
        s_sweAccum -= step;
        maxEnergy = 0.0f;

        /* Pass 1: 2D Wave Equation velocity update with Neumann shore reflection */
        for (int z = 1; z < n - 1; z++)
        {
            const int row = z * n;
            const int rowT = row - n;
            const int rowB = row + n;
            const float vz = fabsf(((float)z + 0.5f) * invN - 0.5f);
            for (int x = 1; x < n - 1; x++)
            {
                const int idx = row + x;
                if (s_sweSolid[idx])
                {
                    s_sweV[idx] = 0.0f;
                    s_sweH[idx] = 0.0f;
                    s_sweFoamTmp[idx] = 0.0f;
                    s_sweChop[idx] = 0.0f;
                    continue;
                }

                const float hc = s_sweH[idx];
                const float hL = s_sweSolid[idx - 1] ? hc : s_sweH[idx - 1];
                const float hR = s_sweSolid[idx + 1] ? hc : s_sweH[idx + 1];
                const float hT = s_sweSolid[rowT + x] ? hc : s_sweH[rowT + x];
                const float hB = s_sweSolid[rowB + x] ? hc : s_sweH[rowB + x];
                const float lap = hL + hR + hT + hB - 4.0f * hc;

                float v = (s_sweV[idx] + lap * stiffness) * velDamp;
                v = fmaxf(-4.7f, fminf(4.7f, v));

                /* Absorbing sponge border near outer edge of 24m x 24m window */
                const float vx = fabsf(((float)x + 0.5f) * invN - 0.5f);
                const float edge = (vx > vz) ? vx : vz;
                float fade = 1.0f;
                if (edge > 0.418f)
                {
                    float eT = fminf(1.0f, (edge - 0.418f) * (1.0f / 0.082f));
                    fade = 1.0f - eT * eT * (3.0f - 2.0f * eT);
                }
                s_sweV[idx] = v * fade;

                /* Semi-Lagrangian foam advection along height slope (Thuy-Anh solve() L229-233) */
                float dX = fmaxf(-0.22f, fminf(0.22f, (hL - hR) * 1.8f));
                float dZ = fmaxf(-0.22f, fminf(0.22f, (hT - hB) * 1.8f));
                float sx = fmaxf(0.0f, fminf((float)(n - 1), (float)x + dX));
                float sz = fmaxf(0.0f, fminf((float)(n - 1), (float)z + dZ));
                int ix0 = (int)sx, iz0 = (int)sz;
                int ix1 = (ix0 + 1 < n) ? (ix0 + 1) : (n - 1);
                int iz1 = (iz0 + 1 < n) ? (iz0 + 1) : (n - 1);
                float fx = sx - (float)ix0, fz = sz - (float)iz0;
                float f00 = s_sweFoam[iz0 * n + ix0], f10 = s_sweFoam[iz0 * n + ix1];
                float f01 = s_sweFoam[iz1 * n + ix0], f11 = s_sweFoam[iz1 * n + ix1];
                float fAdv = (f00 + (f10 - f00) * fx) * (1.0f - fz) + (f01 + (f11 - f01) * fx) * fz;
                float foam = fmaxf(0.0f, fAdv * foamDecay - foamSub);
                const float av = fabsf(v);
                if (av > 0.30f)
                {
                    float tV = fminf(1.0f, (av - 0.30f) * (1.0f / 1.30f));
                    foam += tV * tV * (3.0f - 2.0f * tV) * step * 0.39f;
                }
                foam *= fade;
                s_sweFoamTmp[idx] = (foam > 1.0f) ? 1.0f : foam;

                float ch = fmaxf(0.0f, s_sweChop[idx] * chopDecay - chopSub) * fade;
                s_sweChop[idx] = ch;
            }
        }

        /* Pass 2: Height integration & foam swap */
        for (int z = 1; z < n - 1; z++)
        {
            const int row = z * n;
            const float vz = fabsf(((float)z + 0.5f) * invN - 0.5f);
            for (int x = 1; x < n - 1; x++)
            {
                const int idx = row + x;
                if (s_sweSolid[idx])
                    continue;
                const float vx = fabsf(((float)x + 0.5f) * invN - 0.5f);
                const float edge = (vx > vz) ? vx : vz;
                float fade = 1.0f;
                if (edge > 0.418f)
                {
                    float eT = fminf(1.0f, (edge - 0.418f) * (1.0f / 0.082f));
                    fade = 1.0f - eT * eT * (3.0f - 2.0f * eT);
                }
                float h = (s_sweH[idx] + step * s_sweV[idx]) * fade;
                h = fmaxf(-0.32f, fminf(0.32f, h));
                if (fabsf(h) < 0.00025f && fabsf(s_sweV[idx]) < 0.004f)
                {
                    h = 0.0f;
                    s_sweV[idx] = 0.0f;
                }
                s_sweH[idx] = h;
                s_sweFoam[idx] = s_sweFoamTmp[idx];

                const float e = fabsf(h) * 4.0f + fabsf(s_sweV[idx]) * 0.25f + s_sweFoam[idx] * 0.15f;
                if (e > maxEnergy)
                    maxEnergy = e;
            }
        }
    }

    if (maxEnergy < 0.0012f && !hasPending)
    {
        Water_SweFillNeutral();
        s_sweActive = false;
        return;
    }

    /* Pack heightfield slope (dh/dx, dh/dz), elevation (h), and advected foam into RGBA8 */
    const float inv2Dx = 1.0f / (2.0f * dx);
    for (int z = 0; z < n; z++)
    {
        const int row = z * n;
        const int rowT = (z > 0 ? z - 1 : 0) * n;
        const int rowB = (z < n - 1 ? z + 1 : n - 1) * n;
        for (int x = 0; x < n; x++)
        {
            const int idx = row + x;
            const int p4 = idx * 4;
            if (s_sweSolid[idx] || x == 0 || x == n - 1 || z == 0 || z == n - 1)
            {
                s_swePixels[p4 + 0] = 128;
                s_swePixels[p4 + 1] = 128;
                s_swePixels[p4 + 2] = 128;
                s_swePixels[p4 + 3] = 0;
                continue;
            }
            const float hc = s_sweH[idx];
            const float hL = s_sweSolid[idx - 1] ? hc : s_sweH[idx - 1];
            const float hR = s_sweSolid[idx + 1] ? hc : s_sweH[idx + 1];
            const float hT = s_sweSolid[rowT + x] ? hc : s_sweH[rowT + x];
            const float hB = s_sweSolid[rowB + x] ? hc : s_sweH[rowB + x];
            const float dhx = (hR - hL) * inv2Dx;
            const float dhz = (hB - hT) * inv2Dx;
            s_swePixels[p4 + 0] = Water_EncodeUnorm8(0.5f + dhx * 0.42f);
            s_swePixels[p4 + 1] = Water_EncodeUnorm8(0.5f + dhz * 0.42f);
            s_swePixels[p4 + 2] = Water_EncodeUnorm8(0.5f + hc * 1.55f);
            s_swePixels[p4 + 3] = Water_EncodeUnorm8(s_sweFoam[idx]);
        }
    }
    s_sweDirtyUpload = true;
}

void MapProp_SetGlobalWaterInteractor(Vector3 position, Vector3 velocity, float radius, float submerged)
{
    if (!isfinite(position.x) || !isfinite(position.z) || !isfinite(radius) || !isfinite(submerged))
        return;
    s_globalWaterInteractor.pos = position;
    s_globalWaterInteractor.vel = velocity;
    s_globalWaterInteractor.radius = fmaxf(0.0f, radius);
    s_globalWaterInteractor.submerged = fmaxf(0.0f, fminf(1.0f, submerged));
    s_globalWaterInteractor.stampSec = TimeFX_Elapsed();
}

void MapProp_PushGlobalWaterRipple(Vector3 position, float radius, float intensity)
{
    if (!isfinite(position.x) || !isfinite(position.z) || !isfinite(radius) || !isfinite(intensity))
        return;
    const float amp = fmaxf(0.18f, fminf(1.8f, intensity));
    const float r = fmaxf(0.16f, fminf(0.75f, radius * 0.14f));
    MapProp_ScheduleWaterImpulse(position, r, 0.0f, -1.45f * amp, -0.052f * amp, 0.45f * amp, 0.0f);
}

void MapProp_ScheduleWaterImpulse(Vector3 position, float radius, float ringRadius,
                                  float velocity, float height, float foam, float delaySec)
{
    if (!isfinite(position.x) || !isfinite(position.z) || !isfinite(radius) ||
        !isfinite(velocity) || !isfinite(height) || !isfinite(foam))
        return;

    int slot = -1;
    for (int i = 0; i < WATER_MAX_PENDING_IMPULSES; i++)
    {
        if (!s_waterPendingImpulses[i].active)
        {
            slot = i;
            break;
        }
    }
    if (slot < 0)
    {
        slot = s_waterPendingWriteCursor;
        s_waterPendingWriteCursor = (s_waterPendingWriteCursor + 1) % WATER_MAX_PENDING_IMPULSES;
    }

    const double triggerSec = TimeFX_Elapsed() + (double)fmaxf(0.0f, fminf(4.0f, delaySec));
    WaterPendingImpulse *imp = &s_waterPendingImpulses[slot];
    imp->active = true;
    imp->position = position;
    imp->radius = fmaxf(0.08f, fminf(4.0f, radius));
    imp->ringRadius = fmaxf(0.0f, fminf(6.0f, ringRadius));
    imp->velocity = fmaxf(-5.0f, fminf(5.0f, velocity));
    imp->height = fmaxf(-0.22f, fminf(0.22f, height));
    imp->foam = fmaxf(0.0f, fminf(1.25f, foam));
    imp->triggerSec = triggerSec;
}

void MapProp_ClearWaterImpulses(void)
{
    memset(s_waterPendingImpulses, 0, sizeof(s_waterPendingImpulses));
    s_waterPendingWriteCursor = 0;
    memset(&s_globalWaterInteractor, 0, sizeof(s_globalWaterInteractor));
    memset(s_sweH, 0, sizeof(s_sweH));
    memset(s_sweV, 0, sizeof(s_sweV));
    memset(s_sweFoam, 0, sizeof(s_sweFoam));
    memset(s_sweChop, 0, sizeof(s_sweChop));
    s_sweInit = false;
    s_sweActive = false;
    s_sweAccum = 0.0f;
    Water_SweFillNeutral();
}

void MapProp_SetWaterShadowSpot(int slot, Vector3 worldPos, float radius, float opacity)
{
    if (slot < 0 || slot >= MAX_WATER_SHADOW_SPOTS)
        return;
    s_waterShadowSpots[slot].worldPos = worldPos;
    s_waterShadowSpots[slot].radius = fmaxf(radius, 0.0f);
    s_waterShadowSpots[slot].opacity = fmaxf(0.0f, fminf(1.0f, opacity));
    s_waterShadowSpots[slot].stampSec = TimeFX_Elapsed();
}

void MapProp_ClearWaterShadowSpots(void)
{
    memset(s_waterShadowSpots, 0, sizeof(s_waterShadowSpots));
}

// Tileable 256x256 6-octave wave normal/height/hash texture (Thuy-Long-Tram WebGL2 waves()):
// R = dH/dx, G = dH/dz, B = multi-octave height, A = fine hash.
static Texture2D Water_GetWaveNormalTex(void)
{
    if (s_waterWaveNormalTex.id > 0)
        return s_waterWaveNormalTex;

    const int n = 256;
    const int cells = n * n;
    float *hField = (float *)calloc((size_t)cells, sizeof(float));
    unsigned char *rgba = (unsigned char *)malloc((size_t)cells * 4u);
    if (!hField || !rgba)
    {
        free(hField);
        free(rgba);
        return s_waterWaveNormalTex;
    }

    float *tab = (float *)malloc((size_t)(128 * 128) * sizeof(float));
    if (tab)
    {
        for (int k = 4; k <= 128; k *= 2)
        {
            const int kMask = k - 1;
            for (int i = 0; i < k * k; i++)
                tab[i] = Water_Hash01((uint32_t)(i + k * 133));
            const float amp = powf(4.0f / (float)k, 0.78f);
            const float scale = (float)k / (float)n;
            for (int y = 0; y < n; y++)
            {
                const float v = (float)y * scale;
                const int j0 = (int)v;
                const float fy = v - (float)j0;
                const float gy = fy * fy * (3.0f - 2.0f * fy);
                const int r0 = (j0 & kMask) * k;
                const int r1 = ((j0 + 1) & kMask) * k;
                const int dstRow = y * n;
                for (int x = 0; x < n; x++)
                {
                    const float u = (float)x * scale;
                    const int i0 = (int)u;
                    const float fx = u - (float)i0;
                    const float gx = fx * fx * (3.0f - 2.0f * fx);
                    const int c0 = i0 & kMask;
                    const int c1 = (i0 + 1) & kMask;
                    const float h00 = tab[r0 + c0];
                    const float h10 = tab[r0 + c1];
                    const float h01 = tab[r1 + c0];
                    const float h11 = tab[r1 + c1];
                    const float h = (h00 + (h10 - h00) * gx) +
                                    ((h01 + (h11 - h01) * gx) - (h00 + (h10 - h00) * gx)) * gy;
                    hField[dstRow + x] += (h - 0.5f) * amp;
                }
            }
        }
        free(tab);
    }

    for (int y = 0; y < n; y++)
    {
        const int yPrev = ((y - 1) & 255) * n;
        const int yCurr = y * n;
        const int yNext = ((y + 1) & 255) * n;
        for (int x = 0; x < n; x++)
        {
            const int xPrev = (x - 1) & 255;
            const int xNext = (x + 1) & 255;
            const int idx = yCurr + x;
            const float dhx = (hField[yCurr + xNext] - hField[yCurr + xPrev]) * 6.73f;
            const float dhy = (hField[yNext + x] - hField[yPrev + x]) * 6.73f;
            rgba[idx * 4 + 0] = Water_EncodeUnorm8(0.5f + dhx);
            rgba[idx * 4 + 1] = Water_EncodeUnorm8(0.5f + dhy);
            rgba[idx * 4 + 2] = Water_EncodeUnorm8(0.5f + hField[idx] * 0.83f);
            rgba[idx * 4 + 3] = Water_EncodeUnorm8(Water_Hash01((uint32_t)(idx + 1245)));
        }
    }

    Image img = {
        .data = rgba,
        .width = n,
        .height = n,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    s_waterWaveNormalTex = LoadTextureFromImage(img);
    if (s_waterWaveNormalTex.id > 0)
    {
        GenTextureMipmaps(&s_waterWaveNormalTex);
        SetTextureFilter(s_waterWaveNormalTex, TEXTURE_FILTER_TRILINEAR);
        SetTextureWrap(s_waterWaveNormalTex, TEXTURE_WRAP_REPEAT);
    }

    free(hField);
    free(rgba);
    return s_waterWaveNormalTex;
}

// Uploads RAW world-space lightVP matrices because water_surface.vs and water_bed.vs
// pass true world-space fragPosition (not view/shader space like matModel*vertexPosition).
static void Water_UploadWorldShadowUniforms(Shader shader, const WaterShadowLocs *locs,
                                            int dynSlot, int statSlot, unsigned int defaultTexId)
{
    if (!locs)
        return;

    const Texture2D shadowMap = EnvShadow_GetShadowMap();
    const Texture2D staticMap = EnvShadow_GetStaticShadowMap();
    const int quality = (int)GfxQuality_Get();
    const bool unlit = (quality <= (int)GFX_UNLIT);
    const bool dynamicEnabled = !unlit && EnvShadow_IsEnabled() && shadowMap.id != 0;
    const bool staticEnabled = !unlit && EnvShadow_HasStaticCache() && staticMap.id != 0;
    const bool ultra = quality >= (int)GFX_ULTRA;
    const bool high = quality >= (int)GFX_HIGH;
    const bool med = quality >= (int)GFX_MED;

    const float dynFlag = dynamicEnabled ? 1.0f : 0.0f;
    const float statFlag = staticEnabled ? 1.0f : 0.0f;
    const float filterQ = ultra ? 3.0f : (high ? 2.0f : (med ? 1.0f : 0.0f));
    const float thinBoost = high ? 0.10f : (med ? 0.05f : 0.0f);

    if (locs->locShadowEnabled >= 0)
        SetShaderValue(shader, locs->locShadowEnabled, &dynFlag, SHADER_UNIFORM_FLOAT);
    if (locs->locShadowFilterQuality >= 0)
        SetShaderValue(shader, locs->locShadowFilterQuality, &filterQ, SHADER_UNIFORM_FLOAT);
    if (locs->locShadowThinFeatureBoost >= 0)
        SetShaderValue(shader, locs->locShadowThinFeatureBoost, &thinBoost, SHADER_UNIFORM_FLOAT);
    if (locs->locStaticShadowEnabled >= 0)
        SetShaderValue(shader, locs->locStaticShadowEnabled, &statFlag, SHADER_UNIFORM_FLOAT);

    float shadowMetrics[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    if (dynamicEnabled)
    {
        const Matrix dynVP = EnvShadow_GetLightVP();
        const float dynTexel = shadowMap.width > 0 ? 1.0f / (float)shadowMap.width : 1.0f / 1024.0f;
        const float r0Sq = fmaxf(dynVP.m0 * dynVP.m0 + dynVP.m4 * dynVP.m4 + dynVP.m8 * dynVP.m8, 1e-12f);
        const float r2Sq = fmaxf(dynVP.m2 * dynVP.m2 + dynVP.m6 * dynVP.m6 + dynVP.m10 * dynVP.m10, 1e-12f);
        shadowMetrics[0] = dynTexel * 2.0f / sqrtf(r0Sq);
        shadowMetrics[1] = 0.5f * sqrtf(r2Sq);
        if (locs->locLightVP >= 0)
            SetShaderValueMatrix(shader, locs->locLightVP, dynVP);
        if (locs->locShadowTexel >= 0)
            SetShaderValue(shader, locs->locShadowTexel, &dynTexel, SHADER_UNIFORM_FLOAT);
    }
    if (staticEnabled)
    {
        const Matrix statVP = EnvShadow_GetStaticLightVP();
        const float statTexel = staticMap.width > 0 ? 1.0f / (float)staticMap.width : 1.0f / 512.0f;
        const float r0Sq = fmaxf(statVP.m0 * statVP.m0 + statVP.m4 * statVP.m4 + statVP.m8 * statVP.m8, 1e-12f);
        const float r2Sq = fmaxf(statVP.m2 * statVP.m2 + statVP.m6 * statVP.m6 + statVP.m10 * statVP.m10, 1e-12f);
        shadowMetrics[2] = statTexel * 2.0f / sqrtf(r0Sq);
        shadowMetrics[3] = 0.5f * sqrtf(r2Sq);
        if (locs->locStaticLightVP >= 0)
            SetShaderValueMatrix(shader, locs->locStaticLightVP, statVP);
        if (locs->locStaticShadowTexel >= 0)
            SetShaderValue(shader, locs->locStaticShadowTexel, &statTexel, SHADER_UNIFORM_FLOAT);
    }
    if (locs->locShadowMetrics >= 0)
        SetShaderValue(shader, locs->locShadowMetrics, shadowMetrics, SHADER_UNIFORM_VEC4);

    rlActiveTextureSlot(dynSlot);
    rlEnableTexture(dynamicEnabled ? shadowMap.id : defaultTexId);
    rlActiveTextureSlot(statSlot);
    rlEnableTexture(staticEnabled ? staticMap.id : defaultTexId);
}

// Cache các uniform môi trường dùng chung trong cùng 1 frame khi có nhiều mặt nước/suối
static unsigned int s_waterEnvFrameId = 0;
static Vector3 s_waterCachedLightDir = {0};
static Vector3 s_waterCachedSunRgb = {0};
static Vector3 s_waterCachedAmbientRgb = {0};

static inline void Water_RefreshFrameLightingCache(void)
{
    if (s_waterEnvFrameId == s_natureRenderFrameId)
        return;
    s_waterEnvFrameId = s_natureRenderFrameId;
    s_waterCachedLightDir = Vector3Negate(Environment_GetSunDirection());
    const Vector4 sun = ColorNormalize(Environment_GetSunColor());
    const Vector4 ambient = ColorNormalize(Environment_GetAmbientColor());
    const float sunIntensity = Environment_GetSunIntensity();
    s_waterCachedSunRgb = (Vector3){sun.x * sunIntensity, sun.y * sunIntensity, sun.z * sunIntensity};
    s_waterCachedAmbientRgb = (Vector3){ambient.x, ambient.y, ambient.z};
}

static inline void Water_FillNeutralWavePixels(unsigned char *pixels, int cellCount)
{
    if (!pixels || cellCount <= 0)
        return;
    const Color neutral = {128, 128, 128, 0};
    Color *restrict dst = (Color *)pixels;
    for (int i = 0; i < cellCount; i++)
        dst[i] = neutral;
}

static inline void Water_SetVertex(Mesh *mesh, int index, Vector3 p, Vector2 uv, Color color)
{
    const int v3 = index * 3;
    const int v2 = index * 2;
    const int v4 = index * 4;
    mesh->vertices[v3 + 0] = p.x;
    mesh->vertices[v3 + 1] = p.y;
    mesh->vertices[v3 + 2] = p.z;
    mesh->texcoords[v2 + 0] = uv.x;
    mesh->texcoords[v2 + 1] = uv.y;
    mesh->colors[v4 + 0] = color.r;
    mesh->colors[v4 + 1] = color.g;
    mesh->colors[v4 + 2] = color.b;
    mesh->colors[v4 + 3] = 255;
}

static inline void Water_SetBedVertex(Mesh *mesh, int index, Vector3 p, Vector3 n, Vector2 uv, Color color)
{
    const int v3 = index * 3;
    const int v2 = index * 2;
    const int v4 = index * 4;
    mesh->vertices[v3 + 0] = p.x;
    mesh->vertices[v3 + 1] = p.y;
    mesh->vertices[v3 + 2] = p.z;
    mesh->normals[v3 + 0] = n.x;
    mesh->normals[v3 + 1] = n.y;
    mesh->normals[v3 + 2] = n.z;
    mesh->texcoords[v2 + 0] = uv.x;
    mesh->texcoords[v2 + 1] = uv.y;
    mesh->colors[v4 + 0] = color.r;
    mesh->colors[v4 + 1] = color.g;
    mesh->colors[v4 + 2] = color.b;
    mesh->colors[v4 + 3] = color.a;
}

static inline float Water_EdgeBonus(float angle, unsigned int seed)
{
    const float seedPhase = (float)(seed & 1023u) * 0.0173f;
    float s2, c2, s3, c3, s5, c5, s11, c11;
    Nature_FastSinCos(angle * 2.0f + seedPhase, &s2, &c2);
    Nature_FastSinCos(angle * 3.0f - seedPhase * 0.70f, &s3, &c3);
    Nature_FastSinCos(angle * 5.0f + 1.2f, &s5, &c5);
    Nature_FastSinCos(angle * 11.0f - seedPhase * 0.40f, &s11, &c11);
    return s2 * 0.095f +
           c3 * 0.065f +
           s5 * 0.038f +
           s11 * 0.018f;
}

static inline float Water_EdgeScale(float angle, float radial, unsigned int seed)
{
    float edgeWeight = radial * radial;
    edgeWeight *= edgeWeight;
    return 1.0f + Water_EdgeBonus(angle, seed) * edgeWeight;
}

MapWaterConfig MapProp_DefaultWaterConfig(MapWaterEcosystem eco)
{
    MapWaterConfig c = {0};
    c.shape = WATER_SHAPE_RADIAL;
    c.ecosystem = eco;
    c.maxDepth = 1.25f;
    c.waveHeight = 0.038f;
    c.waveScale = 0.95f;
    c.waveSpeed = 0.72f;
    c.detailScale = 0.10f;
    c.detailStrength = 0.16f;
    c.causticsStrength = 0.65f;
    c.causticsScale = 1.20f;
    c.foamThreshold = 0.12f;
    c.refractionStrength = 0.04f;
    c.scatterCoeff = 0.45f;
    c.foamColor = (Color){215, 230, 222, 255};
    c.bankInnerColor = (Color){52, 58, 43, 255};
    c.bankOuterColor = (Color){65, 84, 51, 255};
    c.opacityScale = 0.62f;
    c.reflectScale = 1.0f;
    c.bankReflect = 0.46f;

    switch (eco)
    {
    case WATER_ECO_ALPINE_STREAM:
        c.absorption = (Vector3){0.80f, 0.20f, 0.05f};
        c.scatterColor = (Vector3){0.20f, 0.85f, 0.72f};
        c.deepColor = (Color){10, 38, 42, 255};
        c.shallowColor = (Color){48, 92, 85, 255};
        c.causticsStrength = 0.72f;
        break;
    case WATER_ECO_FOREST_SWAMP:
        c.absorption = (Vector3){0.30f, 0.70f, 1.30f};
        c.scatterColor = (Vector3){0.80f, 0.55f, 0.22f};
        c.deepColor = (Color){28, 20, 12, 255};
        c.shallowColor = (Color){68, 52, 32, 255};
        c.causticsStrength = 0.35f;
        c.maxDepth = 0.65f;
        break;
    case WATER_ECO_TROPICAL_SHALLOW:
        c.absorption = (Vector3){0.45f, 0.15f, 0.08f};
        c.scatterColor = (Vector3){0.15f, 0.92f, 0.88f};
        c.deepColor = (Color){12, 52, 68, 255};
        c.shallowColor = (Color){58, 122, 118, 255};
        c.causticsStrength = 0.80f;
        break;
    case WATER_ECO_STAGNANT_POND:
        c.absorption = (Vector3){0.90f, 0.60f, 0.90f};
        c.scatterColor = (Vector3){0.42f, 0.68f, 0.28f};
        c.deepColor = (Color){20, 32, 16, 255};
        c.shallowColor = (Color){50, 72, 40, 255};
        c.causticsStrength = 0.40f;
        c.maxDepth = 0.55f;
        break;
    case WATER_ECO_CUSTOM:
    default:
        c.absorption = (Vector3){0.80f, 0.20f, 0.05f};
        c.scatterColor = (Vector3){0.20f, 0.85f, 0.72f};
        c.deepColor = (Color){10, 38, 42, 255};
        c.shallowColor = (Color){48, 92, 85, 255};
        break;
    }
    return c;
}

static void Water_ApplyConfigDefaults(MapWaterConfig *config)
{
    const bool ocean = (config->oceanMode > 0.5f);
    if (!(config->maxDepth > 0.0f) || !isfinite(config->maxDepth))
        config->maxDepth = 1.25f;
    const float maxCap = ocean ? 12.0f : 6.0f;
    if (config->maxDepth > maxCap)
        config->maxDepth = maxCap;
    if (!(config->opacityScale > 0.0f))
        config->opacityScale = ocean ? 0.95f : 0.62f;
    if (!(config->reflectScale > 0.0f))
        config->reflectScale = ocean ? 0.58f : 1.0f;
    if (!ocean && config->bankReflect == 0.0f)
        config->bankReflect = 0.46f;

    if (config->absorption.x <= 0.0f && config->absorption.y <= 0.0f && config->absorption.z <= 0.0f)
    {
        const MapWaterConfig def = MapProp_DefaultWaterConfig(config->ecosystem);
        config->absorption = def.absorption;
        if (config->scatterColor.x <= 0.0f && config->scatterColor.y <= 0.0f)
            config->scatterColor = def.scatterColor;
        if (config->scatterCoeff <= 0.0f)
            config->scatterCoeff = def.scatterCoeff;
        if (config->deepColor.a == 0)
            config->deepColor = def.deepColor;
        if (config->shallowColor.a == 0)
            config->shallowColor = def.shallowColor;
        if (config->foamColor.a == 0)
            config->foamColor = def.foamColor;
        if (config->causticsStrength <= 0.0f)
            config->causticsStrength = def.causticsStrength;
        if (config->causticsScale <= 0.0f)
            config->causticsScale = def.causticsScale;
    }
    if (config->scatterColor.x <= 0.0f && config->scatterColor.y <= 0.0f && config->scatterColor.z <= 0.0f)
        config->scatterColor = (Vector3){0.20f, 0.85f, 0.72f};
    if (config->scatterCoeff <= 0.0f)
        config->scatterCoeff = 0.45f;
    if (config->causticsStrength <= 0.0f)
        config->causticsStrength = 0.65f;
    if (config->causticsScale <= 0.0f)
        config->causticsScale = 1.20f;
    if (config->foamThreshold <= 0.0f)
        config->foamThreshold = 0.12f;
    if (config->waveHeight <= 0.0f)
        config->waveHeight = 0.038f;
    if (config->waveScale <= 0.0f)
        config->waveScale = 0.95f;
    if (config->waveSpeed <= 0.0f)
        config->waveSpeed = 0.72f;
    if (config->detailScale <= 0.0f)
        config->detailScale = 0.10f;
    if (config->detailStrength <= 0.0f)
        config->detailStrength = 0.16f;
}

static void Water_InitializeWaveUploadCache(MapWaterSurface *water)
{
    if (!water->waveFieldTex.id || !water->wavePixels)
        return;
    const unsigned int bytes = WATER_FIELD_SIZE * WATER_FIELD_SIZE * 4u;
    water->waveUploadedPixels = (unsigned char *)MemAlloc(bytes);
    if (!water->waveUploadedPixels)
        return;
    memcpy(water->waveUploadedPixels, water->wavePixels, bytes);
    water->waveUploadedTextureId = water->waveFieldTex.id;
}

// Cache the shoreline and obstacle mask until the grid moves or obstacles change.
static void Water_RebuildBlockedMask(MapWaterSurface *water)
{
    if (!water || !water->waveNextField)
        return;
    const int n = WATER_FIELD_SIZE;
    const float radX = (water->config.shape == WATER_SHAPE_TERRAIN) ? water->waveGridRadius : water->config.radiusX;
    const float radZ = (water->config.shape == WATER_SHAPE_TERRAIN) ? water->waveGridRadius : water->config.radiusZ;
    const Vector3 center = (water->config.shape == WATER_SHAPE_TERRAIN) ? water->waveGridCenter : water->config.center;
    const float invNMinus1 = 2.0f / (float)(n - 1);
    const bool radialShape = (water->config.shape == WATER_SHAPE_RADIAL);

    float normalized[WATER_FIELD_SIZE];
    float worldX[WATER_FIELD_SIZE];
    float worldZ[WATER_FIELD_SIZE];
    for (int i = 0; i < n; i++)
    {
        normalized[i] = (float)i * invNMinus1 - 1.0f;
        worldX[i] = center.x + normalized[i] * radX;
        worldZ[i] = center.z + normalized[i] * radZ;
    }

    float *restrict mask = water->waveNextField;
    for (int z = 0; z < n; z++)
    {
        const float nz = normalized[z];
        const float nz2 = nz * nz;
        const float absNz = fabsf(nz);
        const int row = z * n;
        for (int x = 0; x < n; x++)
        {
            const float nx = normalized[x];
            const float distMetric = radialShape ? (nx * nx + nz2) : fmaxf(fabsf(nx), absNz);
            mask[row + x] = (distMetric >= 0.94f) ? 1.0f : 0.0f;
        }
    }

    // Stamp each obstacle into the shoreline mask using the same grid samples and circle test.
    const int obsCount = (water->obstacleCount < MAX_WATER_OBSTACLES) ? water->obstacleCount : MAX_WATER_OBSTACLES;
    for (int k = 0; k < obsCount; k++)
    {
        const Vector4 obstacle = water->obstacles[k];
        const float radiusSq = obstacle.z * obstacle.z;
        float offsetX[WATER_FIELD_SIZE];
        int firstX = n;
        int lastX = -1;
        for (int x = 0; x < n; x++)
        {
            const float ox = worldX[x] - obstacle.x;
            offsetX[x] = ox;
            if (ox * ox < radiusSq)
            {
                if (firstX == n)
                    firstX = x;
                lastX = x;
            }
        }
        if (lastX < 0)
            continue;
        for (int z = 0; z < n; z++)
        {
            const float oz = worldZ[z] - obstacle.y;
            const float offsetZSq = oz * oz;
            if (!(offsetZSq < radiusSq))
                continue;
            const int row = z * n;
            for (int x = firstX; x <= lastX; x++)
            {
                const float ox = offsetX[x];
                if (ox * ox + oz * oz < radiusSq)
                    mask[row + x] = 1.0f;
            }
        }
    }
}

static void Water_InitializeWaveField(MapWaterSurface *water)
{
    const int cellCount = WATER_FIELD_SIZE * WATER_FIELD_SIZE;
    water->waveHeightField = (float *)calloc((size_t)cellCount, sizeof(float));
    water->waveNextField = (float *)calloc((size_t)cellCount, sizeof(float));
    water->waveVelocityField = (float *)calloc((size_t)cellCount, sizeof(float));
    water->bedHeight = (float *)calloc((size_t)cellCount, sizeof(float));
    water->waterDepth = (float *)calloc((size_t)cellCount, sizeof(float));
    water->smoothEta = (float *)calloc((size_t)cellCount, sizeof(float));
    water->fluxL = (float *)calloc((size_t)cellCount, sizeof(float));
    water->fluxR = (float *)calloc((size_t)cellCount, sizeof(float));
    water->fluxT = (float *)calloc((size_t)cellCount, sizeof(float));
    water->fluxB = (float *)calloc((size_t)cellCount, sizeof(float));
    water->velU = (float *)calloc((size_t)cellCount, sizeof(float));
    water->velV = (float *)calloc((size_t)cellCount, sizeof(float));
    water->wavePixels = (unsigned char *)malloc((size_t)cellCount * 4u);
    if (water->waveHeightField && water->waveNextField && water->waveVelocityField &&
        water->bedHeight && water->waterDepth && water->smoothEta &&
        water->fluxL && water->fluxR && water->fluxT && water->fluxB &&
        water->velU && water->velV && water->wavePixels)
    {
        const float baseDepth = (water->config.maxDepth > 0.05f) ? water->config.maxDepth : 0.85f;
        for (int idx = 0; idx < cellCount; idx++)
        {
            water->bedHeight[idx] = -baseDepth;
            water->waterDepth[idx] = baseDepth;
        }
        water->waveNextField[0] = -1.0f; // Đánh dấu cần khởi tạo mặt nạ bờ/vật cản

        Water_FillNeutralWavePixels(water->wavePixels, cellCount);
        Image waveImage = {
            .data = water->wavePixels,
            .width = WATER_FIELD_SIZE,
            .height = WATER_FIELD_SIZE,
            .mipmaps = 1,
            .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
        water->waveFieldTex = LoadTextureFromImage(waveImage);
        if (water->waveFieldTex.id > 0)
        {
            SetTextureFilter(water->waveFieldTex, TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(water->waveFieldTex, TEXTURE_WRAP_CLAMP);
            Water_InitializeWaveUploadCache(water);
        }
        water->waveStepRemainder = -1.0f;
    }
    else
    {
        free(water->waveHeightField);
        free(water->waveNextField);
        free(water->waveVelocityField);
        free(water->bedHeight);
        free(water->waterDepth);
        free(water->smoothEta);
        free(water->fluxL);
        free(water->fluxR);
        free(water->fluxT);
        free(water->fluxB);
        free(water->velU);
        free(water->velV);
        free(water->wavePixels);
        water->waveHeightField = NULL;
        water->waveNextField = NULL;
        water->waveVelocityField = NULL;
        water->bedHeight = NULL;
        water->waterDepth = NULL;
        water->smoothEta = NULL;
        water->fluxL = NULL;
        water->fluxR = NULL;
        water->fluxT = NULL;
        water->fluxB = NULL;
        water->velU = NULL;
        water->velV = NULL;
        water->wavePixels = NULL;
    }
}

static void Water_UploadWaveField(MapWaterSurface *water)
{
    if (!water->waveFieldTex.id || !water->wavePixels)
        return;
    if (water->waveUploadedPixels && water->waveUploadedTextureId == water->waveFieldTex.id)
        return;

    const unsigned int bytes = WATER_FIELD_SIZE * WATER_FIELD_SIZE * 4u;
    if (water->waveUploadedPixels && water->waveUploadedTextureId == 0 &&
        memcmp(water->waveUploadedPixels, water->wavePixels, bytes) == 0)
    {
        water->waveUploadedTextureId = water->waveFieldTex.id;
        return;
    }
    UpdateTexture(water->waveFieldTex, water->wavePixels);
    if (water->waveUploadedPixels)
    {
        memcpy(water->waveUploadedPixels, water->wavePixels, bytes);
        water->waveUploadedTextureId = water->waveFieldTex.id;
    }
}

static void Water_UploadFlowField(MapWaterSurface *water)
{
    if (water->hydrologyReady && water->flowFieldTex.id > 0 && water->flowDirty && water->flowPixels)
    {
        UpdateTexture(water->flowFieldTex, water->flowPixels);
        water->flowDirty = false;
    }
}

void MapProp_PrepareWaterSurface(MapWaterSurface *water)
{
    if (!water || !water->ready || water->waterModel.meshCount <= 0)
        return;
    if (water->waveUploadedPixels)
        Water_UploadWaveField(water);
    Water_UploadFlowField(water);
}

// ---------------------------------------------------------------------------
// Terrain hydrology (SWE on the real DEM bed + rain/runoff)
// Units: metres / seconds, time-compressed so a shower is visible in game time:
//   intensity 1.0 (~65 mm/h real) -> 5.4 mm/s of depth on every cell.
// ---------------------------------------------------------------------------
#define WATER_RAIN_GAIN_MPS 0.0054f // depth added per second at rain intensity 1.0
#define WATER_INFIL_MPS 0.0036f     // dry-soil infiltration; falls to 25% as the ground saturates
#define WATER_STORM_LIFT_M 0.16f    // max stream swell at runoff 1.5 (mesh + equilibrium depth)
#define WATER_FLOW_ENC 0.25f        // flow texture: 0.5 + v * 0.25  => +-2 m/s range

static inline float Water_StormLift(void)
{
    return WATER_STORM_LIFT_M * fminf(MapProp_GetRunoff(), 1.5f);
}

static void Water_TerrainRefreshCells(MapWaterSurface *w, int i0, int i1, int j0, int j1, bool resetDepth)
{
    const int n = WATER_FIELD_SIZE;
    const float dx = 2.0f * w->waveGridRadius / (float)(n - 1);
    const float x0 = w->waveGridCenter.x - w->waveGridRadius;
    const float z0 = w->waveGridCenter.z - w->waveGridRadius;
    if (i0 < 0)
        i0 = 0;
    if (j0 < 0)
        j0 = 0;
    if (i1 > n)
        i1 = n;
    if (j1 > n)
        j1 = n;
    for (int j = j0; j < j1; j++)
    {
        const float wz = z0 + (float)j * dx;
        const int row = j * n;
        for (int i = i0; i < i1; i++)
        {
            const float wx = x0 + (float)i * dx;
            const int idx = row + i;
            const float bed = w->sampleBed(wx, wz, w->terrainCtx);
            const float surf = w->sampleSurface ? w->sampleSurface(wx, wz, w->terrainCtx) : -1e9f;
            const float eq = (surf > -1e5f && surf > bed + 0.005f) ? (surf - bed) : 0.0f;
            w->bedHeight[idx] = bed;
            w->eqDepth[idx] = eq;
            if (resetDepth)
            {
                w->waterDepth[idx] = eq;
                w->fluxL[idx] = w->fluxR[idx] = w->fluxT[idx] = w->fluxB[idx] = 0.0f;
                w->velU[idx] = w->velV[idx] = 0.0f;
            }
        }
    }
}

static void Water_TerrainRecountWater(MapWaterSurface *w)
{
    const int cells = WATER_FIELD_SIZE * WATER_FIELD_SIZE;
    const float *restrict eq = w->eqDepth;
    bool any = false;
    for (int i = 0; i < cells; i++)
    {
        if (eq[i] > 0.02f)
        {
            any = true;
            break;
        }
    }
    w->windowHasWater = any;
}

// Pipe driving head between two cells in hydrology mode. Inside the baked river both cells
// are measured against their steady depth, so the river at rest exerts no force.
static inline float Water_DeltaEtaHydro(const float *restrict bedHeight,
                                        const float *restrict waterDepth,
                                        const float *restrict eqDepth,
                                        int a, int b)
{
    const float ha = waterDepth[a], hb = waterDepth[b];
    const float ea = eqDepth[a], eb = eqDepth[b];
    if (ea > 0.0f && eb > 0.0f)
        return (ha - ea) - (hb - eb);
    if (ea > 0.0f && eb <= 0.0f)
    {
        const float bankBed = fmaxf(bedHeight[b], bedHeight[a] + ea);
        return (bedHeight[a] + ha) - (bankBed + hb);
    }
    return (bedHeight[a] + ha) - (bedHeight[b] + hb);
}

// Baked steady water surface at a cell (falls back to the centre cell's when the neighbour is land)
static inline float Water_BakedSurf(const float *restrict bedHeight,
                                    const float *restrict eqDepth,
                                    int k, float fallback)
{
    return (eqDepth[k] > 0.0f) ? (bedHeight[k] + eqDepth[k]) : fallback;
}

void MapProp_SetWaterTerrainSource(MapWaterSurface *water,
                                   float (*sampleBed)(float x, float z, void *ctx),
                                   float (*sampleSurface)(float x, float z, void *ctx),
                                   void *ctx)
{
    if (!water || !water->ready || water->config.shape != WATER_SHAPE_TERRAIN ||
        !sampleBed || !water->waterDepth)
        return;
    const int cells = WATER_FIELD_SIZE * WATER_FIELD_SIZE;
    if (!water->eqDepth)
        water->eqDepth = (float *)calloc((size_t)cells, sizeof(float));
    if (!water->flowPixels)
    {
        water->flowPixels = (unsigned char *)malloc((size_t)cells * 4u);
        if (water->flowPixels)
        {
            Water_FillNeutralWavePixels(water->flowPixels, cells);
            Image img = {
                .data = water->flowPixels,
                .width = WATER_FIELD_SIZE,
                .height = WATER_FIELD_SIZE,
                .mipmaps = 1,
                .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
            water->flowFieldTex = LoadTextureFromImage(img);
            if (water->flowFieldTex.id > 0)
            {
                SetTextureFilter(water->flowFieldTex, TEXTURE_FILTER_BILINEAR);
                SetTextureWrap(water->flowFieldTex, TEXTURE_WRAP_CLAMP);
            }
        }
    }
    if (!water->eqDepth || !water->flowPixels)
        return;
    water->sampleBed = sampleBed;
    water->sampleSurface = sampleSurface;
    water->terrainCtx = ctx;
    if (water->manning <= 0.0f)
        water->manning = 0.045f;
    if (water->rngState == 0u)
        water->rngState = 0x9E3779B9u;
    water->hydrologyReady = true;
    water->hydroNeedsFullRefresh = true;
}

MapWaterSurface MapProp_CreateWaterSurface(MapWaterConfig config)
{
    MapWaterSurface water = {0};
    if (!(config.radiusX > 0.0f) || !(config.radiusZ > 0.0f))
        return water;
    if (config.segments < 24)
        config.segments = 24;
    if (config.segments > 192)
        config.segments = 192;
    if (config.rings < 2)
        config.rings = 2;
    if (config.rings > 32)
        config.rings = 32;

    Water_ApplyConfigDefaults(&config);
    config.shape = WATER_SHAPE_RADIAL;
    water.config = config;

    float cosTable[193];
    float sinTable[193];
    float edgeBonusTable[193];
    const float invSegments = 1.0f / (float)config.segments;
    for (int s = 0; s <= config.segments; s++)
    {
        const float a = (float)s * (2.0f * PI) * invSegments;
        Nature_FastSinCos(a, &sinTable[s], &cosTable[s]);
        edgeBonusTable[s] = Water_EdgeBonus(a, config.seed);
    }

    Mesh lakeMesh = {0};
    const int lakeVertices = config.segments * config.rings * 6;
    lakeMesh.vertexCount = lakeVertices;
    lakeMesh.triangleCount = lakeVertices / 3;
    lakeMesh.vertices = (float *)MemAlloc((unsigned int)lakeVertices * 3u * sizeof(float));
    lakeMesh.texcoords = (float *)MemAlloc((unsigned int)lakeVertices * 2u * sizeof(float));
    lakeMesh.colors = (unsigned char *)MemAlloc((unsigned int)lakeVertices * 4u * sizeof(unsigned char));
    if (!lakeMesh.vertices || !lakeMesh.texcoords || !lakeMesh.colors)
    {
        MemFree(lakeMesh.vertices);
        MemFree(lakeMesh.texcoords);
        MemFree(lakeMesh.colors);
        return (MapWaterSurface){0};
    }

    int cursor = 0;
    const float invRings = 1.0f / (float)config.rings;
    for (int ring = 0; ring < config.rings; ring++)
    {
        const float r0 = (float)ring * invRings;
        const float r1 = (float)(ring + 1) * invRings;
        float w0 = r0 * r0;
        w0 *= w0;
        float w1 = r1 * r1;
        w1 *= w1;
        for (int segment = 0; segment < config.segments; segment++)
        {
            const float c0 = cosTable[segment], s0 = sinTable[segment];
            const float c1 = cosTable[segment + 1], s1 = sinTable[segment + 1];
            const float eb0 = edgeBonusTable[segment], eb1 = edgeBonusTable[segment + 1];
            const float e00 = 1.0f + eb0 * w0;
            const float e01 = 1.0f + eb1 * w0;
            const float e10 = 1.0f + eb0 * w1;
            const float e11 = 1.0f + eb1 * w1;
            const Vector3 p00 = {c0 * config.radiusX * r0 * e00, 0.0f, s0 * config.radiusZ * r0 * e00};
            const Vector3 p01 = {c1 * config.radiusX * r0 * e01, 0.0f, s1 * config.radiusZ * r0 * e01};
            const Vector3 p10 = {c0 * config.radiusX * r1 * e10, 0.0f, s0 * config.radiusZ * r1 * e10};
            const Vector3 p11 = {c1 * config.radiusX * r1 * e11, 0.0f, s1 * config.radiusZ * r1 * e11};
            const Vector2 uv00 = {c0 * r0 * 0.5f + 0.5f, s0 * r0 * 0.5f + 0.5f};
            const Vector2 uv01 = {c1 * r0 * 0.5f + 0.5f, s1 * r0 * 0.5f + 0.5f};
            const Vector2 uv10 = {c0 * r1 * 0.5f + 0.5f, s0 * r1 * 0.5f + 0.5f};
            const Vector2 uv11 = {c1 * r1 * 0.5f + 0.5f, s1 * r1 * 0.5f + 0.5f};
            Water_SetVertex(&lakeMesh, cursor++, p00, uv00, WHITE);
            Water_SetVertex(&lakeMesh, cursor++, p01, uv01, WHITE);
            Water_SetVertex(&lakeMesh, cursor++, p11, uv11, WHITE);
            Water_SetVertex(&lakeMesh, cursor++, p00, uv00, WHITE);
            Water_SetVertex(&lakeMesh, cursor++, p11, uv11, WHITE);
            Water_SetVertex(&lakeMesh, cursor++, p10, uv10, WHITE);
        }
    }
    water.waterModel = Nature_ModelFromMesh(lakeMesh, Water_GetShader());
    MapProp_ModelBoundsBox(&water.waterModel, &water.boundsCenter, &water.boundsHalfExtents, &water.boundsRadius);
    Texture2D waterDetail = ResourceManager_LoadTexture("assets/textures/noise.png");
    if (waterDetail.id != 0)
    {
        SetTextureWrap(waterDetail, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(waterDetail, TEXTURE_FILTER_BILINEAR);
    }
    if (water.waterModel.materialCount > 0)
        water.waterModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = waterDetail;

    // ── Build 3D Concave Lake Bed ──────────────────────────────────────────
    Mesh bedMesh = {0};
    const int bedVertices = config.segments * config.rings * 6;
    bedMesh.vertexCount = bedVertices;
    bedMesh.triangleCount = bedVertices / 3;
    bedMesh.vertices = (float *)MemAlloc((unsigned int)bedVertices * 3u * sizeof(float));
    bedMesh.normals = (float *)MemAlloc((unsigned int)bedVertices * 3u * sizeof(float));
    bedMesh.texcoords = (float *)MemAlloc((unsigned int)bedVertices * 2u * sizeof(float));
    bedMesh.colors = (unsigned char *)MemAlloc((unsigned int)bedVertices * 4u * sizeof(unsigned char));
    if (bedMesh.vertices && bedMesh.normals && bedMesh.texcoords && bedMesh.colors)
    {
        int bedCursor = 0;
        const float invMaxRad = config.maxDepth / fmaxf(config.radiusX, config.radiusZ);
        for (int ring = 0; ring < config.rings; ring++)
        {
            const float r0 = (float)ring * invRings;
            const float r1 = (float)(ring + 1) * invRings;
            float w0 = r0 * r0;
            w0 *= w0;
            float w1 = r1 * r1;
            w1 *= w1;
            const float y0 = -(config.maxDepth * (1.0f - powf(r0, 1.6f)) + 0.015f);
            const float y1 = -(config.maxDepth * (1.0f - powf(r1, 1.6f)) + 0.015f);
            const float sand0 = r0 * r0 * (3.0f - 2.0f * r0);
            const float sand1 = r1 * r1 * (3.0f - 2.0f * r1);
            const Color col0 = Nature_LerpColor((Color){119, 101, 73, 255}, config.bankInnerColor, sand0);
            const Color col1 = Nature_LerpColor((Color){119, 101, 73, 255}, config.bankInnerColor, sand1);

            const float slope0 = 1.6f * powf(fmaxf(0.01f, r0), 0.6f) * invMaxRad;
            const float slope1 = 1.6f * powf(fmaxf(0.01f, r1), 0.6f) * invMaxRad;
            const float invNorm0 = Nature_FastInvSqrt(slope0 * slope0 + 1.0f);
            const float invNorm1 = Nature_FastInvSqrt(slope1 * slope1 + 1.0f);

            for (int segment = 0; segment < config.segments; segment++)
            {
                const float c0 = cosTable[segment], s0 = sinTable[segment];
                const float c1 = cosTable[segment + 1], s1 = sinTable[segment + 1];
                const float eb0 = edgeBonusTable[segment], eb1 = edgeBonusTable[segment + 1];
                const float e00 = 1.0f + eb0 * w0;
                const float e01 = 1.0f + eb1 * w0;
                const float e10 = 1.0f + eb0 * w1;
                const float e11 = 1.0f + eb1 * w1;
                const Vector3 p00 = {c0 * config.radiusX * r0 * e00, y0, s0 * config.radiusZ * r0 * e00};
                const Vector3 p01 = {c1 * config.radiusX * r0 * e01, y0, s1 * config.radiusZ * r0 * e01};
                const Vector3 p10 = {c0 * config.radiusX * r1 * e10, y1, s0 * config.radiusZ * r1 * e10};
                const Vector3 p11 = {c1 * config.radiusX * r1 * e11, y1, s1 * config.radiusZ * r1 * e11};
                const Vector2 uv00 = {c0 * r0 * 0.5f + 0.5f, s0 * r0 * 0.5f + 0.5f};
                const Vector2 uv01 = {c1 * r0 * 0.5f + 0.5f, s1 * r0 * 0.5f + 0.5f};
                const Vector2 uv10 = {c0 * r1 * 0.5f + 0.5f, s0 * r1 * 0.5f + 0.5f};
                const Vector2 uv11 = {c1 * r1 * 0.5f + 0.5f, s1 * r1 * 0.5f + 0.5f};

                const Vector3 n00 = {c0 * slope0 * invNorm0, invNorm0, s0 * slope0 * invNorm0};
                const Vector3 n01 = {c1 * slope0 * invNorm0, invNorm0, s1 * slope0 * invNorm0};
                const Vector3 n10 = {c0 * slope1 * invNorm1, invNorm1, s0 * slope1 * invNorm1};
                const Vector3 n11 = {c1 * slope1 * invNorm1, invNorm1, s1 * slope1 * invNorm1};

                Water_SetBedVertex(&bedMesh, bedCursor++, p00, n00, uv00, col0);
                Water_SetBedVertex(&bedMesh, bedCursor++, p01, n01, uv01, col0);
                Water_SetBedVertex(&bedMesh, bedCursor++, p11, n11, uv11, col1);
                Water_SetBedVertex(&bedMesh, bedCursor++, p00, n00, uv00, col0);
                Water_SetBedVertex(&bedMesh, bedCursor++, p11, n11, uv11, col1);
                Water_SetBedVertex(&bedMesh, bedCursor++, p10, n10, uv10, col1);
            }
        }
        water.bedModel = Nature_ModelFromMesh(bedMesh, Water_GetBedShader());
    }
    else
    {
        MemFree(bedMesh.vertices);
        MemFree(bedMesh.normals);
        MemFree(bedMesh.texcoords);
        MemFree(bedMesh.colors);
    }

    water.bedDiffuseTex = ResourceManager_LoadTexture("assets/textures/dirt_diffuse.png");
    if (water.bedDiffuseTex.id != 0)
    {
        SetTextureWrap(water.bedDiffuseTex, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(water.bedDiffuseTex, TEXTURE_FILTER_BILINEAR);
    }
    if (water.bedModel.materialCount > 0)
        water.bedModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = water.bedDiffuseTex;

    water.causticTex = ResourceManager_LoadTexture("assets/textures/water_caustics.png");
    if (water.causticTex.id != 0)
    {
        SetTextureWrap(water.causticTex, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(water.causticTex, TEXTURE_FILTER_BILINEAR);
    }

    const int bankRings = 6;
    Mesh bankMesh = Nature_AllocMesh(config.segments * bankRings * 6);
    if (bankMesh.vertices)
    {
        cursor = 0;
        const float bankOuterY = config.bankGroundY - config.center.y;
        const float seedPhase = (float)(config.seed & 1023u) * 0.0173f;
        float bankWidthTable[193];
        float bankShadeTable[193];
        for (int s = 0; s <= config.segments; s++)
        {
            const float a = (float)s * (2.0f * PI) * invSegments;
            float sh4, ch4, sh9, ch9, ss7, cs7;
            Nature_FastSinCos(a * 4.0f + seedPhase, &sh4, &ch4);
            Nature_FastSinCos(a * 9.0f - seedPhase * 0.61f, &sh9, &ch9);
            Nature_FastSinCos(a * 7.0f - seedPhase * 0.7f, &ss7, &cs7);
            const float habitat = fmaxf(0.0f, fminf(1.0f, 0.5f + 0.34f * sh4 + 0.16f * sh9));
            bankWidthTable[s] = config.bankWidth * (0.10f + 1.04f * habitat * habitat);
            bankShadeTable[s] = 0.88f + 0.16f * (0.5f + 0.5f * ss7);
        }

        for (int ring = 0; ring < bankRings; ring++)
        {
            const float t0 = (float)ring / (float)bankRings;
            const float t1 = (float)(ring + 1) / (float)bankRings;
            const float s0 = t0 * t0 * (3.0f - 2.0f * t0);
            const float s1 = t1 * t1 * (3.0f - 2.0f * t1);
            Color col0 = Nature_LerpColor(config.bankInnerColor, config.bankOuterColor, s0);
            Color col1 = Nature_LerpColor(config.bankInnerColor, config.bankOuterColor, s1);
            col0.a = (unsigned char)(255.0f * (1.0f - s0) + 0.5f);
            col1.a = (unsigned char)(255.0f * (1.0f - s1) + 0.5f);
            const float y0 = -0.015f + (bankOuterY + 0.015f) * s0;
            const float y1 = -0.015f + (bankOuterY + 0.015f) * s1;

            for (int segment = 0; segment < config.segments; segment++)
            {
                const float c0 = cosTable[segment], sin0 = sinTable[segment];
                const float c1 = cosTable[segment + 1], sin1 = sinTable[segment + 1];
                const float inner0 = 1.0f + edgeBonusTable[segment];
                const float inner1 = 1.0f + edgeBonusTable[segment + 1];
                const float width0 = bankWidthTable[segment];
                const float width1 = bankWidthTable[segment + 1];
                const float rx00 = config.radiusX * inner0 + width0 * s0;
                const float rz00 = config.radiusZ * inner0 + width0 * 0.72f * s0;
                const float rx01 = config.radiusX * inner1 + width1 * s0;
                const float rz01 = config.radiusZ * inner1 + width1 * 0.72f * s0;
                const float rx10 = config.radiusX * inner0 + width0 * s1;
                const float rz10 = config.radiusZ * inner0 + width0 * 0.72f * s1;
                const float rx11 = config.radiusX * inner1 + width1 * s1;
                const float rz11 = config.radiusZ * inner1 + width1 * 0.72f * s1;
                const Vector3 p00 = {c0 * rx00, y0, sin0 * rz00};
                const Vector3 p01 = {c1 * rx01, y0, sin1 * rz01};
                const Vector3 p10 = {c0 * rx10, y1, sin0 * rz10};
                const Vector3 p11 = {c1 * rx11, y1, sin1 * rz11};

                const float shade0 = bankShadeTable[segment];
                const float shade1 = bankShadeTable[segment + 1];
                Color bank00 = Nature_ScaleColor(col0, 1.0f + (shade0 - 1.0f) * s0);
                Color bank01 = Nature_ScaleColor(col0, 1.0f + (shade1 - 1.0f) * s0);
                Color bank10 = Nature_ScaleColor(col1, 1.0f + (shade0 - 1.0f) * s1);
                Color bank11 = Nature_ScaleColor(col1, 1.0f + (shade1 - 1.0f) * s1);
                bank00.a = bank01.a = col0.a;
                bank10.a = bank11.a = col1.a;
                Nature_AddQuad4(&bankMesh, &cursor, p00, p01, p11, p10,
                                (Vector3){0.0f, 1.0f, 0.0f}, 0.0f,
                                bank00, bank01, bank11, bank10);
            }
        }
        water.bankModel = Nature_ModelFromMesh(bankMesh, Water_GetBedShader());
        if (water.bankModel.materialCount > 0)
            water.bankModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = water.bedDiffuseTex;
    }

    water.waveGridCenter = config.center;
    water.waveGridRadius = fmaxf(config.radiusX, config.radiusZ);
    Water_InitializeWaveField(&water);
    water.ready = true;
    return water;
}

MapWaterSurface MapProp_CreateWaterPatch(Vector3 center, float width, float depth, MapWaterConfig config)
{
    MapWaterSurface water = {0};
    if (!(width > 0.0f) || !(depth > 0.0f))
        return water;

    config.center = center;
    config.radiusX = width * 0.5f;
    config.radiusZ = depth * 0.5f;
    config.shape = WATER_SHAPE_RECT;
    Water_ApplyConfigDefaults(&config);
    water.config = config;

    const int segX = (config.segments >= 8) ? config.segments : 16;
    const int segZ = (config.rings >= 8) ? config.rings : 16;
    const int totalVerts = segX * segZ * 6;

    Mesh patchMesh = {0};
    patchMesh.vertexCount = totalVerts;
    patchMesh.triangleCount = totalVerts / 3;
    patchMesh.vertices = (float *)MemAlloc((unsigned int)totalVerts * 3u * sizeof(float));
    patchMesh.texcoords = (float *)MemAlloc((unsigned int)totalVerts * 2u * sizeof(float));
    patchMesh.colors = (unsigned char *)MemAlloc((unsigned int)totalVerts * 4u * sizeof(unsigned char));
    if (!patchMesh.vertices || !patchMesh.texcoords || !patchMesh.colors)
    {
        MemFree(patchMesh.vertices);
        MemFree(patchMesh.texcoords);
        MemFree(patchMesh.colors);
        return (MapWaterSurface){0};
    }

    const float halfW = width * 0.5f;
    const float halfD = depth * 0.5f;
    const float invSegX = 1.0f / (float)segX;
    const float invSegZ = 1.0f / (float)segZ;
    int cursor = 0;

    for (int iz = 0; iz < segZ; iz++)
    {
        const float v0 = (float)iz * invSegZ;
        const float v1 = (float)(iz + 1) * invSegZ;
        const float z0 = -halfD + depth * v0;
        const float z1 = -halfD + depth * v1;

        for (int ix = 0; ix < segX; ix++)
        {
            const float u0 = (float)ix * invSegX;
            const float u1 = (float)(ix + 1) * invSegX;
            const float x0 = -halfW + width * u0;
            const float x1 = -halfW + width * u1;

            const Vector3 p00 = {x0, 0.0f, z0};
            const Vector3 p10 = {x1, 0.0f, z0};
            const Vector3 p11 = {x1, 0.0f, z1};
            const Vector3 p01 = {x0, 0.0f, z1};

            const Vector2 uv00 = {u0, v0};
            const Vector2 uv10 = {u1, v0};
            const Vector2 uv11 = {u1, v1};
            const Vector2 uv01 = {u0, v1};

            Water_SetVertex(&patchMesh, cursor++, p00, uv00, WHITE);
            Water_SetVertex(&patchMesh, cursor++, p10, uv10, WHITE);
            Water_SetVertex(&patchMesh, cursor++, p11, uv11, WHITE);
            Water_SetVertex(&patchMesh, cursor++, p00, uv00, WHITE);
            Water_SetVertex(&patchMesh, cursor++, p11, uv11, WHITE);
            Water_SetVertex(&patchMesh, cursor++, p01, uv01, WHITE);
        }
    }

    water.waterModel = Nature_ModelFromMesh(patchMesh, Water_GetShader());
    MapProp_ModelBoundsBox(&water.waterModel, &water.boundsCenter, &water.boundsHalfExtents, &water.boundsRadius);
    Texture2D waterDetail = ResourceManager_LoadTexture("assets/textures/noise.png");
    if (waterDetail.id != 0)
    {
        SetTextureWrap(waterDetail, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(waterDetail, TEXTURE_FILTER_BILINEAR);
    }
    if (water.waterModel.materialCount > 0)
        water.waterModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = waterDetail;

    Mesh patchBedMesh = {0};
    patchBedMesh.vertexCount = totalVerts;
    patchBedMesh.triangleCount = totalVerts / 3;
    patchBedMesh.vertices = (float *)MemAlloc((unsigned int)totalVerts * 3u * sizeof(float));
    patchBedMesh.normals = (float *)MemAlloc((unsigned int)totalVerts * 3u * sizeof(float));
    patchBedMesh.texcoords = (float *)MemAlloc((unsigned int)totalVerts * 2u * sizeof(float));
    patchBedMesh.colors = (unsigned char *)MemAlloc((unsigned int)totalVerts * 4u * sizeof(unsigned char));
    if (patchBedMesh.vertices && patchBedMesh.normals && patchBedMesh.texcoords && patchBedMesh.colors)
    {
        int patchBedCursor = 0;
        const float slopeScaleX = config.maxDepth * PI / width;
        const float slopeScaleZ = config.maxDepth * PI / depth;

        for (int iz = 0; iz < segZ; iz++)
        {
            const float v0 = (float)iz * invSegZ;
            const float v1 = (float)(iz + 1) * invSegZ;
            const float z0 = -halfD + depth * v0;
            const float z1 = -halfD + depth * v1;
            float sinV0, cosV0, sinV1, cosV1;
            Nature_FastSinCos(PI * v0, &sinV0, &cosV0);
            Nature_FastSinCos(PI * v1, &sinV1, &cosV1);

            for (int ix = 0; ix < segX; ix++)
            {
                const float u0 = (float)ix * invSegX;
                const float u1 = (float)(ix + 1) * invSegX;
                const float x0 = -halfW + width * u0;
                const float x1 = -halfW + width * u1;
                float sinU0, cosU0, sinU1, cosU1;
                Nature_FastSinCos(PI * u0, &sinU0, &cosU0);
                Nature_FastSinCos(PI * u1, &sinU1, &cosU1);

                const float y00 = -config.maxDepth * sinU0 * sinV0 - 0.015f;
                const float y10 = -config.maxDepth * sinU1 * sinV0 - 0.015f;
                const float y11 = -config.maxDepth * sinU1 * sinV1 - 0.015f;
                const float y01 = -config.maxDepth * sinU0 * sinV1 - 0.015f;

                const Vector3 p00 = {x0, y00, z0};
                const Vector3 p10 = {x1, y10, z0};
                const Vector3 p11 = {x1, y11, z1};
                const Vector3 p01 = {x0, y01, z1};

                const Vector3 n00 = Nature_FastNormalize((Vector3){cosU0 * sinV0 * slopeScaleX, 1.0f, sinU0 * cosV0 * slopeScaleZ});
                const Vector3 n10 = Nature_FastNormalize((Vector3){cosU1 * sinV0 * slopeScaleX, 1.0f, sinU1 * cosV0 * slopeScaleZ});
                const Vector3 n11 = Nature_FastNormalize((Vector3){cosU1 * sinV1 * slopeScaleX, 1.0f, sinU1 * cosV1 * slopeScaleZ});
                const Vector3 n01 = Nature_FastNormalize((Vector3){cosU0 * sinV1 * slopeScaleX, 1.0f, sinU0 * cosV1 * slopeScaleZ});

                const Vector2 uv00 = {p00.x * 0.16f, p00.z * 0.16f};
                const Vector2 uv10 = {p10.x * 0.16f, p10.z * 0.16f};
                const Vector2 uv11 = {p11.x * 0.16f, p11.z * 0.16f};
                const Vector2 uv01 = {p01.x * 0.16f, p01.z * 0.16f};

                Water_SetBedVertex(&patchBedMesh, patchBedCursor++, p00, n00, uv00, WHITE);
                Water_SetBedVertex(&patchBedMesh, patchBedCursor++, p10, n10, uv10, WHITE);
                Water_SetBedVertex(&patchBedMesh, patchBedCursor++, p11, n11, uv11, WHITE);
                Water_SetBedVertex(&patchBedMesh, patchBedCursor++, p00, n00, uv00, WHITE);
                Water_SetBedVertex(&patchBedMesh, patchBedCursor++, p11, n11, uv11, WHITE);
                Water_SetBedVertex(&patchBedMesh, patchBedCursor++, p01, n01, uv01, WHITE);
            }
        }
        water.bedModel = Nature_ModelFromMesh(patchBedMesh, Water_GetBedShader());
    }
    else
    {
        MemFree(patchBedMesh.vertices);
        MemFree(patchBedMesh.normals);
        MemFree(patchBedMesh.texcoords);
        MemFree(patchBedMesh.colors);
    }

    water.bedDiffuseTex = ResourceManager_LoadTexture("assets/textures/dirt_diffuse.png");
    if (water.bedDiffuseTex.id != 0)
    {
        SetTextureWrap(water.bedDiffuseTex, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(water.bedDiffuseTex, TEXTURE_FILTER_BILINEAR);
    }
    if (water.bedModel.materialCount > 0)
        water.bedModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = water.bedDiffuseTex;

    water.causticTex = ResourceManager_LoadTexture("assets/textures/water_caustics.png");
    if (water.causticTex.id != 0)
    {
        SetTextureWrap(water.causticTex, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(water.causticTex, TEXTURE_FILTER_BILINEAR);
    }

    if (!config.disableWaveField && config.oceanMode < 0.5f && config.radiusX <= 80.0f && config.radiusZ <= 80.0f)
    {
        water.waveGridCenter = config.center;
        water.waveGridRadius = fmaxf(config.radiusX, config.radiusZ);
        Water_InitializeWaveField(&water);
    }

    water.ready = true;
    return water;
}

MapWaterSurface MapProp_CreateWaterStrip(Vector3 start, Vector3 end, float width, MapWaterConfig config)
{
    MapWaterSurface water = {0};
    const Vector3 diff = Vector3Subtract(end, start);
    const float length = Vector3Length(diff);
    if (!(length >= 0.1f) || !(width > 0.0f))
        return water;

    const Vector3 forward = Vector3Scale(diff, 1.0f / length);
    const Vector3 right = (Vector3){-forward.z, 0.0f, forward.x};

    Water_ApplyConfigDefaults(&config);
    config.center = start;
    config.radiusX = length * 0.5f;
    config.radiusZ = width * 0.5f;
    config.shape = WATER_SHAPE_STRIP;

    if (config.flowVelocity.x == 0.0f && config.flowVelocity.y == 0.0f)
        config.flowVelocity = (Vector2){forward.x * 0.85f, forward.z * 0.85f};
    water.config = config;

    int segL = (config.segments >= 4) ? config.segments : (int)(length * 2.0f);
    if (segL < 4)
        segL = 4;
    if (segL > 128)
        segL = 128;
    const int segW = (config.rings >= 2) ? config.rings : 4;
    const int totalVerts = segL * segW * 6;

    Mesh stripMesh = {0};
    stripMesh.vertexCount = totalVerts;
    stripMesh.triangleCount = totalVerts / 3;
    stripMesh.vertices = (float *)MemAlloc((unsigned int)totalVerts * 3u * sizeof(float));
    stripMesh.texcoords = (float *)MemAlloc((unsigned int)totalVerts * 2u * sizeof(float));
    stripMesh.colors = (unsigned char *)MemAlloc((unsigned int)totalVerts * 4u * sizeof(unsigned char));
    if (!stripMesh.vertices || !stripMesh.texcoords || !stripMesh.colors)
    {
        MemFree(stripMesh.vertices);
        MemFree(stripMesh.texcoords);
        MemFree(stripMesh.colors);
        return (MapWaterSurface){0};
    }

    const float halfWidth = width * 0.5f;
    const float invSegL = 1.0f / (float)segL;
    const float invSegW = 1.0f / (float)segW;
    int cursor = 0;

    for (int il = 0; il < segL; il++)
    {
        const float f0 = (float)il * invSegL;
        const float f1 = (float)(il + 1) * invSegL;
        const Vector3 c0 = Vector3Scale(forward, f0 * length);
        const Vector3 c1 = Vector3Scale(forward, f1 * length);

        for (int iw = 0; iw < segW; iw++)
        {
            const float v0 = (float)iw * invSegW;
            const float v1 = (float)(iw + 1) * invSegW;
            const float w0 = -halfWidth + width * v0;
            const float w1 = -halfWidth + width * v1;

            const Vector3 p00 = Vector3Add(c0, Vector3Scale(right, w0));
            const Vector3 p01 = Vector3Add(c0, Vector3Scale(right, w1));
            const Vector3 p11 = Vector3Add(c1, Vector3Scale(right, w1));
            const Vector3 p10 = Vector3Add(c1, Vector3Scale(right, w0));

            const Vector2 uv00 = {f0, v0};
            const Vector2 uv01 = {f0, v1};
            const Vector2 uv11 = {f1, v1};
            const Vector2 uv10 = {f1, v0};

            Water_SetVertex(&stripMesh, cursor++, p00, uv00, WHITE);
            Water_SetVertex(&stripMesh, cursor++, p01, uv01, WHITE);
            Water_SetVertex(&stripMesh, cursor++, p11, uv11, WHITE);
            Water_SetVertex(&stripMesh, cursor++, p00, uv00, WHITE);
            Water_SetVertex(&stripMesh, cursor++, p11, uv11, WHITE);
            Water_SetVertex(&stripMesh, cursor++, p10, uv10, WHITE);
        }
    }

    water.waterModel = Nature_ModelFromMesh(stripMesh, Water_GetShader());
    MapProp_ModelBoundsBox(&water.waterModel, &water.boundsCenter, &water.boundsHalfExtents, &water.boundsRadius);
    Texture2D waterDetail = ResourceManager_LoadTexture("assets/textures/noise.png");
    if (waterDetail.id != 0)
    {
        SetTextureWrap(waterDetail, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(waterDetail, TEXTURE_FILTER_BILINEAR);
    }
    if (water.waterModel.materialCount > 0)
        water.waterModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = waterDetail;

    Mesh stripBedMesh = {0};
    stripBedMesh.vertexCount = totalVerts;
    stripBedMesh.triangleCount = totalVerts / 3;
    stripBedMesh.vertices = (float *)MemAlloc((unsigned int)totalVerts * 3u * sizeof(float));
    stripBedMesh.normals = (float *)MemAlloc((unsigned int)totalVerts * 3u * sizeof(float));
    stripBedMesh.texcoords = (float *)MemAlloc((unsigned int)totalVerts * 2u * sizeof(float));
    stripBedMesh.colors = (unsigned char *)MemAlloc((unsigned int)totalVerts * 4u * sizeof(unsigned char));
    if (stripBedMesh.vertices && stripBedMesh.normals && stripBedMesh.texcoords && stripBedMesh.colors)
    {
        int stripBedCursor = 0;
        const float invHalfWidth = 1.0f / halfWidth;
        const float slopeScale = 2.0f * config.maxDepth * invHalfWidth;

        for (int il = 0; il < segL; il++)
        {
            const float f0 = (float)il * invSegL;
            const float f1 = (float)(il + 1) * invSegL;
            const Vector3 c0 = Vector3Scale(forward, f0 * length);
            const Vector3 c1 = Vector3Scale(forward, f1 * length);

            for (int iw = 0; iw < segW; iw++)
            {
                const float w0 = -halfWidth + width * ((float)iw * invSegW);
                const float w1 = -halfWidth + width * ((float)(iw + 1) * invSegW);
                const float nw0 = w0 * invHalfWidth;
                const float nw1 = w1 * invHalfWidth;
                const float y0 = -config.maxDepth * (1.0f - nw0 * nw0) - 0.015f;
                const float y1 = -config.maxDepth * (1.0f - nw1 * nw1) - 0.015f;

                Vector3 p00 = Vector3Add(c0, Vector3Scale(right, w0));
                p00.y = y0;
                Vector3 p01 = Vector3Add(c0, Vector3Scale(right, w1));
                p01.y = y1;
                Vector3 p11 = Vector3Add(c1, Vector3Scale(right, w1));
                p11.y = y1;
                Vector3 p10 = Vector3Add(c1, Vector3Scale(right, w0));
                p10.y = y0;

                const float g0 = -nw0 * slopeScale;
                const float g1 = -nw1 * slopeScale;
                const Vector3 n0 = Nature_FastNormalize((Vector3){right.x * g0, 1.0f, right.z * g0});
                const Vector3 n1 = Nature_FastNormalize((Vector3){right.x * g1, 1.0f, right.z * g1});

                const Vector2 uv00 = {p00.x * 0.16f, p00.z * 0.16f};
                const Vector2 uv01 = {p01.x * 0.16f, p01.z * 0.16f};
                const Vector2 uv11 = {p11.x * 0.16f, p11.z * 0.16f};
                const Vector2 uv10 = {p10.x * 0.16f, p10.z * 0.16f};

                Water_SetBedVertex(&stripBedMesh, stripBedCursor++, p00, n0, uv00, WHITE);
                Water_SetBedVertex(&stripBedMesh, stripBedCursor++, p01, n1, uv01, WHITE);
                Water_SetBedVertex(&stripBedMesh, stripBedCursor++, p11, n1, uv11, WHITE);
                Water_SetBedVertex(&stripBedMesh, stripBedCursor++, p00, n0, uv00, WHITE);
                Water_SetBedVertex(&stripBedMesh, stripBedCursor++, p11, n1, uv11, WHITE);
                Water_SetBedVertex(&stripBedMesh, stripBedCursor++, p10, n0, uv10, WHITE);
            }
        }
        water.bedModel = Nature_ModelFromMesh(stripBedMesh, Water_GetBedShader());
    }
    else
    {
        MemFree(stripBedMesh.vertices);
        MemFree(stripBedMesh.normals);
        MemFree(stripBedMesh.texcoords);
        MemFree(stripBedMesh.colors);
    }

    water.bedDiffuseTex = ResourceManager_LoadTexture("assets/textures/dirt_diffuse.png");
    if (water.bedDiffuseTex.id != 0)
    {
        SetTextureWrap(water.bedDiffuseTex, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(water.bedDiffuseTex, TEXTURE_FILTER_BILINEAR);
    }
    if (water.bedModel.materialCount > 0)
        water.bedModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = water.bedDiffuseTex;

    water.causticTex = ResourceManager_LoadTexture("assets/textures/water_caustics.png");
    if (water.causticTex.id != 0)
    {
        SetTextureWrap(water.causticTex, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(water.causticTex, TEXTURE_FILTER_BILINEAR);
    }

    if (!config.disableWaveField && config.oceanMode < 0.5f && config.radiusX <= 80.0f && config.radiusZ <= 80.0f)
    {
        water.waveGridCenter = config.center;
        water.waveGridRadius = fmaxf(config.radiusX, config.radiusZ);
        Water_InitializeWaveField(&water);
    }

    water.ready = true;
    return water;
}

MapWaterSurface MapProp_WrapDepthWaterModel(Model model, MapWaterConfig config)
{
    MapWaterSurface water = {0};
    if (model.meshCount < 1 || model.materialCount < 1)
    {
        if (model.meshCount > 0 || model.materialCount > 0)
            UnloadModel(model);
        return water;
    }
    Water_ApplyConfigDefaults(&config);
    config.shape = WATER_SHAPE_TERRAIN;
    config.disableSceneDepth = true;
    water.waterModel = model;
    MapProp_ModelBoundsBox(&water.waterModel, &water.boundsCenter, &water.boundsHalfExtents, &water.boundsRadius);
    if (config.center.x == 0.0f && config.center.z == 0.0f)
        config.center = water.boundsCenter;
    if (config.radiusX <= 0.0f || config.radiusZ <= 0.0f)
    {
        config.radiusX = (water.boundsRadius > 0.0f) ? water.boundsRadius : 100.0f;
        config.radiusZ = config.radiusX;
    }
    water.config = config;
    Texture2D detail = ResourceManager_LoadTextureVariant("assets/textures/noise.png",
                                                          true, TEXTURE_FILTER_TRILINEAR, TEXTURE_WRAP_REPEAT);
    water.causticTex = ResourceManager_LoadTextureVariant("assets/textures/water_caustics.png",
                                                          true, TEXTURE_FILTER_TRILINEAR, TEXTURE_WRAP_REPEAT);
    Shader waterShader = Water_GetShader();
    for (int i = 0; i < water.waterModel.materialCount; i++)
    {
        water.waterModel.materials[i].shader = waterShader;
        water.waterModel.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture = detail;
    }
    water.waveGridCenter = config.center;
    water.waveGridRadius = (config.radiusX > config.radiusZ) ? config.radiusX : config.radiusZ;
    if (!config.disableWaveField)
    {
        water.waveGridRadius = 16.0f;
        water.waveGridCenter = (Vector3){0};
        Water_InitializeWaveField(&water);
    }
    water.ready = true;
    return water;
}

MapWaterSurface MapProp_CreateTerrainWater(const char *meshPath, MapWaterConfig config)
{
    MapWaterSurface water = {0};
#ifndef __ANDROID__
    if (!meshPath || !FileExists(meshPath))
        return water;
#else
    if (!meshPath)
        return water;
#endif
    Water_ApplyConfigDefaults(&config);
    config.shape = WATER_SHAPE_TERRAIN;
    water.waterModel = LoadModel(meshPath);
    MapProp_ModelBoundsBox(&water.waterModel, &water.boundsCenter, &water.boundsHalfExtents, &water.boundsRadius);
    if (water.waterModel.meshCount < 1 || water.waterModel.materialCount < 1)
    {
        UnloadModel(water.waterModel);
        return (MapWaterSurface){0};
    }
    if (config.center.x == 0.0f && config.center.z == 0.0f)
        config.center = water.boundsCenter;
    if (config.radiusX <= 0.0f || config.radiusZ <= 0.0f)
    {
        config.radiusX = (water.boundsRadius > 0.0f) ? water.boundsRadius : 100.0f;
        config.radiusZ = config.radiusX;
    }
    water.config = config;
    Texture2D detail = ResourceManager_LoadTextureVariant("assets/textures/noise.png",
                                                          true, TEXTURE_FILTER_TRILINEAR, TEXTURE_WRAP_REPEAT);
    water.causticTex = ResourceManager_LoadTextureVariant("assets/textures/water_caustics.png",
                                                          true, TEXTURE_FILTER_TRILINEAR, TEXTURE_WRAP_REPEAT);
    Shader waterShader = Water_GetShader();
    for (int i = 0; i < water.waterModel.materialCount; i++)
    {
        water.waterModel.materials[i].shader = waterShader;
        water.waterModel.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture = detail;
    }
    water.waveGridRadius = 16.0f;
    water.waveGridCenter = (Vector3){0};
    Water_InitializeWaveField(&water);
    water.ready = true;
    return water;
}

MapWaterSurface MapProp_CreateWaterSpline(const Vector3 *points, const float *widths, int pointCount, MapWaterConfig config)
{
    MapWaterSurface water = {0};
    if (!points || pointCount < 2)
        return water;

    Water_ApplyConfigDefaults(&config);
    config.center = (Vector3){0.0f, 0.0f, 0.0f};
    config.radiusX = 100.0f;
    config.radiusZ = 100.0f;
    config.shape = WATER_SHAPE_STRIP;
    water.config = config;

    const int totalSegments = pointCount - 1;
    const int rings = 4;
    const int totalVerts = totalSegments * rings * 6;

    Mesh splineMesh = {0};
    splineMesh.vertexCount = totalVerts;
    splineMesh.triangleCount = totalVerts / 3;
    splineMesh.vertices = (float *)MemAlloc((unsigned int)totalVerts * 3u * sizeof(float));
    splineMesh.texcoords = (float *)MemAlloc((unsigned int)totalVerts * 2u * sizeof(float));
    splineMesh.colors = (unsigned char *)MemAlloc((unsigned int)totalVerts * 4u * sizeof(unsigned char));
    Vector3 *normals = (Vector3 *)MemAlloc((unsigned int)pointCount * sizeof(Vector3));
    if (!splineMesh.vertices || !splineMesh.texcoords || !splineMesh.colors || !normals)
    {
        MemFree(splineMesh.vertices);
        MemFree(splineMesh.texcoords);
        MemFree(splineMesh.colors);
        MemFree(normals);
        return (MapWaterSurface){0};
    }

    for (int i = 0; i < pointCount; i++)
    {
        Vector3 t;
        if (i == 0)
        {
            t = Vector3Subtract(points[1], points[0]);
        }
        else if (i == pointCount - 1)
        {
            t = Vector3Subtract(points[pointCount - 1], points[pointCount - 2]);
        }
        else
        {
            const Vector3 t1 = Vector3Subtract(points[i], points[i - 1]);
            const Vector3 t2 = Vector3Subtract(points[i + 1], points[i]);
            t = Vector3Add(Nature_FastNormalize(t1), Nature_FastNormalize(t2));
        }
        t.y = 0.0f;
        const float tLenSq = t.x * t.x + t.z * t.z;
        if (tLenSq > 1e-8f)
        {
            const float invLen = Nature_FastInvSqrt(tLenSq);
            t.x *= invLen;
            t.z *= invLen;
        }
        else
        {
            t = (Vector3){0.0f, 0.0f, 1.0f};
        }
        normals[i] = (Vector3){-t.z, 0.0f, t.x};
    }

    int cursor = 0;
    float cumulativeDist = 0.0f;
    const float invRings = 1.0f / (float)rings;

    for (int i = 0; i < totalSegments; i++)
    {
        const Vector3 p0 = points[i];
        const Vector3 p1 = points[i + 1];
        const float w0 = (widths && widths[i] > 0.05f) ? widths[i] : 2.5f;
        const float w1 = (widths && widths[i + 1] > 0.05f) ? widths[i + 1] : 2.5f;
        const float halfW0 = w0 * 0.5f;
        const float halfW1 = w1 * 0.5f;
        const Vector3 n0 = normals[i];
        const Vector3 n1 = normals[i + 1];

        const float segDist = Vector3Distance(p0, p1);
        const float v0 = cumulativeDist * 0.25f;
        const float v1 = (cumulativeDist + segDist) * 0.25f;
        cumulativeDist += segDist;

        for (int r = 0; r < rings; r++)
        {
            const float fr0 = (float)r * invRings;
            const float fr1 = (float)(r + 1) * invRings;
            const float off0_a = -halfW0 + w0 * fr0;
            const float off0_b = -halfW0 + w0 * fr1;
            const float off1_a = -halfW1 + w1 * fr0;
            const float off1_b = -halfW1 + w1 * fr1;

            const Vector3 v00 = Vector3Add(p0, Vector3Scale(n0, off0_a));
            const Vector3 v01 = Vector3Add(p0, Vector3Scale(n0, off0_b));
            const Vector3 v10 = Vector3Add(p1, Vector3Scale(n1, off1_a));
            const Vector3 v11 = Vector3Add(p1, Vector3Scale(n1, off1_b));

            const Vector2 uv00 = {v0, fr0};
            const Vector2 uv01 = {v0, fr1};
            const Vector2 uv10 = {v1, fr0};
            const Vector2 uv11 = {v1, fr1};

            Water_SetVertex(&splineMesh, cursor++, v00, uv00, WHITE);
            Water_SetVertex(&splineMesh, cursor++, v01, uv01, WHITE);
            Water_SetVertex(&splineMesh, cursor++, v11, uv11, WHITE);
            Water_SetVertex(&splineMesh, cursor++, v00, uv00, WHITE);
            Water_SetVertex(&splineMesh, cursor++, v11, uv11, WHITE);
            Water_SetVertex(&splineMesh, cursor++, v10, uv10, WHITE);
        }
    }

    MemFree(normals);

    water.waterModel = Nature_ModelFromMesh(splineMesh, Water_GetShader());
    MapProp_ModelBoundsBox(&water.waterModel, &water.boundsCenter, &water.boundsHalfExtents, &water.boundsRadius);
    Texture2D waterDetail = ResourceManager_LoadTexture("assets/textures/noise.png");
    if (waterDetail.id != 0)
    {
        SetTextureWrap(waterDetail, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(waterDetail, TEXTURE_FILTER_BILINEAR);
    }
    if (water.waterModel.materialCount > 0)
        water.waterModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = waterDetail;

    water.causticTex = ResourceManager_LoadTexture("assets/textures/water_caustics.png");
    if (water.causticTex.id != 0)
    {
        SetTextureWrap(water.causticTex, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(water.causticTex, TEXTURE_FILTER_BILINEAR);
    }

    if (config.radiusX <= 80.0f && config.radiusZ <= 80.0f)
    {
        water.waveGridCenter = config.center;
        water.waveGridRadius = fmaxf(config.radiusX, config.radiusZ);
        Water_InitializeWaveField(&water);
    }

    water.ready = true;
    return water;
}

Vector3 MapProp_GetWaterEdgePoint(const MapWaterSurface *water, float angleRad,
                                  float radialScale)
{
    if (!water)
        return (Vector3){0};
    const float edge = Water_EdgeScale(angleRad, 1.0f, water->config.seed);
    float sinA, cosA;
    Nature_FastSinCos(angleRad, &sinA, &cosA);
    return (Vector3){
        water->config.center.x + cosA * water->config.radiusX * radialScale * edge,
        water->config.center.y,
        water->config.center.z + sinA * water->config.radiusZ * radialScale * edge,
    };
}

bool MapProp_SampleWaterBed(const MapWaterSurface *water, float x, float z,
                            float *outBedHeight, Vector3 *outNormal)
{
    if (!water || !water->ready || !isfinite(x) || !isfinite(z))
        return false;

    if (water->config.shape == WATER_SHAPE_RADIAL)
    {
        const float dx = x - water->config.center.x;
        const float dz = z - water->config.center.z;
        const float angle = atan2f(dz, dx);
        const float edge = Water_EdgeScale(angle, 1.0f, water->config.seed);
        const float rx = water->config.radiusX * edge;
        const float rz = water->config.radiusZ * edge;
        if (rx <= 0.001f || rz <= 0.001f)
            return false;

        const float nx = dx / rx;
        const float nz = dz / rz;
        const float r2 = nx * nx + nz * nz;
        if (r2 >= 1.0f)
            return false;

        const float r = sqrtf(r2);
        const float depth = water->config.maxDepth * (1.0f - powf(r, 1.6f));
        if (outBedHeight)
            *outBedHeight = water->config.center.y - depth - 0.015f;
        if (outNormal)
        {
            const float slope = 1.6f * powf(fmaxf(0.01f, r), 0.6f) * (water->config.maxDepth / fmaxf(rx, rz));
            *outNormal = Nature_FastNormalize((Vector3){nx * slope, 1.0f, nz * slope});
        }
        return true;
    }
    else if (water->config.shape == WATER_SHAPE_RECT)
    {
        const float dx = x - water->config.center.x;
        const float dz = z - water->config.center.z;
        const float halfW = water->config.radiusX;
        const float halfD = water->config.radiusZ;
        if (halfW <= 0.001f || halfD <= 0.001f || fabsf(dx) >= halfW || fabsf(dz) >= halfD)
            return false;

        const float u = (dx + halfW) / (2.0f * halfW);
        const float v = (dz + halfD) / (2.0f * halfD);
        float sinU, cosU, sinV, cosV;
        Nature_FastSinCos(PI * u, &sinU, &cosU);
        Nature_FastSinCos(PI * v, &sinV, &cosV);
        const float depth = water->config.maxDepth * sinU * sinV;
        if (outBedHeight)
            *outBedHeight = water->config.center.y - depth - 0.015f;
        if (outNormal)
        {
            const float gx = cosU * sinV * (water->config.maxDepth * PI / (2.0f * halfW));
            const float gz = sinU * cosV * (water->config.maxDepth * PI / (2.0f * halfD));
            *outNormal = Nature_FastNormalize((Vector3){gx, 1.0f, gz});
        }
        return true;
    }
    else if (water->config.shape == WATER_SHAPE_STRIP)
    {
        const float dx = x - water->config.center.x;
        const float dz = z - water->config.center.z;
        const Vector2 flowDir = {water->config.flowVelocity.x, water->config.flowVelocity.y};
        const float flowLenSq = flowDir.x * flowDir.x + flowDir.y * flowDir.y;
        const float invFlow = (flowLenSq > 1e-6f) ? Nature_FastInvSqrt(flowLenSq) : 0.0f;
        const Vector3 forward = (flowLenSq > 1e-6f)
                                    ? (Vector3){flowDir.x * invFlow, 0.0f, flowDir.y * invFlow}
                                    : (Vector3){1.0f, 0.0f, 0.0f};
        const Vector3 right = {-forward.z, 0.0f, forward.x};

        const float distLong = dx * forward.x + dz * forward.z;
        const float distCross = dx * right.x + dz * right.z;
        const float halfLen = water->config.radiusX;
        const float halfWid = water->config.radiusZ;
        if (halfWid <= 0.001f || distLong < 0.0f || distLong > 2.0f * halfLen || fabsf(distCross) >= halfWid)
            return false;

        const float w = distCross / halfWid;
        const float depth = water->config.maxDepth * (1.0f - w * w);
        if (outBedHeight)
            *outBedHeight = water->config.center.y - depth - 0.015f;
        if (outNormal)
        {
            const float g = -w * (2.0f * water->config.maxDepth / halfWid);
            *outNormal = Nature_FastNormalize((Vector3){right.x * g, 1.0f, right.z * g});
        }
        return true;
    }

    return false;
}

void MapProp_DrawWaterBed(const MapWaterSurface *water, float time)
{
    if (!water || !water->ready || water->bedModel.meshCount <= 0 || water->bedModel.materialCount < 1)
        return;

    const Vector3 position = water->config.center;
    if (water->boundsRadius > 0.0f)
    {
        Nature_RefreshFrustumCache();
        const Vector3 boundsPos = Vector3Add(position, water->boundsCenter);
        if (!Nature_IsChunkVisibleFast(boundsPos, water->boundsRadius + water->config.bankWidth))
            return;
    }

    Water_RefreshFrameLightingCache();

    const Vector4 deep = ColorNormalize(water->config.deepColor);
    const Vector4 shallow = ColorNormalize(water->config.shallowColor);
    const Vector3 deepRgb = {deep.x, deep.y, deep.z};
    const Vector3 shallowRgb = {shallow.x, shallow.y, shallow.z};

    Shader bedShader = Water_GetBedShader();
    if (bedShader.id == 0)
        return;
    if (s_bedBankPassShaderId != bedShader.id)
    {
        s_bedLocBankPass = GetShaderLocation(bedShader, "u_bankPass");
        s_bedBankPassShaderId = bedShader.id;
    }

    BeginShaderMode(bedShader);
    if (s_bedLocTime >= 0)
        SetShaderValue(bedShader, s_bedLocTime, &time, SHADER_UNIFORM_FLOAT);
    if (s_bedLocWaterHeight >= 0)
        SetShaderValue(bedShader, s_bedLocWaterHeight, &water->config.center.y, SHADER_UNIFORM_FLOAT);
    if (s_bedLocLightDir >= 0)
        SetShaderValue(bedShader, s_bedLocLightDir, &s_waterCachedLightDir, SHADER_UNIFORM_VEC3);
    if (s_bedLocLightColor >= 0)
        SetShaderValue(bedShader, s_bedLocLightColor, &s_waterCachedSunRgb, SHADER_UNIFORM_VEC3);
    if (s_bedLocAmbientColor >= 0)
        SetShaderValue(bedShader, s_bedLocAmbientColor, &s_waterCachedAmbientRgb, SHADER_UNIFORM_VEC3);
    if (s_bedLocViewPos >= 0)
        SetShaderValue(bedShader, s_bedLocViewPos, &camera.position, SHADER_UNIFORM_VEC3);
    if (s_bedLocCausticsStrength >= 0)
        SetShaderValue(bedShader, s_bedLocCausticsStrength, &water->config.causticsStrength, SHADER_UNIFORM_FLOAT);
    if (s_bedLocCausticsScale >= 0)
        SetShaderValue(bedShader, s_bedLocCausticsScale, &water->config.causticsScale, SHADER_UNIFORM_FLOAT);
    if (s_bedLocAbsorption >= 0)
        SetShaderValue(bedShader, s_bedLocAbsorption, &water->config.absorption, SHADER_UNIFORM_VEC3);
    if (s_bedLocDeepColor >= 0)
        SetShaderValue(bedShader, s_bedLocDeepColor, &deepRgb, SHADER_UNIFORM_VEC3);
    if (s_bedLocShallowColor >= 0)
        SetShaderValue(bedShader, s_bedLocShallowColor, &shallowRgb, SHADER_UNIFORM_VEC3);
    if (s_bedLocModelPos >= 0)
        SetShaderValue(bedShader, s_bedLocModelPos, &position, SHADER_UNIFORM_VEC3);

    const unsigned int defaultTexId = rlGetTextureIdDefault();
    const unsigned int causticId = (water->causticTex.id > 0)
                                       ? water->causticTex.id
                                       : (s_defaultCausticTex.id > 0 ? s_defaultCausticTex.id : defaultTexId);
    Water_UploadWorldShadowUniforms(bedShader, &s_bedShadowLocs, 2, 3, defaultTexId);
    rlActiveTextureSlot(1);
    rlEnableTexture(causticId);
    rlActiveTextureSlot(0);

    // Bed refraction: bind the same wake/SWE field the surface shader reads.
    Vector4 bedWaveBounds = {0.0f, 0.0f, 0.0f, 0.0f};
    unsigned int bedWaveTexId = 0;
    if (s_globalSweTex.id > 0 && s_sweActive)
    {
        bedWaveTexId = s_globalSweTex.id;
        bedWaveBounds = (Vector4){s_sweCenterX, s_sweCenterZ, 1.0f / WATER_GLOBAL_SWE_HALF, 1.0f / WATER_GLOBAL_SWE_HALF};
    }
    else if (water->waveFieldTex.id > 0)
    {
        const bool terrainShape = (water->config.shape == WATER_SHAPE_TERRAIN);
        const float rX = terrainShape ? water->waveGridRadius : water->config.radiusX;
        const float rZ = terrainShape ? water->waveGridRadius : water->config.radiusZ;
        if (rX > 1e-4f && rZ > 1e-4f)
        {
            const Vector3 wc = terrainShape ? water->waveGridCenter : water->config.center;
            bedWaveTexId = water->waveFieldTex.id;
            bedWaveBounds = (Vector4){wc.x, wc.z, 1.0f / rX, 1.0f / rZ};
        }
    }
    if (s_bedLocWaveBounds >= 0)
        SetShaderValue(bedShader, s_bedLocWaveBounds, &bedWaveBounds, SHADER_UNIFORM_VEC4);
    const float bedRefraction = 0.30f;
    if (s_bedLocRefraction >= 0)
        SetShaderValue(bedShader, s_bedLocRefraction, &bedRefraction, SHADER_UNIFORM_FLOAT);
    rlActiveTextureSlot(4);
    rlEnableTexture(bedWaveTexId ? bedWaveTexId : defaultTexId);
    rlActiveTextureSlot(0);

    int bankPass = 0;
    if (s_bedLocBankPass >= 0)
        SetShaderValue(bedShader, s_bedLocBankPass, &bankPass, SHADER_UNIFORM_INT);
    DrawModel(water->bedModel, position, 1.0f, WHITE);
    if (water->bankModel.meshCount > 0)
    {
        rlDrawRenderBatchActive();
        bankPass = 1;
        if (s_bedLocBankPass >= 0)
            SetShaderValue(bedShader, s_bedLocBankPass, &bankPass, SHADER_UNIFORM_INT);
        BeginBlendMode(BLEND_ALPHA);
        rlDisableDepthMask();
        DrawModel(water->bankModel, position, 1.0f, WHITE);
        rlDrawRenderBatchActive();
        rlEnableDepthMask();
        EndBlendMode();
        bankPass = 0;
        if (s_bedLocBankPass >= 0)
            SetShaderValue(bedShader, s_bedLocBankPass, &bankPass, SHADER_UNIFORM_INT);
    }

    rlActiveTextureSlot(4);
    rlDisableTexture();
    rlActiveTextureSlot(3);
    rlDisableTexture();
    rlActiveTextureSlot(2);
    rlDisableTexture();
    rlActiveTextureSlot(1);
    rlDisableTexture();
    rlActiveTextureSlot(0);
    EndShaderMode();
}

void MapProp_DrawWaterOverlay(const MapWaterSurface *water, float time)
{
    if (!water || !water->ready || water->waterModel.meshCount <= 0)
        return;
    const Vector3 position = (water->config.shape == WATER_SHAPE_TERRAIN) ? water->waveGridCenter : water->config.center;
    const Vector3 drawPos = (water->config.shape == WATER_SHAPE_TERRAIN) ? (Vector3){0} : position;

    if (water->boundsRadius > 0.0f)
    {
        Nature_RefreshFrustumCache();
        const Vector3 boundsPos = Vector3Add(drawPos, water->boundsCenter);
        if (!Nature_IsChunkVisibleFast(boundsPos, water->boundsRadius))
            return;
    }

    s_hadVisibleWaterThisFrame = true;
    if (water->boundsRadius > 0.0f)
    {
        const Vector3 boundsPos = Vector3Add(drawPos, water->boundsCenter);
        // Water renders with depth-write disabled, so linearDepthTex at water pixels
        // holds the riverbed/floor depth (waterY - maxDepth .. waterY). Pad XZ for
        // water_surface.fs ssrRipple UV perturbation around shorelines.
        const float xzPad = 1.5f;
        const float yPadTop = water->config.waveHeight + 0.35f;
        const float yPadBot = fmaxf(water->config.maxDepth, 0.5f) + 0.50f;
        const float extX = (water->boundsHalfExtents.x > 0.0f ? water->boundsHalfExtents.x : water->boundsRadius) + xzPad;
        const float extZ = (water->boundsHalfExtents.z > 0.0f ? water->boundsHalfExtents.z : water->boundsRadius) + xzPad;
        const BoundingBox wb = {
            (Vector3){boundsPos.x - extX, boundsPos.y - water->boundsHalfExtents.y - yPadBot, boundsPos.z - extZ},
            (Vector3){boundsPos.x + extX, boundsPos.y + water->boundsHalfExtents.y + yPadTop, boundsPos.z + extZ}
        };
        if (s_visibleWaterBoxCount < NATURE_MAX_VISIBLE_WATER_BOXES)
        {
            s_visibleWaterBoxes[s_visibleWaterBoxCount++] = wb;
        }
        else
        {
            BoundingBox *last = &s_visibleWaterBoxes[NATURE_MAX_VISIBLE_WATER_BOXES - 1];
            if (wb.min.x < last->min.x) last->min.x = wb.min.x;
            if (wb.min.y < last->min.y) last->min.y = wb.min.y;
            if (wb.min.z < last->min.z) last->min.z = wb.min.z;
            if (wb.max.x > last->max.x) last->max.x = wb.max.x;
            if (wb.max.y > last->max.y) last->max.y = wb.max.y;
            if (wb.max.z > last->max.z) last->max.z = wb.max.z;
        }
    }
    Water_UploadWaveField((MapWaterSurface *)water);
    Water_UploadFlowField((MapWaterSurface *)water);
    Water_RefreshFrameLightingCache();

    const GfxQuality quality = GfxQuality_Get();
    const Vector4 deep = ColorNormalize(water->config.deepColor);
    const Vector4 shallow = ColorNormalize(water->config.shallowColor);
    const Vector4 foam = ColorNormalize(water->config.foamColor);
    const Vector3 deepRgb = {deep.x, deep.y, deep.z};
    const Vector3 shallowRgb = {shallow.x, shallow.y, shallow.z};
    const Vector3 foamRgb = {foam.x, foam.y, foam.z};

    Shader shader = Water_GetShader();
    if (shader.id == 0)
        return;

    if (GfxDebug_Get()->freezeWind)
        time = 0.0f;
    BeginShaderMode(shader);
    if (s_waterLocGfxDebugView >= 0) {
        int dv = (int)GfxDebug_GetView();
        SetShaderValue(shader, s_waterLocGfxDebugView, &dv, SHADER_UNIFORM_INT);
    }
    if (s_waterLocGfxDebugFlags >= 0) {
        int df = (int)GfxDebug_GetShaderFlags();
        SetShaderValue(shader, s_waterLocGfxDebugFlags, &df, SHADER_UNIFORM_INT);
    }
    if (s_waterLocTime >= 0)
        SetShaderValue(shader, s_waterLocTime, &time, SHADER_UNIFORM_FLOAT);
    if (s_waterLocWaveHeight >= 0)
        SetShaderValue(shader, s_waterLocWaveHeight, &water->config.waveHeight, SHADER_UNIFORM_FLOAT);
    if (s_waterLocWaveScale >= 0)
        SetShaderValue(shader, s_waterLocWaveScale, &water->config.waveScale, SHADER_UNIFORM_FLOAT);
    if (s_waterLocWaveSpeed >= 0)
        SetShaderValue(shader, s_waterLocWaveSpeed, &water->config.waveSpeed, SHADER_UNIFORM_FLOAT);
    if (s_waterLocDetailScale >= 0)
        SetShaderValue(shader, s_waterLocDetailScale, &water->config.detailScale, SHADER_UNIFORM_FLOAT);
    if (s_waterLocDetailStrength >= 0)
        SetShaderValue(shader, s_waterLocDetailStrength, &water->config.detailStrength, SHADER_UNIFORM_FLOAT);

    const float rainVisible = MapProp_GetRain();
    const float runoffNow = MapProp_GetRunoff();
    const Vector2 drawFlow = Vector2Scale(water->config.flowVelocity, 1.0f + 0.5f * fminf(runoffNow, 1.5f));
    if (s_waterLocFlowVelocity >= 0)
        SetShaderValue(shader, s_waterLocFlowVelocity, &drawFlow, SHADER_UNIFORM_VEC2);
    if (s_waterLocRain >= 0)
        SetShaderValue(shader, s_waterLocRain, &rainVisible, SHADER_UNIFORM_FLOAT);
    if (s_waterLocRainRise >= 0)
    {
        float rise = (water->config.shape == WATER_SHAPE_TERRAIN && water->hydrologyReady) ? Water_StormLift() : 0.0f;
        SetShaderValue(shader, s_waterLocRainRise, &rise, SHADER_UNIFORM_FLOAT);
    }

    const int flowEnabled = (water->hydrologyReady && water->flowFieldTex.id > 0) ? 1 : 0;
    const bool reflectScene = !flowEnabled && water->reflectionField.id && !water->hydrologyReady;
    const Vector4 reflectionUV = reflectScene ? water->reflectionUV : (Vector4){0};
    if (s_waterLocReflectionUV >= 0)
        SetShaderValue(shader, s_waterLocReflectionUV, &reflectionUV, SHADER_UNIFORM_VEC4);
    // Note: u_flowFieldTex sampler slot (4) is bound statically in Water_GetShader();
    // avoid SetShaderValueTexture() here so Raylib does not overwrite texture unit assignments.
    if (s_waterLocFlowFieldEnabled >= 0)
        SetShaderValue(shader, s_waterLocFlowFieldEnabled, &flowEnabled, SHADER_UNIFORM_INT);

    int shapeInt = (int)water->config.shape;
    if (s_waterLocWaterShape >= 0)
        SetShaderValue(shader, s_waterLocWaterShape, &shapeInt, SHADER_UNIFORM_INT);
    if (s_waterLocOceanMode >= 0)
        SetShaderValue(shader, s_waterLocOceanMode, &water->config.oceanMode, SHADER_UNIFORM_FLOAT);
    if (s_waterLocSurfStrength >= 0)
        SetShaderValue(shader, s_waterLocSurfStrength, &water->config.surfStrength, SHADER_UNIFORM_FLOAT);
    if (s_waterLocShoreFieldIsSdf >= 0)
        SetShaderValue(shader, s_waterLocShoreFieldIsSdf, &water->config.shoreFieldIsSdf, SHADER_UNIFORM_FLOAT);
    if (s_waterLocHorizonFade >= 0)
        SetShaderValue(shader, s_waterLocHorizonFade, &water->config.horizonFade, SHADER_UNIFORM_FLOAT);
    if (s_waterLocMinAlpha >= 0)
        SetShaderValue(shader, s_waterLocMinAlpha, &water->config.minAlpha, SHADER_UNIFORM_FLOAT);
    if (s_waterLocOpacityScale >= 0)
        SetShaderValue(shader, s_waterLocOpacityScale, &water->config.opacityScale, SHADER_UNIFORM_FLOAT);
    if (s_waterLocReflectScale >= 0)
        SetShaderValue(shader, s_waterLocReflectScale, &water->config.reflectScale, SHADER_UNIFORM_FLOAT);
    if (s_waterLocUniformDepth >= 0)
        SetShaderValue(shader, s_waterLocUniformDepth, &water->config.uniformDepth, SHADER_UNIFORM_FLOAT);
    if (s_waterLocBankReflect >= 0)
        SetShaderValue(shader, s_waterLocBankReflect, &water->config.bankReflect, SHADER_UNIFORM_FLOAT);

    if (s_waterLocLightDir >= 0)
        SetShaderValue(shader, s_waterLocLightDir, &s_waterCachedLightDir, SHADER_UNIFORM_VEC3);
    if (s_waterLocLightColor >= 0)
        SetShaderValue(shader, s_waterLocLightColor, &s_waterCachedSunRgb, SHADER_UNIFORM_VEC3);
    if (s_waterLocAmbientColor >= 0)
        SetShaderValue(shader, s_waterLocAmbientColor, &s_waterCachedAmbientRgb, SHADER_UNIFORM_VEC3);
    if (s_waterLocHazeColor >= 0)
    {
        AtmosphereProfile waterAtmos = Environment_GetAtmosphereProfile();
        Vector3 hazeRgb = {
            waterAtmos.color.r / 255.0f,
            waterAtmos.color.g / 255.0f,
            waterAtmos.color.b / 255.0f
        };
        SetShaderValue(shader, s_waterLocHazeColor, &hazeRgb, SHADER_UNIFORM_VEC3);
    }
    if (s_waterLocNightFactor >= 0)
    {
        float nightFactor = Environment_GetNightFactor();
        SetShaderValue(shader, s_waterLocNightFactor, &nightFactor, SHADER_UNIFORM_FLOAT);
    }
    if (s_waterLocViewPos >= 0)
        SetShaderValue(shader, s_waterLocViewPos, &camera.position, SHADER_UNIFORM_VEC3);
    if (s_waterLocModelPos >= 0)
        SetShaderValue(shader, s_waterLocModelPos, &position, SHADER_UNIFORM_VEC3);

    const Vector2 lakeRadii = (water->config.shape == WATER_SHAPE_TERRAIN)
                                  ? (Vector2){water->waveGridRadius, water->waveGridRadius}
                                  : (Vector2){water->config.radiusX, water->config.radiusZ};
    int lakeSeed = (int)water->config.seed;
    if (s_waterLocLakeRadii >= 0)
        SetShaderValue(shader, s_waterLocLakeRadii, &lakeRadii, SHADER_UNIFORM_VEC2);
    if (s_waterLocLakeSeed >= 0)
        SetShaderValue(shader, s_waterLocLakeSeed, &lakeSeed, SHADER_UNIFORM_INT);

    if (s_waterLocMaxDepth >= 0)
        SetShaderValue(shader, s_waterLocMaxDepth, &water->config.maxDepth, SHADER_UNIFORM_FLOAT);
    if (s_waterLocAbsorption >= 0)
        SetShaderValue(shader, s_waterLocAbsorption, &water->config.absorption, SHADER_UNIFORM_VEC3);
    if (s_waterLocDeepColor >= 0)
        SetShaderValue(shader, s_waterLocDeepColor, &deepRgb, SHADER_UNIFORM_VEC3);
    if (s_waterLocShallowColor >= 0)
        SetShaderValue(shader, s_waterLocShallowColor, &shallowRgb, SHADER_UNIFORM_VEC3);
    if (s_waterLocFoamColor >= 0)
        SetShaderValue(shader, s_waterLocFoamColor, &foamRgb, SHADER_UNIFORM_VEC3);
    if (s_waterLocScatterColor >= 0)
        SetShaderValue(shader, s_waterLocScatterColor, &water->config.scatterColor, SHADER_UNIFORM_VEC3);
    if (s_waterLocScatterCoeff >= 0)
        SetShaderValue(shader, s_waterLocScatterCoeff, &water->config.scatterCoeff, SHADER_UNIFORM_FLOAT);
    if (s_waterLocCausticsStrength >= 0)
        SetShaderValue(shader, s_waterLocCausticsStrength, &water->config.causticsStrength, SHADER_UNIFORM_FLOAT);
    if (s_waterLocCausticsScale >= 0)
        SetShaderValue(shader, s_waterLocCausticsScale, &water->config.causticsScale, SHADER_UNIFORM_FLOAT);
    if (s_waterLocFoamThreshold >= 0)
        SetShaderValue(shader, s_waterLocFoamThreshold, &water->config.foamThreshold, SHADER_UNIFORM_FLOAT);

    Water_SweEnsureTexture();
    if (s_sweDirtyUpload && s_globalSweTex.id > 0)
    {
        UpdateTexture(s_globalSweTex, s_swePixels);
        s_sweDirtyUpload = false;
    }
    const bool useGlobalSwe = (s_globalSweTex.id > 0 && s_sweActive);
    int waveFieldEnabled = useGlobalSwe ? 1 : ((water->waveFieldTex.id > 0) ? 1 : 0);
    if (s_waterLocWaveFieldEnabled >= 0)
        SetShaderValue(shader, s_waterLocWaveFieldEnabled, &waveFieldEnabled, SHADER_UNIFORM_INT);
    const Vector4 sweBounds = useGlobalSwe
                                  ? (Vector4){s_sweCenterX, s_sweCenterZ, 1.0f / WATER_GLOBAL_SWE_HALF, 1.0f / WATER_GLOBAL_SWE_HALF}
                                  : (Vector4){0.0f, 0.0f, 0.0f, 0.0f};
    if (s_waterLocSweBounds >= 0)
        SetShaderValue(shader, s_waterLocSweBounds, &sweBounds, SHADER_UNIFORM_VEC4);

    ((MapWaterSurface *)water)->lastTime = time;
    const double nowSec = TimeFX_Elapsed();

    Vector3 effInterPos = water->interactorPos;
    Vector3 effInterVel = water->interactorVel;
    float effInterRad = water->interactorRadius;
    float effInterSub = water->interactorSubmerged;
    if (effInterSub <= 0.001f && s_globalWaterInteractor.submerged > 0.001f &&
        (nowSec - s_globalWaterInteractor.stampSec) <= 0.18 &&
        (water->config.shape == WATER_SHAPE_TERRAIN ||
         fabsf(s_globalWaterInteractor.pos.y - water->config.center.y) < 5.0f))
    {
        effInterPos = s_globalWaterInteractor.pos;
        effInterVel = s_globalWaterInteractor.vel;
        effInterRad = s_globalWaterInteractor.radius;
        effInterSub = s_globalWaterInteractor.submerged;
    }

    const Vector3 interaction = {effInterPos.x, effInterSub, effInterPos.z};
    if (s_waterLocInteractor >= 0)
        SetShaderValue(shader, s_waterLocInteractor, &interaction, SHADER_UNIFORM_VEC3);
    if (s_waterLocVelocity >= 0)
        SetShaderValue(shader, s_waterLocVelocity, &effInterVel, SHADER_UNIFORM_VEC3);
    if (s_waterLocRadius >= 0)
        SetShaderValue(shader, s_waterLocRadius, &effInterRad, SHADER_UNIFORM_FLOAT);

    Vector4 rings[MAX_WATER_RIPPLES];
    Vector4 params[MAX_WATER_RIPPLES];
    for (int i = 0; i < MAX_WATER_RIPPLES; i++)
    {
        rings[i] = (Vector4){0};
        params[i] = (Vector4){0};
        /* When the global 2D SWE heightfield is active, skip fake analytical ripple circles. */
        if (!useGlobalSwe && water->ripples[i].active)
        {
            float age = time - water->ripples[i].spawnTime;
            if (age < 0.0f)
                age += 3600.0f;
            const float maxRad = fmaxf(water->ripples[i].maxRadius, 0.1f);
            const float curRad = age * water->ripples[i].speed;
            if (curRad < maxRad)
            {
                const float radialFade = 1.0f - (curRad / maxRad);
                const float decayedAmp = water->ripples[i].amplitude * expf(-water->ripples[i].decay * age) * radialFade;
                rings[i] = (Vector4){
                    water->ripples[i].position.x,
                    water->ripples[i].position.z,
                    maxRad,
                    curRad};
                params[i] = (Vector4){
                    decayedAmp,
                    water->ripples[i].wavelength,
                    water->ripples[i].speed,
                    water->ripples[i].decay};
            }
            else
            {
                ((MapWaterSurface *)water)->ripples[i].active = false;
            }
        }
    }
    if (s_waterLocRippleRingsArray >= 0)
        SetShaderValueV(shader, s_waterLocRippleRingsArray, rings, SHADER_UNIFORM_VEC4, MAX_WATER_RIPPLES);
    else
    {
        for (int i = 0; i < MAX_WATER_RIPPLES; i++)
            if (s_waterLocRippleRings[i] >= 0)
                SetShaderValue(shader, s_waterLocRippleRings[i], &rings[i], SHADER_UNIFORM_VEC4);
    }
    if (s_waterLocRippleParamsArray >= 0)
        SetShaderValueV(shader, s_waterLocRippleParamsArray, params, SHADER_UNIFORM_VEC4, MAX_WATER_RIPPLES);
    else
    {
        for (int i = 0; i < MAX_WATER_RIPPLES; i++)
            if (s_waterLocRippleParams[i] >= 0)
                SetShaderValue(shader, s_waterLocRippleParams[i], &params[i], SHADER_UNIFORM_VEC4);
    }
    for (int i = 0; i < MAX_WATER_OBSTACLES; i++)
    {
        const Vector4 rock = (i < water->obstacleCount) ? water->obstacles[i] : (Vector4){0};
        if (s_waterLocObstacles[i] >= 0)
            SetShaderValue(shader, s_waterLocObstacles[i], &rock, SHADER_UNIFORM_VEC4);
    }

    const unsigned int defaultTexId = rlGetTextureIdDefault();
    const unsigned int causticId = (water->causticTex.id > 0)
                                       ? water->causticTex.id
                                       : (s_defaultCausticTex.id > 0 ? s_defaultCausticTex.id : defaultTexId);

    // Upload real directional shadow maps (world-space) and soft dynamic water shadow spots
    Water_UploadWorldShadowUniforms(shader, &s_waterShadowLocs, 6, 7, defaultTexId);

    const float shadowRefY = (water->config.shape == WATER_SHAPE_TERRAIN && fabsf(water->config.center.y) < 1e-3f)
                                 ? water->boundsCenter.y
                                 : water->config.center.y;
    Vector4 shadowSpots[MAX_WATER_SHADOW_SPOTS];
    for (int i = 0; i < MAX_WATER_SHADOW_SPOTS; i++)
    {
        const WaterShadowSpotState *sp = &s_waterShadowSpots[i];
        const double spotAge = nowSec - sp->stampSec;
        if (sp->radius > 0.01f && sp->opacity > 0.001f && spotAge >= -0.05 && spotAge <= 0.18)
        {
            const float hAbove = fmaxf(0.0f, sp->worldPos.y - shadowRefY);
            const float heightFade = expf(-hAbove * 0.28f);
            shadowSpots[i] = (Vector4){
                sp->worldPos.x,
                sp->worldPos.z,
                sp->radius * (1.0f + hAbove * 0.18f),
                sp->opacity * heightFade};
        }
        else
        {
            shadowSpots[i] = (Vector4){0};
        }
    }
    if (s_waterLocShadowSpotsArray >= 0)
        SetShaderValueV(shader, s_waterLocShadowSpotsArray, shadowSpots, SHADER_UNIFORM_VEC4, MAX_WATER_SHADOW_SPOTS);
    else
    {
        for (int i = 0; i < MAX_WATER_SHADOW_SPOTS; i++)
            if (s_waterLocShadowSpots[i] >= 0)
                SetShaderValue(shader, s_waterLocShadowSpots[i], &shadowSpots[i], SHADER_UNIFORM_VEC4);
    }

    const Texture2D waveNormalTex = Water_GetWaveNormalTex();
    rlActiveTextureSlot(8);
    rlEnableTexture(waveNormalTex.id > 0 ? waveNormalTex.id : defaultTexId);
    rlActiveTextureSlot(1);
    rlEnableTexture(causticId);
    rlActiveTextureSlot(3);
    rlEnableTexture(useGlobalSwe ? s_globalSweTex.id : (waveFieldEnabled ? water->waveFieldTex.id : defaultTexId));
    rlActiveTextureSlot(4);
    rlEnableTexture(flowEnabled ? water->flowFieldTex.id :
                    reflectScene ? water->reflectionField.id : defaultTexId);

    const int targetW = SceneTargets_GetWidth();
    const int targetH = SceneTargets_GetHeight();
    const Vector2 screenRes = {
        (float)(targetW > 0 ? targetW : GetScreenWidth()),
        (float)(targetH > 0 ? targetH : GetScreenHeight())};
    if (s_waterLocResolution >= 0)
        SetShaderValue(shader, s_waterLocResolution, &screenRes, SHADER_UNIFORM_VEC2);

    const bool needsSceneDepth = (quality >= GFX_MED) &&
                                 !water->config.disableSceneDepth &&
                                 water->config.oceanMode < 0.5f &&
                                 !(water->config.uniformDepth > 0.0f) &&
                                 (water->config.shape != WATER_SHAPE_RADIAL &&
                                  water->config.shape != WATER_SHAPE_TERRAIN);
    if (needsSceneDepth)
        SceneTargets_RequestSoftDepthRegion((Rectangle){0, 0, screenRes.x, screenRes.y});
    const Texture2D depthTex = needsSceneDepth ? SceneTargets_GetDepthTexture() : (Texture2D){0};
    int hasDepth = (depthTex.id > 0) ? 1 : 0;
    if (s_waterLocHasDepthTex >= 0)
        SetShaderValue(shader, s_waterLocHasDepthTex, &hasDepth, SHADER_UNIFORM_INT);
    rlActiveTextureSlot(2);
    rlEnableTexture(hasDepth ? depthTex.id : defaultTexId);
    const Texture2D ssrTex = SSR_GetTexture();
    const float ssrOn = (SSR_IsActive() && ssrTex.id > 0) ? 1.0f : 0.0f;
    if (s_waterLocSsrEnabled >= 0)
        SetShaderValue(shader, s_waterLocSsrEnabled, &ssrOn, SHADER_UNIFORM_FLOAT);
    rlActiveTextureSlot(5);
    rlEnableTexture(ssrOn > 0.5f ? ssrTex.id : defaultTexId);

    rlActiveTextureSlot(0);
    rlDisableBackfaceCulling();
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ALPHA);

    DrawModel(water->waterModel, drawPos, 1.0f, WHITE);

    rlDrawRenderBatchActive();
    EndBlendMode();
    rlEnableDepthMask();
    rlEnableBackfaceCulling();

    rlActiveTextureSlot(8);
    rlDisableTexture();
    rlActiveTextureSlot(7);
    rlDisableTexture();
    rlActiveTextureSlot(6);
    rlDisableTexture();
    rlActiveTextureSlot(5);
    rlDisableTexture();
    rlActiveTextureSlot(2);
    rlDisableTexture();
    rlActiveTextureSlot(4);
    rlDisableTexture();
    rlActiveTextureSlot(3);
    rlDisableTexture();
    rlActiveTextureSlot(1);
    rlDisableTexture();
    rlActiveTextureSlot(0);
    EndShaderMode();
}

void MapProp_DrawWaterSurface(const MapWaterSurface *water, float time)
{
    MapProp_DrawWaterBed(water, time);
    MapProp_DrawWaterOverlay(water, time);
}

void MapProp_SetWaterInteractor(MapWaterSurface *water, Vector3 position, Vector3 velocity,
                                float radius, float submerged)
{
    if (!water || !water->ready)
        return;
    water->interactorPos = position;
    water->interactorVel = velocity;
    water->interactorRadius = radius;
    water->interactorSubmerged = submerged;
}

void MapProp_AddWaterRipple(MapWaterSurface *water, Vector3 position, float radius, float intensity)
{
    if (!water || !water->ready || !isfinite(position.x) || !isfinite(position.z) || !isfinite(intensity))
        return;

    const bool isStepEvent = (intensity > 0.0f && intensity <= 0.65f);
    if (isStepEvent && fabsf(water->lastTime - water->waveLastImpulseTime) < 0.12f)
        return;
    if (isStepEvent)
        water->waveLastImpulseTime = water->lastTime;
    const int idx = water->nextRipple;

    const float planarSpeedSq = water->interactorVel.x * water->interactorVel.x +
                                water->interactorVel.z * water->interactorVel.z;
    const bool footstep = isStepEvent && (planarSpeedSq > 0.04f);
    if (footstep)
    {
        const float planarSpeed = sqrtf(planarSpeedSq);
        const float side = (idx & 1) ? 1.0f : -1.0f;
        const float footOffset = fmaxf(0.12f, water->interactorRadius * 0.48f) * side / planarSpeed;
        position.x += -water->interactorVel.z * footOffset;
        position.z += water->interactorVel.x * footOffset;
    }
    const bool strongImpact = (!footstep && intensity >= 0.70f);
    water->ripples[idx].position = position;
    water->ripples[idx].spawnTime = water->lastTime;
    water->ripples[idx].maxRadius = footstep ? fminf(radius, 1.8f) : ((radius > 0.0f) ? radius : 6.0f);
    water->ripples[idx].amplitude = (intensity > 0.0f) ? intensity : 1.0f;
    water->ripples[idx].speed = footstep ? (2.25f + 0.16f * (float)(idx & 1))
                                         : (strongImpact ? 3.45f : 3.2f);
    water->ripples[idx].wavelength = footstep ? (0.42f + 0.05f * (float)(idx & 1))
                                              : (strongImpact ? 0.56f : 0.52f);
    water->ripples[idx].decay = footstep ? 2.15f : (strongImpact ? 1.25f : 1.65f);
    water->ripples[idx].active = true;
    water->nextRipple = (water->nextRipple + 1) % MAX_WATER_RIPPLES;

    if (!footstep && water->waterDepth && water->fluxL)
    {
        const int n = WATER_FIELD_SIZE;
        const float radX = (water->config.shape == WATER_SHAPE_TERRAIN) ? water->waveGridRadius : water->config.radiusX;
        const float radZ = (water->config.shape == WATER_SHAPE_TERRAIN) ? water->waveGridRadius : water->config.radiusZ;
        if (radX > 1e-4f && radZ > 1e-4f)
        {
            const Vector3 center = (water->config.shape == WATER_SHAPE_TERRAIN) ? water->waveGridCenter : water->config.center;
            const float dx = 2.0f * radX / (float)(n - 1);
            const float dz = 2.0f * radZ / (float)(n - 1);
            const float invRadX = 1.0f / radX;
            const float invRadZ = 1.0f / radZ;
            const float cellMin = fmaxf(dx * 0.95f, dz * 0.95f);
            const float sigma = fmaxf(cellMin, 0.55f);
            const float invTwoSigmaSq = 1.0f / (2.0f * sigma * sigma);
            const float impulse = fminf(1.8f, fmaxf(0.0f, intensity * 1.5f));
            const int cx = (int)roundf((position.x - center.x + radX) / dx);
            const int cz = (int)roundf((position.z - center.z + radZ) / dz);
            const int reachX = (int)ceilf(3.2f * sigma / dx);
            const int reachZ = (int)ceilf(3.2f * sigma / dz);
            const int minZ = (cz - reachZ > 1) ? (cz - reachZ) : 1;
            const int maxZ = (cz + reachZ < n - 2) ? (cz + reachZ) : (n - 2);
            const int minX = (cx - reachX > 1) ? (cx - reachX) : 1;
            const int maxX = (cx + reachX < n - 2) ? (cx + reachX) : (n - 2);
            const bool radialShape = (water->config.shape == WATER_SHAPE_RADIAL);

            if (water->waveNextField && water->waveNextField[0] < 0.0f)
                Water_RebuildBlockedMask(water);
            const float *restrict blockedMask = water->waveNextField;

            for (int z = minZ; z <= maxZ; z++)
            {
                const float wz = center.z - radZ + (float)z * dz;
                const float nz = (wz - center.z) * invRadZ;
                const float nz2 = nz * nz;
                const float absNz = fabsf(nz);
                const float dzPos = wz - position.z;
                const float dzPosSq = dzPos * dzPos;
                const int row = z * n;
                for (int x = minX; x <= maxX; x++)
                {
                    const int cellIdx = row + x;
                    if (blockedMask && blockedMask[cellIdx] > 0.5f)
                        continue;
                    const float wx = center.x - radX + (float)x * dx;
                    const float nx = (wx - center.x) * invRadX;
                    const float distMetric = radialShape ? (nx * nx + nz2) : fmaxf(fabsf(nx), absNz);
                    if (distMetric >= 0.95f)
                        continue;
                    const float dxPos = wx - position.x;
                    const float dist2 = dxPos * dxPos + dzPosSq;
                    const float q = dist2 * invTwoSigmaSq;
                    if (q > 4.5f)
                        continue;
                    const float falloff = expf(-q);

                    const float shock = impulse * 0.45f * falloff;
                    if (dxPos < 0.0f)
                        water->fluxL[cellIdx] += shock;
                    if (dxPos > 0.0f)
                        water->fluxR[cellIdx] += shock;
                    if (dzPos < 0.0f)
                        water->fluxT[cellIdx] += shock;
                    if (dzPos > 0.0f)
                        water->fluxB[cellIdx] += shock;

                    float waveSin, waveCosTmp;
                    Nature_FastSinCos(sqrtf(dist2) * 10.5f, &waveSin, &waveCosTmp);
                    const float waveRing = waveSin * 0.026f * impulse * falloff;
                    water->waterDepth[cellIdx] = fmaxf(0.01f, water->waterDepth[cellIdx] + waveRing);
                    if (water->waveVelocityField)
                        water->waveVelocityField[cellIdx] += impulse * falloff * (1.0f - q);
                }
            }
            if (water->waveStepRemainder < 0.0f)
                water->waveStepRemainder = 0.0f;
        }
    }
}

void MapProp_AddWaterObstacle(MapWaterSurface *water, Vector3 position, float radius, float strength)
{
    if (!water || !water->ready || water->obstacleCount >= MAX_WATER_OBSTACLES || !(radius > 0.0f))
        return;
    water->obstacles[water->obstacleCount++] = (Vector4){position.x, position.z, radius, strength};
    if (water->waveNextField)
        water->waveNextField[0] = -1.0f;
}

void MapProp_SetWaterObstacles(MapWaterSurface *water, const Vector4 *obstacles, int count)
{
    if (!water || !water->ready || count < 0 || count > MAX_WATER_OBSTACLES || (count > 0 && !obstacles))
        return;

    const size_t bytes = (size_t)count * sizeof(*obstacles);
    if (water->obstacleCount == count && (bytes == 0 || memcmp(water->obstacles, obstacles, bytes) == 0))
        return;

    if (bytes > 0)
        memmove(water->obstacles, obstacles, bytes);
    water->obstacleCount = count;
    if (water->waveNextField)
        water->waveNextField[0] = -1.0f;
}

static void Water_ShiftField(float *field, int n, int shiftX, int shiftZ, float defaultVal)
{
    if (!field || (shiftX == 0 && shiftZ == 0) || abs(shiftX) >= n || abs(shiftZ) >= n)
        return;

    const int offset = shiftZ * n + shiftX;
    const int src = offset > 0 ? offset : 0;
    const int dst = offset < 0 ? -offset : 0;
    memmove(field + dst, field + src, (size_t)(n * n - abs(offset)) * sizeof(*field));

    const int firstRow = shiftZ < 0 ? -shiftZ : 0;
    const int endRow = shiftZ > 0 ? n - shiftZ : n;
    const int exposedRow = shiftZ > 0 ? endRow : 0;
    const int exposedEnd = (exposedRow + abs(shiftZ)) * n;
    for (int i = exposedRow * n; i < exposedEnd; i++)
        field[i] = defaultVal;

    if (shiftX != 0)
    {
        const int edge = shiftX > 0 ? n - shiftX : 0;
        const int width = abs(shiftX);
        for (int z = firstRow; z < endRow; z++)
        {
            float *rowEdge = field + z * n + edge;
            for (int x = 0; x < width; x++)
                rowEdge[x] = defaultVal;
        }
    }
}

static bool Water_DrainPendingImpulses(MapWaterSurface *water)
{
    /* Impulses are solved directly by the unified global 128x128 2D SWE heightfield
     * (MapProp_UpdateGlobalWaterSWE). */
    (void)water;
    return false;
}

void MapProp_UpdateWaterSurface(MapWaterSurface *water, float dt)
{
    if (!water || !water->ready || !(dt > 0.0f) || !isfinite(dt))
        return;

    const bool impulseWoke = Water_DrainPendingImpulses(water);

    // Ocean patches and wave-field-disabled rivers use shader-driven waves, never CPU SWE
    if (water->config.disableWaveField || water->config.oceanMode >= 0.5f ||
        (water->config.shape == WATER_SHAPE_RECT &&
         (water->config.radiusX > 80.0f || water->config.radiusZ > 80.0f)))
        return;

    const int n = WATER_FIELD_SIZE;
    const int cellCount = n * n;

    // 1. Seamlessly shift wave grid to track player on large terrain water maps
    bool hydroStrip = false;
    int hydroShiftX = 0, hydroShiftZ = 0;
    if (water->config.shape == WATER_SHAPE_TERRAIN && water->waterDepth)
    {
        const float dx = 2.0f * water->waveGridRadius / (float)(n - 1);
        const float invDx = 1.0f / dx;

        if (water->waveGridCenter.x == 0.0f && water->waveGridCenter.z == 0.0f)
        {
            water->waveGridCenter = water->interactorPos;
            water->config.center = water->waveGridCenter;
            water->hydroNeedsFullRefresh = true;
            if (water->waveNextField)
                water->waveNextField[0] = -1.0f;
        }

        if ((water->interactorPos.x != 0.0f || water->interactorPos.z != 0.0f) &&
            isfinite(water->interactorPos.x) && isfinite(water->interactorPos.z))
        {
            const int shiftX = (int)roundf((water->interactorPos.x - water->waveGridCenter.x) * invDx);
            const int shiftZ = (int)roundf((water->interactorPos.z - water->waveGridCenter.z) * invDx);

            if (shiftX != 0 || shiftZ != 0)
            {
                const float baseDepth = (water->config.maxDepth > 0.05f) ? water->config.maxDepth : 0.85f;
                if (abs(shiftX) >= n || abs(shiftZ) >= n)
                {
                    for (int idx = 0; idx < cellCount; idx++)
                    {
                        water->bedHeight[idx] = -baseDepth;
                        water->waterDepth[idx] = baseDepth;
                    }
                    memset(water->smoothEta, 0, (size_t)cellCount * sizeof(float));
                    memset(water->fluxL, 0, (size_t)cellCount * sizeof(float));
                    memset(water->fluxR, 0, (size_t)cellCount * sizeof(float));
                    memset(water->fluxT, 0, (size_t)cellCount * sizeof(float));
                    memset(water->fluxB, 0, (size_t)cellCount * sizeof(float));
                    memset(water->velU, 0, (size_t)cellCount * sizeof(float));
                    memset(water->velV, 0, (size_t)cellCount * sizeof(float));
                    if (water->waveHeightField)
                        memset(water->waveHeightField, 0, (size_t)cellCount * sizeof(float));
                    if (water->waveVelocityField)
                        memset(water->waveVelocityField, 0, (size_t)cellCount * sizeof(float));
                    if (water->wavePixels)
                    {
                        Water_FillNeutralWavePixels(water->wavePixels, cellCount);
                        water->waveUploadedTextureId = 0;
                    }
                    water->waveStepRemainder = -1.0f;
                    water->hydroNeedsFullRefresh = true;
                }
                else
                {
                    hydroStrip = true;
                    hydroShiftX = shiftX;
                    hydroShiftZ = shiftZ;
                    Water_ShiftField(water->waterDepth, n, shiftX, shiftZ, baseDepth);
                    Water_ShiftField(water->bedHeight, n, shiftX, shiftZ, -baseDepth);
                    if (water->eqDepth)
                        Water_ShiftField(water->eqDepth, n, shiftX, shiftZ, 0.0f);
                    Water_ShiftField(water->smoothEta, n, shiftX, shiftZ, 0.0f);
                    Water_ShiftField(water->fluxL, n, shiftX, shiftZ, 0.0f);
                    Water_ShiftField(water->fluxR, n, shiftX, shiftZ, 0.0f);
                    Water_ShiftField(water->fluxT, n, shiftX, shiftZ, 0.0f);
                    Water_ShiftField(water->fluxB, n, shiftX, shiftZ, 0.0f);
                    Water_ShiftField(water->velU, n, shiftX, shiftZ, 0.0f);
                    Water_ShiftField(water->velV, n, shiftX, shiftZ, 0.0f);
                    if (water->waveHeightField)
                        Water_ShiftField(water->waveHeightField, n, shiftX, shiftZ, 0.0f);
                    if (water->waveVelocityField)
                        Water_ShiftField(water->waveVelocityField, n, shiftX, shiftZ, 0.0f);
                }
                water->waveGridCenter.x += (float)shiftX * dx;
                water->waveGridCenter.z += (float)shiftZ * dx;
                water->config.center = water->waveGridCenter;
                if (water->waveNextField)
                    water->waveNextField[0] = -1.0f;
            }
        }
    }

    // 1b. Re-sample the DEM bed + steady river depth for cells that scrolled into the window
    if (water->hydrologyReady && water->config.shape == WATER_SHAPE_TERRAIN &&
        (water->waveGridCenter.x != 0.0f || water->waveGridCenter.z != 0.0f))
    {
        if (water->hydroNeedsFullRefresh)
        {
            Water_TerrainRefreshCells(water, 0, n, 0, n, true);
            Water_TerrainRecountWater(water);
            water->hydroNeedsFullRefresh = false;
            water->waveStepRemainder = 0.0f;
        }
        else if (hydroStrip)
        {
            if (hydroShiftX > 0)
                Water_TerrainRefreshCells(water, n - hydroShiftX, n, 0, n, true);
            else if (hydroShiftX < 0)
                Water_TerrainRefreshCells(water, 0, -hydroShiftX, 0, n, true);
            if (hydroShiftZ > 0)
                Water_TerrainRefreshCells(water, 0, n, n - hydroShiftZ, n, true);
            else if (hydroShiftZ < 0)
                Water_TerrainRefreshCells(water, 0, n, 0, -hydroShiftZ, true);
            Water_TerrainRecountWater(water);
            if (water->waveStepRemainder < 0.0f)
                water->waveStepRemainder = 0.0f;
        }
    }

    // 2. Continuous interactor physics & momentum drag
    const float radX = (water->config.shape == WATER_SHAPE_TERRAIN) ? water->waveGridRadius : water->config.radiusX;
    const float radZ = (water->config.shape == WATER_SHAPE_TERRAIN) ? water->waveGridRadius : water->config.radiusZ;
    if (!(radX > 1e-4f) || !(radZ > 1e-4f))
        return;

    const Vector3 center = (water->config.shape == WATER_SHAPE_TERRAIN) ? water->waveGridCenter : water->config.center;
    const float dx = 2.0f * radX / (float)(n - 1);
    const float dz = 2.0f * radZ / (float)(n - 1);
    const float flowU = water->config.flowVelocity.x;
    const float flowV = water->config.flowVelocity.y;
    const bool hasStreamFlow = ((flowU * flowU + flowV * flowV) > 0.0001f);
    const bool interactorActive = (water->interactorSubmerged > 0.01f);
    bool interactorDisturbing = false;

    if (interactorActive && water->waterDepth && water->fluxL && water->fluxR && water->fluxT && water->fluxB)
    {
        const bool hadPrev = water->hasInteractorPrev;
        const Vector3 prevPos = hadPrev ? water->interactorPrevPos : water->interactorPos;
        const float moveDx = hadPrev ? (water->interactorPos.x - prevPos.x) : (water->interactorVel.x * dt);
        const float moveDz = hadPrev ? (water->interactorPos.z - prevPos.z) : (water->interactorVel.z * dt);
        water->interactorPrevPos = water->interactorPos;
        water->hasInteractorPrev = true;

        const float dragLenSq = moveDx * moveDx + moveDz * moveDz;
        if (!hadPrev || (dragLenSq > 0.000025f && isfinite(dragLenSq)))
            interactorDisturbing = true;
        if (dragLenSq > 0.000025f && isfinite(dragLenSq))
        {
            const float dragLen = sqrtf(dragLenSq);
            const float invDragLen = 1.0f / dragLen;
            const float dirX = moveDx * invDragLen;
            const float dirZ = moveDz * invDragLen;
            const float dragStrength = fminf(1.0f, dragLen * 3.5f + 0.15f) * fminf(1.0f, water->interactorSubmerged);
            const float brushRad = fmaxf(0.8f, water->interactorRadius * 2.0f);
            const float brushRadSq = brushRad * brushRad;
            const int rCells = (int)ceilf(brushRad / dx);
            const float invRSq = 1.0f / brushRadSq;

            int subSteps = (int)ceilf(dragLen / fmaxf(dx * 0.55f, 0.08f));
            if (subSteps < 1)
                subSteps = 1;
            if (subSteps > 8)
                subSteps = 8;
            const float invSubSteps = 1.0f / (float)subSteps;

            for (int stepIdx = 0; stepIdx < subSteps; stepIdx++)
            {
                const float frac = (float)(stepIdx + 1) * invSubSteps;
                const float sampleX = prevPos.x + moveDx * frac;
                const float sampleZ = prevPos.z + moveDz * frac;
                const int ci = (int)roundf((sampleX - center.x + radX) / dx);
                const int cj = (int)roundf((sampleZ - center.z + radZ) / dz);

                for (int dj = -rCells; dj <= rCells; dj++)
                {
                    const int nj = cj + dj;
                    if (nj < 1 || nj >= n - 1)
                        continue;
                    const float dzOffset = (float)dj * dz;
                    const float dzSq = dzOffset * dzOffset;
                    if (dzSq > brushRadSq)
                        continue;
                    const int row = nj * n;
                    for (int di = -rCells; di <= rCells; di++)
                    {
                        const int ni = ci + di;
                        if (ni < 1 || ni >= n - 1)
                            continue;
                        const float dxOffset = (float)di * dx;
                        const float distSq = dxOffset * dxOffset + dzSq;
                        if (distSq > brushRadSq)
                            continue;

                        const int idx = row + ni;
                        if (water->waterDepth[idx] > 0.02f)
                        {
                            const float falloff = expf(-distSq * invRSq * 2.5f) * dragStrength * invSubSteps;
                            const float push = 0.06f * falloff;
                            if (dirX > 0.0f)
                                water->fluxR[idx] += push * dirX;
                            else
                                water->fluxL[idx] += push * (-dirX);

                            if (dirZ > 0.0f)
                                water->fluxB[idx] += push * dirZ;
                            else
                                water->fluxT[idx] += push * (-dirZ);
                        }
                    }
                }
            }
        }
    }
    else
    {
        water->hasInteractorPrev = false;
    }

    const float motionSpeedSq = water->interactorVel.x * water->interactorVel.x +
                                water->interactorVel.z * water->interactorVel.z;
    if (interactorActive && motionSpeedSq > 0.0484f)
    {
        interactorDisturbing = true;
        water->waveFootstepTimer += dt;
        if (water->waveFootstepTimer >= 0.20f)
        {
            water->waveFootstepTimer -= 0.20f;
            MapProp_AddWaterRipple(water, water->interactorPos, 2.2f, 0.65f);
        }
    }
    else
    {
        water->waveFootstepTimer = 0.0f;
    }

    // 2b. P4.2 Martial-arts MotionFields -> Water SWE coupling (coarse 6x6 overlap probe, zero cost when idle)
    bool motionWaterActive = false;
    if (water->waterDepth && water->velU && water->velV)
    {
        Vector3 mLo = {0}, mHi = {0};
        if (MotionFields_GetAnchoredBounds(MOTION_RECEIVER_WATER | MOTION_RECEIVER_FOLIAGE, &mLo, &mHi))
        {
            const float halfX = (water->config.shape == WATER_SHAPE_TERRAIN) ? water->waveGridRadius : water->config.radiusX;
            const float halfZ = (water->config.shape == WATER_SHAPE_TERRAIN) ? water->waveGridRadius : water->config.radiusZ;
            const Vector3 center = (water->config.shape == WATER_SHAPE_TERRAIN) ? water->waveGridCenter : water->config.center;
            const float gMinX = center.x - halfX, gMaxX = center.x + halfX;
            const float gMinZ = center.z - halfZ, gMaxZ = center.z + halfZ;
            const float oMinX = fmaxf(gMinX, mLo.x), oMaxX = fminf(gMaxX, mHi.x);
            const float oMinZ = fmaxf(gMinZ, mLo.z), oMaxZ = fminf(gMaxZ, mHi.z);
            if (oMaxX > oMinX && oMaxZ > oMinZ &&
                mLo.y <= center.y + 4.5f && mHi.y >= center.y - 4.5f &&
                halfX > 0.05f && halfZ > 0.05f)
            {
                const BodyPhysicalProperties waterBody = {.massKg = 1.0f, .immersionFraction = 1.0f};
                const ReceiverConstraints waterConstraints = {.mode = RECEIVER_FREE, .permittedAxes = {1, 1, 1}};
                const float inv2HalfX = 1.0f / (2.0f * halfX);
                const float inv2HalfZ = 1.0f / (2.0f * halfZ);
                float peakMagSq = 0.0f;
                Vector3 peakPos = {0};
                const int kProbes = 6;
                for (int pz = 0; pz < kProbes; pz++)
                {
                    const float wz = oMinZ + (oMaxZ - oMinZ) * (((float)pz + 0.5f) / (float)kProbes);
                    int cz = (int)((wz - gMinZ) * inv2HalfZ * (float)(n - 1) + 0.5f);
                    if (cz < 1 || cz >= n - 1) continue;
                    for (int px = 0; px < kProbes; px++)
                    {
                        const float wx = oMinX + (oMaxX - oMinX) * (((float)px + 0.5f) / (float)kProbes);
                        int cx = (int)((wx - gMinX) * inv2HalfX * (float)(n - 1) + 0.5f);
                        if (cx < 1 || cx >= n - 1) continue;
                        const int idx = cz * n + cx;
                        if (water->waterDepth[idx] <= 0.02f) continue;

                        const Vector3 probePos = {wx, center.y, wz};
                        const MediumProperties med = {
                            .densityKgM3 = 1.225f,
                            .velocityMps = Wind_EvaluateBackgroundVelocity(probePos, (float)TimeFX_Elapsed())
                        };
                        FieldSample sample = {0};
                        MotionFields_SampleBody(probePos, (Vector3){0}, &waterBody, &med, &waterConstraints,
                                                dt, MOTION_RECEIVER_WATER | MOTION_RECEIVER_FOLIAGE, NULL, &sample);
                        const float ax = sample.accelerationMps2.x + sample.forceNewtons.x;
                        const float ay = sample.accelerationMps2.y + sample.forceNewtons.y;
                        const float az = sample.accelerationMps2.z + sample.forceNewtons.z;
                        const float airX = sample.mediumWeight > 0.0f ? (sample.mediumVelocityMps.x - med.velocityMps.x) : 0.0f;
                        const float airZ = sample.mediumWeight > 0.0f ? (sample.mediumVelocityMps.z - med.velocityMps.z) : 0.0f;
                        const float pushX = ax * 0.08f + airX * 0.12f;
                        const float pushZ = az * 0.08f + airZ * 0.12f;
                        const float magSq = pushX * pushX + pushZ * pushZ + ay * ay * 0.0064f;
                        if (!isfinite(magSq) || magSq < 1e-4f) continue;

                        motionWaterActive = true;
                        const float dvx = fmaxf(-1.2f, fminf(1.2f, pushX * dt * 4.0f));
                        const float dvz = fmaxf(-1.2f, fminf(1.2f, pushZ * dt * 4.0f));
                        const float dh = fmaxf(-0.04f, fminf(0.04f, (ay * 0.008f - sqrtf(magSq) * 0.012f) * dt * 6.0f));
                        water->velU[idx] = fmaxf(-3.5f, fminf(3.5f, water->velU[idx] + dvx));
                        water->velV[idx] = fmaxf(-3.5f, fminf(3.5f, water->velV[idx] + dvz));
                        water->waterDepth[idx] = fmaxf(0.01f, water->waterDepth[idx] + dh);
                        if (magSq > peakMagSq)
                        {
                            peakMagSq = magSq;
                            peakPos = probePos;
                        }
                    }
                }
                if (peakMagSq > 0.25f)
                {
                    static double s_lastMotionRippleTime = -10.0;
                    const double nowSim = TimeFX_Elapsed();
                    if (nowSim - s_lastMotionRippleTime >= 0.25)
                    {
                        s_lastMotionRippleTime = nowSim;
                        MapProp_AddWaterRipple(water, peakPos, 3.0f, fminf(1.0f, sqrtf(peakMagSq) * 0.35f));
                    }
                }
            }
        }
    }

    // 3. Saint-Venant Shallow Water Equations (SWE) Virtual Pipe Solver
    if (!water->waveFieldTex.id || !water->waterDepth || !water->fluxL)
        return;

    const GfxQuality quality = GfxQuality_Get();
    const float step = (quality >= GFX_HIGH) ? (1.0f / 60.0f)
                                             : (quality == GFX_MED ? (1.0f / 45.0f) : (1.0f / 30.0f));
    const float maxAccum = (quality >= GFX_HIGH) ? (3.0f * step)
                                                 : (quality == GFX_MED ? (2.0f * step) : (1.5f * step));
    const float cellArea = dx * dz;
    const float invCellArea = step / cellArea;

    // Isotropic virtual-pipe factors with explicit CFL stability cap (prevents checkerboard blow-up on small ponds)
    const float avgD = 0.5f * (dx + dz);
    float pipeFactorX = (step * 9.81f / avgD) * (dz / dx);
    float pipeFactorZ = (step * 9.81f / avgD) * (dx / dz);
    const float cflNumber = (pipeFactorX + pipeFactorZ) * invCellArea;
    if (cflNumber > 0.45f)
    {
        const float cflScale = 0.45f / cflNumber;
        pipeFactorX *= cflScale;
        pipeFactorZ *= cflScale;
    }

    const float dampBase = 0.994f;
    const float invNMinus1 = 2.0f / (float)(n - 1);
    const bool radialShape = (water->config.shape == WATER_SHAPE_RADIAL);
    const float baseDepth = (water->config.maxDepth > 0.05f) ? water->config.maxDepth : 0.85f;

    const bool hydro = water->hydrologyReady && water->eqDepth && water->flowPixels &&
                       (water->waveGridCenter.x != 0.0f || water->waveGridCenter.z != 0.0f);
    const float rainVis = MapProp_GetRain();
    const float runoff = MapProp_GetRunoff();
    const float rainAdd = rainVis * WATER_RAIN_GAIN_MPS * step;
    const float infilStep = WATER_INFIL_MPS * (1.0f - 0.75f * MapProp_GetWetness()) * step;
    const float stormLift = Water_StormLift();
    const float stepFric = step * 9.81f * water->manning * water->manning;
    const bool hydroActive = hydro && (rainVis > 0.01f || runoff > 0.01f);
    if (hydro && !water->windowHasWater && !hydroActive)
    {
        water->waveStepRemainder = -1.0f;
        return;
    }

    if (interactorDisturbing || hydroActive || motionWaterActive || impulseWoke)
    {
        if (water->waveStepRemainder < 0.0f)
            water->waveStepRemainder = 0.0f;
    }

    if (water->waveStepRemainder < 0.0f)
        return;

    if (water->waveNextField && water->waveNextField[0] < 0.0f)
        Water_RebuildBlockedMask(water);

    const float *restrict blockedMask = water->waveNextField;
    const float *restrict bedHeight = water->bedHeight;
    const float *restrict eqDepth = water->eqDepth;
    float *restrict waterDepth = water->waterDepth;
    float *restrict fluxL = water->fluxL;
    float *restrict fluxR = water->fluxR;
    float *restrict fluxT = water->fluxT;
    float *restrict fluxB = water->fluxB;
    float *restrict velU = water->velU;
    float *restrict velV = water->velV;

    water->waveStepRemainder = fminf(water->waveStepRemainder + dt, maxAccum);
    float maxEnergy = 0.0f;

    while (water->waveStepRemainder >= step)
    {
        water->waveStepRemainder -= step;
        maxEnergy = 0.0f;
        const bool isFinalSubstep = (water->waveStepRemainder < step);

        // Merged Pass 1+2: Virtual Pipe Flux Update + inline shoreline/obstacle mask zeroing
        if (!hydro)
        {
            float *restrict surfaceEta = water->smoothEta;
            for (int idx = 0; idx < cellCount; idx++)
                surfaceEta[idx] = bedHeight[idx] + waterDepth[idx];

            for (int j = 0; j < n; j++)
            {
                const int row = j * n;
                const bool atBottom = (j == n - 1);
                for (int i = 0; i < n; i++)
                {
                    const int idx = row + i;
                    const float h0 = waterDepth[idx];
                    if (h0 <= 0.0002f || (blockedMask && blockedMask[idx] > 0.5f))
                    {
                        fluxL[idx] = 0.0f;
                        fluxR[idx] = 0.0f;
                        fluxT[idx] = 0.0f;
                        fluxB[idx] = 0.0f;
                        velU[idx] = 0.0f;
                        velV[idx] = 0.0f;
                        continue;
                    }

                    const float eta0 = surfaceEta[idx];
                    float fL = (i > 0) ? (fluxL[idx] * dampBase + pipeFactorX * (eta0 - surfaceEta[idx - 1])) : 0.0f;
                    float fR = (i < n - 1) ? (fluxR[idx] * dampBase + pipeFactorX * (eta0 - surfaceEta[idx + 1])) : 0.0f;
                    float fT = (j > 0) ? (fluxT[idx] * dampBase + pipeFactorZ * (eta0 - surfaceEta[idx - n])) : 0.0f;
                    float fB = (!atBottom)
                                   ? (fluxB[idx] * dampBase + pipeFactorZ * (eta0 - surfaceEta[idx + n]))
                                   : ((hasStreamFlow && flowV > 0.0f) ? (h0 * 0.40f) : 0.0f);

                    if (fL < 0.0f)
                        fL = 0.0f;
                    if (fR < 0.0f)
                        fR = 0.0f;
                    if (fT < 0.0f)
                        fT = 0.0f;
                    if (fB < 0.0f)
                        fB = 0.0f;

                    const float sumOut = fL + fR + fT + fB;
                    if (sumOut * step > h0 * cellArea && sumOut > 1e-6f)
                    {
                        const float K = (h0 * cellArea) / (sumOut * step);
                        fL *= K;
                        fR *= K;
                        fT *= K;
                        fB *= K;
                    }
                    fluxL[idx] = fL;
                    fluxR[idx] = fR;
                    fluxT[idx] = fT;
                    fluxB[idx] = fB;
                }
            }
        }
        else
        {
            for (int j = 0; j < n; j++)
            {
                const int row = j * n;
                for (int i = 0; i < n; i++)
                {
                    const int idx = row + i;
                    const float h0 = waterDepth[idx];
                    if (h0 <= 0.0002f || (blockedMask && blockedMask[idx] > 0.5f))
                    {
                        fluxL[idx] = 0.0f;
                        fluxR[idx] = 0.0f;
                        fluxT[idx] = 0.0f;
                        fluxB[idx] = 0.0f;
                        velU[idx] = 0.0f;
                        velV[idx] = 0.0f;
                        continue;
                    }

                    const float u0 = velU[idx], v0 = velV[idx];
                    const float spSq = u0 * u0 + v0 * v0;
                    float damping = 0.998f;
                    if (spSq > 1e-6f)
                    {
                        const float hh = fmaxf(h0, 0.02f);
                        damping = 0.998f / (1.0f + stepFric * sqrtf(spSq) / (hh * sqrtf(hh)));
                    }

                    float fL = (i > 0) ? (fluxL[idx] * damping + pipeFactorX * Water_DeltaEtaHydro(bedHeight, waterDepth, eqDepth, idx, idx - 1)) : 0.0f;
                    float fR = (i < n - 1) ? (fluxR[idx] * damping + pipeFactorX * Water_DeltaEtaHydro(bedHeight, waterDepth, eqDepth, idx, idx + 1)) : 0.0f;
                    float fT = (j > 0) ? (fluxT[idx] * damping + pipeFactorZ * Water_DeltaEtaHydro(bedHeight, waterDepth, eqDepth, idx, idx - n)) : 0.0f;
                    float fB = (j < n - 1) ? (fluxB[idx] * damping + pipeFactorZ * Water_DeltaEtaHydro(bedHeight, waterDepth, eqDepth, idx, idx + n)) : 0.0f;

                    if (fL < 0.0f)
                        fL = 0.0f;
                    if (fR < 0.0f)
                        fR = 0.0f;
                    if (fT < 0.0f)
                        fT = 0.0f;
                    if (fB < 0.0f)
                        fB = 0.0f;

                    const float sumOut = fL + fR + fT + fB;
                    if (sumOut * step > h0 * cellArea && sumOut > 1e-6f)
                    {
                        const float K = (h0 * cellArea) / (sumOut * step);
                        fL *= K;
                        fR *= K;
                        fT *= K;
                        fB *= K;
                    }
                    fluxL[idx] = fL;
                    fluxR[idx] = fR;
                    fluxT[idx] = fT;
                    fluxB[idx] = fB;
                }
            }
        }

        // Pass 3: Depth & Velocity Integration
        const float inv2Dx = 0.5f / dx;
        for (int j = 0; j < n; j++)
        {
            const int row = j * n;
            const float nzm = (float)j * invNMinus1 - 1.0f;
            const float absNzm = fabsf(nzm);
            for (int i = 0; i < n; i++)
            {
                const int idx = row + i;
                const float inL = (i > 0) ? fluxR[idx - 1] : 0.0f;
                const float inR = (i < n - 1) ? fluxL[idx + 1] : 0.0f;
                const float inT = (j > 0) ? fluxB[idx - n] : 0.0f;
                const float inB = (j < n - 1) ? fluxT[idx + n] : 0.0f;

                const float netRate = (inL + inR + inT + inB) -
                                      (fluxL[idx] + fluxR[idx] + fluxT[idx] + fluxB[idx]);
                const float hPrev = waterDepth[idx];
                float hNew = hPrev + netRate * invCellArea;
                if (hNew < 0.0f)
                    hNew = 0.0f;

                if (hydro)
                {
                    const float nxm = (float)i * invNMinus1 - 1.0f;
                    float edge = (fmaxf(fabsf(nxm), absNzm) - 0.70f) * (1.0f / 0.24f);
                    edge = (edge > 0.0f) ? ((edge < 1.0f) ? edge : 1.0f) : 0.0f;
                    const float eq = eqDepth[idx];
                    if (eq > 0.0f)
                    {
                        float k = step * (0.35f + 5.0f * edge);
                        if (k > 1.0f)
                            k = 1.0f;
                        hNew += (eq + stormLift - hNew) * k;
                    }
                    else
                    {
                        hNew -= fminf(hNew, infilStep);
                        if (edge > 0.0f)
                            hNew *= 1.0f - fminf(1.0f, step * 4.0f * edge);
                        hNew += rainAdd;
                    }
                }
                waterDepth[idx] = hNew;

                if (hNew > 0.008f)
                {
                    const float invDenom = inv2Dx / fmaxf(0.04f, 0.5f * (hPrev + hNew));
                    float u = (inL - fluxL[idx] + fluxR[idx] - inR) * invDenom;
                    float v = (inT - fluxT[idx] + fluxB[idx] - inB) * invDenom;
                    u = (u > 3.5f) ? 3.5f : ((u < -3.5f) ? -3.5f : u);
                    v = (v > 3.5f) ? 3.5f : ((v < -3.5f) ? -3.5f : v);
                    velU[idx] = velU[idx] * 0.65f + u * 0.35f;
                    velV[idx] = velV[idx] * 0.65f + v * 0.35f;
                }
                else
                {
                    velU[idx] *= 0.5f;
                    velV[idx] *= 0.5f;
                }

                const float cellEnergy = fabsf(hNew - hPrev) + fabsf(velU[idx]) + fabsf(velV[idx]);
                if (cellEnergy > maxEnergy)
                    maxEnergy = cellEnergy;
            }
        }

        // Pass 3b: Semi-Lagrangian persistent foam advection & breaking-crest agitation (Thuy-Anh solve() L229-233)
        // Reuses water->waveVelocityField as persistent foam and water->smoothEta as scratch buffer (zero extra RAM).
        if (water->waveVelocityField && water->smoothEta)
        {
            float *restrict foamSrc = water->waveVelocityField;
            float *restrict foamDst = water->smoothEta;
            const float foamDecay = 1.0f - step * 0.78f;
            const float foamSub = 0.067f * step;
            const float invDxStep = step / fmaxf(dx, 1e-4f);
            const float invDzStep = step / fmaxf(dz, 1e-4f);
            for (int j = 0; j < n; j++)
            {
                const int row = j * n;
                const int rowT = (j > 0 ? j - 1 : 0) * n;
                const int rowB = (j < n - 1 ? j + 1 : n - 1) * n;
                for (int i = 0; i < n; i++)
                {
                    const int idx = row + i;
                    if (blockedMask && blockedMask[idx] > 0.5f)
                    {
                        foamDst[idx] = 0.0f;
                        continue;
                    }
                    const int idxL = row + (i > 0 ? i - 1 : 0);
                    const int idxR = row + (i < n - 1 ? i + 1 : n - 1);
                    float dX = (waterDepth[idxL] - waterDepth[idxR]) * 1.8f - velU[idx] * invDxStep;
                    float dZ = (waterDepth[rowT + i] - waterDepth[rowB + i]) * 1.8f - velV[idx] * invDzStep;
                    dX = fmaxf(-0.35f, fminf(0.35f, dX));
                    dZ = fmaxf(-0.35f, fminf(0.35f, dZ));
                    float sx = fmaxf(0.0f, fminf((float)(n - 1), (float)i + dX));
                    float sz = fmaxf(0.0f, fminf((float)(n - 1), (float)j + dZ));
                    int x0 = (int)sx;
                    int z0 = (int)sz;
                    int x1 = (x0 + 1 < n) ? (x0 + 1) : (n - 1);
                    int z1 = (z0 + 1 < n) ? (z0 + 1) : (n - 1);
                    float fx = sx - (float)x0;
                    float fz = sz - (float)z0;
                    float f00 = foamSrc[z0 * n + x0];
                    float f10 = foamSrc[z0 * n + x1];
                    float f01 = foamSrc[z1 * n + x0];
                    float f11 = foamSrc[z1 * n + x1];
                    float fAdv = (f00 + (f10 - f00) * fx) * (1.0f - fz) + (f01 + (f11 - f01) * fx) * fz;
                    float fNew = fAdv * foamDecay - foamSub;
                    if (fNew < 0.0f)
                        fNew = 0.0f;
                    const float spd = sqrtf(velU[idx] * velU[idx] + velV[idx] * velV[idx]);
                    if (spd > 0.30f)
                    {
                        float tSpd = fminf(1.0f, (spd - 0.30f) * (1.0f / 1.30f));
                        fNew += (tSpd * tSpd * (3.0f - 2.0f * tSpd)) * step * 0.39f;
                    }
                    if (fNew > 1.0f)
                        fNew = 1.0f;
                    foamDst[idx] = fNew;
                    if (fNew * 0.05f > maxEnergy)
                        maxEnergy = fNew * 0.05f;
                }
            }
            memcpy(foamSrc, foamDst, (size_t)cellCount * sizeof(float));
        }

        // Pass 4: Encode normal/displacement/foam texture on final substep only
        if (isFinalSubstep)
        {
            const float inv2Dx = 1.0f / (2.0f * dx);
            const float inv2Dz = 1.0f / (2.0f * dz);
            const float inv4Dx = 1.0f / (4.0f * dx);
            const float inv4Dz = 1.0f / (4.0f * dz);
            unsigned char *restrict wavePixels = water->wavePixels;
            unsigned char *restrict flowPixels = water->flowPixels;
            float *restrict smoothEta = water->smoothEta;
            float *restrict waveHeightField = water->waveHeightField;

            // Precompute disturbance eta into waveHeightField in hydro mode (avoids 5x redundant work per cell)
            if (hydro && waveHeightField)
            {
                for (int idx = 0; idx < cellCount; idx++)
                {
                    const float hq = waterDepth[idx];
                    const float eq = eqDepth[idx];
                    waveHeightField[idx] = (hq > 0.008f) ? (hq - ((eq > 0.0f) ? (eq + stormLift) : 0.0f)) : 0.0f;
                }
            }

            for (int j = 0; j < n; j++)
            {
                const int row = j * n;
                const int rowT = (j > 0 ? j - 1 : 0) * n;
                const int rowB = (j < n - 1 ? j + 1 : n - 1) * n;
                const int rowT2 = (j > 1 ? j - 2 : 0) * n;
                const int rowB2 = (j < n - 2 ? j + 2 : n - 1) * n;
                const float nzMetric = (float)j * invNMinus1 - 1.0f;
                const float nzMetricSq = nzMetric * nzMetric;
                const float absNzMetric = fabsf(nzMetric);

                for (int i = 0; i < n; i++)
                {
                    const int idx = row + i;
                    const float b0 = bedHeight[idx], h0 = waterDepth[idx];
                    const int idxL = row + (i > 0 ? i - 1 : 0);
                    const int idxR = row + (i < n - 1 ? i + 1 : n - 1);
                    const int idxT = rowT + i;
                    const int idxB = rowB + i;

                    float eta0, etaL, etaR, etaT, etaB;
                    if (hydro)
                    {
                        if (waveHeightField)
                        {
                            eta0 = waveHeightField[idx];
                            etaL = waveHeightField[idxL];
                            etaR = waveHeightField[idxR];
                            etaT = waveHeightField[idxT];
                            etaB = waveHeightField[idxB];
                        }
                        else
                        {
                            const int ids[5] = {idx, idxL, idxR, idxT, idxB};
                            float dv[5];
                            for (int q = 0; q < 5; q++)
                            {
                                const float hq = waterDepth[ids[q]];
                                const float eq = eqDepth[ids[q]];
                                dv[q] = (hq > 0.008f) ? (hq - ((eq > 0.0f) ? (eq + stormLift) : 0.0f)) : 0.0f;
                            }
                            eta0 = dv[0];
                            etaL = dv[1];
                            etaR = dv[2];
                            etaT = dv[3];
                            etaB = dv[4];
                        }
                    }
                    else
                    {
                        eta0 = (h0 > 0.006f) ? (b0 + h0) : (b0 - 0.025f);
                        etaL = (waterDepth[idxL] > 0.008f) ? (bedHeight[idxL] + waterDepth[idxL]) : eta0;
                        etaR = (waterDepth[idxR] > 0.008f) ? (bedHeight[idxR] + waterDepth[idxR]) : eta0;
                        etaT = (waterDepth[idxT] > 0.008f) ? (bedHeight[idxT] + waterDepth[idxT]) : eta0;
                        etaB = (waterDepth[idxB] > 0.008f) ? (bedHeight[idxB] + waterDepth[idxB]) : eta0;
                    }

                    const float sEta = eta0 * 0.5f + 0.125f * (etaL + etaR + etaT + etaB);
                    smoothEta[idx] = sEta;
                    if (waveHeightField)
                        waveHeightField[idx] = hydro ? 0.0f : (sEta - (b0 + h0));

                    float nx = -(etaR - etaL) * inv2Dx;
                    float nz = -(etaB - etaT) * inv2Dz;
                    nx = (nx > 1.2f) ? 1.2f : ((nx < -1.2f) ? -1.2f : nx);
                    nz = (nz > 1.2f) ? 1.2f : ((nz < -1.2f) ? -1.2f : nz);

                    const float u = velU[idx], v = velV[idx];
                    const float speedSq = u * u + v * v;
                    const float slopeSq = nx * nx + nz * nz;
                    float foam = hydro
                                     ? ((slopeSq - 0.06f) * 3.0f + (speedSq - 2.25f) * 0.25f)
                                     : ((slopeSq - 0.03f) * 2.5f + (speedSq - 0.25f) * 0.35f);
                    if (water->waveVelocityField && water->waveVelocityField[idx] > foam)
                        foam = water->waveVelocityField[idx];
                    foam = (foam > 0.0f) ? ((foam < 1.0f) ? foam : 1.0f) : 0.0f;

                    const float nxMetric = (float)i * invNMinus1 - 1.0f;
                    const float bndMetric = radialShape ? (nxMetric * nxMetric + nzMetricSq) : fmaxf(fabsf(nxMetric), absNzMetric);
                    if (bndMetric >= 0.91f)
                    {
                        nx = 0.0f;
                        nz = 0.0f;
                        foam = 0.0f;
                    }

                    const int p4 = idx * 4;
                    float dispRef = baseDepth;
                    if (hydro)
                    {
                        const float eqBase = eqDepth[idx];
                        dispRef = (eqBase > 0.0f) ? (eqBase + stormLift) : 0.0f;
                    }
                    float disp = (h0 > 0.005f) ? (h0 - dispRef) : 0.0f;
                    if (hydro)
                    {
                        const float ad = fabsf(disp) - 0.012f;
                        disp = (ad > 0.0f) ? copysignf(ad, disp) : 0.0f;
                    }
                    wavePixels[p4 + 0] = Water_EncodeUnorm8(0.5f + nx * 0.45f);
                    wavePixels[p4 + 1] = Water_EncodeUnorm8(0.5f + nz * 0.45f);
                    wavePixels[p4 + 2] = Water_EncodeUnorm8(0.5f + disp * 4.0f);
                    wavePixels[p4 + 3] = Water_EncodeUnorm8(foam);

                    if (hydro)
                    {
                        const bool wet = (h0 > 0.03f) && (bndMetric < 0.91f);
                        float bu = 0.0f, bv = 0.0f;
                        const float eqHere = eqDepth[idx];
                        if (eqHere > 0.0f)
                        {
                            const float sC = b0 + eqHere;
                            const int iL = row + (i > 1 ? i - 2 : 0);
                            const int iR = row + (i < n - 2 ? i + 2 : n - 1);
                            const int iT = rowT2 + i;
                            const int iB = rowB2 + i;
                            const float gx = (Water_BakedSurf(bedHeight, eqDepth, iR, sC) - Water_BakedSurf(bedHeight, eqDepth, iL, sC)) * inv4Dx;
                            const float gz = (Water_BakedSurf(bedHeight, eqDepth, iB, sC) - Water_BakedSurf(bedHeight, eqDepth, iT, sC)) * inv4Dz;
                            const float gSq = gx * gx + gz * gz;
                            if (gSq > 1e-10f)
                            {
                                const float g = sqrtf(gSq);
                                float sp = sqrtf(g) * 2.0f;
                                sp = (sp < 0.08f) ? 0.08f : ((sp > 0.5f) ? 0.5f : sp);
                                const float scale = -sp / g;
                                bu = gx * scale;
                                bv = gz * scale;
                            }
                        }
                        const float fu = u * 0.5f + bu;
                        const float fv = v * 0.5f + bv;
                        flowPixels[p4 + 0] = Water_EncodeUnorm8(0.5f + fu * WATER_FLOW_ENC);
                        flowPixels[p4 + 1] = Water_EncodeUnorm8(0.5f + fv * WATER_FLOW_ENC);
                        flowPixels[p4 + 2] = 128;
                        flowPixels[p4 + 3] = wet ? 255 : 0;
                    }
                }
            }
            water->waveUploadedTextureId = 0;
            if (hydro && (hydroStrip || maxEnergy > 5e-4f || !water->flowFieldTex.id))
                water->flowDirty = true;
        }

        if (!interactorDisturbing && !hydroActive && !motionWaterActive && maxEnergy < 1e-5f)
        {
            Water_FillNeutralWavePixels(water->wavePixels, cellCount);
            water->waveUploadedTextureId = 0;
            water->waveStepRemainder = -1.0f;
            return;
        }
    }
}

void MapProp_UnloadWaterSurface(MapWaterSurface *water)
{
    if (!water || !water->ready)
        return;
    if (water->waterModel.meshCount > 0 || water->waterModel.materialCount > 0)
        UnloadModel(water->waterModel);
    if (water->bankModel.meshCount > 0 || water->bankModel.materialCount > 0)
        UnloadModel(water->bankModel);
    if (water->bedModel.meshCount > 0 || water->bedModel.materialCount > 0)
        UnloadModel(water->bedModel);
    if (water->waveFieldTex.id > 0)
        UnloadTexture(water->waveFieldTex);
    free(water->waveHeightField);
    free(water->waveNextField);
    free(water->waveVelocityField);
    free(water->bedHeight);
    free(water->waterDepth);
    free(water->smoothEta);
    free(water->fluxL);
    free(water->fluxR);
    free(water->fluxT);
    free(water->fluxB);
    free(water->velU);
    free(water->velV);
    free(water->wavePixels);
    if (water->reflectionField.id) UnloadTexture(water->reflectionField);
    if (water->flowFieldTex.id > 0)
        UnloadTexture(water->flowFieldTex);
    free(water->eqDepth);
    free(water->flowPixels);
    if (water->waveUploadedPixels)
        MemFree(water->waveUploadedPixels);
    *water = (MapWaterSurface){0};
}

void MapProp_BuildOceanShoreField(MapWaterSurface *water, const MapGroundSurface *ground,
                                  const MapCliffSkirt *cliff, Vector3 center,
                                  float width, float depth, float seaY, float seaSpan)
{
    if (!water || !water->ready || water->flowFieldTex.id != 0 || !ground || !(seaSpan > 0.0f))
        return;

    // The ocean patch is much wider than the island. Keep shoreline texels
    // below one metre at MOBA scale so the surf can follow small headlands.
    const int res = 1024;
    const float patchSpan = seaSpan;
    const float shoreMaxDist = 24.0f * (seaSpan / 840.0f);
    const float cell = patchSpan / (float)res;
    const float invCell = 1.0f / cell;
    const float diag = cell * 1.41421356f;
    const size_t totalCells = (size_t)res * (size_t)res;

    float *distGrid = (float *)malloc(totalCells * sizeof(float));
    unsigned char *rgba = (unsigned char *)malloc(totalCells * 4u);
    if (!distGrid || !rgba)
    {
        free(distGrid);
        free(rgba);
        return;
    }

    const float minX = center.x - (patchSpan - cell) * 0.5f;
    const float minZ = center.z - (patchSpan - cell) * 0.5f;
    const bool cliffShore = MapProp_RasterizeCliffShore(cliff, distGrid, res, minX, minZ,
                                                        cell, seaY, shoreMaxDist);
    TraceLog(LOG_INFO, "MapProp: ocean shoreline source=%s", cliffShore ? "cliff" : "terrain");

    if (!cliffShore)
    {
        for (size_t i = 0; i < totalCells; i++)
            distGrid[i] = shoreMaxDist;

        // Derive true island XZ bounds from center + ground->drawOffset (handles both centered & corner-origin maps)
        const float gMinX = center.x + ground->drawOffset.x;
        const float gMaxX = gMinX + width;
        const float gMinZ = center.z + ground->drawOffset.z;
        const float gMaxZ = gMinZ + depth;

        int i0 = (int)floorf((gMinX - minX) * invCell);
        int i1 = (int)ceilf((gMaxX - minX) * invCell);
        int j0 = (int)floorf((gMinZ - minZ) * invCell);
        int j1 = (int)ceilf((gMaxZ - minZ) * invCell);
        if (i0 < 0)
            i0 = 0;
        if (j0 < 0)
            j0 = 0;
        if (i1 >= res)
            i1 = res - 1;
        if (j1 >= res)
            j1 = res - 1;

        for (int j = j0; j <= j1; j++)
        {
            const float wz = minZ + (float)j * cell;
            if (wz < gMinZ || wz > gMaxZ)
                continue;
            const int row = j * res;
            for (int i = i0; i <= i1; i++)
            {
                const float wx = minX + (float)i * cell;
                if (wx < gMinX || wx > gMaxX)
                    continue;
                Vector3 gp = {0}, gn = {0};
                if (MapProp_SampleGroundSurface(ground, center, wx, wz, &gp, &gn))
                {
                    if (gp.y >= seaY)
                    {
                        distGrid[row + i] = 0.0f;
                    }
                    else
                    {
                        const float slope = hypotf(gn.x, gn.z);
                        const float rise = (seaY - gp.y) * gn.y;
                        if (slope > 0.001f && rise <= cell * slope)
                            distGrid[row + i] = rise / slope;
                    }
                }
            }
        }
    }

    for (int j = 1; j < res - 1; j++)
    {
        const int row = j * res;
        const int rowUp = (j - 1) * res;
        for (int i = 1; i < res - 1; i++)
        {
            const int idx = row + i;
            float d = distGrid[idx];
            const float dL = distGrid[idx - 1] + cell;
            const float dU = distGrid[rowUp + i] + cell;
            const float dUL = distGrid[rowUp + i - 1] + diag;
            const float dUR = distGrid[rowUp + i + 1] + diag;
            if (dL < d)
                d = dL;
            if (dU < d)
                d = dU;
            if (dUL < d)
                d = dUL;
            if (dUR < d)
                d = dUR;
            distGrid[idx] = d;
        }
    }
    for (int j = res - 2; j >= 1; j--)
    {
        const int row = j * res;
        const int rowDn = (j + 1) * res;
        for (int i = res - 2; i >= 1; i--)
        {
            const int idx = row + i;
            float d = distGrid[idx];
            const float dR = distGrid[idx + 1] + cell;
            const float dD = distGrid[rowDn + i] + cell;
            const float dDL = distGrid[rowDn + i - 1] + diag;
            const float dDR = distGrid[rowDn + i + 1] + diag;
            if (dR < d)
                d = dR;
            if (dD < d)
                d = dD;
            if (dDL < d)
                d = dDL;
            if (dDR < d)
                d = dDR;
            distGrid[idx] = d;
        }
    }

    const float invShoreMax = 1.0f / shoreMaxDist;
    for (int j = 0; j < res; j++)
    {
        const int row = j * res;
        const int row0 = ((j > 0) ? (j - 1) : 0) * res;
        const int row1 = ((j < res - 1) ? (j + 1) : (res - 1)) * res;
        for (int i = 0; i < res; i++)
        {
            const int i0 = (i > 0) ? (i - 1) : 0;
            const int i1 = (i < res - 1) ? (i + 1) : (res - 1);
            const int idx = row + i;
            const float gx = distGrid[row + i0] - distGrid[row + i1];
            const float gz = distGrid[row0 + i] - distGrid[row1 + i];
            const float lenSq = gx * gx + gz * gz;
            float nx = 0.0f, nz = 0.0f;
            if (lenSq > 1e-8f)
            {
                const float invLen = 1.0f / sqrtf(lenSq);
                nx = gx * invLen;
                nz = gz * invLen;
            }
            float normDist = distGrid[idx] * invShoreMax;
            if (normDist > 1.0f)
                normDist = 1.0f;
            const size_t p4 = (size_t)idx * 4u;
            rgba[p4 + 0] = (unsigned char)((nx * 0.5f + 0.5f) * 255.0f + 0.5f);
            rgba[p4 + 1] = (unsigned char)((nz * 0.5f + 0.5f) * 255.0f + 0.5f);
            rgba[p4 + 2] = (unsigned char)(normDist * 255.0f + 0.5f);
            rgba[p4 + 3] = 255;
        }
    }

    Image shoreImg = {
        .data = rgba,
        .width = res,
        .height = res,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,
    };
    water->flowFieldTex = LoadTextureFromImage(shoreImg);
    if (water->flowFieldTex.id > 0)
    {
        SetTextureFilter(water->flowFieldTex, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(water->flowFieldTex, TEXTURE_WRAP_CLAMP);
        water->config.shoreFieldIsSdf = 1.0f;
        water->hydrologyReady = true;
    }

    // Cull ocean patch triangles buried strictly inside dry interior land so the GPU
    // never rasterizes hidden ocean quads beneath the terrain island.
    if (water->waterModel.meshCount > 0)
    {
        Mesh *mesh = &water->waterModel.meshes[0];
        if (!mesh->indices && mesh->vertices && mesh->texcoords && mesh->colors && mesh->triangleCount > 0)
        {
            const float wxBase = water->config.center.x;
            const float wzBase = water->config.center.z;
            const float gMinX = center.x + ground->drawOffset.x;
            const float gMaxX = gMinX + width;
            const float gMinZ = center.z + ground->drawOffset.z;
            const float gMaxZ = gMinZ + depth;
            const int marginCells = 2;
            int keptTris = 0;
            const int origTris = mesh->triangleCount;

            for (int tri = 0; tri < origTris; tri++)
            {
                const int vBase = tri * 3;
                bool allBuried = true;
                for (int k = 0; k < 3; k++)
                {
                    const int vi = vBase + k;
                    const float wx = wxBase + mesh->vertices[vi * 3 + 0];
                    const float wz = wzBase + mesh->vertices[vi * 3 + 2];
                    if (wx < gMinX || wx > gMaxX || wz < gMinZ || wz > gMaxZ)
                    {
                        allBuried = false;
                        break;
                    }
                    const int gi = (int)floorf((wx - minX) * invCell + 0.5f);
                    const int gj = (int)floorf((wz - minZ) * invCell + 0.5f);
                    if (gi < marginCells || gi >= res - marginCells ||
                        gj < marginCells || gj >= res - marginCells)
                    {
                        allBuried = false;
                        break;
                    }
                    // Require vertex and its margin ring to be strictly dry in distGrid
                    bool dryRing = (distGrid[gj * res + gi] <= 0.0f &&
                                    distGrid[gj * res + (gi - marginCells)] <= 0.0f &&
                                    distGrid[gj * res + (gi + marginCells)] <= 0.0f &&
                                    distGrid[(gj - marginCells) * res + gi] <= 0.0f &&
                                    distGrid[(gj + marginCells) * res + gi] <= 0.0f);
                    if (!dryRing)
                    {
                        allBuried = false;
                        break;
                    }
                    Vector3 gp = {0}, gn = {0};
                    if (!MapProp_SampleGroundSurface(ground, center, wx, wz, &gp, &gn) ||
                        gp.y <= seaY + 2.5f)
                    {
                        allBuried = false;
                        break;
                    }
                }
                if (!allBuried)
                {
                    if (keptTris != tri)
                    {
                        const int dstV = keptTris * 3;
                        memcpy(&mesh->vertices[dstV * 3], &mesh->vertices[vBase * 3], 9u * sizeof(float));
                        memcpy(&mesh->texcoords[dstV * 2], &mesh->texcoords[vBase * 2], 6u * sizeof(float));
                        memcpy(&mesh->colors[dstV * 4], &mesh->colors[vBase * 4], 12u * sizeof(unsigned char));
                    }
                    keptTris++;
                }
            }

            if (keptTris > 0 && keptTris < origTris)
            {
                mesh->triangleCount = keptTris;
                mesh->vertexCount = keptTris * 3;
                if (mesh->vboId)
                {
                    if (mesh->vboId[0] > 0)
                        rlUpdateVertexBuffer(mesh->vboId[0], mesh->vertices,
                                             mesh->vertexCount * 3 * (int)sizeof(float), 0);
                    if (mesh->vboId[1] > 0)
                        rlUpdateVertexBuffer(mesh->vboId[1], mesh->texcoords,
                                             mesh->vertexCount * 2 * (int)sizeof(float), 0);
                    if (mesh->vboId[3] > 0)
                        rlUpdateVertexBuffer(mesh->vboId[3], mesh->colors,
                                             mesh->vertexCount * 4 * (int)sizeof(unsigned char), 0);
                }
                TraceLog(LOG_INFO, "MapProp: ocean interior cull %d -> %d tris (-%d)",
                         origTris, keptTris, origTris - keptTris);
            }
        }
    }

    free(distGrid);
    free(rgba);
}

MapWaterConfig MapProp_DefaultOceanWaterConfig(Vector3 center, float radiusX, float radiusZ,
                                               unsigned int seed)
{
    MapWaterConfig cfg = {0};
    cfg.shape = WATER_SHAPE_RECT;
    cfg.ecosystem = WATER_ECO_CUSTOM;
    cfg.center = center;
    cfg.radiusX = radiusX;
    cfg.radiusZ = radiusZ;
    cfg.maxDepth = 4.2f;
    cfg.waveHeight = 0.28f;
    cfg.waveScale = 0.45f;
    cfg.waveSpeed = 1.20f;
    cfg.flowVelocity = (Vector2){0.20f, 0.14f};
    cfg.detailScale = 0.24f;
    cfg.detailStrength = 0.42f;
    cfg.absorption = (Vector3){0.58f, 0.16f, 0.08f};
    cfg.scatterColor = (Vector3){0.06f, 0.48f, 0.50f};
    cfg.scatterCoeff = 0.46f;
    cfg.causticsStrength = 0.40f;
    cfg.causticsScale = 1.45f;
    cfg.foamThreshold = 0.28f;
    cfg.deepColor = (Color){4, 24, 42, 255};
    cfg.shallowColor = (Color){18, 152, 152, 255};
    cfg.foamColor = (Color){248, 246, 240, 235};
    cfg.oceanMode = 1.0f;
    cfg.surfStrength = 1.0f;
    cfg.shoreFieldIsSdf = 1.0f;
    cfg.horizonFade = 1.0f;
    cfg.minAlpha = 0.28f;
    cfg.opacityScale = 0.95f;
    cfg.reflectScale = 0.58f;
    cfg.bankReflect = 0.0f;
    cfg.disableWaveField = true;
    cfg.disableSceneDepth = true;
    cfg.seed = seed;
    return cfg;
}

MapWaterConfig MapProp_DefaultRiverWaterConfig(Color shallowColor, Color deepColor,
                                               float maxDepth, Vector2 flowVelocity,
                                               unsigned int seed)
{
    MapWaterConfig cfg = {0};
    cfg.shape = WATER_SHAPE_TERRAIN;
    cfg.ecosystem = WATER_ECO_CUSTOM;
    cfg.maxDepth = (maxDepth > 0.05f) ? maxDepth : 1.85f;
    cfg.waveHeight = 0.022f;
    cfg.waveScale = 1.20f;
    cfg.waveSpeed = 0.62f;
    cfg.flowVelocity = flowVelocity;
    cfg.detailScale = 0.24f;
    cfg.detailStrength = 0.20f;
    cfg.absorption = (Vector3){0.52f, 0.14f, 0.06f};
    cfg.scatterColor = (Vector3){0.08f, 0.38f, 0.36f};
    cfg.scatterCoeff = 0.28f;
    cfg.causticsStrength = 0.56f;
    cfg.causticsScale = 2.05f;
    cfg.foamThreshold = 0.09f;
    cfg.deepColor = deepColor;
    cfg.shallowColor = shallowColor;
    cfg.foamColor = (Color){245, 250, 255, 220};
    cfg.opacityScale = 0.58f;
    cfg.reflectScale = 0.72f;
    cfg.bankReflect = 0.46f;
    cfg.disableWaveField = true;
    cfg.disableSceneDepth = true;
    cfg.seed = seed;
    return cfg;
}

MapWaterConfig MapProp_DefaultPondWaterConfig(Vector3 center, float radiusX, float radiusZ,
                                              float bankGroundY, unsigned int seed)
{
    MapWaterConfig cfg = {0};
    cfg.shape = WATER_SHAPE_RADIAL;
    cfg.ecosystem = WATER_ECO_CUSTOM;
    cfg.center = center;
    cfg.radiusX = radiusX;
    cfg.radiusZ = radiusZ;
    cfg.bankWidth = 1.05f;
    cfg.bankGroundY = bankGroundY;
    cfg.maxDepth = 1.15f;
    cfg.waveHeight = 0.010f;
    cfg.waveScale = 1.15f;
    cfg.waveSpeed = 0.48f;
    cfg.detailScale = 0.18f;
    cfg.detailStrength = 0.12f;
    cfg.absorption = (Vector3){0.52f, 0.14f, 0.06f};
    cfg.scatterColor = (Vector3){0.08f, 0.38f, 0.36f};
    cfg.scatterCoeff = 0.26f;
    cfg.causticsStrength = 0.42f;
    cfg.causticsScale = 2.10f;
    cfg.foamThreshold = 0.075f;
    cfg.refractionStrength = 0.04f;
    cfg.deepColor = (Color){12, 42, 50, 228};
    cfg.shallowColor = (Color){44, 102, 98, 92};
    cfg.foamColor = (Color){245, 250, 255, 210};
    cfg.bankInnerColor = (Color){68, 76, 56, 255};
    cfg.bankOuterColor = (Color){78, 94, 58, 255};
    cfg.opacityScale = 0.62f;
    cfg.reflectScale = 0.90f;
    cfg.bankReflect = 0.46f;
    cfg.disableSceneDepth = true;
    cfg.segments = 48;
    cfg.rings = 16;
    cfg.seed = seed;
    return cfg;
}

MapWaterConfig MapProp_DefaultPaddyWaterConfig(unsigned int seed)
{
    MapWaterConfig cfg = {0};
    cfg.shape = WATER_SHAPE_RECT;
    cfg.ecosystem = WATER_ECO_CUSTOM;
    cfg.maxDepth = 0.38f;
    cfg.waveHeight = 0.006f;
    cfg.waveScale = 1.20f;
    cfg.waveSpeed = 0.36f;
    cfg.flowVelocity = (Vector2){0.04f, 0.02f};
    cfg.detailScale = 0.18f;
    cfg.detailStrength = 0.10f;
    cfg.absorption = (Vector3){0.62f, 0.44f, 0.28f};
    cfg.scatterColor = (Vector3){0.24f, 0.34f, 0.22f};
    cfg.scatterCoeff = 0.14f;
    cfg.causticsStrength = 0.26f;
    cfg.causticsScale = 2.10f;
    cfg.foamThreshold = 0.030f;
    cfg.refractionStrength = 0.036f;
    cfg.deepColor = (Color){44, 58, 42, 185};
    cfg.shallowColor = (Color){82, 92, 68, 78};
    cfg.foamColor = (Color){245, 250, 255, 195};
    cfg.uniformDepth = 0.22f;
    cfg.opacityScale = 0.28f;
    cfg.reflectScale = 0.62f;
    cfg.bankReflect = 0.46f;
    cfg.disableSceneDepth = true;
    cfg.segments = 24;
    cfg.rings = 12;
    cfg.seed = seed;
    return cfg;
}
