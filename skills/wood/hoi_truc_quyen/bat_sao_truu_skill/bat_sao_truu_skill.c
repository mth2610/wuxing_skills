#include "skills/wood/hoi_truc_quyen/bat_sao_truu_skill/bat_sao_truu_skill.h"
#include "skills/wood/hoi_truc_quyen/hoi_truc_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

HTQ_MOVE(BatSaoTruu, "BAT_SAO_TRUU", "elbow_punching", 1.85f, 29, 1.10f, 0.25f)

/* Load below the elbow, drive upward under the chin, fold back to the ribs. */
static void DrawPose(const HTQPose *p) {
    VFX_WoodVineConfig b = p->stem;
    b.startPos = HTQ_Joint(p, "mixamorig:RightForeArm", HTQ_Point(p, 0.24f, 0.29f, 0.93f));
    b.targetPos = HTQ_Point(p, Lerp(0.81f, p->reach, p->snap), 0.06f,
                            0.78f - 0.34f * p->load + 1.37f * p->snap);
    b.bambooBend = HTQ_Offset(p, 0.28f, 0.09f, -0.37f * p->load);
    b.baseRadius = 0.115f;
    VFX_ComposeWoodVine(&b);
}
