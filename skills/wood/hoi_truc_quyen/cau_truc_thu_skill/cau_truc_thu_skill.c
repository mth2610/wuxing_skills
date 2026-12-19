#include "skills/wood/hoi_truc_quyen/cau_truc_thu_skill/cau_truc_thu_skill.h"
#include "skills/wood/hoi_truc_quyen/hoi_truc_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

HTQ_MOVE(CauTrucThu, "CAU_TRUC_THU", "hook_punch", 3.40f, 17, 1.10f, 0.34f)

/* Feed the bent tip past the opponent's flank, turn the wrist, reel it in. */
static void DrawPose(const HTQPose *p) {
    VFX_WoodVineConfig b = p->stem;
    /* Fold the last joint back behind the catch as the palm turns over. */
    float reach = 0.9f + (p->reach - 0.9f) * p->load - 0.85f * p->snap - 1.2f * p->recoil;
    b.startPos = HTQ_Joint(p, "mixamorig:RightHand", HTQ_Point(p, 0.40f, 0.27f, 1.13f));
    b.targetPos = HTQ_Point(p, reach, 0.56f - p->snap * 0.78f, 0.86f);
    b.bambooBend = HTQ_Offset(p, 1.57f * p->snap * (1 - p->recoil), 0.68f * p->load, 0.13f);
    b.baseRadius = 0.092f;
    VFX_ComposeWoodVine(&b);
}
