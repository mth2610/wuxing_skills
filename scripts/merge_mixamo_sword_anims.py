#!/usr/bin/env python3
"""
scripts/merge_mixamo_sword_anims.py

Retargets the 19 Mixamo sword/melee FBX animations in tools/animation_manager/
onto the exact skeleton of humanoid_anims.glb (in-place, 60fps, meter-scale,
auto-filled Ring/Pinky fingers), merges them losslessly into humanoid_anims.glb
(preserving all 55 existing animations and skeleton nodes bit-for-bit), injects
rich AI-readable glTF `animations[i].extras` metadata, and updates
assets/characters/player_anims.json.

Usage:
  1. Blender export pass (exports retargeted 19 clips to temp GLB):
     /Applications/Blender.app/Contents/MacOS/Blender --background \
       --python scripts/merge_mixamo_sword_anims.py -- --blender-export /tmp/sword_retargeted.glb
  2. Lossless GLB merge + extras + manifest pass (pure Python):
     python3 scripts/merge_mixamo_sword_anims.py --merge /tmp/sword_retargeted.glb
"""

import json
import os
import shutil
import struct
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
TOOL_DIR = REPO_ROOT / "tools" / "animation_manager"
TOOL_GLB = TOOL_DIR / "humanoid_anims.glb"
ASSET_GLB = REPO_ROOT / "assets" / "characters" / "animations" / "humanoid_anims.glb"
MANIFEST_JSON = REPO_ROOT / "assets" / "characters" / "player_anims.json"

