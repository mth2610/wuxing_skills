#include "skills/taiji/ngu_hanh_quyen/nhq_ngu_hanh_ho_the_skill/nhq_ngu_hanh_ho_the_skill.h"
#include "skills/taiji/ngu_hanh_quyen/ngu_hanh_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

/* Upgraded Thủ Tấn Bãi Dâu (wide_arm_spell_casting) raising Ngũ Hành Hộ Thể shield. */
NHQ_MOVE(NhqNguHanhHoThe, "NHQ_NGU_HANH_HO_THE", "wide_arm_spell_casting",
         NHQ_KIND_HO_THE, 0.0f, 180.0f, 0.0f, 1.5f, 0, 0.32f, 0.0f)

static void DrawPose(const NHQPose *p) { (void)p; }
