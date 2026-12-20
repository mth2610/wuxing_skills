#include "skills/taiji/ngu_hanh_quyen/nhq_kim_phong_quyen_skill/nhq_kim_phong_quyen_skill.h"
#include "skills/taiji/ngu_hanh_quyen/ngu_hanh_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

/* Upgraded Đốn Củi Quyền (punching) infused with Kim Khí. */
NHQ_MOVE(NhqKimPhongQuyen, "NHQ_KIM_PHONG_QUYEN", "punching",
         NHQ_KIND_METAL_PIERCE, 4.80f, 18.0f, 0.72f, 1.30f, 3, 0.24f, 0.0f)

static void DrawPose(const NHQPose *p) { (void)p; }
