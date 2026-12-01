// Component-neutral spatial Motion ABI v1. Scene/body bindings remain 5/6.
#ifndef WUXING_MOTION_FIELDS_GLSL
#define WUXING_MOTION_FIELDS_GLSL
#define MOTION_GPU_FLAG_PRESSURE_WAVE 32u
#define MOTION_GPU_FLAG_TOROIDAL 64u
#define MOTION_GPU_FLAG_DIRECTIONAL_WAVE 128u
#define MOTION_GPU_FLAG_WAKE 256u
#define MOTION_GPU_FLAG_MULTISCALE_FLOW 512u
#define MOTION_GPU_FLAG_TERRAIN_WAVE 1024u
#define MOTION_GPU_FLAG_THERMAL_PLUME 2048u
#define MOTION_GPU_FLAG_OBSTACLES 4096u
struct MotionGpuLaw { vec4 forceType, accelerationMagnitude, centerStiffness, params, procedural; };
struct MotionGpuField {
    uvec4 identity;
    vec4 volume, halfExtents, capsuleA, capsuleB;
    vec4 position, axisX, axisY, axisZ, frameVelocity, angularVelocity;
    vec4 flowVelocity, flowAxis, flowParams;
    vec4 trajectory[64], points[64], tangents[64], normals[64];
    MotionGpuLaw laws[8];
};
struct MotionGpuBody {
    uvec4 meta;
    vec4 body0, body1, body2, body3, acceleration, force;
    uvec4 laneHandles;
    vec4 laneOffsets[4];
};
layout(std430,binding=5) readonly buffer MotionSceneBuffer {
    uvec4 motionMeta;
    vec4 zoneDirectionStrength, zoneNoise;
    MotionGpuField motionFields[];
};
layout(std430,binding=6) buffer MotionBodyBuffer { MotionGpuBody motionBodies[]; };
bool mFinite(vec3 p) { return !any(isnan(p)) && !any(isinf(p)); }
bool mFiniteFloat(float x) { return !isnan(x) && !isinf(x); }
int mCount(float x,int cap) {return mFiniteFloat(x)?int(clamp(x,0.0,float(cap))):0;}
int mFieldCount() {return motionMeta.y==1u?int(min(min(motionMeta.x,32u),uint(motionFields.length()))):0;}
// Replaced const int motionPerm[256] with a stateless integer hash: a 256-element
// dynamically-indexed constant array causes Mali Vulkan's alloca2const pass to OOM.
int mPerm(int i) {
    uint x = uint(i & 255);
    x = ((x >> 16u) ^ x) * 0x45d9f3bu;
    x = ((x >> 16u) ^ x) * 0x45d9f3bu;
    x = (x >> 16u) ^ x;
    return int(x & 255u);
}
float mGrad(int hash,vec3 p) {
    int h=hash&15;float u=h<8?p.x:p.y;
    float v=h<4?p.y:((h==12 || h==14)?p.x:p.z);
    return ((h&1)!=0?-u:u)+((h&2)!=0?-v:v);
}
float motionPerlin(vec3 p) {
    if(!mFinite(p)) return 0.0;
    // Periodic lattice; reduce before int conversion only for extreme coordinates.
    vec3 cellFloor=floor(p);
    ivec3 cell=all(lessThan(abs(cellFloor),vec3(2147483520.0)))?
        (ivec3(cellFloor)&ivec3(255)):ivec3(mod(cellFloor,256.0));vec3 q=fract(p);
    vec3 u=q*q*q*(q*(q*6.0-15.0)+10.0);
    int a=mPerm(cell.x)+cell.y,b=mPerm(cell.x+1)+cell.y;
    int aa=mPerm(a)+cell.z,ab=mPerm(a+1)+cell.z;
    int ba=mPerm(b)+cell.z,bb=mPerm(b+1)+cell.z;
    return mix(mix(mix(mGrad(mPerm(aa),q),mGrad(mPerm(ba),q-vec3(1,0,0)),u.x),
        mix(mGrad(mPerm(ab),q-vec3(0,1,0)),mGrad(mPerm(bb),q-vec3(1,1,0)),u.x),u.y),
        mix(mix(mGrad(mPerm(aa+1),q-vec3(0,0,1)),mGrad(mPerm(ba+1),q-vec3(1,0,1)),u.x),
        mix(mGrad(mPerm(ab+1),q-vec3(0,1,1)),mGrad(mPerm(bb+1),q-vec3(1,1,1)),u.x),u.y),u.z);
}
vec3 mNorm(vec3 v) { float q=dot(v,v);return q>1e-12 && mFiniteFloat(q)?v*inversesqrt(q):vec3(0); }
vec3 mLimit(vec3 v,float cap) {
    if(!mFinite(v) || !mFiniteFloat(cap) || cap<=0.0) return vec3(0);
    float q=dot(v,v), c=cap*cap;
    if(mFiniteFloat(q)) return q>c?v*(cap*inversesqrt(q)):v;
    float m=max(abs(v.x),max(abs(v.y),abs(v.z)));vec3 u=v/m;
    return (cap/m<length(u))?u*(cap/length(u)):v;
}
vec3 mRotate(vec3 v,vec3 axis,float angle) {
    float c=cos(angle),s=sin(angle);
    return v*c+cross(axis,v)*s+axis*dot(axis,v)*(1.0-c);
}
vec3 mLegacyCurl(vec3 p) {
    float e=.1;vec3 dx=vec3(e,0,0),dy=vec3(0,e,0),dz=vec3(0,0,e);
    return vec3((motionPerlin(p+dy+vec3(67.234))-motionPerlin(p-dy+vec3(67.234)))
        -(motionPerlin(p+dz+vec3(31.416))-motionPerlin(p-dz+vec3(31.416))),
        (motionPerlin(p+dz)-motionPerlin(p-dz))
        -(motionPerlin(p+dx+vec3(67.234))-motionPerlin(p-dx+vec3(67.234))),
        (motionPerlin(p+dx+vec3(31.416))-motionPerlin(p-dx+vec3(31.416)))
        -(motionPerlin(p+dy)-motionPerlin(p-dy)))/(2.0*e);
}
mat3 mAxes(int fi) { return mat3(motionFields[fi].axisX.xyz,motionFields[fi].axisY.xyz,motionFields[fi].axisZ.xyz); }
struct MPath { vec3 p,t,n,b; };
MPath mPath(int fi,vec3 p) {
    int count=mCount(motionFields[fi].halfExtents.w,64);float best=1e30;
    int bestSeg=0;vec3 bestPos=vec3(0);
    for(int i=0;i<count-1;i++) {
        vec3 a=motionFields[fi].points[i].xyz,d=motionFields[fi].points[i+1].xyz-a;
        float dsq=dot(d,d);
        float t=dsq>1e-10?clamp(dot(p-a,d)/dsq,0.0,1.0):0.0;
        vec3 proj=a+t*d;
        vec3 e=p-proj;
        float distSq=dot(e,e);
        if(distSq<best) { best=distSq; bestSeg=i; bestPos=proj; }
    }
    MPath q;q.p=bestPos;
    q.t=motionFields[fi].tangents[bestSeg].xyz;
    q.n=motionFields[fi].normals[bestSeg].xyz;
    q.b=cross(q.t,q.n);
    return q;
}
float mWeight(int fi,vec3 p,vec3 nearest) {
    int shape=int(motionFields[fi].identity.y);
    float r=motionFields[fi].volume.x,core=motionFields[fi].volume.y;
    if(shape==2) {
        if(any(lessThanEqual(motionFields[fi].halfExtents.xyz,vec3(0)))) return 0.0;
        vec3 q=abs(p)/motionFields[fi].halfExtents.xyz;
        float d=max(q.x,max(q.y,q.z));
        if(d<=core) return 1.0;
        if(d>=1.0) return 0.0;
        float x=(d-core)/max(1.0-core,.0001);
        return 1.0-x*x*(3.0-2.0*x);
    }
    if(!(r>0.0)) return 0.0;
    vec3 diff;
    if(shape==1) {
        vec3 a=motionFields[fi].capsuleA.xyz,v=motionFields[fi].capsuleB.xyz-a;
        float sq=dot(v,v);float t=sq>1e-10?clamp(dot(p-a,v)/sq,0.0,1.0):0.0;
        diff=p-a-t*v;
    } else diff=p-(shape==3?nearest:vec3(0));
    float distSq=dot(diff,diff);
    if(distSq>=r*r) return 0.0;
    float coreR=r*core;
    if(distSq<=coreR*coreR) return 1.0;
    float d=sqrt(distSq)/r;
    float x=(d-core)/max(1.0-core,.0001);
    return 1.0-x*x*(3.0-2.0*x);
}
float mRadius(int fi) {
    vec3 h=motionFields[fi].halfExtents.xyz;
    return motionFields[fi].identity.y==2u?min(h.x,min(h.y,h.z)):motionFields[fi].volume.x;
}
// Curl of the weighted vector potential, matching the CPU boundary formula.
// The GPU lattice hash remains intentionally different (Mali compiler workaround).
vec3 mCurl(int fi,vec3 p,vec3 nearest,float age,float speed,float eddy,float life) {
    if(speed<=0.0 || life<=0.0) return vec3(0);
    if(eddy<=0.0) eddy=mRadius(fi)*.25;
    if(!(eddy>0.0)) return vec3(0);
    float invEddy=1.0/eddy;
    vec3 q=p*invEddy+age*speed*invEddy*vec3(.37,.51,.29);
    const float step=0.02;
    float h=eddy*step;
    if(!mFinite(q) || !(h>0.0) || !mFiniteFloat(h)) return vec3(0);
    int shape=int(motionFields[fi].identity.y);
    float core=motionFields[fi].volume.y;
    float cr=motionFields[fi].volume.x*core-h;
    vec3 diff=p-(shape==3?nearest:vec3(0));
    bool deep=core>0.0 && ((shape==0 || shape==3) && cr>0.0 && dot(diff,diff)<=cr*cr);
    if(shape==2) deep=all(lessThanEqual(abs(p)+vec3(h),motionFields[fi].halfExtents.xyz*core));
    vec3 wp=vec3(1),wm=vec3(1);
    if(!deep) {
        wp=vec3(mWeight(fi,p+vec3(h,0,0),nearest),mWeight(fi,p+vec3(0,h,0),nearest),mWeight(fi,p+vec3(0,0,h),nearest));
        wm=vec3(mWeight(fi,p-vec3(h,0,0),nearest),mWeight(fi,p-vec3(0,h,0),nearest),mWeight(fi,p-vec3(0,0,h),nearest));
    }
    const vec3 dx=vec3(step,0,0),dy=vec3(0,step,0),dz=vec3(0,0,step);
    const vec3 c31=vec3(31.416),c67=vec3(67.234);
    float ax_y=wp.x*motionPerlin(q+dx+c31)-wm.x*motionPerlin(q-dx+c31);
    float ax_z=wp.x*motionPerlin(q+dx+c67)-wm.x*motionPerlin(q-dx+c67);
    float ay_x=wp.y*motionPerlin(q+dy)-wm.y*motionPerlin(q-dy);
    float ay_z=wp.y*motionPerlin(q+dy+c67)-wm.y*motionPerlin(q-dy+c67);
    float az_x=wp.z*motionPerlin(q+dz)-wm.z*motionPerlin(q-dz);
    float az_y=wp.z*motionPerlin(q+dz+c31)-wm.z*motionPerlin(q-dz+c31);
    return vec3(ay_z-az_y,az_x-ax_z,ax_y-ay_x)*(speed*life/(2.0*step));
}
// Opt-in analytical curl spectrum. Same hash and gradient convention as
// MotionFlow_HashNoiseDerivative; no dynamic permutation table on Mali.
vec3 mHashGradient(int h) {
    h &= 15;
    float u=(h&1)!=0?-1.0:1.0,v=(h&2)!=0?-1.0:1.0;
    vec3 g=vec3(0);
    if(h<8) g.x=u;else g.y=u;
    if(h<4) g.y+=v;else if(h==12||h==14) g.x+=v;else g.z+=v;
    return g;
}
// xyz=gradient in noise coordinates, w=value.
vec4 mNoiseDerivative(vec3 p) {
    if(!mFinite(p)) return vec4(0);
    vec3 cellFloor=floor(p);
    ivec3 cell=all(lessThan(abs(cellFloor),vec3(2147483520.0)))?
        (ivec3(cellFloor)&ivec3(255)):ivec3(mod(cellFloor,256.0));
    vec3 q=fract(p),u=q*q*q*(q*(q*6.0-15.0)+10.0);
    vec3 du=q*(q-1.0);du=30.0*du*du;
    vec4 result=vec4(0);
    for(int x=0;x<2;x++) {
        int hx=mPerm(cell.x+x)+cell.y;
        float wx=x!=0?u.x:1.0-u.x,dx=x!=0?du.x:-du.x;
        for(int y=0;y<2;y++) {
            int hy=mPerm(hx+y)+cell.z;
            float wy=y!=0?u.y:1.0-u.y,dy=y!=0?du.y:-du.y;
            for(int z=0;z<2;z++) {
                float wz=z!=0?u.z:1.0-u.z,dz=z!=0?du.z:-du.z;
                vec3 g=mHashGradient(mPerm(hy+z));
                float v=dot(g,q-vec3(float(x),float(y),float(z))),w=wx*wy*wz;
                result+=vec4(w*g+vec3(dx*wy*wz,wx*dy*wz,wx*wy*dz)*v,w*v);
            }
        }
    }
    return result;
}
vec3 mWeightGradient(int fi,vec3 p,vec3 nearest,float weight) {
    if(!(weight>0.0 && weight<1.0)) return vec3(0);
    int shape=int(motionFields[fi].identity.y);
    float d;vec3 grad;
    if(shape==2) {
        vec3 h=motionFields[fi].halfExtents.xyz,q=abs(p)/h;
        if(q.x>=q.y && q.x>=q.z) {d=q.x;grad=vec3((p.x<0.0?-1.0:1.0)/h.x,0,0);}
        else if(q.y>=q.z) {d=q.y;grad=vec3(0,(p.y<0.0?-1.0:1.0)/h.y,0);}
        else {d=q.z;grad=vec3(0,0,(p.z<0.0?-1.0:1.0)/h.z);}
    } else {
        vec3 center=shape==3?nearest:vec3(0);
        if(shape==1) {
            vec3 a=motionFields[fi].capsuleA.xyz,delta=motionFields[fi].capsuleB.xyz-a;
            float sq=dot(delta,delta);float t=sq>1e-12?clamp(dot(p-a,delta)/sq,0.0,1.0):0.0;
            center=a+t*delta;
        }
        vec3 diff=p-center;float len=length(diff),r=motionFields[fi].volume.x;
        if(!(len>0.0) || !(r>0.0)) return vec3(0);
        d=len/r;grad=diff*((1.0/len)/r);
    }
    float core=motionFields[fi].volume.y,inv=1.0/max(1.0-core,.0001);
    float x=clamp((d-core)*inv,0.0,1.0);
    return grad*(-6.0*x*(1.0-x)*inv);
}
// Legacy mCurl stays unchanged. 2..4 selects the analytic spectrum.
vec3 mCurlSpectrum(int fi,vec3 p,vec3 nearest,float age,float speed,float eddy,
                   float life,vec3 config) {
    int count=mCount(config.x,4);
    if(count<2) return mCurl(fi,p,nearest,age,speed,eddy,life);
    if(!(speed>0.0) || !(life>0.0)) return vec3(0);
    if(eddy<=0.0) eddy=mRadius(fi)*.25;
    if(!(eddy>0.0)||!mFiniteFloat(eddy)||!mFiniteFloat(age)) return vec3(0);
    float w=mWeight(fi,p,nearest);
    if(!(w>0.0)) return vec3(0);
    vec3 grad=mWeightGradient(fi,p,nearest,w);
    float lac=config.y>=1.25&&config.y<=4.0?config.y:2.0;
    float persistence=config.z>0.0&&config.z<=1.0?config.z:.5;
    float gain=1.0,sum=0.0;
    vec3 potential=vec3(0),curl=vec3(0);
    for(int i=0;i<count;i++,gain*=persistence,eddy/=lac) {
        sum+=gain;
        float inv=1.0/eddy,phase=age*speed*inv,amp=speed*gain;
        vec3 q=p*inv+phase*vec3(.37,.51,.29)+float(i)*vec3(17.7,37.3,73.1);
        if(!mFinite(q)||!mFiniteFloat(amp*eddy)) continue;
        vec4 a=mNoiseDerivative(q),b=mNoiseDerivative(q+vec3(31.416)),c=mNoiseDerivative(q+vec3(67.234));
        potential+=vec3(a.w,b.w,c.w)*(amp*eddy);
        curl+=vec3(c.y-b.z,a.z-c.x,b.x-a.y)*amp;
    }
    vec3 result=(curl*w+cross(grad,potential))*(life/sum);
    return mFinite(result)?result:vec3(0);
}
vec3 mFlowCurl(int fi,vec3 p,vec3 nearest,float age,float life) {
    // Do not read cold path lanes at all for ordinary one-octave flow.
    if((motionFields[fi].identity.w & MOTION_GPU_FLAG_MULTISCALE_FLOW)==0u)
        return mCurl(fi,p,nearest,age,motionFields[fi].flowParams.x,motionFields[fi].flowParams.z,life);
    vec3 config=vec3(motionFields[fi].normals[0].w,motionFields[fi].normals[1].w,motionFields[fi].normals[2].w);
    return mCurlSpectrum(fi,p,nearest,age,motionFields[fi].flowParams.x,motionFields[fi].flowParams.z,life,config);
}
vec3 mLawCurl(int fi,vec3 p,vec3 nearest,float age,float life,MotionGpuLaw law) {
    return mCurlSpectrum(fi,p,nearest,age,law.procedural.x,law.procedural.z,life,vec3(law.procedural.w,law.params.zw));
}
// Compatibility overload for external shader consumers of the old signature.
// w is combined spatial and lifetime weight; derive the lifetime factor.
vec3 mCurl(int fi,vec3 p,float age,float speed,float eddy,float w) {
    vec3 nearest=vec3(0);
    if(motionFields[fi].identity.y==3u) {
        if(mCount(motionFields[fi].halfExtents.w,64)<2) return vec3(0);
        nearest=mPath(fi,p).p;
    }
    float spatial=mWeight(fi,p,nearest);
    return spatial>0.0?mCurl(fi,p,nearest,age,speed,eddy,clamp(w/spatial,0.0,1.0)):vec3(0);
}
void mFrame(int fi,float age,out vec3 center,out vec3 velocity) {
    center=motionFields[fi].position.xyz;velocity=motionFields[fi].frameVelocity.xyz;
    int count=mCount(motionFields[fi].axisX.w,64);if(count<2) return;
    float last=motionFields[fi].trajectory[count-1].w;
    float dist=clamp(max(age-motionFields[fi].axisY.w,0.0)*motionFields[fi].position.w,0.0,last);
    int lo=0,hi=count-1;
    while(hi-lo>1) {int mid=(lo+hi)/2;if(motionFields[fi].trajectory[mid].w<dist) lo=mid;else hi=mid;}
    int s=lo;
    vec4 a=motionFields[fi].trajectory[s],b=motionFields[fi].trajectory[s+1];
    float span=b.w-a.w;if(!(span>0.0)) return;
    float t=clamp((dist-a.w)/span,0.0,1.0);mat3 axes=mAxes(fi);
    center+=axes*mix(a.xyz,b.xyz,t);
    if(dist<last) velocity+=axes*mNorm(b.xyz-a.xyz)*motionFields[fi].position.w;
}
// Prescribed transport shares CPU Hermite arc-distance interpolation. No force
// solve, state readback or extra scene ABI. Generation identity fails closed.
int mFindPathTransport(uint handle) {
    if(handle==0u) return -1;
    for(int fi=0;fi<mFieldCount();fi++)
        if(motionFields[fi].identity.x==handle && motionFields[fi].identity.y==3u &&
           mCount(motionFields[fi].halfExtents.w,64)>=2) return fi;
    return -1;
}
vec3 mPathTransportDerivative(int fi,int knot,int count) {
    int a=max(knot-1,0),b=min(knot+1,count-1);
    vec4 p=motionFields[fi].points[a],q=motionFields[fi].points[b];
    float span=q.w-p.w;return span>0.0?(q.xyz-p.xyz)/span:vec3(0);
}
MPath mPathTransportFrame(int fi,float distance) {
    int count=mCount(motionFields[fi].halfExtents.w,64);
    float d=clamp(distance,0.0,motionFields[fi].points[count-1].w);
    int lo=0,hi=count-1;
    while(hi-lo>1) {int mid=(lo+hi)/2;if(motionFields[fi].points[mid].w<=d) lo=mid;else hi=mid;}
    if(lo==count-1) lo--;
    int b=lo+1;
    vec4 p=motionFields[fi].points[lo],q=motionFields[fi].points[b];
    float span=q.w-p.w,t=span>0.0?clamp((d-p.w)/span,0.0,1.0):0.0,t2=t*t,t3=t2*t;
    vec3 aSlope=mPathTransportDerivative(fi,lo,count),bSlope=mPathTransportDerivative(fi,b,count);
    vec3 position=(2.0*t3-3.0*t2+1.0)*p.xyz+(-2.0*t3+3.0*t2)*q.xyz
        +span*(t3-2.0*t2+t)*aSlope+span*(t3-t2)*bSlope;
    float blend=t2*(3.0-2.0*t);
    vec3 tangent=mNorm(mix(aSlope,bSlope,blend));
    if(dot(tangent,tangent)<.5) tangent=mNorm(q.xyz-p.xyz);
    if(dot(tangent,tangent)<.5) tangent=vec3(0,0,1);
    vec3 normal=mix(motionFields[fi].normals[lo].xyz,motionFields[fi].normals[b].xyz,blend);
    normal-=tangent*dot(normal,tangent);
    if(length(normal)<1e-5) {
        vec3 ref=abs(tangent.y)<.9?vec3(0,1,0):vec3(1,0,0);
        normal=ref-tangent*dot(ref,tangent);
    }
    normal=mNorm(normal);
    MPath result;result.p=position;result.t=tangent;result.n=normal;result.b=cross(tangent,normal);return result;
}
vec3 mPathTransportWorld(int fi,MPath q,vec3 lane) {
    vec3 local=q.p+q.t*lane.x+q.n*lane.y+q.b*lane.z;
    vec3 center,velocity;mFrame(fi,motionFields[fi].volume.z,center,velocity);
    return center+mAxes(fi)*local;
}
vec3 mPathTransportSample(int fi,float distance,vec3 lane) {
    return mPathTransportWorld(fi,mPathTransportFrame(fi,distance),lane);
}
// Bounded field response in a moving path frame. Body laneOffsets[0/1] are
// transport offset/velocity only in this opt-in branch; physical lanes retain
// their original ABI and ownership. No path projection or iterative solve.
vec3 mPathTransportAdvance(int fi,float distance,vec3 birthLane,float lag,float dt,inout MotionGpuBody body) {
    MPath q=mPathTransportFrame(fi,distance);
    int pathCount=mCount(motionFields[fi].halfExtents.w,64);
    if(distance<=0.0 || distance>=motionFields[fi].points[pathCount-1].w) {
        body.laneOffsets[0]=vec4(0);body.laneOffsets[1]=vec4(0);
        return mPathTransportWorld(fi,q,vec3(0));
    }
    float radius=motionFields[fi].volume.x,age=motionFields[fi].volume.z;
    if(radius<=0.0) return mPathTransportWorld(fi,q,vec3(0));
    bool flowOn=motionFields[fi].volume.w>0.5;
    float angle=flowOn?motionFields[fi].flowParams.y/radius*(age-lag):0.0;
    float c=cos(angle),sn=sin(angle);
    vec3 base=mLimit(vec3(0,birthLane.y*c-birthLane.z*sn,birthLane.y*sn+birthLane.z*c),radius);
    float room=max(0.0,radius-length(base));
    vec3 displacement=vec3(0,body.laneOffsets[0].yz),velocity=vec3(0,body.laneOffsets[1].yz);
    if(!mFinite(displacement) || !mFinite(velocity)) {displacement=vec3(0);velocity=vec3(0);}
    vec3 lane=base+displacement,local=q.p+q.n*lane.y+q.b*lane.z;
    vec3 localVelocity=q.n*velocity.y+q.b*velocity.z;
    float lifeAge=age-motionFields[fi].axisY.w,duration=motionFields[fi].axisZ.w;
    float life=lifeAge<0.0 || lifeAge>=duration?0.0:1.0;
    if(motionFields[fi].frameVelocity.w>0.0) life*=clamp(lifeAge/motionFields[fi].frameVelocity.w,0.0,1.0);
    if(motionFields[fi].angularVelocity.w>0.0) life*=clamp((duration-lifeAge)/motionFields[fi].angularVelocity.w,0.0,1.0);
    life=life*life*(3.0-2.0*life);
    float w=mWeight(fi,local,q.p)*life;
    vec3 gravity=transpose(mAxes(fi))*vec3(0,-9.81*body.body0.y,0);
    vec3 force=vec3(0),acc=vec3(0),air=vec3(0);float stiffness=0.0;
    if(flowOn) {
        air=motionFields[fi].flowVelocity.xyz*w;
        if(w>0.0 && motionFields[fi].flowParams.x>0.0)
            air+=mFlowCurl(fi,local,q.p,age,life);
    }
    for(int j=0;j<mCount(motionFields[fi].flowParams.w,8);j++) {
        MotionGpuLaw law=motionFields[fi].laws[j];int type=int(law.forceType.w);
        if(type==6) stiffness=max(stiffness,law.centerStiffness.w>0.0?law.centerStiffness.w:law.accelerationMagnitude.w/radius);
        else if(type==8) {
            float speed=law.procedural.x;
            if(speed>0.0 && law.accelerationMagnitude.w>0.0 && w>0.0)
                force+=mLimit(mLawCurl(fi,local,q.p,age,life,law)*
                    (law.accelerationMagnitude.w/speed),law.accelerationMagnitude.w*w);
        } else if(type==0) force+=law.forceType.xyz*w;
        else if(type==1) acc+=law.accelerationMagnitude.xyz*w;
        else if(type==2) force+=mNorm(law.centerStiffness.xyz-local)*law.accelerationMagnitude.w*w;
        else if(type==3) force+=((law.centerStiffness.xyz-local)*law.centerStiffness.w-localVelocity*law.params.x)*w;
        else if(type==4 && body.body2.w>0.0) force-=gravity*((body.body2.z>0.0?body.body2.z:1.225)/body.body2.w/body.body0.x*w);
    }
    vec3 relative=air-localVelocity;
    float rho=body.body2.z>0.0?body.body2.z:1.225;
    force+=relative*(.5*rho*body.body2.x*body.body2.y*length(relative));
    vec3 acceleration=gravity+acc+force*body.body0.x;
    vec3 lateral=vec3(0,dot(acceleration,q.n),dot(acceleration,q.b));
    float omega=sqrt(stiffness*body.body0.x);if(omega<=0.0) omega=1.0;
    float denom=1.0+2.0*omega*dt+omega*omega*dt*dt;
    velocity=(velocity+dt*(lateral-omega*omega*displacement))/denom;
    displacement+=velocity*dt;
    float len=length(displacement);
    if(len>room) {
        vec3 normal=displacement/len;displacement=normal*room;
        float outward=dot(velocity,normal);if(outward>0.0) velocity-=normal*outward;
    }
    if(!mFinite(displacement) || !mFinite(velocity)) {displacement=vec3(0);velocity=vec3(0);}
    body.laneOffsets[0]=vec4(displacement,0);body.laneOffsets[1]=vec4(velocity,0);
    int count=mCount(motionFields[fi].halfExtents.w,64);
    float total=motionFields[fi].points[count-1].w,d=clamp(distance,0.0,total);
    float edge=clamp(min(d,total-d)/radius,0.0,1.0);edge=edge*edge*(3.0-2.0*edge);
    return mPathTransportWorld(fi,q,(base+displacement)*edge);
}
// Guide resistance is isotropic, axial or transverse: R=aI+b*u*u^T.
// A zero axis means isotropic; unit axis with signed response selects axial
// (positive) or transverse (negative). Two vec4s avoid full private matrices.
struct MController { vec4 driveCap,axisResponse; };
void mCoefficients(MController r,out vec3 diagonal,out vec3 off) {
    vec3 axis=r.axisResponse.xyz;float gain=r.axisResponse.w;
    if(dot(axis,axis)<.5) {diagonal=vec3(gain);off=vec3(0);return;}
    float isotropic=gain<0.0?-gain:0.0;
    diagonal=vec3(isotropic)+gain*axis*axis;
    off=gain*axis.xxy*axis.yzz;
}
struct MSample {
    vec3 force,acc,air,dragAir;
    float weight,dragK;int priority;bool buoyancy,drag;
    int count;MController controllers[8];
};
void mController(inout MSample s,vec3 drive,vec3 axis,float response,float cap,float dt,float mass) {
    if(s.count<8) {
        s.controllers[s.count].driveCap=vec4(drive,cap);
        s.controllers[s.count].axisResponse=vec4(axis,response);s.count++;
    } else {
        float isotropic=dot(axis,axis)<.5?response:max(-response,0.0);
        float axial=dot(axis,axis)<.5?0.0:response;
        // Sherman-Morrison gives the same bounded overflow response without
        // constructing and inverting a general matrix.
        float scale=dt/mass,denom=1.0+isotropic*scale;
        vec3 force=(drive-axis*(axial*scale*dot(axis,drive)/(denom+axial*scale*dot(axis,axis))))/denom;
        s.force+=mLimit(force,cap);
    }
}

