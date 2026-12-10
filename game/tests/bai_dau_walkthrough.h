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
const char *BaiDauVerify_TakeCapture(void);

#endif
