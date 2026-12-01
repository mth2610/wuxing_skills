#include "environment/atmosphere.h"
#include "core/vfx_render.h"
#include "environment/wind/wind_system.h"
#include "core/motion/motion_fields.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stdlib.h>
#include <float.h>

#define ATMO_MAX_MOTES 512

// Dust / spirit motes — additive glints drifting in the air. (Ground mist was
// prototyped here too but removed: camera-facing billboards clip hard where
// they intersect the floor, which needs soft-particle depth fade to fix — not
// worth it for now.)
typedef struct {
    Vector3 pos;
    Vector3 drift;
    Vector3 velocity;
    float   phase;
    float   swaySpd;
    float   size;
    float   bright;
} Mote;

static Mote      s_motes[ATMO_MAX_MOTES];
static int       s_count  = 340;
static Texture2D s_dotTex = {0};
static Vector3   s_center = { 6.0f, 3.0f, 4.4f };
static Vector3   s_extent = { 15.0f, 5.0f, 15.0f };
static Color          s_tint   = { 160, 190, 235, 255 };
static AtmosphereMode s_mode   = ATMO_MODE_MOONLIGHT_DUST;
static double         s_time   = 0.0;
static Vector3 s_invFadeWidth={1.0f/2.25f,1.0f/0.75f,1.0f/2.25f};
static bool           s_ready  = false;

static inline float Rand01(void) { return (float)rand() / (float)RAND_MAX; }
static inline float RandRange(float a, float b) { return a + (b - a) * Rand01(); }

static bool AtmoFinite(Vector3 v) { return isfinite(v.x)&&isfinite(v.y)&&isfinite(v.z); }
static float AtmoExtent(float e) { return isfinite(e)&&e>0.0f?fminf(e,1.0e6f):0.0f; }
static void AtmoCacheFade(void) {
    s_invFadeWidth=(Vector3){1.0f/fmaxf(s_extent.x*.15f,.001f),1.0f/fmaxf(s_extent.y*.15f,.001f),1.0f/fmaxf(s_extent.z*.15f,.001f)};
}
static inline float WrapAxis(float p, float center, float ext) {
    if (!(ext>0.0f) || !isfinite(p)) return center;
    float rel=p-center;
    if (rel>=-ext && rel<ext) return p;
    if (rel>=ext && rel<3.0f*ext) return p-2.0f*ext;
    if (rel< -ext && rel>=-3.0f*ext) return p+2.0f*ext;
    double r=fmod((double)p-center+ext,2.0*(double)ext);
    if (r<0.0) r+=2.0*(double)ext;
    return (float)((double)center+r-ext);
}

static float MoteBoundaryFade(Vector3 pos) {
    float dx = s_extent.x - fabsf(pos.x - s_center.x);
    float dy = s_extent.y - fabsf(pos.y - s_center.y);
    float dz = s_extent.z - fabsf(pos.z - s_center.z);
    float fx = fminf(fmaxf(dx * s_invFadeWidth.x, 0.0f), 1.0f);
    float fy = fminf(fmaxf(dy * s_invFadeWidth.y, 0.0f), 1.0f);
    float fz = fminf(fmaxf(dz * s_invFadeWidth.z, 0.0f), 1.0f);
    return fx * fx * (3.0f - 2.0f * fx) *
           fy * fy * (3.0f - 2.0f * fy) *
           fz * fz * (3.0f - 2.0f * fz);
}

/* Legacy guide Wind publication remains the tracer approximation. Generic
 * fields provide absolute medium velocity directly; ignore legacy direct flow
 * here so the same published source cannot arrive by both channels. */
typedef struct AtmoAirContext {
    bool hasMotion, uniformWind, published;
    Vector3 uniform;
} AtmoAirContext;

static AtmoAirContext Atmosphere_AirContext(void) {
    AtmoAirContext ctx={0};
    Vector3 lo,hi;
    ctx.hasMotion=MotionFields_GetAnchoredBounds(MOTION_RECEIVER_PARTICLE,&lo,&hi);
    ctx.published=Wind_GetPublishedMotionAirflowCount()>0;
    WindMacroConfig wind=Wind_GetMacro();
    ctx.uniformWind=!ctx.hasMotion && Wind_GetActiveCount()==0 &&
        wind.gustAmplitude<=1e-4f && wind.heightGradientK<=0.0f && wind.terrainLiftK<=0.0f &&
        !Wind_GetGuidingWindState().active;
    if (ctx.uniformWind) ctx.uniform=Wind_EvaluateVelocity(s_center,(float)s_time);
    return ctx;
}