float mExtSmooth(float x) {x=clamp(x,0.0,1.0);return x*x*(3.0-2.0*x);}
float mExtLife(int fi,float age) {
    float duration=motionFields[fi].axisZ.w;
    if(age<0.0 || age>=duration) return 0.0;
    float w=1.0;
    if(motionFields[fi].frameVelocity.w>0.0) w*=clamp(age/motionFields[fi].frameVelocity.w,0.0,1.0);
    if(motionFields[fi].angularVelocity.w>0.0) w*=clamp((duration-age)/motionFields[fi].angularVelocity.w,0.0,1.0);
    return mExtSmooth(w);
}
float mExtLobeMean(float a,float b) {
    a=abs(a);b=abs(b);return clamp(1.0-(a*a+a*b+b*b)+.5*(a+b)*(a*a+b*b),0.0,1.0);
}
float mDirectionalWeight(float age,float dt,float axial,float axialVel,vec4 wave,float duration,out float crossTime,out float crossAge) {
    crossTime=0.0;crossAge=age;
    if(dt<=0.0) return age>=0.0 && age<duration?1.0-mExtSmooth(abs(axial-wave.x*age)/wave.y):0.0;
    float lo=max(0.0,-age),hi=min(dt,duration-age);
    if(axialVel>0.0) lo=max(lo,-axial/axialVel);
    else if(axialVel<0.0) hi=min(hi,-axial/axialVel);
    else if(axial<0.0) return 0.0;
    if(!(hi>lo)) return 0.0;
    float x=(axial-wave.x*age)/wave.y,rate=(axialVel-wave.x)/wave.y;
    if(!mFiniteFloat(x) || !mFiniteFloat(rate)) return 0.0;
    if(abs(rate)*dt<1e-6) {if(!(abs(x)<1.0)) return 0.0;}
    else {
        float a=(-1.0-x)/rate,b=(1.0-x)/rate;
        lo=max(lo,min(a,b));hi=min(hi,max(a,b));if(!(hi>lo)) return 0.0;
    }
    float a=clamp(x+rate*lo,-1.0,1.0),b=clamp(x+rate*hi,-1.0,1.0),mean;
    if(a*b<0.0) {float f=abs(a)/(abs(a)+abs(b));mean=f*mExtLobeMean(a,0.0)+(1.0-f)*mExtLobeMean(0.0,b);}
    else mean=mExtLobeMean(a,b);
    crossTime=lo+(hi-lo)*.5;crossAge=age+crossTime;
    return mean*((hi-lo)/dt);
}
void mExtBlend(inout MSample s,vec3 air,float w,int priority) {
    if(!(w>0.0) || !mFinite(air)) return;
    if(s.weight<=0.0 || priority>s.priority) {s.air=air;s.weight=w;s.priority=priority;}
    else if(priority==s.priority) {s.air=(s.air*s.weight+air*w)/(s.weight+w);s.weight+=w;}
}
// Same 16x16 grid and bilinear derivative as CPU. One vec4 per four cells.
float mTerrainHeight(int fi,int i) { return motionFields[fi].points[i/4][i%4]; }
bool mTerrainValid(int fi,int i) { return motionFields[fi].tangents[i/4][i%4]>.5; }
bool mTerrainSample(int fi,vec3 p,out float h,out vec3 n) {
    vec4 grid=motionFields[fi].capsuleA;
    if(!(grid.z>0.0)) return false;
    vec2 q=(p.xz-grid.xy)/grid.z;
    if(!all(greaterThanEqual(q,vec2(0))) || !all(lessThanEqual(q,vec2(15)))) return false;
    ivec2 cell=ivec2(min(q,vec2(14)));int i=cell.y*16+cell.x;
    if(!mTerrainValid(fi,i)||!mTerrainValid(fi,i+1)||!mTerrainValid(fi,i+16)||!mTerrainValid(fi,i+17)) return false;
    vec2 f=q-vec2(cell);
    float a=mTerrainHeight(fi,i),b=mTerrainHeight(fi,i+1),c=mTerrainHeight(fi,i+16),d=mTerrainHeight(fi,i+17);
    float ab=a+(b-a)*f.x,cd=c+(d-c)*f.x;
    h=ab+(cd-ab)*f.y;
    float dx=((b-a)*(1.0-f.y)+(d-c)*f.y)/grid.z,dz=((c-a)*(1.0-f.x)+(d-b)*f.x)/grid.z;
    n=mNorm(vec3(-dx,1,-dz));return mFiniteFloat(h) && dot(n,n)>.5;
}
vec3 mObstacleFilter(int fi,vec3 source,vec3 pos,vec3 value,bool pressure,out bool inside) {
    inside=false;
    if((motionFields[fi].identity.w&MOTION_GPU_FLAG_OBSTACLES)==0u) return value;
    vec3 config=motionFields[fi].flowParams.xyz;
    float skin=motionFields[fi].flowAxis.w,limit=1.0+skin,transmission=1.0;
    if(!(skin>=.01 && skin<=1.0)) return value;
    for(int i=0;i<mCount(config.x,24);i++) {
        vec3 center=motionFields[fi].trajectory[i].xyz,inv=motionFields[fi].normals[i].xyz;
        vec3 b=(pos-center)*inv;float b2=dot(b,b);
        if(!(b2>=0.0) || !mFiniteFloat(b2)) continue;
        if(b2<1.0) {inside=true;return vec3(0);}
        if(pressure && config.y>0.0) {
            vec3 a=(source-center)*inv;float a2=dot(a,a);
            if(a2>=1.0 && mFiniteFloat(a2) &&
                !any(greaterThan(min(a,b),vec3(limit))) &&
                !any(lessThan(max(a,b),vec3(-limit)))) {
                vec3 d=b-a;float d2=dot(d,d);
                if(d2>1e-12 && mFiniteFloat(d2)) {
                    float u=clamp(-dot(a,d)/d2,0.0,1.0);
                    if(u>0.0 && u<1.0) {
                        vec3 nearest=a+d*u;float q=dot(nearest,nearest);
                        if(q<limit*limit) {
                            float hit=1.0-mExtSmooth((sqrt(max(q,0.0))-1.0)/skin);
                            transmission=min(transmission,1.0-config.y*hit);
                        }
                    }
                }
            }
        }
        if(config.z>0.0 && b2<limit*limit) {
            vec3 gradient=b*inv;
            float maxComponent=max(abs(gradient.x),max(abs(gradient.y),abs(gradient.z)));
            vec3 n=maxComponent>0.0?mNorm(gradient/maxComponent):vec3(0);
            float inward=dot(value,n);
            if(inward<0.0) {
                float w=config.z*(1.0-mExtSmooth((sqrt(b2)-1.0)/skin));
                value-=n*(inward*w);
            }
        }
    }
    return value*transmission;
}
void mObstacleBlend(int fi,vec3 pos,vec3 ordinary,vec3 perturb,float w,int priority,inout MSample s) {
    if((motionFields[fi].identity.w&MOTION_GPU_FLAG_OBSTACLES)==0u) {
        mExtBlend(s,ordinary+perturb*w,w,priority);return;
    }
    bool inside;vec3 delta=mObstacleFilter(fi,vec3(0),pos,perturb*w,false,inside);
    if(!inside) mExtBlend(s,ordinary+delta,w,priority);
}

