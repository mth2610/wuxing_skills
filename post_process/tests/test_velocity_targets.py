#!/usr/bin/env python3
"""Check velocity shader layouts and run production target allocation with a fake GPU."""
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
SOURCE = (ROOT / "post_process/scene_targets.c").read_text()


def function(name):
    start = re.search(r"^(?:static )?\w+ " + name + r"\(", SOURCE, re.M).start()
    depth = 0
    for brace in re.finditer("[{}]", SOURCE[start:]):
        depth += 1 if brace.group() == "{" else -1
        if not depth:
            return SOURCE[start:start + brace.end()] + "\n"
    raise AssertionError(name)


STUBS = r"""
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct { unsigned id; int width, height, mipmaps, format; } Texture2D;
typedef struct { Texture2D depth; } RenderTexture2D;
typedef int Shader, Matrix;
enum { RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_COLOR_CHANNEL1,
       RL_ATTACHMENT_COLOR_CHANNEL2, RL_ATTACHMENT_DEPTH,
       RL_ATTACHMENT_TEXTURE2D, RL_ATTACHMENT_RENDERBUFFER,
       RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,
       TEXTURE_FILTER_POINT, TEXTURE_WRAP_CLAMP, GFX_HIGH };
static int s_targetWidth = 1280, s_targetHeight = 720, s_sceneSamples = 1;
static uint64_t s_frameSerial;
static RenderTexture2D renderTex = {{.id=99}};
static bool s_hdrActive = true, s_depthTextureActive = true;
static bool s_inScenePass, s_worldRefraction, s_sceneFinished, s_sceneSnapshotValid, s_sceneCameraValid;
static int s_softReprojectionMode;
static unsigned textureCount, framebufferCount, nextTex, nextFbo, bound;
static unsigned attachments[32][4], outputs[32];
static bool alive[32], complete = true;

#define TargetValid(t) true
#define GfxQuality_Get() GFX_HIGH
#define GfxSettings_NeedsGBuffer() true
#define TraceLog(...)
#define SetTextureFilter(...)
#define SetTextureWrap(...)
#define BeginTextureMode(...)
#define rlDrawRenderBatchActive()
#define rlEnableColorBlend()
#define rlViewport(...)
static bool depthWritable = true;
static void rlEnableDepthMask(void) { depthWritable = true; }
static void rlDisableDepthMask(void) { depthWritable = false; }
#if defined(GRAPHICS_API_VULKAN)
static bool velocityColorCleared;
#define rlDisableColorBlend()
#define rlEnableDepthTest()
static void rlClearColor(int r, int g, int b, int a) { assert(!r && !g && !b && !a); }
static void rlClearScreenBuffers(void) {
    assert(bound && outputs[bound] == 2 && !depthWritable);
    assert(attachments[bound][3] == renderTex.depth.id);
    velocityColorCleared = true;
}
#endif
static unsigned rlLoadTexture(void *p, int w, int h, int fmt, int levels) {
    assert(!p && w == s_targetWidth && h == s_targetHeight && fmt && levels == 1);
    textureCount++; alive[++nextTex] = true; return nextTex;
}
static void rlUnloadTexture(unsigned id) { assert(alive[id]); alive[id] = false; textureCount--; }
static unsigned rlLoadFramebuffer(void) { framebufferCount++; return ++nextFbo; }
static void rlUnloadFramebuffer(unsigned fbo) { assert(fbo && framebufferCount); framebufferCount--; }
static void rlEnableFramebuffer(unsigned fbo) { bound = fbo; }
static void rlDisableFramebuffer(void) { bound = 0; }
static void rlFramebufferAttach(unsigned fbo, unsigned tex, int slot, int kind, int level) {
    assert(bound == fbo && kind == RL_ATTACHMENT_TEXTURE2D && !level);
    attachments[fbo][slot] = tex;
}
static void rlActiveDrawBuffers(int n) { outputs[bound] = n; }
static bool rlFramebufferComplete(unsigned fbo) { assert(bound == fbo); return complete; }
"""

