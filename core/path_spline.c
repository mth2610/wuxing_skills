#include "core/path_spline.h"
#include <float.h>
#include <math.h>
#include <stdbool.h>

static inline bool Finite3(Vector3 v) {
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static inline Vector3 LerpSafe(Vector3 a, Vector3 b, double t) {
    if (t <= 0.0) return a;
    if (t >= 1.0) return b;
    return (Vector3){(float)((double)a.x + ((double)b.x-a.x)*t),
                     (float)((double)a.y + ((double)b.y-a.y)*t),
                     (float)((double)a.z + ((double)b.z-a.z)*t)};
}

static inline double DistSq(Vector3 a, Vector3 b) {
    const double x=(double)b.x-a.x, y=(double)b.y-a.y, z=(double)b.z-a.z;
    return x*x+y*y+z*z;
}

static inline bool FitsFloat(double x) {
    return isfinite(x) && fabs(x) <= FLT_MAX;
}

Vector3 GetBezierPoint(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t) {
    if (!isfinite(t) || !Finite3(p0) || !Finite3(p1) || !Finite3(p2) || !Finite3(p3))
        return (Vector3){0};
    if (t == 0.0f) return p0;
    if (t == 1.0f) return p3;
    // Preserve extrapolation for finite t outside [0,1]. Use double intermediates
    // to avoid overflow when the final position is representable.
    const double s=t, u=1.0-s, a=u*u*u, b=3*u*u*s, c=3*u*s*s, d=s*s*s;
    const double x=a*p0.x+b*p1.x+c*p2.x+d*p3.x;
    const double y=a*p0.y+b*p1.y+c*p2.y+d*p3.y;
    const double z=a*p0.z+b*p1.z+c*p2.z+d*p3.z;
    if (!FitsFloat(x) || !FitsFloat(y) || !FitsFloat(z)) return (Vector3){0};
    return (Vector3){(float)x,(float)y,(float)z};
}

Vector3 GetBezierTangent(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 target, float t) {
    const Vector3 fallback={1.0f,0.0f,0.0f};
    if (!isfinite(t) || !Finite3(p0) || !Finite3(p1) || !Finite3(p2) || !Finite3(target)) return fallback;
    const double s=t, u=1.0-s, a=u*u, b=2*u*s, c=s*s;
    // Factor 3 cancels on normalization. Double prevents squared-length
    // underflow/overflow for very small/large finite float coordinates.
    const double x=a*((double)p1.x-p0.x)+b*((double)p2.x-p1.x)+c*((double)target.x-p2.x);
    const double y=a*((double)p1.y-p0.y)+b*((double)p2.y-p1.y)+c*((double)target.y-p2.y);
    const double z=a*((double)p1.z-p0.z)+b*((double)p2.z-p1.z)+c*((double)target.z-p2.z);
    const double len=sqrt(x*x+y*y+z*z);
    if (!(len>0.0) || !isfinite(len)) return fallback;
    return (Vector3){(float)(x/len),(float)(y/len),(float)(z/len)};
}

// Hermite coefficients for a centripetal span (alpha = 0.5). All knot
// differences are computed directly, avoiding cancellation in cumulative knots.
PathSplineSpan PathSpline_PrepareCentripetal(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3) {
    PathSplineSpan s={0};
    s.linear=true;
    if (!Finite3(p1) || !Finite3(p2)) return s;
    s.start=p1; s.end=p2;
    if (!Finite3(p0) || !Finite3(p3)) return s;
    const double d0=DistSq(p0,p1), d1=DistSq(p1,p2), d2=DistSq(p2,p3);
    if (d1 <= 1e-12) return s;
    const double h=sqrt(sqrt(d1));
    // Repeated outer controls are treated as extrapolated endpoints, matching
    // weapon trail's previous endpoint handling without manufacturing points.
    const bool left=d0<=1e-12, right=d2<=1e-12;
    const double a=left?h:sqrt(sqrt(d0)), c=right?h:sqrt(sqrt(d2));
    const double w0=h*h/(a*(a+h)), w1=a/(a+h);
    const double w2=c/(h+c), w3=h*h/(c*(h+c));
    const float v0[3]={p0.x,p0.y,p0.z}, v1[3]={p1.x,p1.y,p1.z};
    const float v2[3]={p2.x,p2.y,p2.z}, v3[3]={p3.x,p3.y,p3.z};
    float A[3], B[3], C[3];
    for (int i=0;i<3;++i) {
        const double d=(double)v2[i]-v1[i];
        const double m1=left?d:w0*((double)v1[i]-v0[i])+w1*d;
        const double m2=right?d:w2*d+w3*((double)v3[i]-v2[i]);
        const double aa=m1+m2-2*d, bb=3*d-2*m1-m2;
        if (!FitsFloat(aa) || !FitsFloat(bb) || !FitsFloat(m1)) return s;
        A[i]=(float)aa; B[i]=(float)bb; C[i]=(float)m1;
    }
    s.a=(Vector3){A[0],A[1],A[2]};
    s.b=(Vector3){B[0],B[1],B[2]};
    s.c=(Vector3){C[0],C[1],C[2]};
    s.linear=false;
    return s;
}

Vector3 PathSpline_Evaluate(const PathSplineSpan *s, float t) {
    if (!s) return (Vector3){0};
    if (isnan(t) || t<=0.0f) return s->start;
    if (t>=1.0f) return s->end;
    if (s->linear) return LerpSafe(s->start,s->end,t);
    Vector3 v={s->start.x+t*(s->c.x+t*(s->b.x+t*s->a.x)),
               s->start.y+t*(s->c.y+t*(s->b.y+t*s->a.y)),
               s->start.z+t*(s->c.z+t*(s->b.z+t*s->a.z))};
    return Finite3(v)?v:LerpSafe(s->start,s->end,t);
}

Vector3 CatmullRom_Centripetal(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t) {
    if (isnan(t) || t<=0.0f) return Finite3(p1)?p1:(Vector3){0};
    if (t>=1.0f) return Finite3(p2)?p2:(Vector3){0};
    PathSplineSpan s=PathSpline_PrepareCentripetal(p0,p1,p2,p3);
    return PathSpline_Evaluate(&s,t);
}

int SamplePath(const Vector3 *path, int pathCount, float spacing, Vector3 *outSegments, int maxSegments) {
    if (!path || !outSegments || pathCount<=0 || maxSegments<=0 ||
        !isfinite(spacing) || spacing<=0.0f || !Finite3(path[0])) return 0;
    outSegments[0]=path[0];
    int count=1;
    if (count==maxSegments) return count;
    // Carry residual distance across edges instead of summing unbounded float
    // arc lengths. The output buffer is checked BEFORE every write.
    const double step=spacing;
    double remaining=step;
    for (int i=0;i<pathCount-1;++i) {
        const Vector3 a=path[i], b=path[i+1];
        if (!Finite3(b)) break;
        const double length=sqrt(DistSq(a,b));
        if (length==0.0) continue;
        double offset=remaining;
        while (offset<=length) {
            outSegments[count++]=LerpSafe(a,b,offset/length);
            if (count==maxSegments) return count;
            const double next=offset+step;
            // For spacing below double resolution at this scale there is no
            // meaningful next sample; return the valid prefix rather than stall.
            if (!(next>offset)) return count;
            offset=next;
        }
        remaining=offset-length;
    }
    return count;
}