static Vector3 Atmosphere_Airflow(const AtmoAirContext *ctx,Vector3 position,float time) {
    if (ctx->uniformWind) return ctx->uniform;
    if (!ctx->hasMotion) return Wind_EvaluateVelocity(position,time);
    BodyPhysicalProperties body={.massKg=0.05f,.immersionFraction=1.0f};
    MediumProperties medium={.densityKgM3=1.225f,
        .velocityMps=Wind_EvaluateBackgroundVelocity(position,time)};
    ReceiverConstraints constraints={.mode=RECEIVER_TRACER,.permittedAxes={1,1,1}};
    FieldSample sample={0};
    MotionFields_SampleBody(position,(Vector3){0},&body,&medium,&constraints,
        0,MOTION_RECEIVER_PARTICLE,NULL,&sample);
    Vector3 vel;
    if (sample.mediumIsAbsolute && sample.mediumWeight>0 && AtmoFinite(sample.mediumVelocityMps))
        vel = sample.mediumVelocityMps;
    else
        vel = ctx->published ? Wind_EvaluateVelocity(position,time) : medium.velocityMps;

    /* P4.2: Allow force-only shockwaves / pressure waves to push ambient motes
     * with a bounded, dt-independent air-velocity nudge without disturbing
     * absolute-medium flow tests. */
    Vector3 wavePush = {
        sample.accelerationMps2.x + sample.forceNewtons.x,
        sample.accelerationMps2.y + sample.forceNewtons.y,
        sample.accelerationMps2.z + sample.forceNewtons.z
    };
    if (AtmoFinite(wavePush)) {
        float pushSq = wavePush.x * wavePush.x + wavePush.y * wavePush.y + wavePush.z * wavePush.z;
        if (pushSq > 1e-6f) {
            const float kMaxWaveSpeed = 18.0f;
            float pushScale = 0.25f;
            float mag = sqrtf(pushSq) * pushScale;
            if (mag > kMaxWaveSpeed) pushScale *= (kMaxWaveSpeed / mag);
            vel.x += wavePush.x * pushScale;
            vel.y += wavePush.y * pushScale;
            vel.z += wavePush.z * pushScale;
        }
    }
    return vel;
}

static void SeedMote(Mote *m,const AtmoAirContext *air) {
    m->pos = (Vector3){
        s_center.x + RandRange(-s_extent.x, s_extent.x),
        s_center.y + RandRange(-s_extent.y, s_extent.y),
        s_center.z + RandRange(-s_extent.z, s_extent.z),
    };
    if (s_mode == ATMO_MODE_WAR_EMBERS) {
        // Tàn tro than hồng: luồng nhiệt bốc lên cao (+Y), nhấp nháy mạnh mẽ
        m->drift   = (Vector3){ RandRange(-0.07f, 0.07f), RandRange(0.12f, 0.35f), RandRange(-0.07f, 0.07f) };
        m->phase   = RandRange(0.0f, 6.2831853f);
        m->swaySpd = RandRange(0.8f, 2.0f);
        m->size    = RandRange(0.035f, 0.11f);
        m->bright  = RandRange(0.7f, 1.8f);
    } else if (s_mode == ATMO_MODE_SPIRIT_SPARKS) {
        // Đốm sáng tiên khí: lơ lửng, nhẹ nhàng, huyền ảo
        m->drift   = (Vector3){ 0.0f, RandRange(-0.02f, 0.02f), 0.0f };
        m->phase   = RandRange(0.0f, 6.2831853f);
        m->swaySpd = RandRange(0.4f, 1.2f);
        m->size    = RandRange(0.03f, 0.08f);
        m->bright  = RandRange(0.6f, 1.4f);
    } else if (s_mode == ATMO_MODE_DESERT_DUST) {
        // Hạt cát & bụi vàng sa mạc bay thấp theo gió
        m->drift   = (Vector3){ RandRange(0.18f, 0.45f), RandRange(-0.03f, 0.04f), RandRange(0.10f, 0.28f) };
        m->phase   = RandRange(0.0f, 6.2831853f);
        m->swaySpd = RandRange(0.6f, 1.4f);
        m->size    = RandRange(0.022f, 0.055f);
        m->bright  = RandRange(0.45f, 0.95f);
    } else if (s_mode == ATMO_MODE_ALPINE_SPINDRIFT) {
        // Tinh thể tuyết lấp lánh (diamond dust) & bụi tuyết bay thấp theo gió núi
        m->drift   = (Vector3){ RandRange(-0.22f, -0.05f), RandRange(-0.16f, -0.03f), RandRange(0.05f, 0.22f) };
        m->phase   = RandRange(0.0f, 6.2831853f);
        m->swaySpd = RandRange(1.2f, 2.8f);
        m->size    = RandRange(0.018f, 0.044f);
        m->bright  = RandRange(0.42f, 1.15f);
    } else {
        // Bụi trôi ánh trăng (mặc định)
        m->drift   = (Vector3){ 0.0f, RandRange(-0.045f, -0.015f), 0.0f };
        m->phase   = RandRange(0.0f, 6.2831853f);
        m->swaySpd = RandRange(0.3f, 0.9f);
        m->size    = RandRange(0.035f, 0.10f);
        m->bright  = RandRange(0.5f, 1.0f);
    }
    m->velocity = Vector3Add(Atmosphere_Airflow(air,m->pos,(float)s_time), m->drift);
}

