// Fissure passage with two open ends. The same stations drive the baked
// interior, exposed bedrock, portal returns and pedestrian clearance.
#include "maps/toolkit/map_karst.h"
#include "maps/toolkit/map_village_kit.h"
#include "raymath.h"
#include <math.h>

enum { KARST_RUN = 60, KARST_ARC = 40 };

typedef struct {
    float along, center, halfWidth, height;
} KarstSection;

typedef struct {
    Vector3 p;
    Vector2 uv;
    Color tint;
} KarstVertex;

Vector3 MapKarst_Point(const MapKarst *c, float a, float b, float h)
{
    return (Vector3){c->center.x+a*c->axis.x-b*c->axis.y, c->center.y+h,
                     c->center.z+a*c->axis.y+b*c->axis.x};
}

static float KarstBand(float x, float center, float span)
{
    float d = Clamp(fabsf(x-center)/span,0,1);
    return 1-d*d*(3-2*d);
}

static KarstSection KarstSlice(const MapKarst *c, int i)
{
    const float t = (float)i/KARST_RUN;
    const float a = (t-0.5f)*c->length;
    const float throat = KarstBand(t,0.52f,0.16f);
    const float drift = 0.55f*sinf(t*7.4f-0.64f)*sinf(t*PI)+0.16f*sinf(a*0.79f);
    const float half = 2.14f + 0.22f*sinf(a*0.68f) + 0.095f*cosf(a*1.95f);
    const float height = c->height*(0.69f+0.30f*KarstBand(t,0.29f,0.32f)
                                  +0.20f*KarstBand(t,0.78f,0.21f))
                       + 0.32f*sinf(1.3f*a) - 0.65f*throat;
    return (KarstSection){a,drift,Lerp(half,0.92f,throat),height};
}

// First four courses shield the full walking envelope. Above the shoulders,
// displaced bedding planes form projecting shelves and a twisting roof joint.
static KarstVertex KarstWall(const MapKarst *c, KarstSection s, int j, bool outside, Color tint)
{
    const float v = (float)j/KARST_ARC, theta = v*PI;
    const float a = s.along, side = cosf(theta), top = sinf(theta);
    const float edge = fminf(j,KARST_ARC-j);
    const float high = Clamp((edge-4)/6,0,1);
    const float k = a*0.51f + theta*3.4f;
    const float fissure = sinf(2.27f*a+theta*4.4f)*cosf(9.3f*theta-a*0.79f);
    const float flake = 0.13f*sinf(4.21f*a+12.7f*theta)+0.22f*fissure;
    float b,h,offset;
    Color col;
    if (outside) {
        const float shoulder = 0.86f+0.10f*cosf(0.47f*a)+0.04f*sinf(k);
        b = c->ridgeRadius*side*shoulder + top*(0.87f*sinf(k)+flake);
        h = -3.6f+top*(c->height+8.9f+1.5f*sinf(a*0.52f+theta)+0.83f*cosf(k)+flake);
        // Sink the toes into the hillside and erode the exposed brow.
        offset = (0.74f*cosf(5*theta+a*0.35f)+flake)*top;
        const float moss = Clamp(0.82f*top*top*top+0.29f*sinf(k)+0.22f*fissure,0,1);
        col = ColorLerp((Color){207,210,208,255},(Color){111,137,81,255},moss);
    } else {
        const float width = Lerp(1,powf(fabsf(side),0.74f),high);
        const float reach = s.halfWidth*width + high*(0.28f*sinf(k)+flake)*fabsf(side);
        b = s.center + (j < KARST_ARC/2 ? reach : -reach)
          + high*(0.57f*sinf(0.85f*a+1.7f*theta)+0.16f*fissure);
        // Common floor, shin and shoulder samples simplify the collision envelope.
        const float arch = sinf(0.5f*PI*(edge-4)/(0.5f*KARST_ARC-4));
        h = edge == 0 ? -0.65f : edge <= 4 ? 0.56f*edge :
            2.24f+(s.height-2.24f)*arch+high*(0.40f*sinf(7.4f*theta+a)+flake);
        offset = high*0.24f*fissure;
        const float depth = c->length*0.5f-fabsf(a);
        const float daylight = 0.53f+0.47f*expf(-depth*0.29f);
        const float wet = Clamp(0.51f+0.27f*cosf(k)+0.23f*fissure-0.14f*h,0,1);
        col = ColorLerp((Color){227,221,206,255},(Color){117,134,122,255},wet);
        col = ColorBrightness(col,daylight-1.0f);
    }
    const float u = (a+offset)*0.285f;
    const float w = outside ? v*c->ridgeRadius*0.88f :
        v*(2*c->height+3.9f)*0.26f+0.04f*sinf(k)+0.025f*fissure;
    return (KarstVertex){MapKarst_Point(c,a+offset,b,h),{u,w},ColorTint(col,tint)};
}

