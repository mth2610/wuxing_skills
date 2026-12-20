#include "skills/taiji/ngu_hanh_quyen/nhq_thuy_ba_chuong_skill/nhq_thuy_ba_chuong_skill.h"
#include "skills/taiji/ngu_hanh_quyen/ngu_hanh_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

/* Upgraded Đẩy Mái Chèo Chưởng (hook_punch) infused with Thủy Khí. */
NHQ_MOVE(NhqThuyBaChuong, "NHQ_THUY_BA_CHUONG", "hook_punch",
         NHQ_KIND_WATER_WAVE, 4.60f, 32.5f, 0.0f, 1.35f, 5, 0.34f, 0.0f)

static void DrawPose(const NHQPose *p) { (void)p; }
