#include "skills/wood/hoi_truc_quyen/dot_truc_chi_skill/dot_truc_chi_skill.h"
#include "skills/wood/hoi_truc_quyen/hoi_truc_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

HTQ_MOVE(DotTrucChi, "DOT_TRUC_CHI", "cross_punch", 2.15f, 14, 1.10f, 0.16f)

/* Cock the wrist, flick a single split tip straight out, then let it bow back. */
static void DrawPose(const HTQPose *p) {
    VFX_WoodVineConfig b = p->stem;
    b.startPos = HTQ_Joint(p, "mixamorig:RightHand", HTQ_Point(p, 0.33f, 0.23f, 1.18f));
    b.targetPos = HTQ_Point(p, Lerp(0.73f, p->reach, p->snap), 0, 1.24f);
    b.bambooBend = HTQ_Offset(p, 0, 0.22f * (p->load - p->snap), 0.13f * p->recoil);
    b.baseRadius = 0.066f;
    VFX_ComposeWoodVine(&b);
}