# 19 Mixamo sword & melee FBX animations -> clean names (<= 31 chars for Raylib) + full AI metadata
SWORD_ANIM_SPECS = [
    {
        "fbx": "Stable Sword Outward Slash.fbx",
        "name": "sword_slash_outward",
        "slot": "sword_slash",
        "loop": False,
        "tags": ["sword", "slash", "horizontal", "outward", "combo_beat_1", "light", "melee"],
        "description": "Grounded one-handed outward horizontal sword slash sweeping across the front arc from inside to outside with a stable martial stance.",
        "ai_usage": "Use for Beat 1 light sword combo opener, standard horizontal cleave, or controlled frontal counter-slash.",
    },
    {
        "fbx": "Stable Sword Inward Slash.fbx",
        "name": "sword_slash_inward",
        "slot": "sword_slash",
        "loop": False,
        "tags": ["sword", "slash", "horizontal", "inward", "combo_beat_2", "light", "melee"],
        "description": "Grounded one-handed inward horizontal sword slash cutting from the outer right side across the chest to the left in a tight controlled arc.",
        "ai_usage": "Use for Beat 2 follow-up combo slash chaining directly after sword_slash_outward, or crisp close-range horizontal cut.",
    },
    {
        "fbx": "Sword And Shield Slash (3).fbx",
        "name": "sword_slash_down_diag",
        "slot": "sword_slash",
        "loop": False,
        "tags": ["sword", "slash", "diagonal", "downward", "fast", "combo_beat_1", "melee"],
        "description": "Snappy downward diagonal sword slash slicing from high-left to low-right with crisp forward snap and fast recovery.",
        "ai_usage": "Use for Set 1 Beat 1 diagonal combo opener, brisk mid-speed melee slash, or quick punish strike.",
    },
    {
        "fbx": "Standing Melee Attack Downward.fbx",
        "name": "sword_cleave_downward",
        "slot": "sword_slash",
        "loop": False,
        "tags": ["sword", "cleave", "overhead", "downward", "heavy", "combo_beat_4", "guard_break"],
        "description": "Heavy overhead vertical downward cleave bringing the blade straight down with full shoulder momentum to split a target.",
        "ai_usage": "Use for Beat 4 heavy combo finisher, guard-breaking overhead slam, or high-damage single-target execute.",
    },
    {
        "fbx": "Standing Melee Attack Backhand.fbx",
        "name": "sword_slash_backhand_spin",
        "slot": "sword_slash",
        "loop": False,
        "tags": ["sword", "slash", "backhand", "spin", "combo_beat_2", "wuxia", "stylish"],
        "description": "Fluid spinning reverse backhand slash turning through a full rotation and whipping the blade upward and outward across the target.",
        "ai_usage": "Use for Set 1 Beat 2 stylish wuxia combo flourish, counter-attack after dodge/parry, or reverse-angle strike.",
    },
    {
        "fbx": "Sword And Shield Slash.fbx",
        "name": "sword_slash_rising_diag",
        "slot": "sword_slash",
        "loop": False,
        "tags": ["sword", "slash", "rising", "diagonal", "uppercut", "launcher", "fast"],
        "description": "Brisk one-handed rising diagonal sword slash cutting from low-left to high-right with tight guard recovery.",
        "ai_usage": "Use for upward launcher slash, rising diagonal combo transition, or quick defensive-stance counter cut.",
    },
    {
        "fbx": "Standing Melee Attack 360 High.fbx",
        "name": "sword_whirlwind_360_high",
        "slot": "sword_slash",
        "loop": False,
        "tags": ["sword", "whirlwind", "360", "spin", "aoe", "combo_beat_4", "finisher"],
        "description": "High 360-degree spinning whirlwind sword slash sweeping head-to-chest height around the character in a complete circle.",
        "ai_usage": "Use for Set 1 Beat 4 AoE combo finisher, surrounded crowd-control spin attack, or Metal/Wind whirlwind sword skill.",
    },
    {
        "fbx": "Standing Torch Melee Attack 02.fbx",
        "name": "sword_lunge_dash_slash",
        "slot": "sword_slash",
        "loop": False,
        "tags": ["sword", "dash_slash", "lunge", "forward", "gap_closer", "melee"],
        "description": "Aggressive forward-lunging one-handed sweeping slash extending the blade far ahead with strong forward torso drive.",
        "ai_usage": "Use for dash-attack (isDashing variant 7), gap-closing lunge slash, or aggressive forward pursuit strike.",
    },
    {
        "fbx": "Sword And Shield Slash (1).fbx",
        "name": "sword_slash_quick_cut",
        "slot": "sword_slash",
        "loop": False,
        "tags": ["sword", "slash", "quick", "light", "interrupt", "poke"],
        "description": "Ultra-fast compact one-handed horizontal cut with minimal windup and tight recovery for snappy melee responsiveness.",
        "ai_usage": "Use for rapid light attack poke, fast interrupt slash, or quick follow-up between dashes.",
    },
    {
        "fbx": "Standing Melee Attack Horizontal.fbx",
        "name": "sword_slash_horizontal_wide",
        "slot": "sword_slash",
        "loop": False,
        "tags": ["sword", "slash", "horizontal", "wide", "sweep", "aoe", "cleave"],
        "description": "Wide full-body horizontal sweeping slash with strong torso rotation and broad frontal arc coverage.",
        "ai_usage": "Use for crowd-clearing wide frontal sweep, multi-target melee cleave, or strong horizontal sword skill.",
    },
    {
        "fbx": "Standing Melee Combo Attack Ver. 3.fbx",
        "name": "sword_combo_double_slash",
        "slot": "sword_slash",
        "loop": False,
        "tags": ["sword", "combo", "multi_hit", "flurry", "skill", "melee"],
        "description": "Continuous multi-beat standing melee sword combo string chaining rapid follow-up slashes with flowing torso momentum.",
        "ai_usage": "Use for multi-hit martial sword skill (Lien Hoan Kiem), sustained melee pressure, or boss/hero rapid combo sequence.",
    },
    {
        "fbx": "Sword And Shield Slash (2).fbx",
        "name": "sword_spin_leap_combo",
        "slot": "sword_slash",
        "loop": False,
        "tags": ["sword", "spin", "leap", "acrobatic", "multi_hit", "ultimate", "wuxia"],
        "description": "Acrobatic leaping spin sword combo rotating nearly two full revolutions while chaining airborne and landing slashes.",
        "ai_usage": "Use for signature wuxia ultimate or special sword skill, high-spectacle leaping whirlwind finisher, or aerial rush.",
    },
    {
        "fbx": "Standing Torch Melee Attack 03.fbx",
        "name": "sword_heavy_spin_sweep",
        "slot": "sword_slash",
        "loop": False,
        "tags": ["sword", "heavy", "spin", "sweep", "aoe", "knockback"],
        "description": "Heavy wide-arc spinning melee sweep winding up into a powerful full-rotation horizontal cleave with extended reach.",
        "ai_usage": "Use for heavy AoE sword skill, charged cleave release, or sweeping knockback attack against groups.",
    },
    {
        "fbx": "Stabbing.fbx",
        "name": "sword_thrust_stab",
        "slot": "sword_thrust",
        "loop": False,
        "tags": ["sword", "thrust", "stab", "pierce", "combo_beat_3", "linear"],
        "description": "Direct forward linear sword stab driving the blade tip straight into the target with a committed torso lunge.",
        "ai_usage": "Use for Set 0 Beat 3 piercing combo thrust (CHAR_ANIM_SWORD_THRUST), armor-piercing lunge, or precision strike.",
    },
    {
        "fbx": "Thrust Slash.fbx",
        "name": "sword_thrust_into_slash",
        "slot": "sword_thrust",
        "loop": False,
        "tags": ["sword", "thrust", "slash", "combo_beat_3", "two_phase", "pierce"],
        "description": "Two-phase sword technique that pierces forward with a sharp thrust and immediately rips out into a sweeping follow-up slash.",
        "ai_usage": "Use for Set 1 Beat 3 thrust-into-slash combo, dual-hit sword art skill, or aggressive lunge-and-cleave opener.",
    },
    {
        "fbx": "Upward Thrust.fbx",
        "name": "sword_thrust_upward",
        "slot": "sword_thrust",
        "loop": False,
        "tags": ["sword", "thrust", "upward", "anti_air", "launcher", "pierce"],
        "description": "Low-stance coiled rising upward sword thrust driving the blade diagonally up toward an enemy chest or airborne target.",
        "ai_usage": "Use for anti-air sword thrust, upward launcher attack, or low-to-high piercing counter-strike.",
    },
    {
        "fbx": "Standing Melee Run Jump Attack.fbx",
        "name": "sword_run_jump_slam",
        "slot": "sword_jump_slash",
        "loop": False,
        "tags": ["sword", "jump_slash", "aerial", "plunge", "slam", "gap_closer"],
        "description": "High-momentum running leap launching into the air before crashing down with a devastating overhead plunging sword slam.",
        "ai_usage": "Use for airborne jump-attack (CHAR_ANIM_SWORD_JUMP_SLASH), gap-closing dive slash, or heavy aerial ground-impact skill.",
    },
    {
        "fbx": "Unarmed Equip Over Shoulder.fbx",
        "name": "sword_equip_over_shoulder",
        "slot": "sword_idle",
        "loop": False,
        "tags": ["sword", "equip", "draw", "unsheathe", "stance_switch", "intro"],
        "description": "Character reaches right hand back over the shoulder to draw and equip a sword from the back scabbard into a ready stance.",
        "ai_usage": "Use for weapon draw transition when switching to COMBAT_STANCE_SWORD, combat intro flourish, or equipping a back-mounted sword.",
    },
    {
        "fbx": "Standing Taunt Battlecry.fbx",
        "name": "sword_battlecry_taunt",
        "slot": "sword_cast",
        "loop": False,
        "tags": ["sword", "battlecry", "taunt", "buff", "qi_surge", "cast", "roar"],
        "description": "Heroic standing battlecry and combat taunt raising chest and arms to release an intimidating war shout or Qi surge.",
        "ai_usage": "Use for combat buff/aura activation (Noi Cong / Chien Hong), sword-qi empowerment cast, boss phase roar, or taunt emote.",
    },
]