void mExtendedField(int fi,vec3 pos,vec3 vel,vec3 ordinary,float age,float dt,float offset,inout MSample s) {
    uint flags=motionFields[fi].identity.w;
    vec4 data=motionFields[fi].halfExtents;
    vec3 center,frameV;mFrame(fi,age,center,frameV);
    vec3 axis=mAxes(fi)*motionFields[fi].flowAxis.xyz,rel=pos-center;
    float life=mExtLife(fi,age);
    if((flags&MOTION_GPU_FLAG_TERRAIN_WAVE)!=0u) {
        if(!(data.x>0.0 && data.y>0.0)) return;
        vec3 origin=motionFields[fi].position.xyz;
        vec3 horizontal=vec3(pos.x-origin.x,0,pos.z-origin.z);
        float dist=length(horizontal);if(!mFiniteFloat(dist) || dist<=1e-5) return;
        vec3 radial=horizontal/dist;
        float start=offset==0.0 && dt>0.0?age-dt:age,crossTime,crossAge;
        float w=mDirectionalWeight(start,dt,dist,dot(vel,radial),data,motionFields[fi].axisZ.w,crossTime,crossAge);
        if(!(w>0.0)) return;
        vec3 at=pos+vel*crossTime,n;float ground;
        if(!mTerrainSample(fi,at,ground,n)) return;
        float above=at.y-ground,band=motionFields[fi].capsuleA.w;
        if(above<-.05 || !(above<band) || !(band>0.0)) return;
        radial=mNorm(vec3(at.x-origin.x,0,at.z-origin.z));
        if(dot(radial,radial)<.5 || n.y<=1e-5) return;
        vec3 tangent=mNorm(vec3(radial.x,-dot(n.xz,radial.xz)/n.y,radial.z));
        w*=1.0-mExtSmooth(above/band);
        if(data.z>0.0){float a=data.z/(data.z+data.x*crossAge);w*=a*a;}
        vec3 force=(tangent+n*motionFields[fi].capsuleB.x)*(data.w*w*mExtLife(fi,crossAge));
        bool inside;force=mObstacleFilter(fi,origin,at,force,true,inside);
        if(mFinite(force)) s.force+=force;
    } else if((flags&MOTION_GPU_FLAG_THERMAL_PLUME)!=0u) {
        if(!(life>0.0 && data.x>0.0)) return;
        float z=dot(rel,axis),u=z/data.x;
        if(!(u>0.0 && u<1.0)) return;
        float radius=data.y+(data.z-data.y)*u;
        vec3 radial=rel-axis*z;
        float q=dot(radial,radial)/(radius*radius);if(!(q<1.0)) return;
        float w=(1.0-q)*(1.0-q)*mExtSmooth(u/.12)*mExtSmooth((1.0-u)/.22)*life;
        vec3 direction=radial/radius;
        vec3 perturb=axis*data.w-direction*(motionFields[fi].capsuleA.x*(1.0-u))+cross(axis,direction)*motionFields[fi].capsuleA.y;
        perturb+=frameV+cross(motionFields[fi].angularVelocity.xyz,rel);
        mObstacleBlend(fi,pos,ordinary,perturb,w,int(motionFields[fi].capsuleB.w),s);
    } else if((flags&MOTION_GPU_FLAG_DIRECTIONAL_WAVE)!=0u) {
        if(!(data.x>0.0 && data.y>0.0)) return;
        float start=offset==0.0 && dt>0.0?age-dt:age,crossTime,crossAge;
        float duration=motionFields[fi].axisZ.w;
        float w=mDirectionalWeight(start,dt,dot(rel,axis),dot(vel,axis),data,duration,crossTime,crossAge);
        if(!(w>0.0)) return;
        rel+=vel*crossTime;
        float z=dot(rel,axis),front=data.x*crossAge;
        float radius=motionFields[fi].capsuleA.x+(motionFields[fi].capsuleA.y-motionFields[fi].capsuleA.x)*clamp(crossAge/duration,0.0,1.0);
        float r=length(rel-axis*z);
        if(z<0.0 || !(r<radius)) return;
        w*=1.0-mExtSmooth((r/radius-.65)/.35);
        if(data.z>0.0) {float a=data.z/(data.z+front);w*=a*a;}
        vec3 force=axis*(data.w*w*mExtLife(fi,crossAge));
        bool inside;force=mObstacleFilter(fi,center,pos+vel*crossTime,force,true,inside);
        if(mFinite(force)) s.force+=force;
    } else if((flags&MOTION_GPU_FLAG_TOROIDAL)!=0u) {
        if(!(life>0.0 && data.y>0.0)) return;
        float travel=motionFields[fi].capsuleA.x,expansion=motionFields[fi].capsuleA.y;
        float R=data.x+expansion*age;
        rel-=axis*(travel*age);
        float z=dot(rel,axis);vec3 radial=rel-axis*z;
        float rho=length(radial),x=(rho-R)/data.y,y=z/data.y,q=x*x+y*y;
        if(!(q<1.0) || !(rho>1e-5)) return;
        radial/=rho;
        float w=(1.0-q)*(1.0-q)*life;
        vec3 perturb=(radial*y-axis*x)*(data.z*(R/rho))+cross(axis,radial)*data.w+axis*travel+radial*expansion;
        perturb+=frameV+cross(motionFields[fi].angularVelocity.xyz,pos-center);
        mObstacleBlend(fi,pos,ordinary,perturb,w,int(motionFields[fi].capsuleB.w),s);
    } else if((flags&MOTION_GPU_FLAG_WAKE)!=0u) {
        if(!(age>=0.0 && age<motionFields[fi].axisZ.w && data.x>0.0 && data.y>0.0)) return;
        int n=mCount(motionFields[fi].capsuleA.w,64);
        if(n==0 || any(lessThan(pos,motionFields[fi].capsuleA.xyz)) || any(greaterThan(pos,motionFields[fi].capsuleB.xyz))) return;
        float best=0.0;vec3 perturb=vec3(0);
        for(int i=0;i<n;i++) {
            vec4 b=motionFields[fi].points[i],bv=motionFields[fi].tangents[i];
            int j=(i>0 && bv.w<.5)?i-1:i;
            vec4 a=motionFields[fi].points[j];
            if(a.w>age || age-b.w>=data.y) continue;
            vec3 segment=b.xyz-a.xyz;
            float sq=dot(segment,segment),span=b.w-a.w;
            float maxT=span>0.0?clamp((age-a.w)/span,0.0,1.0):1.0;
            float minT=span>0.0?clamp((age-data.y-a.w)/span,0.0,1.0):0.0;
            if(minT>maxT) continue;
            float u=sq>1e-10?clamp(dot(pos-a.xyz,segment)/sq,minT,maxT):maxT;
            float elapsed=age-(a.w+span*u);
            if(elapsed<0.0 || elapsed>=data.y) continue;
            vec3 delta=pos-(a.xyz+segment*u);
            float r2=dot(delta,delta)/(data.x*data.x);
            if(!(r2<1.0)) continue;
            float w=(1.0-r2)*(1.0-r2)*(1.0-mExtSmooth(elapsed/data.y));
            if(!(w>best)) continue;
            vec3 av=motionFields[fi].tangents[j].xyz,source=av+(bv.xyz-av)*u,tangent=mNorm(segment);
            if(dot(tangent,tangent)<.5) tangent=mNorm(source);
            perturb=source*data.z+cross(tangent,delta)*(data.w/data.x);best=w;
        }
        mObstacleBlend(fi,pos,ordinary,perturb,best,int(motionFields[fi].capsuleB.w),s);
    }
}

