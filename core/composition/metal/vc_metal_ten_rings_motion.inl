// Shared by the immediate preview, managed instances and headless motion tests.
#define VC_TR_RING_COUNT 10
#define VC_TR_SHOTS (VC_TR_RING_COUNT / 2)

typedef struct {
    Vector3 center, normal;
    float radius, halfW, heat, spin;
} VC_TR_RingState;

typedef struct {
    bool tracked, returning;
    Vector3 pos, tangent;
    float returnStart;
} VC_TR_Shot;

static VFX_TenRingsMode TR_ValidMode(VFX_TenRingsMode m)
{
    return ((unsigned int)m < VFX_TEN_RINGS_MODE_COUNT) ? m : VFX_TEN_RINGS_MODE_WHIP;
}

static float TR_Smooth01(float x)
{
    x = Clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

static Vector3 TR_FlatForward(Vector3 f)
{
    f.y = 0.0f;
    float ls = f.x * f.x + f.z * f.z;
    if (ls < 1e-6f) return (Vector3){ 0.0f, 0.0f, 1.0f };
    return Vector3Scale(f, 1.0f / sqrtf(ls));
}

static Vector3 TR_SafeNorm(Vector3 v, Vector3 fallback)
{
    float ls = Vector3LengthSqr(v);
    if (ls < 1e-6f) return fallback;
    return Vector3Scale(v, 1.0f / sqrtf(ls));
}

/* Rings have no front or back. Rotate through the nearer face so an opposing
 * forearm axis cannot collapse the normal midway through release or recall. */
static void TR_Deploy(VC_TR_RingState *ring, Vector3 target, Vector3 axis,
                      float amount, float radius, float width, float heat, float spin)
{
    axis = TR_SafeNorm(axis, ring->normal);
    if (Vector3DotProduct(axis, ring->normal) < 0.0f) axis = Vector3Scale(axis, -1.0f);
    ring->center = Vector3Lerp(ring->center, target, amount);
    ring->normal = TR_SafeNorm(Vector3Lerp(ring->normal, axis, amount), axis);
    ring->radius = Lerp(ring->radius, radius, amount);
    ring->halfW = Lerp(ring->halfW, width, amount);
    ring->heat = heat * amount;
    ring->spin = spin * amount;
}

/* Five pairs, one from each wrist per shot. Live casts follow collision
 * positions, even after moving away from the original launch point. */
static void TR_Barrage(VC_TR_RingState *ring, const VC_TR_Shot *shot, int index,
                       float side, Vector3 origin, Vector3 fwd, Vector3 rgt,
                       float range, float sc, float t, float age)
{
    const float launch = 0.10f + 0.14f * (float)index;
    float clock = t * 1.50f;
    float flight = fminf(range / 16.5f, 0.54f);
    float u = Clamp((clock - launch) / flight, 0.0f, 1.0f);
    float angle = u * 2.0f * PI;
    float sway = (index & 1) ? 0.58f : -0.58f;
    Vector3 p = Vector3Add(origin, Vector3Scale(fwd, 0.65f + u * range));
    p.y += 1.04f;
    p = Vector3Add(p, Vector3Scale(rgt, sway * sinf(angle)));
    Vector3 tangent = TR_SafeNorm(Vector3Add(fwd, Vector3Scale(rgt, sway * 2.0f * PI * cosf(angle) / range)), fwd);
    float release = TR_Smooth01((clock - launch + 0.095f) / 0.095f);
    float recall = TR_Smooth01((clock - launch - flight) / 0.29f);
    if (shot && shot->tracked) {
        release = 1.0f;
        p = shot->pos;
        tangent = shot->tangent;
        recall = shot->returning ? TR_Smooth01((age - shot->returnStart) / 0.29f) : 0.0f;
    }
    float arch = sinf(PI * recall);
    /* The leading band comes from the wrist on the first bend of each shot.
     * Keep pair offsets equal and opposite so the pair midpoint stays exact. */
    float lead = (index & 1) ? side : -side;
    p = Vector3Add(p, Vector3Scale(tangent, lead * 0.093f));
    p.y += side * 0.032f * (1.0f - recall);
    p = Vector3Add(p, Vector3Scale(rgt, side * 1.35f * arch));
    p.y += 0.68f * arch;
    /* Bank each flying ring edge-on like a spinning chakram so its silhouette
     * slices crisply in isometric view instead of foreshortening head-on. */
    Vector3 bankAxis = TR_SafeNorm(
        Vector3Add(Vector3Scale((Vector3){ 0.0f, 1.0f, 0.0f }, 0.84f),
        Vector3Add(Vector3Scale(rgt, side * 0.44f),
                   Vector3Scale(tangent, 0.28f))),
        tangent);
    float spin = side * age * 18.0f;
    TR_Deploy(ring, p, bankAxis, release * (1.0f - recall), 0.212f * sc, 0.047f * sc, 0.62f, spin);
}

static void TR_EvalRings(const VFX_TenRingsConfig *cfg, Vector3 origin, Vector3 forward,
                         bool hasAnchors, Vector3 rE, Vector3 rH, Vector3 lE, Vector3 lH,
                         float t, float age, const VC_TR_Shot *shots, VC_TR_RingState out[VC_TR_RING_COUNT])
{
    Vector3 fwd = TR_FlatForward(forward);
    Vector3 up = { 0.0f, 1.0f, 0.0f };
    Vector3 rgt = { fwd.z, 0.0f, -fwd.x };
    float sc = Clamp(isfinite(cfg->radiusScale) ? cfg->radiusScale : 1.0f, 0.4f, 3.0f);
    float range = Clamp(isfinite(cfg->range) ? cfg->range : 5.2f, 1.2f, 14.0f);
    VFX_TenRingsMode mode = TR_ValidMode(cfg->mode);
    Vector3 chest = { origin.x, origin.y + 1.06f, origin.z };
    if (!hasAnchors) {
        rE = Vector3Add(chest, Vector3Scale(rgt,  0.34f));
        lE = Vector3Add(chest, Vector3Scale(rgt, -0.34f));
        rH = Vector3Add(rE, Vector3Scale(fwd, 0.32f));
        lH = Vector3Add(lE, Vector3Scale(fwd, 0.32f));
        rH.y -= 0.06f;
        lH.y -= 0.06f;
    }

    Vector3 impact = {0}, floorAxis = up;
    if (mode == VFX_TEN_RINGS_MODE_SLAM) {
        impact = Vector3Add(origin, Vector3Scale(fwd, 1.10f));
        impact.y = VFX_GroundHeightFromMap(impact.x, impact.z, NULL);
        // Fit the stack to the landing surface, even on sloped ground.
        float r = 0.25f * sc;
        float dx = VFX_GroundHeightFromMap(impact.x-r, impact.z, NULL)
                 - VFX_GroundHeightFromMap(impact.x+r, impact.z, NULL);
        float dz = VFX_GroundHeightFromMap(impact.x, impact.z-r, NULL)
                 - VFX_GroundHeightFromMap(impact.x, impact.z+r, NULL);
        floorAxis = TR_SafeNorm((Vector3){dx, 2.0f*r, dz}, up);
    }

    for (int i = 0; i < VC_TR_RING_COUNT; ++i) {
        bool left = i >= VC_TR_SHOTS;
        float side = left ? -1.0f : 1.0f;
        int j = i % VC_TR_SHOTS;
        Vector3 e = left ? lE : rE, h = left ? lH : rH;
        Vector3 arm = Vector3Subtract(h, e);
        float spacing = sqrtf(Vector3LengthSqr(arm)) * 0.175f;
        VC_TR_RingState ring = {
            .center = Vector3Lerp(e, h, 0.18f + j * 0.175f),
            .normal = TR_SafeNorm(arm, fwd),
            .radius = (0.096f - 0.0045f*j) * sc,
            .halfW = Clamp(spacing * 0.395f, 0.012f, 0.024f) * sc
        };
        float lane = (float)i / (VC_TR_RING_COUNT - 1);
        float unfold = TR_Smooth01((t - (4-j)*0.012f) / 0.14f);
        float fold = TR_Smooth01((t - 0.78f - j*0.012f) / 0.16f);
        switch (mode) {
            case VFX_TEN_RINGS_MODE_FOREARM: {
                if (cfg->persistent) {
                    /* Subtle martial breathing micro-shift along the forearm (<= 2.5 mm), zero spin. */
                    float breathe = sinf(age * 2.1f + (float)j * 0.65f + (left ? PI : 0.0f));
                    ring.center = Vector3Add(ring.center, Vector3Scale(ring.normal, spacing * 0.055f * breathe));
                    ring.heat = 0.06f + 0.05f * (0.5f + 0.5f * sinf(age * 1.4f - (float)j * 0.9f));
                    break;
                }
                // Both cross_punch and hook_punch strike with the right hand.
                // Coil briefly toward the elbow, drive through contact with front-ring
                // piston flare, then recoil cleanly back along the forearm.
                float ageSec = t * 0.72f;
                float hit = ageSec < 0.35f ? 0.18f : 0.52f;
                float dt = ageSec - hit + (4 - j) * 0.008f;
                float coil = TR_Smooth01((dt + 0.140f) / 0.040f) * (1.0f - TR_Smooth01((dt + 0.085f) / 0.040f));
                float pulse = TR_Smooth01((dt + 0.135f) / 0.135f) * (1.0f - TR_Smooth01(dt / 0.17f));
                float recoil = TR_Smooth01((dt - 0.032f) / 0.045f) * (1.0f - TR_Smooth01((dt - 0.077f) / 0.09f));
                float slide = (0.76f * pulse - 0.70f * recoil - 0.22f * coil) * (left ? -0.32f : 1.0f);
                ring.center = Vector3Add(ring.center, Vector3Scale(ring.normal, spacing * slide));
                if (!left && j >= 3) {
                    float flare = (j == 4 ? 0.32f : 0.16f) * pulse * pulse;
                    ring.radius *= (1.0f + flare);
                }
                ring.heat = pulse * (left ? 0.18f : 1.0f);
                ring.spin = (left ? -0.35f : 1.25f) * pulse;
                break;
            }
            case VFX_TEN_RINGS_MODE_WHIP: {
                // Phase-lagged martial S-curve whip: interior rings bow gracefully behind
                // the driving sweep while tip ring 9 locks exactly onto the gameplay arc.
                float reach = TR_Smooth01(t / 0.14f) * (1.0f - TR_Smooth01((t - 0.84f) / 0.16f));
                float theta = atan2f(fwd.z, fwd.x) + t * (2.85f * 2.0f * PI);
                float bow = sinf(PI * lane);
                float wave = sinf(theta * 2.0f - lane * 4.2f);
                float lag = (-0.48f * bow + 0.15f * bow * wave) * reach;
                float a = theta + lag;
                Vector3 dir = { cosf(a), 0.0f, sinf(a) };
                Vector3 perp = { -dir.z, 0.0f, dir.x };
                float rDist = Lerp(0.28f, range, powf(lane, 0.90f));
                Vector3 p = Vector3Lerp(rH, chest, lane);
                p = Vector3Add(p, Vector3Scale(dir, rDist));
                p.y += 0.42f * sinf(theta * 0.85f - lane * 4.4f) * (0.35f + 0.65f * bow) + 0.28f * bow;
                float dAdL = (-0.48f * PI * cosf(PI * lane)
                            + 0.15f * (PI * cosf(PI * lane) * wave - 4.2f * bow * cosf(theta * 2.0f - lane * 4.2f))) * reach;
                Vector3 tangent = Vector3Add(dir, Vector3Scale(perp, dAdL * (rDist / fmaxf(range, 1.0f))));
                tangent.y += 0.28f * cosf(theta * 0.85f - lane * 4.4f);
                float spin = ((i & 1) ? 1.0f : -1.0f) * age * (7.0f + 6.5f * lane);
                TR_Deploy(&ring, p, tangent, reach,
                          (0.145f + 0.105f * lane) * sc,
                          (0.041f + 0.014f * lane) * sc,
                          0.38f + 0.52f * powf(lane, 0.85f),
                          spin);
                break;
            }
            case VFX_TEN_RINGS_MODE_BARRAGE: {
                int shot = 4 - j;
                TR_Barrage(&ring, shots ? &shots[shot] : NULL, shot, side, origin, fwd, rgt, range, sc, t, age);
                break;
            }
            case VFX_TEN_RINGS_MODE_SLAM: {
                // Telegraph: tapered counter-spinning pagoda cone above impact.
                // Strike: collapses tight so ring 0 kisses the sloped floor at t = 0.5.
                // Rebound: cascades outward into concentric flat horizontal iron rings, then recalls.
                float lift = TR_Smooth01((t - 0.055f * lane) / 0.29f);
                float drop = Clamp((t - 0.36f) / 0.14f, 0.0f, 1.0f);
                float strike = drop * drop * drop;
                float bounce = Clamp((t - 0.5f) / 0.23f, 0.0f, 1.0f);
                float rise = 4.0f * bounce * (1.0f - bounce);
                float tremor = (1.0f - strike) * lift * 0.025f * sinf(age * 38.0f + (float)i * 1.7f);
                float stackH = Lerp((0.058f + i * 0.102f), (0.058f + i * 0.058f), rise) * sc;
                Vector3 p = Vector3Add(impact, Vector3Scale(floorAxis, stackH));
                p.y += (2.02f + 0.62f * lane) * (1.0f - strike) + (0.09f + 0.22f * lane) * rise + tremor;
                p = Vector3Add(p, Vector3Scale(rgt, side * (0.40f * (1.0f - lift) + 0.18f * rise)));
                float recall = TR_Smooth01((t - 0.63f - 0.12f * lane) / 0.24f);
                float teleRad = (0.23f + 0.14f * lane) * (1.0f - strike) + 0.24f * strike;
                float rippleRad = Lerp(teleRad, 0.24f + 0.90f * lane, rise);
                float spin = ((i & 1) ? 1.0f : -1.0f) * age * (8.5f + 4.0f * strike);
                TR_Deploy(&ring, p, floorAxis, lift * (1.0f - recall), rippleRad * sc, 0.047f * sc,
                          0.32f + 0.68f * strike * (1.0f - TR_Smooth01(bounce)), spin);
                break;
            }
            case VFX_TEN_RINGS_MODE_SCATTER: {
                // Windup: tight crossed-plane armillary sphere around the chest.
                // Burst: snaps outward into a tilted 3D razor crown, then magnetic arcs return to wrists.
                float coil = TR_Smooth01((t - (4 - j) * 0.012f) / 0.17f);
                float burst = Clamp((t - 0.225f) / 0.31f, 0.0f, 1.0f);
                float expand = 1.0f - powf(1.0f - burst, 3.0f);
                float recall = TR_Smooth01((t - 0.54f - j * 0.023f) / 0.36f);
                float armillarySpin = (1.0f - expand) * 0.42f * sinf(age * 6.5f);
                float a = side * ((j + 0.5f) * PI / 5.0f - 0.30f * (1.0f - coil) + 0.65f * sinf(recall * PI)) + armillarySpin;
                Vector3 dir = Vector3Add(Vector3Scale(rgt, sinf(a)), Vector3Scale(fwd, cosf(a)));
                float planeTilt = ((i & 1) ? 0.56f : -0.56f) * (1.0f - expand);
                float dist = Lerp(0.54f, range, expand);
                Vector3 p = Vector3Add(chest, Vector3Scale(dir, dist));
                p.y += sinf(planeTilt) * 0.45f * sinf((float)i * 1.4f + age * 4.0f)
                     + 0.36f * sinf((float)i * 2.1f) * expand + 0.24f * sinf(PI * burst);
                Vector3 crownAxis = TR_SafeNorm(
                    Vector3Add(Vector3Scale(up, 0.72f * expand + sinf(planeTilt) * 0.55f),
                               Vector3Scale(dir, 1.0f - 0.32f * expand)),
                    dir);
                float spin = side * age * (10.0f + 8.0f * expand);
                TR_Deploy(&ring, p, crownAxis, coil * (1.0f - recall), Lerp(0.145f, 0.248f, expand) * sc,
                          0.049f * sc, 0.42f + 0.58f * (1.0f - expand), spin);
                break;
            }
            case VFX_TEN_RINGS_MODE_AEGIS: {
                // The leading right wrist band guards the centre. Open the remaining
                // four right and five left bands in continuous iris counter-rotation.
                Vector3 wall = Vector3Add(chest, Vector3Scale(fwd, 1.04f));
                float ready = unfold * (1.0f - fold);
                if (i == VC_TR_SHOTS - 1) {
                    Vector3 boss = Vector3Add(wall, Vector3Scale(fwd, 0.125f * sc));
                    TR_Deploy(&ring, boss, fwd, ready, 0.283f * sc, 0.061f * sc, 0.50f, age * 4.5f);
                } else {
                    int slot = left ? i - 1 : i;
                    float a = (slot - 1.5f) * (2.0f * PI / 9.0f) + age * 1.15f;
                    Vector3 p = VC_MotionOrbitAxis(wall, rgt, up, 0.778f * sc, a);
                    Vector3 axis = Vector3Add(fwd, Vector3Scale(Vector3Subtract(p, wall), 0.37f / sc));
                    TR_Deploy(&ring, p, axis, ready, 0.195f * sc, 0.047f * sc, 0.38f, -age * 7.5f);
                }
                break;
            }
            case VFX_TEN_RINGS_MODE_GALE: {
                // Two counter-rotating 5-ring orbits tilted +/-28 deg into nested
                // Tai-Chi gyroscope planes with guaranteed clearance at crossings.
                float tilt = side * 0.49f;
                float ct = cosf(tilt), st = sinf(tilt);
                Vector3 planeFwd = Vector3Add(Vector3Scale(fwd, ct), Vector3Scale(up, st));
                Vector3 planeNorm = Vector3Subtract(Vector3Scale(up, ct), Vector3Scale(fwd, st));
                float a = side * (age * 3.1f + j * (2.0f * PI / 5.0f));
                float orbitR = (left ? 1.44f : 1.04f) * sc;
                Vector3 p = VC_MotionOrbitAxis(chest, rgt, planeFwd, orbitR, a);
                p.y += 0.16f * side * sc;
                Vector3 axis = TR_SafeNorm(
                    Vector3Add(planeNorm, Vector3Scale(Vector3Subtract(p, chest), 0.30f * side / sc)),
                    planeNorm);
                TR_Deploy(&ring, p, axis, unfold * (1.0f - fold), 0.195f * sc, 0.042f * sc, 0.42f, side * age * 11.0f);
                break;
            }
            default: break;
        }
        out[i] = ring;
    }
}

/* One bounded, timestamped history per cast. Store the actual solved centres
 * after collision updates. No shared trail handles across shots or casts. */
#define VC_TR_SAMPLES 24
#define VC_TR_WAKE_SECONDS 0.145f
typedef struct {
    float time;
    Vector3 pos[VC_TR_RING_COUNT];
} VC_TR_Frame;

typedef struct {
    VC_TR_Frame frames[VC_TR_SAMPLES];
    Vector3 rim[VC_TR_RING_COUNT];
    Vector3 origin;
    int head, count;
} VC_TR_History;

typedef struct {
    Vector3 pts[VC_TR_SAMPLES];
    float distance[VC_TR_SAMPLES];
    float width, alpha;
    int count;
} VC_TR_Wake;

/* Reverse motion projected onto the band selects its trailing edge. For a
 * shot travelling down the axis, transport the previous edge through the
 * changing ring plane rather than amplifying tiny lateral steering errors. */
static Vector3 TR_TrailingEdge(Vector3 normal, Vector3 back, Vector3 prior, float dt)
{
    Vector3 radial = Vector3Subtract(back, Vector3Scale(normal, Vector3DotProduct(back, normal)));
    Vector3 ref = Vector3Subtract(prior, Vector3Scale(normal, Vector3DotProduct(prior, normal)));
    float distance = sqrtf(Vector3LengthSqr(back));
    float lateral = sqrtf(Vector3LengthSqr(radial));
    float weight = TR_Smooth01((lateral / fmaxf(distance, 0.0001f) - 0.05f) / 0.25f)
                 * TR_Smooth01(lateral / (0.15f * dt));
    if (Vector3LengthSqr(ref) < 1e-5f) {
        if (weight > 0.5f) return TR_SafeNorm(radial, prior);
        Vector3 axis = fabsf(normal.y) < 0.9f ? (Vector3){0,1,0} : (Vector3){1,0,0};
        ref = Vector3Subtract(axis, Vector3Scale(normal, Vector3DotProduct(axis, normal)));
    }
    ref = TR_SafeNorm(ref, prior);
    if (weight <= 0.0f) return ref;
    Vector3 side = Vector3CrossProduct(normal, ref);
    float angle = atan2f(Vector3DotProduct(radial, side), Vector3DotProduct(radial, ref));
    float limit = 32.0f * dt * weight;
    angle = Clamp(angle, -limit, limit);
    return Vector3Add(Vector3Scale(ref, cosf(angle)), Vector3Scale(side, sinf(angle)));
}

static void TR_RecordFrame(VC_TR_History *h, const VC_TR_RingState *rings, Vector3 origin, float age)
{
    if (h->count) {
        float dt = age - h->frames[h->head].time;
        float maxMove = 0.18f + 14.0f * dt;
        if (dt <= 0.0f || dt > 0.10f ||
            Vector3LengthSqr(Vector3Subtract(origin, h->origin)) > maxMove*maxMove) h->count = 0;
        if (h->count) {
            for (int i = 0; i < VC_TR_RING_COUNT; ++i) {
                Vector3 back = Vector3Subtract(h->frames[h->head].pos[i], rings[i].center);
                h->rim[i] = TR_TrailingEdge(rings[i].normal, back, h->rim[i], dt);
            }
        }
    }
    if (!h->count) memset(h->rim, 0, sizeof(h->rim));
    // Keep the latest position exact while limiting retained samples at high FPS.
    int previous = (h->head + VC_TR_SAMPLES - 1) % VC_TR_SAMPLES;
    if (h->count < 2 || h->frames[h->head].time - h->frames[previous].time >= 1.0f/120.0f) {
        h->head = (h->head + 1) % VC_TR_SAMPLES;
        if (h->count < VC_TR_SAMPLES) ++h->count;
    }
    h->origin = origin;
    VC_TR_Frame *frame = &h->frames[h->head];
    frame->time = age;
    for (int i = 0; i < VC_TR_RING_COUNT; ++i) frame->pos[i] = rings[i].center;
}

static bool TR_BuildWake(const VC_TR_History *h, const VC_TR_RingState *ring,
                         VFX_TenRingsMode mode, int id, VC_TR_Wake *wake)
{
    if (h->count < 2 || ring->heat < 0.015f) return false;
    bool punch = mode == VFX_TEN_RINGS_MODE_FOREARM;
    bool whip = mode == VFX_TEN_RINGS_MODE_WHIP;
    float lane = (float)id / (float)(VC_TR_RING_COUNT - 1);
    float maxLength = whip ? Lerp(0.62f, 1.85f, lane) : (punch ? 0.52f : 1.15f);
    float speedLimit = whip ? 105.0f : 68.0f;
    float now = h->frames[h->head].time;
    float length = 0.0f;
    wake->pts[0] = ring->center;
    wake->distance[0] = 0.0f;
    wake->count = 1;
    int current = h->head;
    for (int k = 1; k < h->count; ++k) {
        int next = (current + VC_TR_SAMPLES - 1) % VC_TR_SAMPLES;
        const VC_TR_Frame *a = &h->frames[current], *b = &h->frames[next];
        float dt = a->time - b->time;
        float remaining = VC_TR_WAKE_SECONDS - (now - a->time);
        if (remaining <= 0.0f || dt <= 0.0f) break;
        Vector3 delta = Vector3Subtract(b->pos[id], a->pos[id]);
        float segment = sqrtf(Vector3LengthSqr(delta));
        if (segment > 0.10f + speedLimit * dt) break;
        current = next;
        if (segment < 0.0001f) continue;
        // Cut at an abrupt reversal instead of drawing back over an impact.
        int n = wake->count;
        if (n >= 2) {
            Vector3 last = Vector3Subtract(wake->pts[n-1], wake->pts[n-2]);
            if (Vector3DotProduct(last, delta) < -0.35f * segment * (length - wake->distance[n-2])) break;
        }
        float fraction = fminf(1.0f, fminf(remaining/dt, (maxLength-length)/segment));
        length += segment * fraction;
        wake->pts[n] = Vector3Add(a->pos[id], Vector3Scale(delta, fraction));
        wake->distance[n] = length;
        ++wake->count;
        if (fraction < 1.0f || length >= maxLength) break;
    }
    if (length < 0.01f) return false;
    // Shift the short history as one piece to keep its length and curvature
    // independent of any rotation of the metal or motion of the arm anchors.
    Vector3 offset = Vector3Scale(h->rim[id], ring->radius);
    for (int i = 0; i < wake->count; ++i) {
        wake->pts[i] = Vector3Add(wake->pts[i], offset);
        wake->distance[i] /= length;
    }
    float travel = TR_Smooth01(length / (punch ? 0.075f : 0.31f));
    float widthScale = whip ? Lerp(0.27f, 0.46f, lane) : 0.39f;
    wake->width = Clamp(widthScale * ring->radius, 0.028f, 0.105f);
    wake->alpha = travel * TR_Smooth01(ring->heat / 0.30f) * (0.66f + 0.34f * ring->heat);
    if (whip) wake->alpha *= (0.45f + 0.55f * lane);
    return wake->alpha > 0.01f;
}
