#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "sandbox/vfx_recorder.h"
#include "raylib.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#define vfx_popen _popen
#define vfx_pclose _pclose
#else
#define vfx_popen popen
#define vfx_pclose pclose
#endif

typedef struct {
    bool active;
    bool failed;
    FILE *pipe;
    int width;
    int height;
    int fps;
    int frameCount;
    double startTime;
    char outputPath[256];
    char lastSavedPath[256];
    float lastSavedTimer;
} VFXRecorderState;

static VFXRecorderState s_rec = {0};

static bool VFXRecorder_IsSafePath(const char *path)
{
    if (!path || !path[0]) return false;
    for (const char *p = path; *p; ++p) {
        if (*p == '"' || *p == '\'' || *p == '`' || *p == '$' ||
            *p == ';' || *p == '|' || *p == '&' || *p == '\n' || *p == '\r') {
            return false;
        }
    }
    return true;
}

static void VFXRecorder_EnsureParentDir(const char *path)
{
    char dir[256];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (!slash) slash = strrchr(dir, '\\');
    if (slash && slash > dir) {
        *slash = '\0';
        if (!DirectoryExists(dir)) MakeDirectory(dir);
    }
}

bool VFXRecorder_Start(const char *outputPath, int fps)
{
#if defined(PLATFORM_ANDROID)
    (void)outputPath;
    (void)fps;
    TraceLog(LOG_WARNING, "VFX_RECORD: video recording is not supported on Android.");
    return false;
#else
    if (s_rec.active) return false;

    memset(&s_rec, 0, sizeof(s_rec));
    s_rec.fps = (fps >= 1 && fps <= 240) ? fps : 60;

    if (outputPath && outputPath[0]) {
        if (!VFXRecorder_IsSafePath(outputPath)) {
            TraceLog(LOG_ERROR, "VFX_RECORD: rejected unsafe output path '%s'", outputPath);
            return false;
        }
        snprintf(s_rec.outputPath, sizeof(s_rec.outputPath), "%s", outputPath);
    } else {
        time_t now = time(NULL);
        struct tm *tmNow = localtime(&now);
        char stamp[32] = "00000000_000000";
        if (tmNow) strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", tmNow);
        snprintf(s_rec.outputPath, sizeof(s_rec.outputPath), "autotest_output/vfx_%s.mp4", stamp);
    }

    VFXRecorder_EnsureParentDir(s_rec.outputPath);
    s_rec.active = true;
    s_rec.startTime = GetTime();
    TraceLog(LOG_INFO, "VFX_RECORD: armed -> %s (%d fps)", s_rec.outputPath, s_rec.fps);
    return true;
#endif
}

void VFXRecorder_CaptureFrame(void)
{
#if defined(PLATFORM_ANDROID)
    return;
#else
    if (!s_rec.active) return;

    Image img = LoadImageFromScreen();
    if (!img.data || img.width <= 0 || img.height <= 0) {
        UnloadImage(img);
        return;
    }

    if (img.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) {
        ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    }

    if (!s_rec.pipe) {
        char cmd[768];
        snprintf(cmd, sizeof(cmd),
                 "ffmpeg -y -loglevel error -f rawvideo -pixel_format rgba "
                 "-video_size %dx%d -framerate %d -i - "
                 "-vf \"pad=ceil(iw/2)*2:ceil(ih/2)*2\" "
                 "-c:v libx264 -pix_fmt yuv420p -preset ultrafast -crf 18 "
                 "\"%s\"",
                 img.width, img.height, s_rec.fps, s_rec.outputPath);
        s_rec.pipe = vfx_popen(cmd, "w");
        if (!s_rec.pipe) {
            TraceLog(LOG_ERROR, "VFX_RECORD: failed to launch ffmpeg for '%s'", s_rec.outputPath);
            s_rec.active = false;
            s_rec.failed = true;
            UnloadImage(img);
            return;
        }
        s_rec.width = img.width;
        s_rec.height = img.height;
        TraceLog(LOG_INFO, "VFX_RECORD: capturing %dx%d @ %d fps -> %s",
                 s_rec.width, s_rec.height, s_rec.fps, s_rec.outputPath);
    }

    if (img.width != s_rec.width || img.height != s_rec.height) {
        TraceLog(LOG_WARNING, "VFX_RECORD: viewport resized (%dx%d -> %dx%d), stopping recording.",
                 s_rec.width, s_rec.height, img.width, img.height);
        UnloadImage(img);
        VFXRecorder_Stop();
        return;
    }

    size_t rowBytes = (size_t)img.width * 4u;
    size_t totalBytes = rowBytes * (size_t)img.height;
    size_t written = fwrite(img.data, 1, totalBytes, s_rec.pipe);
    if (written != totalBytes) {
        TraceLog(LOG_ERROR, "VFX_RECORD: short write to ffmpeg (%zu / %zu bytes)", written, totalBytes);
        s_rec.failed = true;
        UnloadImage(img);
        VFXRecorder_Stop();
        return;
    }

    s_rec.frameCount++;
    UnloadImage(img);
#endif
}

bool VFXRecorder_Stop(void)
{
#if defined(PLATFORM_ANDROID)
    return true;
#else
    if (!s_rec.active && !s_rec.pipe) return !s_rec.failed;

    int rc = 0;
    if (s_rec.pipe) {
        fflush(s_rec.pipe);
        rc = vfx_pclose(s_rec.pipe);
        s_rec.pipe = NULL;
    }
    s_rec.active = false;
    if (rc != 0) s_rec.failed = true;

    if (!s_rec.failed && s_rec.frameCount > 0) {
        snprintf(s_rec.lastSavedPath, sizeof(s_rec.lastSavedPath), "%s", s_rec.outputPath);
        s_rec.lastSavedTimer = 4.0f;
    }
    TraceLog(LOG_INFO, "VFX_RECORD: stopped frames=%d output=%s status=%s (rc=%d)",
             s_rec.frameCount, s_rec.outputPath, s_rec.failed ? "FAIL" : "OK", rc);
    return !s_rec.failed;
#endif
}

bool VFXRecorder_Toggle(int fps)
{
    if (s_rec.active) return VFXRecorder_Stop();
    return VFXRecorder_Start(NULL, fps);
}

bool VFXRecorder_IsRecording(void)
{
    return s_rec.active;
}

int VFXRecorder_GetFrameCount(void)
{
    return s_rec.frameCount;
}

float VFXRecorder_GetElapsedSeconds(void)
{
    if (!s_rec.active) return 0.0f;
    return (float)(GetTime() - s_rec.startTime);
}

const char *VFXRecorder_GetOutputPath(void)
{
    return s_rec.outputPath;
}

const char *VFXRecorder_GetLastSavedPath(void)
{
    return s_rec.lastSavedPath;
}

float VFXRecorder_GetLastSavedTimer(void)
{
    return s_rec.lastSavedTimer;
}

void VFXRecorder_TickToast(float dt)
{
    if (s_rec.lastSavedTimer > 0.0f) {
        s_rec.lastSavedTimer -= dt;
        if (s_rec.lastSavedTimer < 0.0f) s_rec.lastSavedTimer = 0.0f;
    }
}
