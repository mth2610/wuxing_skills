#include "skills/wood/hoi_truc_quyen/khep_phen_thu_skill/khep_phen_thu_skill.h"
#include "skills/wood/hoi_truc_quyen/hoi_truc_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

HTQ_MOVE(KhepPhenThu, "KHEP_PHEN_THU", "two_hand_spell_casting", 0.00f, 0, 0.0f, 0.19f)

/* Turn both forearms inward. Two short, crossed splints catch the blow. */
static void DrawPose(const HTQPose *p) {
    for (int side = -1; side <= 1; side += 2) {
        VFX_WoodVineConfig b = p->stem;
        b.startPos = HTQ_Joint(p, side > 0 ? "mixamorig:RightForeArm" : "mixamorig:LeftForeArm",
                               HTQ_Point(p, 0.19f, side * 0.34f, 0.83f));
        b.targetPos = HTQ_Point(p, 0.77f + 0.08f * side, side * (0.45f - 1.12f * p->load), 1.75f);
        b.bambooBend = HTQ_Offset(p, 0.25f, 0, -0.11f);
        b.baseRadius = 0.085f;
        VFX_ComposeWoodVine(&b);
    }
}
