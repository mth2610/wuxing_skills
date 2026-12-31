#version 330

in vec2 fragTexCoord;
uniform sampler2D u_treeFoliageAtlas;
out vec4 finalColor;

void main()
{
#if !defined(TREE_PASS_BARK)
    if (fragTexCoord.x >= 0.0) {
        // Sample mip 0 with higher alpha cutoff (0.48) so foliage shadow casters preserve
        // lacy dappled leaf openings along canopy rims instead of sealing into solid ovals.
        float a = textureLod(u_treeFoliageAtlas, fragTexCoord, 0.0).a;
        if (a < 0.48)
            discard;
    }
#endif
    finalColor = vec4(gl_FragCoord.z, 0.0, 0.0, 1.0);
}