void mSampleField(int fi,vec3 pos,vec3 vel,vec3 ordinary,float rho,float mass,float dt,
    float offset,inout MotionGpuBody body,inout MSample s,bool dragPass) {
    if(motionFields[fi].identity.x==0u) return;
    if(dragPass && (motionFields[fi].identity.w & 8u)==0u) return;
    if((motionFields[fi].identity.z & body.meta.z)==0u) return;
    float age=motionFields[fi].volume.z+offset,lifeAge=age-motionFields[fi].axisY.w;
    float duration=motionFields[fi].axisZ.w;
    if((motionFields[fi].identity.w & (MOTION_GPU_FLAG_TOROIDAL|MOTION_GPU_FLAG_DIRECTIONAL_WAVE|MOTION_GPU_FLAG_WAKE|MOTION_GPU_FLAG_TERRAIN_WAVE|MOTION_GPU_FLAG_THERMAL_PLUME))!=0u) {
        if(!dragPass) mExtendedField(fi,pos,vel,ordinary,lifeAge,dt,offset,s);
        return;
    }
    if((motionFields[fi].identity.w & MOTION_GPU_FLAG_PRESSURE_WAVE)!=0u) {
        if(dragPass) return;
        vec4 wave=motionFields[fi].halfExtents;
        if(!(wave.x>0.0 && wave.y>0.0)) return;
        vec3 centerP,frameVP;mFrame(fi,age,centerP,frameVP);
        vec3 offP=pos-centerP;
        if(!mFinite(offP)) return;
        float dist=length(offP);
        float w=0.0;
        float evalLifeAge=lifeAge;
        if(dt>0.0) {
            float lifeStart=(offset==0.0)?(lifeAge-dt):lifeAge;
            float lo=max(0.0,lifeStart);
            float hi=min(duration,lifeStart+dt);
            if(!(hi>lo)) return;
            float tA=max(lo,(dist-wave.y)/wave.x);
            float tB=min(hi,(dist+wave.y)/wave.x);
            if(!(tB>tA)) return;
            float u0=clamp((dist-wave.x*tB)/wave.y,-1.0,1.0);
            float u1=clamp((dist-wave.x*tA)/wave.y,-1.0,1.0);
            float f0=u0-u0*u0*u0+0.5*u0*u0*u0*abs(u0);
            float f1=u1-u1*u1*u1+0.5*u1*u1*u1*abs(u1);
            w=(f1-f0)*(wave.y/(wave.x*dt));
            if(!(w>0.0)) return;
            evalLifeAge=0.5*(tA+tB);
        } else {
            if(lifeAge<0.0 || lifeAge>=duration) return;
            float front=wave.x*lifeAge;
            float u=abs(dist-front)/wave.y;
            if(!(u<1.0)) return;
            w=1.0-u*u*(3.0-2.0*u);
        }
        float lifeP=1.0;
        if(motionFields[fi].frameVelocity.w>0.0) lifeP*=clamp(evalLifeAge/motionFields[fi].frameVelocity.w,0.0,1.0);
        if(motionFields[fi].angularVelocity.w>0.0) lifeP*=clamp((duration-evalLifeAge)/motionFields[fi].angularVelocity.w,0.0,1.0);
        if(lifeP<=0.0) return;
        lifeP=lifeP*lifeP*(3.0-2.0*lifeP);
        float evalFront=wave.x*evalLifeAge;
        if(wave.z>0.0) {float a=wave.z/(wave.z+evalFront);w*=a*a;}
        bool inside;vec3 force=mObstacleFilter(fi,centerP,pos,mNorm(offP)*(wave.w*w*lifeP),true,inside);
        if(mFinite(force)) s.force+=force;
        return;
    }
    if(lifeAge<0.0 || lifeAge>=duration) return;
    float life=1.0;
    if(motionFields[fi].frameVelocity.w>0.0) life*=clamp(lifeAge/motionFields[fi].frameVelocity.w,0.0,1.0);
    if(motionFields[fi].angularVelocity.w>0.0) life*=clamp((duration-lifeAge)/motionFields[fi].angularVelocity.w,0.0,1.0);
    if(life<=0.0) return;
    life=life*life*(3.0-2.0*life);
    vec3 center,frameV;mFrame(fi,age,center,frameV);mat3 axes=mAxes(fi);
    vec3 off=pos-center,p=transpose(axes)*off;int shape=int(motionFields[fi].identity.y);
    if(shape<0 || shape>3 || !mFinite(p)) return;
    if(shape==3 && mCount(motionFields[fi].halfExtents.w,64)<2) return;
    float radius=motionFields[fi].volume.x;
    if(shape==0 && dot(off,off)>radius*radius) return;
    if(shape==2) {
        vec3 h=motionFields[fi].halfExtents.xyz;
        if(any(greaterThan(abs(p),h))) return;
    }
    if(shape==3) {
        if(any(lessThan(p, motionFields[fi].capsuleA.xyz)) || any(greaterThan(p, motionFields[fi].capsuleB.xyz))) return;
    }
    if(shape==1) {
        vec3 cMin = min(motionFields[fi].capsuleA.xyz, motionFields[fi].capsuleB.xyz) - vec3(radius);
        vec3 cMax = max(motionFields[fi].capsuleA.xyz, motionFields[fi].capsuleB.xyz) + vec3(radius);
        if(any(lessThan(p, cMin)) || any(greaterThan(p, cMax))) return;
    }
    MPath path;path.p=vec3(0);path.t=vec3(1,0,0);path.n=vec3(0,1,0);path.b=vec3(0,0,1);
    if(shape==3) path=mPath(fi,p);
    float w=mWeight(fi,p,path.p)*life;if(w<=0.0) return;
    uint flags=motionFields[fi].identity.w;
    bool flowOn=motionFields[fi].volume.w>0.5;
    vec3 flow=ordinary,axis=mNorm(motionFields[fi].flowAxis.xyz);
    if(length(axis)<.1) axis=vec3(0,1,0);
    vec3 curl=vec3(0),flowCenter=vec3(0),flowAxis=axis;
    if(shape==3) {flowCenter=path.p;flowAxis=path.t;}
    else if(shape==1) {
        vec3 delta=motionFields[fi].capsuleB.xyz-motionFields[fi].capsuleA.xyz;float sq=dot(delta,delta);
        float along=sq>1e-12?clamp(dot(p-motionFields[fi].capsuleA.xyz,delta)/sq,0.0,1.0):0.0;
        flowCenter=motionFields[fi].capsuleA.xyz+delta*along;if(sq>1e-12) flowAxis=mNorm(delta);
    }
    float rad=shape==2?min(motionFields[fi].halfExtents.x,min(motionFields[fi].halfExtents.y,motionFields[fi].halfExtents.z)):radius;
    float invRadius=rad>1e-5?1.0/rad:0.0;
    float swirl=motionFields[fi].flowParams.y;
    if(!dragPass && flowOn) {
        vec3 radial=p-flowCenter;radial-=flowAxis*dot(radial,flowAxis);
        vec3 local=motionFields[fi].flowVelocity.xyz*w;
        if(shape==3) local+=path.t*motionFields[fi].capsuleA.w*w;
        local+=cross(flowAxis,radial)*(swirl*invRadius*w);
        if(motionFields[fi].flowParams.x>0.0)
            local+=mFlowCurl(fi,p,path.p,age,life);
        flow=(frameV+cross(motionFields[fi].angularVelocity.xyz,off))*w+axes*local;
        if(motionFields[fi].flowAxis.w>0.5) flow+=ordinary;
        float weight=w*motionFields[fi].flowVelocity.w;int priority=int(motionFields[fi].capsuleB.w);
        if(s.weight<=0.0 || priority>s.priority) {s.air=flow;s.weight=weight;s.priority=priority;}
        else if(priority==s.priority) {s.air=(s.air*s.weight+flow*weight)/(s.weight+weight);s.weight+=weight;}
    }
    if(dragPass) flow=s.weight>0.0?s.air:ordinary;
    vec3 lane=vec3(0);bool hasLane=false;
    bool preserve=shape==0?(flags&1u)!=0u:(shape==3 && (flags&2u)!=0u);
    if(!dragPass && body.meta.y!=0u && preserve) {
        bool guide=(flags & 16u)!=0u;
        int slot=-1;
        if(guide) {
            int emptySlot=-1;
            for(int j=0;j<4;j++) {
                uint h=body.laneHandles[j];
                if(h==motionFields[fi].identity.x) {slot=j;hasLane=true;break;}
                if(h==0u && emptySlot<0) emptySlot=j;
            }
            if(!hasLane) {
                slot=emptySlot;
                if(slot<0) {
                    for(int j=0;j<4;j++) {
                        bool alive=false;
                        for(int k=0;k<mFieldCount();k++)
                            if(body.laneHandles[j]==motionFields[k].identity.x) {alive=true;break;}
                        if(!alive) {slot=j;break;}
                    }
                }
                if(slot>=0) {
                    if(shape==0) {lane=mLimit(p,radius*.65);if(flowOn) lane=mRotate(lane,axis,-swirl*invRadius*age);}
                    else {vec3 radial=p-path.p;radial-=path.t*dot(radial,path.t);radial=mLimit(radial,radius*.65);
                        lane=vec3(0,dot(radial,path.n),dot(radial,path.b));
                        if((flags&4u)!=0u && flowOn) lane=mRotate(lane,vec3(1,0,0),-swirl*invRadius*age);}
                    body.laneHandles[slot]=motionFields[fi].identity.x;body.laneOffsets[slot]=vec4(lane,0);hasLane=true;
                }
            }
            if(hasLane) lane=body.laneOffsets[slot].xyz;
        }
    }
    for(int j=0;j<mCount(motionFields[fi].flowParams.w,8);j++) {
        MotionGpuLaw law=motionFields[fi].laws[j];int type=int(law.forceType.w);
        if((type==5)!=dragPass) continue;
        float cap=law.accelerationMagnitude.w*w,k=law.centerStiffness.w;
        vec3 goal=center+axes*law.centerStiffness.xyz;
        vec3 relative=vel-frameV-cross(motionFields[fi].angularVelocity.xyz,off);
        if(type==7) {
            if(k<=0.0) k=law.accelerationMagnitude.w*invRadius;
            vec3 desired=frameV+cross(motionFields[fi].angularVelocity.xyz,off);
            if(hasLane) {vec3 rotated=flowOn?mRotate(lane,axis,swirl*invRadius*age):lane;
                goal+=axes*rotated;if(flowOn) desired+=axes*(cross(axis,rotated)*(swirl*invRadius));}
            k*=w;float response=2.0*sqrt(k*mass)+k*dt;
            mController(s,(goal-pos)*k-(vel-desired)*response,vec3(0),response,cap,dt,mass);
        } else if(type==6 && shape==3) {
            if(k<=0.0) k=law.accelerationMagnitude.w*invRadius;
            vec3 tangent=axes*path.t,rotated=lane;
            if(hasLane && (flags&4u)!=0u && flowOn) rotated=mRotate(lane,vec3(1,0,0),swirl*invRadius*age);
            vec3 laneWorld=axes*(path.t*rotated.x+path.n*rotated.y+path.b*rotated.z);
            vec3 error=center+axes*path.p+(hasLane?laneWorld:vec3(0))-pos;
            error-=tangent*dot(error,tangent);
            float speed=dot(relative,tangent);vec3 dampingV=relative-tangent*speed;
            if(hasLane && (flags&4u)!=0u && flowOn) dampingV-=cross(tangent,laneWorld)*(swirl*invRadius);
            vec3 responseAxis=tangent;float responseSign=-1.0;
            if((flags&4u)==0u && flowOn && swirl!=0.0) {
                vec3 radial=p-path.p;radial-=path.t*dot(radial,path.t);
                if(length(radial)<1e-5 && hasLane) radial=path.t*lane.x+path.n*lane.y+path.b*lane.z;
                if(dot(radial,radial)>1e-10) {vec3 r=axes*mNorm(radial);responseAxis=r;responseSign=1.0;dampingV=r*dot(dampingV,r);}
            }
            k*=w;float response=2.0*sqrt(k*mass)+k*dt;
            mController(s,error*k-dampingV*response,responseAxis,responseSign*response,cap,dt,mass);
            float target=motionFields[fi].capsuleA.w;
            if(law.params.y>0.0 && abs(target)>1e-5) {
                float gain=law.params.y/abs(target)*w;
                mController(s,tangent*(target-speed)*gain,tangent,gain,law.params.y*w,dt,mass);
            }
        } else if(type==8) {
            float speed=law.procedural.x;
            if(speed>0.0 && cap>0.0) s.force+=axes*mLimit(mLawCurl(fi,p,path.p,age,life,law)*(law.accelerationMagnitude.w/speed),cap);
        } else if(type==0) s.force+=axes*law.forceType.xyz*w;
        else if(type==1) s.acc+=axes*law.accelerationMagnitude.xyz*w;
        else if(type==2) s.force+=mNorm(goal-pos)*cap;
        else if(type==3) s.force+=((goal-pos)*k-relative*law.params.x)*w;
        else if(type==4) {s.buoyancy=true;float volume=body.body2.w>0.0?mass/body.body2.w:0.0;
            s.force+=vec3(0,9.81*body.body0.y*rho*volume*w,0);}
        else if(type==5) {s.drag=true;s.dragK+=w*.5*rho*body.body2.x*body.body2.y;s.dragAir=flow;}
    }
}
vec3 mControllerResponse(MController r,vec3 delta) {
    vec3 axis=r.axisResponse.xyz;float gain=r.axisResponse.w;
    if(dot(axis,axis)<.5) return gain*delta;
    return gain<0.0?-gain*(delta-axis*dot(axis,delta)):gain*axis*dot(axis,delta);
}
vec3 mSolveControllers(inout MSample s,vec3 acceleration,float invMass,float dt) {
    if(s.count==0) return acceleration*dt;
    if(s.count==1) {
        vec3 diagonal,offDiagonal;mCoefficients(s.controllers[0],diagonal,offDiagonal);
        if(all(equal(offDiagonal,vec3(0.0)))) {
            vec4 driveCap=s.controllers[0].driveCap;
            vec3 delta=(acceleration*dt+driveCap.xyz*(invMass*dt)) /
                (vec3(1.0)+diagonal*(invMass*dt));
            vec3 force=driveCap.xyz-diagonal*delta;float cap=driveCap.w;
            if(dot(force,force)>cap*cap) delta=acceleration*dt+mLimit(force,cap)*(invMass*dt);
            return delta;
        }
    }
    vec3 delta=vec3(0);float scale=invMass*dt;
    for(int pass=0;pass<=s.count;pass++) {
        vec3 diagonal=vec3(1.0),offDiagonal=vec3(0.0),rhs=acceleration*dt;
        for(int i=0;i<s.count;i++) {
            rhs+=s.controllers[i].driveCap.xyz*scale;
            vec3 d,o;mCoefficients(s.controllers[i],d,o);
            diagonal+=d*scale;offDiagonal+=o*scale;
        }
        // Same symmetric LDL transpose solve as MotionBody_SolveResponse.
        float l10=offDiagonal.x/diagonal.x,l20=offDiagonal.y/diagonal.x;
        float d1=diagonal.y-l10*offDiagonal.x;
        float l21=(offDiagonal.z-l20*offDiagonal.x)/d1;
        float d2=diagonal.z-l20*offDiagonal.y-l21*l21*d1;
        float y1=rhs.y-l10*rhs.x,y2=rhs.z-l20*rhs.x-l21*y1;
        float z=y2/d2,y=y1/d1-l21*z;
        delta=vec3(rhs.x/diagonal.x-l10*y-l20*z,y,z);
        bool changed=false;
        for(int i=0;i<s.count;i++) {
            float cap=s.controllers[i].driveCap.w;
            if(cap<0.0) continue;
            vec3 force=s.controllers[i].driveCap.xyz-mControllerResponse(s.controllers[i],delta);
            if(dot(force,force)>cap*cap) {
                // Reuse the record for a fixed saturated force. A negative
                // cap marks it as fixed; zero resistance keeps later passes exact.
                s.controllers[i].driveCap=vec4(mLimit(force,cap),-1.0);
                s.controllers[i].axisResponse=vec4(0.0);
                changed=true;
            }
        }
        if(!changed) break;
    }
    return delta;
}
vec3 motionZone(vec3 p,float time) {
    if(zoneNoise.w<.5) return vec3(0);
    float strength=zoneDirectionStrength.w;
    vec3 acc=zoneDirectionStrength.xyz*strength+vec3(0,0,motionPerlin(vec3(53.9,0,0))*strength*.35);
    if(zoneNoise.x>0.0) acc+=mLegacyCurl(p*zoneNoise.y+vec3(time*zoneNoise.z,0,time*zoneNoise.z))*zoneNoise.x;
    return acc;
}

