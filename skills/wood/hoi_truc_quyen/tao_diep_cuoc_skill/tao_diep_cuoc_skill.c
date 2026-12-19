#include "skills/wood/hoi_truc_quyen/tao_diep_cuoc_skill/tao_diep_cuoc_skill.h"
#include "skills/wood/hoi_truc_quyen/hoi_truc_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

HTQ_MOVE(TaoDiepCuoc, "TAO_DIEP_CUOC", "leg_sweep", 2.65f, 61, 0.38f, 0.29f)

/* Plant the left foot. The ankle carries the leading tip through a low fan. */
static void DrawPose(const HTQPose *p) {
    VFX_WoodVineConfig b = p->stem;
    float angle = (66 - 116 * p->snap - 20 * p->recoil) * DEG2RAD;
    float reach = Lerp(0.9f, p->reach, p->load);
    b.startPos = HTQ_Joint(p, "mixamorig:RightFoot", HTQ_Point(p, 0.38f, 0.22f, 0.19f));
    b.targetPos = HTQ_Point(p, reach * cosf(angle), reach * sinf(angle), 0.23f);
    b.bambooBend = HTQ_Offset(p, p->snap * 0.97f, 0.65f * p->load, 0.09f);
    b.baseRadius = 0.095f;
    VFX_ComposeWoodVine(&b);
}