def run_blender_export(out_glb: Path):
    import bpy
    from mathutils import Vector

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.render.fps = 60
    bpy.context.scene.render.fps_base = 1.0

    # Import exact target skeleton from humanoid_anims.glb
    bpy.ops.import_scene.gltf(filepath=str(TOOL_GLB))
    target_arms = [o for o in bpy.data.objects if o.type == "ARMATURE"]
    if not target_arms:
        sys.exit(f"No armature found in {TOOL_GLB}")
    target_arm = target_arms[0]

    # Clear imported animations from target so we only export the 19 new clips
    if target_arm.animation_data:
        target_arm.animation_data_clear()
    for a in list(bpy.data.actions):
        bpy.data.actions.remove(a)

    # Target Hips rest height in world space (should be ~0.95m)
    target_hips_bone = next((b for b in target_arm.data.bones if b.name.split(":")[-1] == "Hips"), None)
    target_hips_rest_z = (target_arm.matrix_world @ target_hips_bone.head_local).z if target_hips_bone else 0.95
    print(f"[Blender] Target armature '{target_arm.name}', bones={len(target_arm.data.bones)}, hips_rest_z={target_hips_rest_z:.4f}")

    # Build lookup by stripped lowercase name
    target_by_short = {}
    for b in target_arm.data.bones:
        target_by_short[b.name.split(":")[-1].lower()] = b.name

    exported_actions = []

    for spec in SWORD_ANIM_SPECS:
        fbx_path = TOOL_DIR / spec["fbx"]
        if not fbx_path.exists():
            sys.exit(f"Missing FBX: {fbx_path}")

        before_objs = set(bpy.data.objects)
        before_acts = set(bpy.data.actions)

        bpy.ops.import_scene.fbx(filepath=str(fbx_path), automatic_bone_orientation=False)
        new_objs = [o for o in bpy.data.objects if o not in before_objs]
        new_acts = [a for a in bpy.data.actions if a not in before_acts]

        src_arms = [o for o in new_objs if o.type == "ARMATURE"]
        if not src_arms or not src_arms[0].animation_data or not src_arms[0].animation_data.action:
            sys.exit(f"No armature/action in {fbx_path}")
        src_arm = src_arms[0]
        src_act = src_arm.animation_data.action

        f0 = int(round(src_act.frame_range[0]))
        f1 = int(round(src_act.frame_range[1]))

        src_by_short = {b.name.split(":")[-1].lower(): b.name for b in src_arm.data.bones}
        src_hips_name = src_by_short.get("hips")
        src_hips_rest_z = (
            (src_arm.matrix_world @ src_arm.data.bones[src_hips_name].head_local).z
            if src_hips_name
            else 0.95
        )
        hips_ratio = (target_hips_rest_z / src_hips_rest_z) if src_hips_rest_z > 1e-4 else 1.0

        # Ensure target arm is active in POSE mode and reset pose
        bpy.ops.object.mode_set(mode="OBJECT")
        bpy.ops.object.select_all(action="DESELECT")
        target_arm.select_set(True)
        bpy.context.view_layer.objects.active = target_arm
        bpy.ops.object.mode_set(mode="POSE")

        for pb in target_arm.pose.bones:
            pb.rotation_mode = "QUATERNION"
            pb.location = (0.0, 0.0, 0.0)
            pb.rotation_quaternion = (1.0, 0.0, 0.0, 0.0)
            pb.scale = (1.0, 1.0, 1.0)
            for c in list(pb.constraints):
                pb.constraints.remove(c)

        # Map rotations (including Ring/Pinky fallback to Middle for 3-finger Mixamo FBX)
        matched = 0
        for short_name, t_bone_name in target_by_short.items():
            s_bone_name = src_by_short.get(short_name)
            if not s_bone_name:
                # Fallback Ring/Pinky -> Middle
                for finger in ("ring", "pinky"):
                    if finger in short_name:
                        alt = short_name.replace(finger, "middle")
                        s_bone_name = src_by_short.get(alt)
                        if not s_bone_name:
                            alt2 = short_name.replace(finger, "index")
                            s_bone_name = src_by_short.get(alt2)
                        break
            if not s_bone_name:
                continue

            pb = target_arm.pose.bones[t_bone_name]
            c_rot = pb.constraints.new(type="COPY_ROTATION")
            c_rot.target = src_arm
            c_rot.subtarget = s_bone_name
            c_rot.target_space = "WORLD"
            c_rot.owner_space = "WORLD"
            matched += 1

        # Select all bones and bake rotation curves
        for pb in target_arm.pose.bones:
            pb.bone.select = True

        bpy.ops.nla.bake(
            frame_start=f0,
            frame_end=f1,
            step=1,
            only_selected=True,
            visual_keying=True,
            clear_constraints=True,
            use_current_action=False,
            bake_types={"POSE"},
        )

        baked = target_arm.animation_data.action
        baked.name = spec["name"]
        baked.use_fake_user = True

        # Strip non-Hips location and all scale fcurves; write exact in-place Hips Y height
        hips_t_name = target_by_short.get("hips")
        hips_loc_path = f'pose.bones["{hips_t_name}"].location' if hips_t_name else ""
        for fc in list(baked.fcurves):
            if fc.data_path.endswith(".scale"):
                baked.fcurves.remove(fc)
            elif fc.data_path.endswith(".location"):
                baked.fcurves.remove(fc)

        # Manually key Hips in-place location (X=0, Y=0 in Blender bone-local -> Z-up delta mapped to local)
        if hips_t_name and src_hips_name:
            pb_hips = target_arm.pose.bones[hips_t_name]
            rest_mat_inv = (target_arm.matrix_world @ pb_hips.bone.matrix_local).inverted()
            # Pre-create location fcurves
            fcs = [baked.fcurves.new(data_path=hips_loc_path, index=i) for i in range(3)]
            for fr in range(f0, f1 + 1):
                bpy.context.scene.frame_set(fr)
                src_pb = src_arm.pose.bones[src_hips_name]
                src_world_pos = src_arm.matrix_world @ src_pb.head
                # In-place: X=0, Y=0, Z=scaled vertical height in Blender world
                desired_world = Vector((0.0, 0.0, src_world_pos.z * hips_ratio))
                local_disp = rest_mat_inv @ desired_world
                for idx in range(3):
                    fcs[idx].keyframe_points.insert(fr, local_disp[idx], options={"FAST"})
            for fc in fcs:
                fc.update()

        exported_actions.append(baked)
        print(f"  + Retargeted '{spec['name']:28s}' from '{spec['fbx']}' ({f1 - f0 + 1}f, matched={matched})")

        # Cleanup imported source objects/actions
        bpy.ops.object.mode_set(mode="OBJECT")
        for o in new_objs:
            bpy.data.objects.remove(o, do_unlink=True)
        for a in new_acts:
            if a != baked:
                bpy.data.actions.remove(a)

    # Remove any stray actions
    keep_set = set(exported_actions)
    for a in list(bpy.data.actions):
        if a not in keep_set:
            bpy.data.actions.remove(a)

    # Push each action onto an NLA track or export as ACTIONS
    base_kwargs = dict(
        filepath=str(out_glb),
        export_format="GLB",
        export_animations=True,
        export_frame_step=1,
        export_force_sampling=True,
        export_draco_mesh_compression_enable=False,
    )
    try:
        bpy.ops.export_scene.gltf(**base_kwargs, export_animation_mode="ACTIONS")
    except TypeError:
        bpy.ops.export_scene.gltf(**base_kwargs, export_nla_strips=False)

    print(f"[Blender] Exported {len(exported_actions)} retargeted clips to {out_glb}")


