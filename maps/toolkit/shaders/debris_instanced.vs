#version 330
#include "maps/toolkit/shaders/seismic_displacement.glsl"

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec2 vertexTexCoord2;
in vec3 vertexNormal;
in vec4 vertexColor;

uniform mat4 mvp;
uniform vec3 u_viewPos;
uniform sampler2D u_debrisInstanceTex;
uniform float u_debrisDrawDistSq;
uniform ivec4 u_debrisIds[64];
uniform int u_contactType;
uniform vec3 u_lightDir;
uniform mat4 u_lightVP;
uniform float u_shadowEnabled;
uniform mat4 u_staticLightVP;
uniform float u_staticShadowEnabled;

out vec3 fragPosition;
out vec3 fragNormal;
out vec3 fragColor;
out vec2 fragUV;
out float fragSeat;
flat out int material;
out vec4 v_lightSpace;
out vec4 v_staticLightSpace;

void main()
{
    v_lightSpace = vec4(0.0, 0.0, 0.0, -1.0);
    v_staticLightSpace = vec4(0.0, 0.0, 0.0, -1.0);
    int id = u_debrisIds[gl_InstanceID >> 2][gl_InstanceID & 3];
    ivec2 address = ivec2((id & 255)*2, id >> 8);
    vec4 pose = texelFetch(u_debrisInstanceTex, address, 0);
    vec4 data = texelFetch(u_debrisInstanceTex, address + ivec2(1,0), 0);
    vec3 toCam = pose.xyz - u_viewPos;
    float d2 = dot(toCam,toCam);
    if (data.x <= 0.0 || d2 > u_debrisDrawDistSq) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    // Shortest rotation from +Y to the measured contact plane, then
    // local yaw about its normal. The CPU rejects overturned surfaces.
    vec2 slope = data.zw;
    float ny = sqrt(max(0.0,1.0-dot(slope,slope)));
    vec2 k = slope / (1.0+ny);
    vec3 tx = vec3(1.0-k.x*slope.x,-slope.x,-k.x*slope.y);
    vec3 tz = vec3(-k.y*slope.x,-slope.y,1.0-k.y*slope.y);
    float c = cos(pose.w), s = sin(pose.w);
    mat3 frame = mat3(tx*c-tz*s,vec3(slope.x,ny,slope.y),tx*s+tz*c);

    vec3 variant = fract(vec3(pose.xz,pose.w)*vec3(0.1031,0.1030,0.0973));
    variant += dot(variant,variant.yzx+33.33);
    variant = fract((variant.xxy+variant.yzz)*variant.zyx);
    vec3 stretch = vec3(0.83,0.68,0.71) + vec3(0.34,0.50,0.46)*variant;
    float fade = 1.0-smoothstep(0.76,1.0,d2/u_debrisDrawDistSq);
    vec3 local = vertexPosition;
    bool contact = vertexTexCoord.x < -0.5;
    if (contact) {
        vec2 halfSize = u_contactType == 1 ? vec2(0.082,0.062) :
                        u_contactType == 0 ? vec2(0.046,0.084) :
                        u_contactType == 2 ? vec2(0.125,0.028) : vec2(0.10,0.085);
        local.xz *= halfSize;
        vec2 sun = vec2(dot(frame[0],u_lightDir),dot(frame[2],u_lightDir));
        local.xz -= sun*(u_contactType == 1 ? 0.018 : 0.004);
    }
    vec3 world = pose.xyz + frame*(local*stretch)*(data.x*fade);
    if (contact) world.y += 0.0012;
    vec3 n = normalize(frame*(vertexNormal/stretch));
    vec2 seismicSlope = vec2(0.0);
    world.y += EvaluateSeismicDisplacement(world.xz,seismicSlope);
    if (dot(seismicSlope,seismicSlope) > 1e-8) n = PerturbNormalWithSeismicWave(n,seismicSlope);

    // All RGB24 integers are exact in float32. Adding 0.5 can round up a channel.
    int rgb = int(data.y);
    vec3 tint = vec3((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255)/255.0;
    fragColor = vertexColor.rgb*tint*(0.89+0.19*variant.y);
    fragUV = contact ? vertexPosition.xz : vertexTexCoord2;
    fragSeat = contact ? (1.0-smoothstep(100.0,484.0,d2)) : vertexPosition.y;
    material = contact ? -1-u_contactType : int(vertexTexCoord.x);
    fragPosition = world;
    fragNormal = n;
    if (!contact) {
        vec4 world4 = vec4(world, 1.0);
        if (u_shadowEnabled > 0.5)
            v_lightSpace = u_lightVP * world4;
        if (u_staticShadowEnabled > 0.5)
            v_staticLightSpace = u_staticLightVP * world4;
    }
    gl_Position = mvp * vec4(world,1.0);
}
