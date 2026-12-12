#version 330

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec4 vertexColor;
#if defined(BAI_DAU_REGION) || defined(BAI_DAU_TERRAIN)
in vec3 vertexNormal;
out vec3 terrainNormal;
#endif
uniform mat4 u_worldFromView;
out vec3 villageWorld;

uniform mat4 mvp;
#ifndef BAI_DAU_BATCH
uniform mat4 matModel;
#endif
uniform mat4 u_lightVP;
uniform mat4 u_staticLightVP;

out vec2 fragUV;
#if defined(BAI_DAU_TERRAIN) || defined(BAI_DAU_WATER)
out vec2 fragSurfaceData;
out vec3 fragLocalPosition;
#endif
out vec4 fragColor;
out vec3 fragPosition;
out vec4 fragLightSpace;
out vec4 fragStaticLightSpace;

void main()
{
    vec4 vertex = vec4(vertexPosition, 1.0);
#ifdef BAI_DAU_BATCH
    // rlgl has already applied its transform to immediate vertices.
    vec4 shaderPosition = vertex;
#else
    vec4 shaderPosition = matModel * vertex;
#endif
#if defined(BAI_DAU_TERRAIN) || defined(BAI_DAU_WATER)
    fragUV = vertexPosition.xz;
    fragLocalPosition = vertexPosition;
    fragSurfaceData = vertexTexCoord;
#else
    fragUV = vertexTexCoord;
#endif
#if defined(BAI_DAU_REGION) || defined(BAI_DAU_TERRAIN)
    terrainNormal = mat3(matModel) * vertexNormal;
#endif
    villageWorld = (u_worldFromView * shaderPosition).xyz;
    fragColor = vertexColor;
    fragPosition = shaderPosition.xyz;
    fragLightSpace = u_lightVP * shaderPosition;
    fragStaticLightSpace = u_staticLightVP * shaderPosition;
    gl_Position = mvp * vertex;
}
