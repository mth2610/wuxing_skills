#include "skills/taiji/ngu_hanh_quyen/nhq_duong_khi_skill/nhq_duong_khi_skill.h"
#include "skills/taiji/ngu_hanh_quyen/ngu_hanh_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

/* Upgraded Dưỡng Tức Khinh Thân (spell_casting) with finite Qi/HP recovery. */
NHQ_MOVE(NhqDuongKhi, "NHQ_DUONG_KHI", "spell_casting",
         NHQ_KIND_DUONG_KHI, 0.0f, 180.0f, 0.0f, 1.5f, 0, 0.36f, 0.0f)

static void DrawPose(const NHQPose *p) { (void)p; }
