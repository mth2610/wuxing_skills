#ifndef BAI_DAU_WALKTHROUGH_H
#define BAI_DAU_WALKTHROUGH_H

#include "raylib.h"

typedef enum {
    BAI_DAU_VERIFY_RUNNING,
    BAI_DAU_VERIFY_PASSED,
    BAI_DAU_VERIFY_FAILED
} BaiDauVerifyResult;

// Drive the normal episode input through all objectives and checkpoint reloads.
BaiDauVerifyResult BaiDauVerify_Advance(Camera3D *camera, const char *savePath);
// Exercise the Open World episode boundary with collision-resolved positions,
// prompt requests and the live pre-scene camera. Requires a fresh scratch save.
BaiDauVerifyResult BaiDauVerify_AdvanceOpenWorld(Camera3D *camera, Vector3 *player, const char *savePath);
const char *BaiDauVerify_TakeCapture(void);

#endif