static void KarstQuad(Texture2D tex, KarstVertex a, KarstVertex b, KarstVertex c, KarstVertex d)
{
    VillageBake_EmitQuad(tex,false,a.p,a.uv,a.tint,b.p,b.uv,b.tint,c.p,c.uv,c.tint,d.p,d.uv,d.tint);
}

// Several layers turn from the cave wall back to the weathered face.
// Both boundary rings are reused exactly, including their displaced vertices.
static KarstVertex KarstLip(const MapKarst *c, KarstVertex inner, KarstVertex outer,
                            int j, int end, float t, Color tint)
{
    Vector3 p = Vector3Lerp(inner.p,outer.p,t);
    float theta = PI*j/KARST_ARC;
    const float fracture = sinf(5.7f*theta+7*t+end)*cosf(16*theta-4*t);
    float ledge = 4*t*(1-t)*(1.08f+0.59f*sinf(6*theta+end)+0.39f*cosf(23*theta+14*t)
                              +0.58f*fracture);
    p.y += 1.4f*t*(1-t)*fracture;
    p.x += end*c->axis.x*ledge;
    p.z += end*c->axis.y*ledge;
    const float b = (p.z-c->center.z)*c->axis.x-(p.x-c->center.x)*c->axis.y;
    const float runoff = 0.28f*cosf(2*b+0.08f*p.y)+0.22f*sinf(theta*9)+0.16f*fracture;
    const float stain = Clamp(0.20f+runoff+0.46f*t+0.34f*KarstBand(p.y,c->center.y,2.4f),0,1);
    Color col = ColorLerp((Color){223,218,204,255},(Color){96,118,75,255},stain);
    return (KarstVertex){p,{b*0.29f,(p.y+0.4f*ledge)*0.29f},ColorTint(col,tint)};
}

void MapKarst_Outcrop(Vector3 base, Vector3 size, float phase, Color tint)
{
    const Texture2D tex = VillageBake_IsShadow() ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_KARST);
    enum { SIDES = 12 };
    KarstVertex ring[2][SIDES+1];
    const float levels[] = {0,0.18f,0.67f,0.87f,0.98f};
    const float radii[] = {0.39f,0.49f,0.48f,0.43f,0.32f};
    for (int layer=0; layer<5; ++layer) {
        const int r=layer&1;
        const Color col=ColorBrightness(tint,-0.38f+0.08f*layer);
        for (int j=0; j<=SIDES; ++j) {
            const float theta=(j%SIDES)*(2*PI/SIDES);
            const float x=cosf(theta), z=sinf(theta);
            const float fault=sinf(theta*3+phase)+0.48f*cosf(theta*5-phase+layer);
            const float d=radii[layer]*(1+0.10f*fault)/powf(x*x*x*x+z*z*z*z,0.25f);
            const Vector3 p={base.x+size.x*(x*d+0.02f*layer*sinf(phase)),
                             base.y+size.y*(levels[layer]+0.046f*fault+0.046f*x),
                             base.z+size.z*z*d};
            KarstVertex *row=ring[r], *prev=ring[1-r];
            row[j]=(KarstVertex){p,{j*(size.x+size.z)*0.47f/SIDES+phase,p.y*0.29f},col};
            if (!j) continue;
            if (layer) KarstQuad(tex,prev[j-1],row[j-1],row[j],prev[j]);
            if (layer==0 || layer==4) {
                Vector3 center=base;
                if (layer) center.y+=size.y;
                const Vector3 a=row[layer ? j : j-1].p, b=row[layer ? j-1 : j].p;
                VillageBake_EmitTri(tex,false,center,(Vector2){center.x*.29f,center.z*.29f},col,
                                    a,(Vector2){a.x*.29f,a.z*.29f},col,b,(Vector2){b.x*.29f,b.z*.29f},col);
            }
        }
    }
}

static void KarstFloor(const MapKarst *c, Texture2D tex, Color tint)
{
    KarstVertex rows[2][13];
    for (int i = 0; i <= KARST_RUN; ++i) {
        KarstSection s = KarstSlice(c,i);
        int r = i&1, prev = 1-r;
        for (int j = 0; j <= 12; ++j) {
            const float t = (j-6)/6.0f, b = s.center+t*(s.halfWidth+0.18f);
            const float debris = t*t*(0.06f+0.065f*sinf(i*2.37f+j*1.94f));
            const float light = expf(-(c->length*0.5f-fabsf(s.along))*0.31f);
            Color col = ColorLerp((Color){140,133,119,255},(Color){211,196,168,255},light);
            col = ColorBrightness(col,-0.34f*t*t);
            rows[r][j] = (KarstVertex){MapKarst_Point(c,s.along,b,0.032f+debris),
                                       {s.along*0.76f,b*0.78f},ColorTint(col,tint)};
            // Embed small spalls in the contact shadow. Leave the walking strip clear.
            if ((j==1 || j==11) && t*t*s.halfWidth>0.95f) {
                const float scatter = sinf(i*2.47f+j)*cosf(i*0.34f-j*4.19f);
                if (scatter>0.38f) {
                    const float width=0.12f+0.23f*scatter;
                    Vector3 foot=rows[r][j].p;
                    foot.y-=0.075f;
                    MapKarst_Outcrop(foot,(Vector3){width,width*0.64f+0.05f,width*0.72f},
                                     i+j,ColorTint(col,tint));
                }
            }
            if (i && j) KarstQuad(tex,rows[prev][j-1],rows[prev][j],rows[r][j],rows[r][j-1]);
        }
    }
}