void Atmosphere_Init(void) {
    if (s_ready) return;
    // Diagnostic disable must avoid texture creation and all seeding work.
    if (getenv("WUXING_NO_ATMO") != NULL) return;
    s_time=0.0;
    // Soft round dot with a tight, punchy core — reads as a glint when additive.
    const int R = 32;
    Image img = GenImageColor(R, R, (Color){0, 0, 0, 0});
    if (!img.data) return;
    for (int y = 0; y < R; y++)
        for (int x = 0; x < R; x++) {
            float dx = (x - R * 0.5f + 0.5f) / (R * 0.5f);
            float dy = (y - R * 0.5f + 0.5f) / (R * 0.5f);
            float a = 1.0f - sqrtf(dx * dx + dy * dy);
            if (a < 0.0f) a = 0.0f;
            a = a * a * a;
            ImageDrawPixel(&img, x, y, (Color){255, 255, 255, (unsigned char)(a * 255.0f)});
        }
    s_dotTex = LoadTextureFromImage(img);
    UnloadImage(img);
    if (!s_dotTex.id) return;
    SetTextureFilter(s_dotTex, TEXTURE_FILTER_BILINEAR);

    AtmoAirContext air=Atmosphere_AirContext();
    for (int i = 0; i < s_count; i++) SeedMote(&s_motes[i],&air);
    s_ready = true;

}

void Atmosphere_Configure(Vector3 center, Vector3 extent, int count, Color tint) {
    if (!AtmoFinite(center)) return;
    s_center = center;
    s_extent = (Vector3){AtmoExtent(extent.x),AtmoExtent(extent.y),AtmoExtent(extent.z)};
    AtmoCacheFade();
    s_tint   = tint;
    if (count < 0) count = 0;
    if (count > ATMO_MAX_MOTES) count = ATMO_MAX_MOTES;
    s_count = count;
    if (!s_ready || !s_count) return;
    AtmoAirContext air=Atmosphere_AirContext();
    for (int i = 0; i < s_count; i++) SeedMote(&s_motes[i],&air);
}

void Atmosphere_SetMode(AtmosphereMode mode) {
    if (mode<ATMO_MODE_MOONLIGHT_DUST || mode>ATMO_MODE_ALPINE_SPINDRIFT) return;
    s_mode = mode;
    if (mode == ATMO_MODE_WAR_EMBERS) {
        s_tint = (Color){ 255, 120, 24, 255 }; // Sắc cam than hồng rực lửa
    } else if (mode == ATMO_MODE_SPIRIT_SPARKS) {
        s_tint = (Color){ 160, 255, 210, 255 }; // Sắc ngọc bích / tiên khí
    } else if (mode == ATMO_MODE_DESERT_DUST) {
        s_tint = (Color){ 242, 214, 168, 255 }; // Sắc cát vàng nắng chiều
    } else if (mode == ATMO_MODE_ALPINE_SPINDRIFT) {
        s_tint = (Color){ 224, 238, 255, 255 }; // Sắc băng tinh tuyết trắng ánh lam
    } else {
        s_tint = (Color){ 160, 190, 235, 255 }; // Sắc trăng lạnh
    }
    if (!s_ready || !s_count) return;
    AtmoAirContext air=Atmosphere_AirContext();
    for (int i = 0; i < s_count; i++) SeedMote(&s_motes[i],&air);
}

