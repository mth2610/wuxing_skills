/* Perceptual contract for the five canonical liquid profiles.
 *
 * These numbers are not a screenshot test. They pin the colour relationships
 * that make the materials readable under the same light: clear water is blue,
 * poison is yellow-green, mud is opaque earth, lava has a dark skin and warm
 * core, and liquid metal has a nearly neutral conductor F0. */
#include "core/liquid/liquid_water_palette.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { bad++; printf("FAIL line %d: %s\n",__LINE__,#x); } } while (0)

static char *ReadFile(const char *path)
{
    FILE *f=fopen(path,"rb"); long n; char *s;
    if (!f) return NULL;
    fseek(f,0,SEEK_END); n=ftell(f); rewind(f);
    s=(char *)malloc((size_t)n+1);
    if (!s) { fclose(f); return NULL; }
    fread(s,1,(size_t)n,f); s[n]=0; fclose(f); return s;
}

static float ScatterGain(float opacityPerMetre)
{
    float mediumOpacity=1.0f-expf(-opacityPerMetre*0.25f);
    return 0.22f+(1.0f-0.22f)*mediumOpacity;
}

/* Normal incidence through 36 cm of water, before Fresnel. */
static float WaterTransmission(float channel, float peak)
{
    float tint=fmaxf(0.12f,channel/peak);
    float path=log1pf(1.65f*0.36f)/1.65f;
    float absorption=-logf(0.28f+0.72f*tint)/0.36f+0.10f+0.32f;
    return expf(-absorption*path);
}

int main(void)
{
    int bad=0;
    char *host=ReadFile("core/liquid/liquid_surface.c");
    char *shader=ReadFile("core/liquid/shaders/liquid_surface.fs");
    char *swe=ReadFile("core/liquid/liquid_swe.c");
    char *wave=ReadFile("core/shaders/tsunami_swe.fs");
    char *mesh=ReadFile("core/liquid/shaders/liquid_mesh.fs");
    const int body[]=LIQUID_WATER_BODY, crest[]=LIQUID_WATER_CREST, foam[]=LIQUID_WATER_FOAM;
    if (!host || !shader || !swe || !wave || !mesh) bad++;
    else {
        const char *swatches[]={"(Color)LIQUID_WATER_BODY","(Color)LIQUID_WATER_CREST","(Color)LIQUID_WATER_FOAM"};
        for (int i=0;i<3;i++) {
            CHECK(strstr(host,swatches[i]) && strstr(swe,swatches[i]));
            CHECK(body[i]<crest[i] && crest[i]<foam[i]);
        }
        CHECK(body[2]>body[1] && body[1]>body[0]);
        const char *paths[]={mesh,shader,wave};
        for (int i=0;i<3;i++) {
            CHECK(strstr(paths[i],"LiquidWaterShade(")!=NULL);
            CHECK(strstr(paths[i],"LiquidFoamColor(")!=NULL);
            CHECK(strstr(paths[i],"LiquidRefractOffset(")!=NULL);
        }
        CHECK(strstr(host,"(Color){52, 175, 42, 255}")!=NULL);
        CHECK(strstr(host,"(Color){92, 58, 34, 255}")!=NULL);
        CHECK(strstr(host,"(Color){78, 16, 5, 255}")!=NULL);
        CHECK(strstr(host,"(Color){226, 224, 218, 255}")!=NULL);
        CHECK(strstr(shader,"mix(0.22, 1.0, mediumOpacity)")!=NULL);
        CHECK(strstr(shader,"backdropReflectionBoost")==NULL);
        CHECK(strstr(shader,"backdropTransmission")==NULL);

        /* The established water preset is selective enough to retain a blue
         * silhouette over green. The rejected near-white profile transmits all
         * channels similarly, so grass remains grass and the water vanishes. */
        CHECK(WaterTransmission(body[2],body[2])-WaterTransmission(body[0],body[2])>0.45f);
        CHECK(WaterTransmission(235,235)-WaterTransmission(185,235)<0.15f);

        /* Clear liquids must not receive the same milky in-scatter as mud. */
        CHECK(fabsf(ScatterGain(0.0f)-0.22f)<0.0001f);
        CHECK(fabsf(ScatterGain(1.2f)-0.42216f)<0.0001f);
        CHECK(ScatterGain(32.0f)>0.99f);
    }
    free(host); free(shader); free(swe); free(wave); free(mesh);
    printf("fluid profile palette: %s\n",bad?"FAIL":"PASS");
    return bad!=0;
}
