#include "skills/wood/hoi_truc_quyen/song_can_phach_skill/song_can_phach_skill.h"
#include "skills/wood/hoi_truc_quyen/hoi_truc_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

HTQ_MOVE(SongCanPhach, "SONG_CAN_PHACH", "standing_2h_magic_attack_02", 3.10f, 42, 1.10f, 0.42f)

/* Tension two canes wide, clap the tips inward, let the halves spring apart. */
static void DrawPose(const HTQPose *p) {
    for (int side = -1; side <= 1; side += 2) {
        VFX_WoodVineConfig b = p->stem;
        b.startPos = HTQ_Joint(p, side > 0 ? "mixamorig:RightHand" : "mixamorig:LeftHand",
                               HTQ_Point(p, 0.28f, side * 0.37f, 1.16f));
        b.targetPos = HTQ_Point(p, Lerp(0.98f, p->reach, p->snap),
                                side * (0.38f + 1.77f * p->load - 2.1f * p->snap + p->recoil),
                                1.33f + 0.53f * p->load - 0.87f * p->snap);
        b.bambooBend = HTQ_Offset(p, 0.25f, side * (0.3f + 0.79f * p->load), -0.24f);
        b.baseRadius = 0.143f;
        b.seed += side + 1;
        VFX_ComposeWoodVine(&b);
    }
}