AtmosphereMode Atmosphere_GetMode(void) {
    return s_mode;
}

void Atmosphere_Update(float dt, Camera3D camera) {
    if (!s_ready || dt <= 0.0f || !isfinite(dt)) return;
    if (!AtmoFinite(camera.target) || s_count<=0) return;
    // Ambient tracers are decorative. Discard exceptional backlog instead of
    // running thousands of queries or teleporting through a long stalled step.
    dt=fminf(dt,8.0f/60.0f);
    s_time += dt;
    // Volume locked to the look-at point so the field always fills the view.
    s_center = camera.target;

    // Bound integration intervals in sharply turning/converging airflow. Cap
    // catch-up work after exceptional stalls; ordinary frames use <= 1/60 s.
    AtmoAirContext air=Atmosphere_AirContext();
    int steps = air.uniformWind?1:(int)fminf(ceilf(dt * 60.0f),8.0f);
    if (steps<1) steps=1;
    float stepDt = dt / (float)steps;
    for (int i = 0; i < s_count; i++) {
        Mote *m = &s_motes[i];
        if (!AtmoFinite(m->pos)||!AtmoFinite(m->velocity)) SeedMote(m,&air);
        m->phase += dt * m->swaySpd;
        // All authored twinkle frequencies are multiples of 0.1, so 20*pi
        // is a common phase period; avoids precision loss over long sessions.
        if (m->phase>=62.831853f) m->phase-=62.831853f;
        // Size changes drag response time, not eventual air speed.
        float response = (s_mode == ATMO_MODE_WAR_EMBERS ? 3.0f : 2.0f) *
                         0.06f / fmaxf(m->size, 0.02f);
        float follow = -expm1f(-response * stepDt);
        float lag = follow / response;
        for (int step = 0; step < steps; step++) {
            // Predict the midpoint along the existing trajectory instead of
            // holding the entry velocity field constant across a whole frame.
            Vector3 midpoint = {
                m->pos.x + m->velocity.x * stepDt * 0.5f,
                m->pos.y + m->velocity.y * stepDt * 0.5f,
                m->pos.z + m->velocity.z * stepDt * 0.5f
            };
            float sampleTime = (float)(s_time - dt + ((double)step + 0.5) * stepDt);
            Vector3 target = Vector3Add(
                Atmosphere_Airflow(&air,midpoint,sampleTime), m->drift);
            if (!AtmoFinite(target)) target=m->drift;
            // Exact drag relaxation and displacement for this midpoint sample.
            Vector3 displacement = {
                target.x * stepDt + (m->velocity.x - target.x) * lag,
                target.y * stepDt + (m->velocity.y - target.y) * lag,
                target.z * stepDt + (m->velocity.z - target.z) * lag
            };
            m->velocity.x += (target.x - m->velocity.x) * follow;
            m->velocity.y += (target.y - m->velocity.y) * follow;
            m->velocity.z += (target.z - m->velocity.z) * follow;
            m->pos.x = WrapAxis(m->pos.x + displacement.x, s_center.x, s_extent.x);
            m->pos.y = WrapAxis(m->pos.y + displacement.y, s_center.y, s_extent.y);
            m->pos.z = WrapAxis(m->pos.z + displacement.z, s_center.z, s_extent.z);
        }
    }
}

