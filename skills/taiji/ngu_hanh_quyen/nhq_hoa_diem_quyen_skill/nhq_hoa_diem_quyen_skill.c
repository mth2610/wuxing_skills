#include "skills/taiji/ngu_hanh_quyen/nhq_hoa_diem_quyen_skill/nhq_hoa_diem_quyen_skill.h"
#include "skills/taiji/ngu_hanh_quyen/ngu_hanh_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

/* Upgraded Phong Trần Bộ (flip_kick + lunge dash) infused with Hỏa Khí. */
NHQ_MOVE(NhqHoaDiemQuyen, "NHQ_HOA_DIEM_QUYEN", "flip_kick",
         NHQ_KIND_FIRE_BURST, 2.85f, 38.0f, 0.0f, 1.35f, 4, 0.30f, 11.5f)

static void DrawPose(const NHQPose *p) { (void)p; }
