#include "skills/taiji/ngu_hanh_quyen/nhq_tho_chan_cuoc_skill/nhq_tho_chan_cuoc_skill.h"
#include "skills/taiji/ngu_hanh_quyen/ngu_hanh_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

/* Upgraded Tảo Địa Quét Cước (leg_sweep) infused with Thổ Khí. */
NHQ_MOVE(NhqThoChanCuoc, "NHQ_THO_CHAN_CUOC", "leg_sweep",
         NHQ_KIND_EARTH_STOMP, 2.75f, 180.0f, 0.0f, 1.30f, 6, 0.36f, 0.0f)

static void DrawPose(const NHQPose *p) { (void)p; }