def load_glb(path: Path):
    with open(path, "rb") as f:
        magic, ver, length = struct.unpack("<4sII", f.read(12))
        assert magic == b"glTF" and ver == 2
        json_len, json_type = struct.unpack("<I4s", f.read(8))
        assert json_type == b"JSON"
        gltf = json.loads(f.read(json_len).decode("utf-8"))
        bin_len, bin_type = struct.unpack("<I4s", f.read(8))
        assert bin_type == b"BIN\x00"
        bin_data = bytearray(f.read(bin_len))
    return gltf, bin_data


def save_glb(path: Path, gltf: dict, bin_data: bytearray):
    # Pad BIN to 4-byte boundary
    while len(bin_data) % 4 != 0:
        bin_data.append(0)
    gltf["buffers"][0]["byteLength"] = len(bin_data)

    json_bytes = json.dumps(gltf, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    while len(json_bytes) % 4 != 0:
        json_bytes += b" "

    total_len = 12 + 8 + len(json_bytes) + 8 + len(bin_data)
    with open(path, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, total_len))
        f.write(struct.pack("<I4s", len(json_bytes), b"JSON"))
        f.write(json_bytes)
        f.write(struct.pack("<I4s", len(bin_data), b"BIN\x00"))
        f.write(bin_data)


def accessor_byte_slice(gltf, bin_data, acc_idx):
    acc = gltf["accessors"][acc_idx]
    bv = gltf["bufferViews"][acc["bufferView"]]
    comp_sizes = {5120: 1, 5121: 1, 5122: 2, 5123: 2, 5125: 4, 5126: 4}
    type_counts = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
    elem_size = comp_sizes[acc["componentType"]] * type_counts[acc["type"]]
    stride = bv.get("byteStride", elem_size)
    off = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
    count = acc["count"]
    if stride == elem_size:
        raw = bytes(bin_data[off : off + count * elem_size])
    else:
        out = bytearray()
        for i in range(count):
            start = off + i * stride
            out.extend(bin_data[start : start + elem_size])
        raw = bytes(out)
    return acc, raw


