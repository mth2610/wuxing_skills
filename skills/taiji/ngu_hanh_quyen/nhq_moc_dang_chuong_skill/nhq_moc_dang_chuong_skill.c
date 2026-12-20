#include "skills/taiji/ngu_hanh_quyen/nhq_moc_dang_chuong_skill/nhq_moc_dang_chuong_skill.h"
#include "skills/taiji/ngu_hanh_quyen/ngu_hanh_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

/* Upgraded Đá Gốc Dâu Cước (mma_kick) infused with Mộc Khí. */
NHQ_MOVE(NhqMocDangChuong, "NHQ_MOC_DANG_CHUONG", "mma_kick",
         NHQ_KIND_WOOD_VINE, 3.00f, 24.0f, 0.0f, 1.25f, 3, 0.34f, 0.0f)

static void DrawPose(const NHQPose *p) {
    float t = Clamp(p->load, 0.0f, 1.0f);
    float ease = 1.0f - (1.0f - t) * (1.0f - t);
    float growth = Clamp(ease * (1.0f - p->recoil), 0.0f, 1.0f);
    if (growth <= 0.02f) return;
    float groundY = VFX_GroundHeightFromMap(p->origin.x, p->origin.z, NULL) + 0.04f;
    for (int side = -1; side <= 1; side += 2) {
        VFX_WoodVineConfig v = VFX_WoodVine_DefaultConfig();
        v.style = WOOD_VINE_STYLE_JADE_EMERALD;
        v.enableThorns = true;
        v.enableLeaves = true;
        v.enableTwin = true;
        v.coilRadius = 0.22f * (0.45f + 0.55f * p->snap);
        v.coilTurns = 1.65f;
        v.targetRadius = 0.0f;
        v.baseRadius = 0.068f * (0.45f + 0.55f * growth);
        v.growth = growth;
        v.sapPhase = p->age * 6.0f;
        v.seed = 1409u + (unsigned)(p->caster * 31 + side + 1);
        Vector3 root = NHQ_Point(p, 0.40f, side * 0.62f, 0.0f);
        root.y = groundY;
        v.startPos = root;
        v.targetPos = NHQ_Point(p, Lerp(0.85f, p->reach, p->snap),
                                side * (0.48f * (1.0f - p->snap) + 0.10f),
                                Lerp(0.65f, 0.92f, p->snap));
        VFX_ComposeWoodVine(&v);
    }
}
