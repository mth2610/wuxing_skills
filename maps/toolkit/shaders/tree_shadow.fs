#version 330

in vec2 fragTexCoord;
uniform sampler2D u_treeFoliageAtlas;
out vec4 finalColor;

void main()
{
    if (fragTexCoord.x >= 0.0) {
        // Explicit mip 1 (256x256/cell): single bilinear tap, disables 8x AF & trilinear in shadow pass
        float a = textureLod(u_treeFoliageAtlas, fragTexCoord, 1.0).a;
        if (a < 0.34)
            discard;
    }
    finalColor = vec4(gl_FragCoord.z, 0.0, 0.0, 1.0);
}