CHECKS = r"""
int main(void) {
    for (int motionFirst = 0; motionFirst <= 1; motionFirst++) {
        assert(SceneTargets_EnsureGBuffer(motionFirst));
        assert(textureCount == (motionFirst ? 2 : 3));
        unsigned vel = s_gbVelocity.id, flags = s_gbFlags.id;
        assert(SceneTargets_EnsureGBuffer(!motionFirst));
        assert(SceneTargets_EnsureGBuffer(motionFirst));
        assert(textureCount == 3 && framebufferCount == 2);
        assert(outputs[s_velocityFbo] == 2 && outputs[s_gbufferFbo] == 3);
        assert(attachments[s_velocityFbo][0] == vel && attachments[s_velocityFbo][1] == flags);
        assert(attachments[s_gbufferFbo][0] == s_gbNormalRM.id);
        assert(attachments[s_gbufferFbo][1] == vel && attachments[s_gbufferFbo][2] == flags);
        assert(attachments[s_velocityFbo][3] == 99 && attachments[s_gbufferFbo][3] == 99);
        s_inPrePass = true;
        SceneTargets_EndPrePass();
        SceneTargets_Begin();
        assert(SceneTargets_HasGBuffer() && SceneTargets_GetGBufferVelocity().id == vel);
        s_inScenePass = false;
        SceneTargets_Begin();
        assert(!SceneTargets_HasGBuffer() && !SceneTargets_GetGBufferVelocity().id);
        s_inScenePass = false;
#if defined(GRAPHICS_API_VULKAN)
        s_sceneFinished = true;
        velocityColorCleared = false;
        assert(SceneTargets_BeginVelocityPass());
        assert(bound == s_velocityFbo && velocityColorCleared && !depthWritable);
#else
        s_inPrePass = true;
#endif
        SceneTargets_EndVelocityPass();
        assert(depthWritable);
        assert(SceneTargets_GetGBufferFlags().id == flags);
        SceneTargets_Begin();
        assert(!SceneTargets_GetGBufferFlags().id && !SceneTargets_GetGBufferVelocity().id);
        s_inScenePass = false;
        s_targetWidth++;
        assert(SceneTargets_EnsureGBuffer(motionFirst));
        assert(!alive[vel] && !alive[flags] && framebufferCount == 1);
        complete = false;
        assert(!SceneTargets_EnsureGBuffer(!motionFirst));
        assert(SceneTargets_EnsureGBuffer(motionFirst));
        assert(alive[s_gbVelocity.id] && alive[s_gbFlags.id]);
        complete = true;
        SceneTargets_DestroyGBuffer();
        assert(!textureCount && !framebufferCount);
    }
    s_sceneSamples = 4;
    assert(!SceneTargets_EnsureGBuffer(true) && !textureCount && !framebufferCount);
}
"""


class VelocityTargets(unittest.TestCase):
    def test_layouts(self):
        outputs = re.compile(r"layout\s*\(location\s*=\s*(\d+)\)\s*out vec4 (\w+);")
        motion = {"0": "outVelocity", "1": "outFlags"}
        shaders = ROOT / "maps/toolkit/shaders"
        for path in [ROOT / "core/shaders/vel_clear.fs", *shaders.glob("*_velocity.fs")]:
            self.assertEqual(dict(outputs.findall(path.read_text())), motion, str(path))
        prepass = ROOT / "core/shaders/gbuffer_prepass.fs"
        self.assertEqual(dict(outputs.findall(prepass.read_text())),
                         {"0": "outNormalRM", "1": "outVelocity", "2": "outFlags"})
        velocity = function("SceneTargets_BeginVelocityPass")
        self.assertIn("rlEnableFramebuffer(s_velocityFbo)", velocity)
        self.assertIn("rlActiveDrawBuffers(2)", velocity)

    def test_lifecycle(self):
        storage = SOURCE[SOURCE.index("static unsigned int s_gbufferFbo"):SOURCE.index("static void SceneTargets_DestroyGBuffer")]
        code = STUBS + storage + "".join(function("SceneTargets_" + name) for name in (
            "DestroyGBuffer", "EnsureGBuffer", "Begin", "EndPrePass", "EndVelocityPass",
            "HasGBuffer", "GetGBufferVelocity", "GetGBufferFlags"))
        code += "#if defined(GRAPHICS_API_VULKAN)\n" + function("SceneTargets_BeginVelocityPass") + "#endif\n"
        code += CHECKS
        with tempfile.TemporaryDirectory() as tmp:
            for backend in ("GRAPHICS_API_OPENGL_33", "GRAPHICS_API_VULKAN"):
                exe = Path(tmp) / "targets"
                subprocess.run([os.environ.get("CC", "cc"), "-std=c99", "-D" + backend,
                                "-x", "c", "-", "-o", exe], input=code, text=True, check=True)
                subprocess.run([exe], check=True)


if __name__ == "__main__":
    unittest.main()