void Atmosphere_Draw(Camera3D camera) {
    if (!s_ready || s_count <= 0 || !s_dotTex.id ||
        !AtmoFinite(camera.position)||!AtmoFinite(camera.target)||!AtmoFinite(camera.up)) return;
    Vector3 forward=Vector3Subtract(camera.target,camera.position);
    float len2=Vector3LengthSqr(forward);
    if (!(len2>1e-12f)||!isfinite(len2)) return;
    forward=Vector3Scale(forward,1.0f/sqrtf(len2));
    Vector3 right={forward.y*camera.up.z-forward.z*camera.up.y,
                   forward.z*camera.up.x-forward.x*camera.up.z,
                   forward.x*camera.up.y-forward.y*camera.up.x};
    len2=Vector3LengthSqr(right);
    if (!(len2>1e-12f)||!isfinite(len2)) return;
    right=Vector3Scale(right,1.0f/sqrtf(len2));
    Vector3 up={right.y*forward.z-right.z*forward.y,
                right.z*forward.x-right.x*forward.z,
                right.x*forward.y-right.y*forward.x};
    // One camera basis and one shared textured quad batch. Keep additive VFX
    // state ownership in the existing render scope. Spherical glints face the
    // actual view plane (including camera pitch/roll).
    VFXRenderScope scope={0};
    bool begun=false;
    for (int i=0;i<s_count;++i) {
        const Mote *m=&s_motes[i];
        if (!AtmoFinite(m->pos)) continue;
        Vector3 delta=Vector3Subtract(m->pos,camera.position);
        if (delta.x*forward.x+delta.y*forward.y+delta.z*forward.z < -m->size) continue;
        float fade=MoteBoundaryFade(m->pos);
        if (!(fade>0.0f)) continue;
        float tw=s_mode==ATMO_MODE_WAR_EMBERS ?
            .4f+.6f*sinf(m->phase*2.8f)*sinf(m->phase*1.3f) : .7f+.3f*sinf(m->phase*1.7f);
        float b=m->bright*tw*fade;
        if (!(b>=1.0f/255.0f)) continue;
        Color c={(unsigned char)fminf(255.0f,s_tint.r*b),
                 (unsigned char)fminf(255.0f,s_tint.g*b),
                 (unsigned char)fminf(255.0f,s_tint.b*b),255};
        if (!(c.r||c.g||c.b)) continue;
        if (!begun) {
            scope=VFXRender_BeginDraw(VFX_RENDER_PASS_EMISSION,VFX_SURFACE_ADDITIVE,false);
            if (!scope.active) return;
            rlCheckRenderBatchLimit(s_count*4);
            rlSetTexture(s_dotTex.id);rlBegin(RL_QUADS);begun=true;
        }
        // CCW facing camera, UV origin at top-left.
        Vector3 r=Vector3Scale(right,m->size*.5f),u=Vector3Scale(up,m->size*.5f);
        Vector3 bl=Vector3Subtract(Vector3Subtract(m->pos,r),u);
        Vector3 br=Vector3Subtract(Vector3Add(m->pos,r),u);
        Vector3 tr=Vector3Add(Vector3Add(m->pos,r),u);
        Vector3 tl=Vector3Add(Vector3Subtract(m->pos,r),u);
        rlColor4ub(c.r,c.g,c.b,c.a);
        rlTexCoord2f(0,1);rlVertex3f(bl.x,bl.y,bl.z);
        rlTexCoord2f(1,1);rlVertex3f(br.x,br.y,br.z);
        rlTexCoord2f(1,0);rlVertex3f(tr.x,tr.y,tr.z);
        rlTexCoord2f(0,0);rlVertex3f(tl.x,tl.y,tl.z);
    }
    if (begun) { rlEnd();rlSetTexture(0);VFXRender_EndDraw(&scope); }
}

void Atmosphere_Reset(void) {
    s_mode = ATMO_MODE_MOONLIGHT_DUST;
    s_tint = (Color){ 160, 190, 235, 255 };
    s_center = (Vector3){ 6.0f, 3.0f, 4.4f };
    s_extent = (Vector3){ 15.0f, 5.0f, 15.0f };
    s_count = 340;
    AtmoCacheFade();
    s_time = 0.0;
    if (!s_ready) return;
    AtmoAirContext air = Atmosphere_AirContext();
    for (int i = 0; i < s_count; i++) SeedMote(&s_motes[i], &air);
}

void Atmosphere_Unload(void) {
    if (s_dotTex.id != 0) UnloadTexture(s_dotTex);
    s_dotTex = (Texture2D){0};
    s_ready = false;
    s_time=0.0;
}