// One integration substep; component adapters provide background airflow and
// optional legacy acceleration. Persistent lane state remains in body.
void motionAdvanceStep(inout vec3 pos,inout vec3 vel,inout MotionGpuBody body,
    vec3 ordinary,vec3 externalAcceleration,float viscosity,float time,float dt,float offset) {
    if(!(dt>0.0) || !mFiniteFloat(dt) || !mFinite(pos) || !mFinite(vel)) return;
    float invMass=body.body0.x;if(!(invMass>0.0) || !mFiniteFloat(invMass)) return;
    vec3 oldPos=pos,oldVel=vel;
    float mass=1.0/invMass,rho=body.body2.z>0.0?body.body2.z:1.225;
        MSample s;s.force=vec3(0);s.acc=vec3(0);s.air=ordinary;s.dragAir=vec3(0);
        s.weight=0.0;s.priority=0;s.dragK=0.0;s.buoyancy=false;s.drag=false;s.count=0;
        int maxPass = motionMeta.z != 0u ? 2 : 1;
        int fieldCount=mFieldCount();
        for(int pass=0;pass<maxPass;pass++) for(int fi=0;fi<fieldCount;fi++)
            mSampleField(fi,pos,vel,ordinary,rho,mass,dt,offset,body,s,pass!=0);
        vec3 acceleration=body.acceleration.xyz+s.acc+(body.force.xyz+s.force)*invMass;
        acceleration+=externalAcceleration;
        if(body.body1.x*body.body1.z>0.0)
            acceleration+=motionZone(pos,time)*(body.body1.x*body.body1.z);
        float buoyancy=!s.buoyancy && body.body2.w>0.0?rho/body.body2.w:0.0;
        acceleration.y+=9.81*body.body0.y*(buoyancy-1.0);
        vel+=mSolveControllers(s,acceleration,invMass,dt);
        if(body.body0.z>0.0) vel*=exp(-body.body0.z*dt);
        if(!s.drag) {
            if(body.body2.x>0.0 && body.body2.y>0.0) {
                float k=.5*rho*body.body2.x*body.body2.y*invMass*max(body.body1.z,0.0);
                vec3 relative=vel-s.air;vel=s.air+relative*2.0/(1.0+sqrt(1.0+4.0*k*length(relative)*dt));
            } else if(body.body1.y>0.0 && body.body1.z>0.0)
                vel=mix(vel,s.air,1.0-exp(-body.body1.y*body.body1.z*dt));
        }
        if(body.body0.w>0.0) vel=mLimit(vel,body.body0.w);
        if(s.drag && s.dragK>0.0) {
            vec3 relative=vel-s.dragAir;float k=s.dragK*invMass;
            vel=s.dragAir+relative*2.0/(1.0+sqrt(1.0+4.0*k*length(relative)*dt));
        }
        if(body.body0.w>0.0) vel=mLimit(vel,body.body0.w);
        if(viscosity>0.0) vel*=exp(-viscosity*dt);
        pos+=vel*dt;
    if(!mFinite(pos) || !mFinite(vel)) {pos=oldPos;vel=oldVel;}
}

#endif // WUXING_MOTION_FIELDS_GLSL
