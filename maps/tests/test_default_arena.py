#!/usr/bin/env python3
"""Exercise the arena vertex stream through idle, crack, wave, and reset frames."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
HEADERS = r'''
#include "maps/map_manager.h"
#include "rlgl.h"
#include <assert.h>
#include <math.h>
#include <string.h>
'''
STUBS = r'''
static int samples, vertices, frame;
static Color color, flatColors[20448];
static float bump(float x, float z) { return 0.1f*x - 0.25f*z; }
static bool wave(Vector4 *a, Vector4 *b, Vector4 *c) { return true; }
float MapManager_GetGroundHeightAt(float x, float z) {
    ++samples;
    return MapManager_EvalGroundDisplacement(x,z);
}
static Vector3 Environment_GetSunDirection(void) { return (Vector3){-0.6f,-0.8f,0}; }
static Vector3 Vector3Negate(Vector3 v) { return (Vector3){-v.x,-v.y,-v.z}; }
static void GroundShadow_Begin(void) {}
static void GroundShadow_End(void) {}
void rlDisableBackfaceCulling(void) {}
void rlEnableBackfaceCulling(void) {}
void rlSetTexture(unsigned id) {}
bool rlCheckRenderBatchLimit(int n) { return false; }
void rlBegin(int mode) { assert(mode==(vertices<20448 ? RL_TRIANGLES : RL_LINES)); }
void rlEnd(void) {}
Color GetColor(unsigned h) { return (Color){h>>24,h>>16,h>>8,h}; }
Color ColorLerp(Color a,Color b,float t) {
    return (Color){a.r+t*(b.r-a.r),a.g+t*(b.g-a.g),a.b+t*(b.b-a.b),255};
}
void rlColor4ub(unsigned char r,unsigned char g,unsigned char b,unsigned char a) {
    color=(Color){r,g,b,a};
}
void rlVertex3f(float x,float y,float z) {
    if (vertices < 20448) {
        float dy = frame==1 || frame==2 ? bump(x,z) : 0;
        assert(fabsf(y-(-0.0005f+dy))<1e-6f);
        if (frame==0) flatColors[vertices]=color;
        bool changed = memcmp(&color,&flatColors[vertices],sizeof(color))!=0;
        assert(changed==(frame==2));
    } else assert(y==0);
    ++vertices;
}
'''
TEST = r'''
int main(void) {
    int expected[] = {0,3493,17465,0};
    for (frame=0;frame<4;frame++) {
        MapManager_RegisterGroundDisplacementHook(1,frame==1?bump:NULL);
        MapManager_RegisterGroundDisplacementHook(3,frame==2?bump:NULL);
        MapManager_SetGroundWaveParamsHook(frame==2?wave:NULL);
        samples=vertices=0;
        DrawDefaultArenaMap();
        assert(samples==expected[frame] && vertices==20448+484);
    }
}
'''

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--raylib-include", default="/tmp/rlvk_check_cache")
    args = parser.parse_args()
    manager = (ROOT / "maps/map_manager.c").read_text()
    arena = (ROOT / "maps/worlds/default_arena/default_arena.c").read_text()
    hooks = manager[manager.index("#define MAP_MAX_DISPLACEMENT_HOOKS"):manager.index("/* Stable, undisplaced")]
    shader = arena[arena.index("static inline Color ShadeArenaVertex"):arena.index("// Radial-gradient")]
    source = HEADERS + hooks + STUBS
    source += shader + arena[arena.index("enum { ARENA_RINGS"):] + TEST
    with tempfile.TemporaryDirectory() as tmp:
        cfile = Path(tmp) / "arena.c"
        cfile.write_text(source)
        binary = cfile.with_suffix("")
        subprocess.run(["cc", "-std=c99", "-O2", "-Wall", "-Werror", "-I", str(ROOT),
                        "-I", args.raylib_include, str(cfile), "-lm", "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
    print("Default arena idle, displacement, slope shading and reset passed")