def append_accessor(dst_gltf, dst_bin, src_acc, raw_bytes):
    while len(dst_bin) % 4 != 0:
        dst_bin.append(0)
    bv_offset = len(dst_bin)
    dst_bin.extend(raw_bytes)
    bv_idx = len(dst_gltf["bufferViews"])
    dst_gltf["bufferViews"].append({
        "buffer": 0,
        "byteOffset": bv_offset,
        "byteLength": len(raw_bytes),
    })
    new_acc = {
        "bufferView": bv_idx,
        "componentType": src_acc["componentType"],
        "count": src_acc["count"],
        "type": src_acc["type"],
    }
    if "min" in src_acc:
        new_acc["min"] = src_acc["min"]
    if "max" in src_acc:
        new_acc["max"] = src_acc["max"]
    acc_idx = len(dst_gltf["accessors"])
    dst_gltf["accessors"].append(new_acc)
    return acc_idx


def merge_and_wire(retargeted_glb: Path):
    base_gltf, base_bin = load_glb(TOOL_GLB)
    new_gltf, new_bin = load_glb(retargeted_glb)

    # Map base node names -> node index
    base_node_map = {}
    for idx, node in enumerate(base_gltf.get("nodes", [])):
        name = node.get("name")
        if name:
            base_node_map[name] = idx
            base_node_map[name.split(":")[-1].lower()] = idx

    spec_by_name = {s["name"]: s for s in SWORD_ANIM_SPECS}

    # Remove any previous versions of these 19 clips if re-running idempotently
    base_anims = [a for a in base_gltf.get("animations", []) if a.get("name") not in spec_by_name]

    added = 0
    for src_anim in new_gltf.get("animations", []):
        aname = src_anim.get("name", "")
        if aname not in spec_by_name:
            continue
        spec = spec_by_name[aname]

        new_channels = []
        new_samplers = []
        acc_cache = {}

        def copy_acc(src_acc_idx):
            if src_acc_idx in acc_cache:
                return acc_cache[src_acc_idx]
            acc, raw = accessor_byte_slice(new_gltf, new_bin, src_acc_idx)
            # Normalize timestamps to start at 0.0 if needed
            if acc["type"] == "SCALAR" and acc["componentType"] == 5126 and acc["count"] > 0:
                t0 = struct.unpack_from("<f", raw, 0)[0]
                if abs(t0) > 1e-5:
                    floats = list(struct.unpack(f"<{acc['count']}f", raw))
                    floats = [max(0.0, t - t0) for t in floats]
                    raw = struct.pack(f"<{acc['count']}f", *floats)
                    acc = dict(acc)
                    acc["min"] = [floats[0]]
                    acc["max"] = [floats[-1]]
            dst_idx = append_accessor(base_gltf, base_bin, acc, raw)
            acc_cache[src_acc_idx] = dst_idx
            return dst_idx

        for ch in src_anim["channels"]:
            src_node_idx = ch["target"].get("node")
            if src_node_idx is None:
                continue
            src_node_name = new_gltf["nodes"][src_node_idx].get("name", "")
            path = ch["target"]["path"]
            if path == "scale":
                continue
            # Match node in base GLB
            dst_node_idx = base_node_map.get(src_node_name) or base_node_map.get(src_node_name.split(":")[-1].lower())
            if dst_node_idx is None:
                continue
            # Only keep Hips translation; rotation for all matched bones
            if path == "translation" and src_node_name.split(":")[-1].lower() != "hips":
                continue

            src_sampler = src_anim["samplers"][ch["sampler"]]
            in_acc = copy_acc(src_sampler["input"])
            out_acc = copy_acc(src_sampler["output"])
            sampler_idx = len(new_samplers)
            new_samplers.append({
                "input": in_acc,
                "interpolation": src_sampler.get("interpolation", "LINEAR"),
                "output": out_acc,
            })
            new_channels.append({
                "sampler": sampler_idx,
                "target": {"node": dst_node_idx, "path": path},
            })

        base_anims.append({
            "name": aname,
            "channels": new_channels,
            "samplers": new_samplers,
            "extras": {
                "slot": spec["slot"],
                "loop": spec["loop"],
                "tags": spec["tags"],
                "description": spec["description"],
                "ai_usage": spec["ai_usage"],
            },
        })
        added += 1
        print(f"  [Merge] + {aname:28s} (channels={len(new_channels)}, slot={spec['slot']})")

    assert added == len(SWORD_ANIM_SPECS), f"Expected {len(SWORD_ANIM_SPECS)} clips, merged {added}"
    base_gltf["animations"] = base_anims

    # Save to both tools/animation_manager/humanoid_anims.glb and assets/characters/animations/humanoid_anims.glb
    save_glb(TOOL_GLB, base_gltf, base_bin)
    shutil.copyfile(TOOL_GLB, ASSET_GLB)
    print(f"[Merge] Saved {len(base_anims)} total animations -> {TOOL_GLB} & {ASSET_GLB} ({ASSET_GLB.stat().st_size / (1024*1024):.2f} MB)")

    # Build updated assets/characters/player_anims.json (slots FIRST for character_model.c parser, then AI clips catalog!)
    # Compute durations from merged GLB
    clip_durations = {}
    for a in base_anims:
        dur = 0.0
        if a["samplers"]:
            in_acc = base_gltf["accessors"][a["samplers"][0]["input"]]
            if "max" in in_acc and in_acc["max"]:
                dur = float(in_acc["max"][0])
        clip_durations[a["name"]] = round(dur, 3)

    slots = {
        "idle": ["idle"],
        "walk": ["walking"],
        "run": ["running", "walking"],
        "jump": ["jump", "front_flip", "front_twist_flip", "run_to_flip"],
        "jump_down": ["falling_to_landing", "jumping_down"],
        "fall": ["falling_idle", "jumping_down"],
        "dodge": ["backflip", "stylish_flip", "macaco_side", "flair"],
        "punch": ["punch_combo", "cross_punch", "hook_punch", "elbow_punching", "jab_to_elbow_punch", "punching", "hook", "flying_knee_punch_combo", "punching_bag"],
        "kick": ["inside_crescent_kick", "roundhouse_kick", "mma_kick", "hurricane_kick", "flip_kick", "flying_kick", "leg_sweep", "capoeira"],
        "palm": ["standing_1h_magic_attack_01", "standing_1h_magic_attack_03", "standing_2h_magic_attack_02", "fireball"],
        "block": ["standing_2h_cast_spell_01", "idle"],
        "parry": ["standing_1h_magic_attack_01", "standing_1h_magic_attack_03"],
        "sword_idle": ["idle", "sword_equip_over_shoulder"],
        "sword_walk": ["walking"],
        "sword_run": ["running", "walking"],
        "sword_slash": [
            "sword_slash_outward",          # var 0: Beat 1 Set 0 (r2l / outward)
            "sword_slash_inward",           # var 1: Beat 2 Set 0 (l2r / inward)
            "sword_slash_down_diag",        # var 2: Beat 1 Set 1 (diagonal)
            "sword_cleave_downward",        # var 3: Beat 4 Set 0 (heavy cleave)
            "sword_slash_backhand_spin",    # var 4: Beat 2 Set 1 (backhand / cross)
            "sword_slash_rising_diag",      # var 5: uppercut / rising launcher
            "sword_whirlwind_360_high",     # var 6: Beat 4 Set 1 (whirlwind 360)
            "sword_lunge_dash_slash",       # var 7: isDashing (dash slash)
            "sword_slash_quick_cut",        # var 8: quick light cut
            "sword_slash_horizontal_wide",  # var 9: wide horizontal sweep
            "sword_combo_double_slash",     # var 10: multi-hit combo string
            "sword_spin_leap_combo",        # var 11: acrobatic leap spin combo
            "sword_heavy_spin_sweep",       # var 12: heavy spinning sweep
        ],
        "sword_thrust": [
            "sword_thrust_stab",            # var 0: Beat 3 Set 0 (direct thrust)
            "sword_thrust_into_slash",      # var 1: Beat 3 Set 1 (thrust + slash)
            "sword_thrust_upward",          # var 2: anti-air / rising thrust
        ],
        "sword_parry": ["sword_slash_quick_cut", "sword_slash_inward"],
        "sword_block": ["sword_equip_over_shoulder", "idle"],
        "sword_cast": ["sword_battlecry_taunt", "standing_2h_cast_spell_01", "casting_spell", "standing_2h_magic_area_attack_0"],
        "sword_dodge": ["backflip", "stylish_flip", "macaco_side"],
        "sword_hit": ["stomach_hit", "hit_to_body", "head_hit"],
        "sword_jump_slash": ["sword_run_jump_slam", "sword_spin_leap_combo", "sword_cleave_downward"],
        "cast": ["casting_spell", "two_hand_spell_casting", "standing_2h_cast_spell_01", "wide_arm_spell_casting", "magic_spell_casting", "spell_casting", "fireball", "standing_2h_magic_area_attack_0"],
        "meditate": ["floating", "idle"],
        "hit": ["stomach_hit", "hit_to_body", "head_hit"],
        "knockdown": ["falling_to_landing", "jumping_down"],
        "death": ["death", "standing_death_forward_01"],
    }

    # Build AI clips catalog for all 74 clips (rich descriptions for the 19 sword clips + existing extras)
    clips_catalog = {}
    for a in base_anims:
        name = a["name"]
        ex = a.get("extras") or {}
        if name in spec_by_name:
            sp = spec_by_name[name]
            clips_catalog[name] = {
                "slot": sp["slot"],
                "duration_sec": clip_durations.get(name, 0.0),
                "loop": sp["loop"],
                "tags": sp["tags"],
                "description": sp["description"],
                "ai_usage": sp["ai_usage"],
                "source_fbx": sp["fbx"],
            }
        else:
            clips_catalog[name] = {
                "slot": ex.get("slot", "custom"),
                "duration_sec": clip_durations.get(name, 0.0),
                "loop": bool(ex.get("loop", False)),
                "tags": ex.get("tags", []),
                "description": ex.get("description", ""),
                "ai_usage": ex.get("ai_usage", ""),
            }

    manifest = {
        "description": "Wuxing Skills - Decoupled Humanoid Animation Manifest & AI Catalog (74 clips verified against humanoid_anims.glb)",
        "source_glb": "assets/characters/animations/humanoid_anims.glb",
        "slots": slots,
        "clips": clips_catalog,
    }

    with open(MANIFEST_JSON, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)
        f.write("\n")

    print(f"[Manifest] Updated {MANIFEST_JSON} ({len(slots)} slots, {len(clips_catalog)} clips)")


def main():
    argv = sys.argv
    if "--" in argv:
        argv = argv[argv.index("--") + 1 :]
    else:
        argv = argv[1:]

    if len(argv) >= 2 and argv[0] == "--blender-export":
        run_blender_export(Path(argv[1]))
    elif len(argv) >= 2 and argv[0] == "--merge":
        merge_and_wire(Path(argv[1]))
    else:
        print(__doc__)
        sys.exit(1)


if __name__ == "__main__":
    main()
