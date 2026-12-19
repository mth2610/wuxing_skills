#version 330
#include "core/shaders/common/fs_header.glsl"
#include "core/shaders/common/lighting.glsl"
#include "core/shaders/common/wood_fx.glsl"

uniform float u_growth;
uniform float u_wither;
uniform float u_fire;
uniform float u_bambooNodes;
uniform float u_sapPulseFreq;
uniform float u_sapPulseSpeed;
uniform vec4  u_baseColor;     // Dark bark tone (e.g. 0.16, 0.10, 0.06)
uniform vec4  u_foliageColor;  // Lush emerald green (e.g. 0.18, 0.65, 0.28)
uniform vec4  u_sapColor;      // Luminous jade sap (HDR) (e.g. 0.40, 1.40, 0.65)

void main()
{
    float arc = fragTexCoord.y;
    vec3 normal = (length(fragNormal) > 0.001) ? normalize(fragNormal) : vec3(0.0, 1.0, 0.0);
    vec3 lightDir = (length(u_lightDir) > 0.001) ? normalize(u_lightDir) : normalize(vec3(0.4, 0.8, 0.4));
    vec3 viewDir = (length(viewPos - fragPosition) > 0.001) ? normalize(viewPos - fragPosition) : vec3(0.0, 1.0, 0.0);

    // Periodic around the circumference to avoid a visible tube seam. Broad
    // irregular ridges survive at gameplay scale; fibres provide close detail.
    float angle = fragTexCoord.x * 6.2831853;
    float axial = fragTexCoord.y;
    float warp = 0.32 * sin(axial * 9.0 + 2.0 * sin(angle));
    float ridges = 0.5 + 0.5 * cos(5.0 * angle + warp);
    float broken = 0.5 + 0.5 * sin(axial * 22.0 + 2.0 * sin(2.0 * angle));
    float barkRibs = clamp(ridges * (0.76 + 0.24 * broken), 0.0, 1.0);
    float barkFibers = 0.5 + 0.5 * sin(axial * 57.0 + 2.2 * sin(3.0 * angle));
    float woodNoise = 0.7 * barkRibs + 0.3 * barkFibers;

    vec3 barkDeep = u_baseColor.rgb * 0.82;
    vec3 barkRidge = u_baseColor.rgb * (1.40 + woodNoise * 0.35);
    vec3 barkMoss = u_baseColor.rgb * vec3(0.65, 1.15, 0.55);
    vec3 agedBark = mix(barkDeep, barkRidge, smoothstep(0.12, 0.90, barkRibs));
    agedBark = mix(agedBark, barkMoss, 0.18 * broken * (1.0 - barkRibs));

    // Tender growth follows the active front, not the completed tip.
    float tipTender = smoothstep(max(0.0, u_growth - 0.22), max(0.001, u_growth), arc);
    vec3 lushAlbedo = mix(agedBark, u_foliageColor.rgb * (0.52 + woodNoise * 0.20), tipTender * 0.65);
    float collar = 0.0;
    if (u_bambooNodes > 0.0) {
        // Pale, waxy sheaths on the widened rings with a dark lip underneath.
        float joint = fract(arc * u_bambooNodes) - 0.5;
        collar = 1.0 - smoothstep(0.045, 0.11, abs(joint));
        float lip = 1.0 - smoothstep(0.025, 0.085, abs(joint + 0.12));
        vec3 shaft = mix(u_baseColor.rgb, u_foliageColor.rgb, 0.38 + 0.26 * barkRibs + 0.19 * tipTender);
        vec3 sheath = mix(u_foliageColor.rgb, vec3(1.0), 0.48);
        lushAlbedo = mix(shaft * (1.0 - 0.56 * lip), sheath, collar);
    }
    vec3 albedo = Wood_WitherAlbedo(lushAlbedo, u_wither, arc);
    // Char is independent of the dry-wood wither palette.
    albedo = mix(albedo, u_baseColor.rgb * (0.65 + 0.65 * barkRibs), clamp(u_fire, 0.0, 1.0));

    // 4. Wrap diffuse lighting + rough bark specular sheen
    float NdotL = dot(normal, lightDir);
    float wrapDiffuse = clamp((NdotL + 0.35) / 1.35, 0.0, 1.0);
    
    vec3 halfVec = normalize(lightDir + viewDir);
    float spec = pow(max(dot(normal, halfVec), 0.0), 22.0) * 0.25 * (1.0 - u_wither);

    // Ambient floor: gentle forest bounce
    vec3 ambient = albedo * vec3(0.38, 0.40, 0.35);
    vec3 litColor = ambient + albedo * (wrapDiffuse * 0.85) + vec3(spec);

    // 5. Biological sap pulse — confined inside bark fissures and cracks
    float sapFreq = (u_sapPulseFreq > 0.1) ? u_sapPulseFreq : 4.0;
    float sapSpeed = (u_sapPulseSpeed > 0.1) ? u_sapPulseSpeed : 2.5;
    float sapFactor = Wood_SapPulse(arc, u_time, sapFreq, sapSpeed);
    sapFactor *= mix(1.0 - clamp(u_wither * 1.3, 0.0, 1.0), 0.65, clamp(u_fire, 0.0, 1.0));

    // Sap only shines through deep bark fissures, never as a flat wash
    float fissureVein = smoothstep(0.68, 0.94, barkFibers * 0.7 + (1.0 - barkRibs) * 0.3);
    if (u_bambooNodes > 0.0) fissureVein = 0.34 * collar + 0.18 * tipTender;
    vec3 sapGlow = u_sapColor.rgb * (sapFactor * fissureVein * 1.5);

    // 6. Subtle botanical velvet rim lighting (subsurface peach-fuzz)
    float fresnel = pow(clamp(1.0 - max(dot(normal, viewDir), 0.0), 0.0, 1.0), 3.2);
    vec3 rimLight = mix(vec3(0.12, 0.16, 0.09), vec3(0.50, 0.75, 0.40), tipTender) * (fresnel * 0.30);

    // 7. Final HDR color composition
    vec3 finalRGB = litColor + sapGlow + rimLight;
    float alpha = (u_baseColor.a > 0.01) ? clamp(u_baseColor.a, 0.0, 1.0) : 1.0;

    // Optional wither dissolve fade at final stage
    if (u_wither > 0.90) {
        alpha *= (1.0 - (u_wither - 0.90) * 10.0);
    }

    finalColor = vec4(finalRGB, alpha);
}
