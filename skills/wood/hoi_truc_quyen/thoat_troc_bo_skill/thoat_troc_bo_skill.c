#include "skills/wood/hoi_truc_quyen/thoat_troc_bo_skill/thoat_troc_bo_skill.h"
#include "skills/wood/hoi_truc_quyen/hoi_truc_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

HTQ_MOVE(ThoatTrocBo, "THOAT_TROC_BO", "wide_arm_spell_casting", 0.00f, 0, 0.0f, 0.22f)

/* Compress a pair of ankle bows and spring the ends outward to shed the bind. */
static void DrawPose(const HTQPose *p) {
    for (int side = -1; side <= 1; side += 2) {
        VFX_WoodVineConfig b = p->stem;
        b.startPos = HTQ_Joint(p, side > 0 ? "mixamorig:RightFoot" : "mixamorig:LeftFoot",
                               HTQ_Point(p, 0, side * 0.17f, 0.11f));
        b.targetPos = HTQ_Point(p, 0.30f, side * (0.15f + 0.91f * p->snap), 0.61f - 0.39f * p->snap);
        b.bambooBend = HTQ_Offset(p, -0.25f, side * (0.33f - 0.28f * p->snap), 0.12f);
        b.baseRadius = 0.065f;
        VFX_ComposeWoodVine(&b);
    }
}
