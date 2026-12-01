/* Private CPU -> shader packet encoding. Included by the renderer and its
 * headless upload-contract test; shader ids are not public FogVolumeShape ids. */
#include <math.h>
static inline Vector4 VolumetricFog_PackPositionShape(const LocalFogVolume *volume) {
    float shaderShape;
    switch (volume->shape) {
        case FOG_SHAPE_SPHERE: shaderShape = 1.0f; break;
        case FOG_SHAPE_CYLINDER: shaderShape = 2.0f; break;
        case FOG_SHAPE_BOX:
        default: shaderShape = 0.0f; break;
    }
    return (Vector4){volume->position.x, volume->position.y, volume->position.z,
                     shaderShape};
}

static inline bool FogFiniteVector(Vector3 v) {
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static inline bool VolumetricFog_PackVolumeEx(const LocalFogVolume *v, Vector3 camera,
    Vector3 forward, float maxDist, bool ortho, bool allowZeroDensity,
    Vector4 *pos, Vector4 *extent, Vector4 *color, float *outLifeEnvelope) {
    if (!v || !v->active || !FogFiniteVector(v->position) || !FogFiniteVector(v->extents) ||
        !isfinite(v->density) || v->density < 0.0f) return false;
    if (!allowZeroDensity && !(v->density > 0.0f)) return false;
    Vector3 e=v->extents;
    // Sphere supports ellipsoid extents; zero y/z use x. Cylinder keeps the
    // established circular x radius (z is optional in the public contract).
    if (v->shape==FOG_SHAPE_SPHERE) {
        if (e.y==0.0f) e.y=e.x;
        if (e.z==0.0f) e.z=e.x;
    } else if (v->shape==FOG_SHAPE_CYLINDER) e.z=e.x;
    else if (v->shape!=FOG_SHAPE_BOX) return false;
    if (!(e.x>0 && e.y>0 && e.z>0)) return false;
    e.x=fmaxf(e.x,0.001f); e.y=fmaxf(e.y,0.001f); e.z=fmaxf(e.z,0.001f);
    float lifeEnv = 1.0f;
    if (v->maxLifetime>0.0f) {
        if (!isfinite(v->maxLifetime) || !isfinite(v->lifetime)) return false;
        float r=fminf(1.0f,fmaxf(0.0f,v->lifetime/v->maxLifetime));
        lifeEnv=fminf(1.0f,fminf((1.0f-r)/0.15f,r/0.25f));
    }
    float den=v->density*lifeEnv;
    if (!allowZeroDensity && !(den>0.0f)) return false;
    if (allowZeroDensity && !(lifeEnv>0.0f)) return false;
    // World-space AABB projection along the camera axis; valid for both
    // orthographic and perspective rays whose length is <= maxDist.
    double dx=(double)v->position.x-camera.x,dy=(double)v->position.y-camera.y,dz=(double)v->position.z-camera.z;
    double z=dx*forward.x+dy*forward.y+dz*forward.z;
    double r=fabs((double)forward.x)*e.x+fabs((double)forward.y)*e.y+fabs((double)forward.z)*e.z;
    if (z+r<0.0 || z-r>maxDist) return false;
    if (!ortho) {
        // Conservative distance test against the enclosing AABB, not its centre.
        dx=fmax(0.0,fabs(dx)-e.x); dy=fmax(0.0,fabs(dy)-e.y); dz=fmax(0.0,fabs(dz)-e.z);
        if (dx*dx+dy*dy+dz*dz>(double)maxDist*maxDist) return false;
    }
    *pos=VolumetricFog_PackPositionShape(v);
    *extent=(Vector4){e.x,e.y,e.z,den};
    *color=(Vector4){v->color.r/255.0f,v->color.g/255.0f,v->color.b/255.0f,
        isfinite(v->edgeSoftness)?fminf(0.99f,fmaxf(0.1f,v->edgeSoftness)):0.8f};
    if (outLifeEnvelope) *outLifeEnvelope = lifeEnv;
    return true;
}

static inline bool VolumetricFog_PackVolume(const LocalFogVolume *v, Vector3 camera,
    Vector3 forward, float maxDist, bool ortho, Vector4 *pos, Vector4 *extent, Vector4 *color) {
    return VolumetricFog_PackVolumeEx(v, camera, forward, maxDist, ortho, false, pos, extent, color, NULL);
}
