#ifndef VFX_RECORDER_H
#define VFX_RECORDER_H

#include <stdbool.h>

// Starts recording frames from LoadImageFromScreen() into an MP4 file via ffmpeg.
// If outputPath is NULL or empty, generates "autotest_output/vfx_<timestamp>.mp4".
// Returns false if already recording, path is invalid, or unsupported on platform.
bool VFXRecorder_Start(const char *outputPath, int fps);

// Captures the current backbuffer (call right after EndDrawing()).
// Opens the ffmpeg pipe lazily on the first captured frame using actual pixel dimensions.
void VFXRecorder_CaptureFrame(void);

// Stops recording, flushes and closes the ffmpeg pipe, and finalizes the MP4.
// Returns true if no write/encoder error occurred.
bool VFXRecorder_Stop(void);

// Toggles recording on/off with an auto-generated filename.
bool VFXRecorder_Toggle(int fps);

bool VFXRecorder_IsRecording(void);
int VFXRecorder_GetFrameCount(void);
float VFXRecorder_GetElapsedSeconds(void);
const char *VFXRecorder_GetOutputPath(void);
const char *VFXRecorder_GetLastSavedPath(void);
float VFXRecorder_GetLastSavedTimer(void);
void VFXRecorder_TickToast(float dt);

#endif // VFX_RECORDER_H