void MapKarst_Draw(const MapKarst *c, Color tint, bool proxy)
{
    const Texture2D tex = VillageBake_IsShadow() ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_KARST);
    const int stride = proxy ? 5 : 1;
    KarstVertex rings[2][2][KARST_ARC+1];
    int r = 0;
    for (int i = 0; i <= KARST_RUN; i += stride, r ^= 1) {
        const KarstSection s = KarstSlice(c,i);
        for (int j = 0; j <= KARST_ARC; j += stride) {
            const int k = j-stride;
            for (int outer = 0; outer < 2; ++outer) {
                KarstVertex *row = rings[r][outer], *prev = rings[1-r][outer];
                row[j] = KarstWall(c,s,j,outer,tint);
                if (!i || !j) continue;
                if (outer) KarstQuad(tex,prev[k],row[k],row[j],prev[j]);
                else KarstQuad(tex,prev[k],prev[j],row[j],row[k]);
            }
            if (j && (i == 0 || i == KARST_RUN)) {
                const int end = i ? 1 : -1;
                int p = i ? j : k, q = i ? k : j;
                KarstVertex a = KarstLip(c,rings[r][0][p],rings[r][1][p],p,end,0,tint);
                KarstVertex b = KarstLip(c,rings[r][0][q],rings[r][1][q],q,end,0,tint);
                for (int layer = stride; layer <= 5; layer += stride) {
                    KarstVertex d = KarstLip(c,rings[r][0][p],rings[r][1][p],p,end,layer/5.0f,tint);
                    KarstVertex e = KarstLip(c,rings[r][0][q],rings[r][1][q],q,end,layer/5.0f,tint);
                    KarstQuad(tex,a,d,e,b);
                    a=d; b=e;
                }
            }
        }
    }
    if (!proxy && !VillageBake_IsShadow()) KarstFloor(c,tex,tint);
}

// Interpolate the same two wall stations used by the full-detail mesh.
static KarstSection KarstAt(const MapKarst *c,float a)
{
    const float sample = Clamp((a/c->length+0.5f)*KARST_RUN,0,KARST_RUN);
    const int i = (int)fminf(sample,KARST_RUN-1);
    const KarstSection p = KarstSlice(c,i), q = KarstSlice(c,i+1);
    const float t = sample-i;
    return (KarstSection){a,Lerp(p.center,q.center,t),Lerp(p.halfWidth,q.halfWidth,t),
                          Lerp(p.height,q.height,t)};
}

Vector3 MapKarst_WallPoint(const MapKarst *c, float along, int side, float h, float inset)
{
    const KarstSection s = KarstAt(c,along);
    return MapKarst_Point(c,along,s.center+side*(s.halfWidth-inset),h);
}

void MapKarst_Resolve(const MapKarst *c, Vector3 *pos, float radius)
{
    const float x = pos->x-c->center.x, z = pos->z-c->center.z;
    const float a = x*c->axis.x+z*c->axis.y, b = z*c->axis.x-x*c->axis.y;
    const float half = c->length*0.5f;
    if (fabsf(a)>half+radius || fabsf(b)>c->ridgeRadius+radius || pos->y>c->center.y+c->height+4) return;
    const KarstSection s = KarstAt(c,a);
    const float center = s.center, inner = s.halfWidth;
    const float side = b < center ? -1 : 1;
    const float theta = side > 0 ? 0 : PI;
    const float outer = c->ridgeRadius*(0.86f+0.10f*cosf(a*0.47f)+0.04f*sinf(a*0.51f+theta*3.4f));
    const float wall = side*center+inner;
    const float into = side*b-wall+radius;
    const float out = outer+radius-side*b;
    const float end = half+radius-fabsf(a);
    if (into<=0 || out<=0) return;
    if (end < fminf(into,out)) {
        pos->x += copysignf(end,a)*c->axis.x;
        pos->z += copysignf(end,a)*c->axis.y;
    } else {
        const float shift = side*(into<out ? -into : out);
        pos->x -= shift*c->axis.y;
        pos->z += shift*c->axis.x;
    }
}
