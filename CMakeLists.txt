cmake_minimum_required(VERSION 3.12)
project(wuxing_skills C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Thiết lập chế độ Build mặc định là Release cho mượt
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Cấu hình FetchContent để tự động tải Raylib
# cmake -S . -B build
include(FetchContent)

# Tối ưu hóa build Raylib bằng cách tắt các module không cần thiết
set(BUILD_EXAMPLES OFF CACHE BOOL "Build raylib examples" FORCE)
set(BUILD_GAMES OFF CACHE BOOL "Build raylib games" FORCE)
# CUSTOMIZE_BUILD đã BỊ BỎ (2026-07, CORE_ISSUES.md Item 41): trên raylib 6.0 +
# macOS/Intel HD, build raylib với CUSTOMIZE_BUILD ON khiến cửa sổ init "thành
# công" nhưng vô hình (Dock icon có, không có cửa sổ) — một SUPPORT_* mặc định
# đổi giá trị so với 5.5. Dự án chưa từng set cờ SUPPORT_* tùy biến nào nên cờ
# này vô dụng; bỏ đi để raylib build theo default chuẩn (đã kiểm chứng hiện
# window bằng mini app cô lập). ĐỪNG bật lại mà không set kèm SUPPORT_* đúng.

# -----------------------------------------------------------------
# VULKAN BACKEND SWITCH (Lớp phân tách Renderer)
# -----------------------------------------------------------------
option(WUXING_USE_VULKAN "Build with Vulkan 1.1 backend (rlvk) instead of OpenGL" ON)

if(WUXING_USE_VULKAN)
    message(STATUS "[WUXING] Vulkan Backend ENABLED. Disabling Raylib's OpenGL backend (rlgl.c)...")
    add_compile_definitions(WUXING_USE_VULKAN)
    add_compile_definitions(GRAPHICS_API_VULKAN)
else()
    message(STATUS "[WUXING] OpenGL Backend ENABLED. Using native Raylib rlgl.")
endif()

# -----------------------------------------------------------------
# FRAME-TIME MEASUREMENT BUILD
# -----------------------------------------------------------------
# With vsync (FIFO present) + SetTargetFPS(60), FPS is QUANTIZED: a frame at 17 ms and a frame at
# 33 ms both report 30. Every partial optimization therefore looks like it "did nothing" until the
# very last one crosses 16.6 ms. This option switches the swapchain to IMMEDIATE present and drops
# the FPS cap, so the HUD shows the real frame cost and improvements are visible as they land.
#   cmake -S . -B build -DWUXING_PERF_CAPTURE=ON && cmake --build build -j4
# Turn it back OFF for normal play (uncapped present burns GPU and can tear).
option(WUXING_PERF_CAPTURE "Uncapped present + no FPS cap: measure real frame time, not vsync buckets" OFF)
if(WUXING_PERF_CAPTURE)
    message(STATUS "[WUXING] PERF CAPTURE build: vsync OFF, FPS cap OFF (measurement only)")
    add_compile_definitions(PERFORMANCE_CAPTURE)
endif()

# Tải Raylib phiên bản 6.0
FetchContent_Declare(
  raylib
  GIT_REPOSITORY https://github.com/raysan5/raylib.git
  GIT_TAG        6.0
)
FetchContent_MakeAvailable(raylib)
# Raylib 6.0 disables JPEG by default, including image/jpeg in GLB materials.
target_compile_definitions(raylib PRIVATE SUPPORT_FILEFORMAT_JPG=1)

if(WUXING_USE_VULKAN)
    # Tự động vá raylib source tree để sử dụng rlvk thay vì rlgl
    execute_process(COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/scripts/rlvk_patch_raylib.py ${raylib_SOURCE_DIR})
endif()

if(WUXING_USE_VULKAN)
    find_package(Vulkan REQUIRED)
    target_include_directories(raylib PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/vulkan ${Vulkan_INCLUDE_DIRS})
endif()

if(WUXING_USE_VULKAN)
    # Ép CMake coi rlgl.c (chứa code OpenGL của Raylib) như một file Header, 
    # từ đó ngăn chặn trình biên dịch dịch file này thành mã máy.
    set_source_files_properties(${raylib_SOURCE_DIR}/src/rlgl.c PROPERTIES HEADER_FILE_ONLY TRUE)
endif()

# ENet (Module 11 net transport — peer-hosted PvP). Small C89 lib, no deps.
FetchContent_Declare(
  enet
  GIT_REPOSITORY https://github.com/lsalzman/enet.git
  GIT_TAG        v1.3.18
)
FetchContent_MakeAvailable(enet)

# -----------------------------------------------------------------
# BIÊN DỊCH TRỰC TIẾP FILE MAIN.C Ở THƯ MỤC GỐC
# -----------------------------------------------------------------

# Tự động quét và sinh registry cho skill mới trước khi build
execute_process(COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_registry.py)
execute_process(COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_map_registry.py)
execute_process(COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/scripts/gen_vfx_surface_registry.py)

# Compile core/shading/materials/*.mat -> core/shaders/<name>.fs plus the C
# parameter tables. A .mat is the ONE list the shader's uniforms and the C table
# are both generated from; they used to be two hand-kept lists that drifted.
# Failure is fatal on purpose: a half-generated material would compile into a
# shader whose table binds uniforms it no longer declares.
execute_process(
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/scripts/gen_materials.py
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    RESULT_VARIABLE GEN_MATERIALS_RESULT)
if(NOT GEN_MATERIALS_RESULT EQUAL 0)
    message(FATAL_ERROR "gen_materials.py failed (see above) - material sources are inconsistent")
endif()

# Texture packing is a HARD rule, not a convention: assets/TEXTURE_PACKING.md is
# enforced here, at configure time, so a non-conforming sheet cannot reach a
# build. The validator existed before this line and was wired to nothing — it
# had been failing on five profiles for an unknown length of time with nobody
# looking. Do not demote this to a warning.
execute_process(
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/scripts/validate_vfx_surface_registry.py
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    RESULT_VARIABLE WUXING_VFX_SURFACE_VALID)
if(NOT WUXING_VFX_SURFACE_VALID EQUAL 0)
    message(FATAL_ERROR
        "VFX surface registry failed validation — see the FAIL lines above and "
        "assets/TEXTURE_PACKING.md")
endif()

# A shader that redefines a function its own #include already exports does not fail
# loudly: GLSL rejects the duplicate body, and raylib substitutes the DEFAULT shader
# with a valid non-zero id, so the effect renders as something else and nothing says
# so. Three shaders shipped in that state after the shared-include migration, and a
# VFX survey then ranked one of them the largest effect in the game while it was
# actually drawing the fallback. Configure time is the only place this gets caught
# before it reaches a screenshot. Do not demote this to a warning.
execute_process(
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/scripts/validate_shader_includes.py
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    RESULT_VARIABLE WUXING_SHADER_INCLUDES_VALID)
if(NOT WUXING_SHADER_INCLUDES_VALID EQUAL 0)
    message(FATAL_ERROR
        "Shader include validation failed — see the FAIL lines above. Rename the local "
        "function with a file prefix; deleting it changes the look.")
endif()

# A draw that binds a blend surface its shader's resolver contradicts fails silently and
# in the worst possible direction: bound ADDITIVE, a VFX_ResolveBody output has its
# coverage term discarded, so the effect can never darken anything and is invisible on
# bright scenery while looking perfect over the night arena. ENERGY ORB shipped that way
# and measured 0.07% body area against white versus 10.04% against black.
execute_process(
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/scripts/validate_vfx_surface_contract.py
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    RESULT_VARIABLE WUXING_VFX_SURFACE_CONTRACT_VALID)
if(NOT WUXING_VFX_SURFACE_CONTRACT_VALID EQUAL 0)
    message(FATAL_ERROR
        "VFX surface/resolver contract violated — see the FAIL lines above and "
        "core/shaders/common/vfx_composite.glsl's header.")
endif()

# Tự động quét toàn bộ mã nguồn của kỹ năng trong thư mục skills/
file(GLOB_RECURSE SKILL_SOURCES CONFIGURE_DEPENDS "skills/**/*.c")
# Tự động quét toàn bộ mã nguồn của map trong thư mục maps/
file(GLOB_RECURSE MAP_SOURCES CONFIGURE_DEPENDS "maps/**/*.c")

# Khai báo mục tiêu build ứng dụng chạy trực tiếp trên máy tính
add_executable(wuxing 
    main.c 
    # --- Environment System ---
    environment/environment_system.c
    environment/env_shadow.c
    environment/local_shadow_atlas.c
    environment/atmosphere.c
    environment/atmosphere_lut.c
    environment/weather_system.c
    environment/volumetric/volumetric.c
    environment/volumetric/volumetric_fog.c
    environment/volumetric/froxel_fog.c
    environment/volumetric/volumetric_clouds.c
    environment/volumetric/volumetric_gas.c
    environment/volumetric/gas_sim.c
    environment/wind/wind_system.c
    # --- Audio System ---
    audio/audio_system.c
    audio/voice_system.c
    # --- Maps System ---
    maps/map_manager.c
    # --- Skills System ---
    skills/skill_manager.c
    skills/skill_helper.c
    skills/skill_curve.c
    # --- Core Systems ---
    core/resource_manager.c
    core/color_gradient.c
    core/float_curve.c
    core/tuning.c
    core/emitter/emitter.c
    core/emitter/emitter_sources.c
    core/emitter/mesh_surface_source.c
    core/emitter/particle_children.c
    core/emitter/emitter_gpu.c
    core/emitter/legacy_particle_emitter.c
    core/emitter/preset_emitter.c
    core/emitter/particle_source.c
    core/emitter/emitter_sinks.c
    core/uv/flow_map.c
    core/deform/mesh_deform.c
    core/uv/uv_deform.c
    core/uv/surface_flow.c
    core/force_field.c
    core/motion/motion_fields.c
    core/motion/motion_env_recipe.c
    core/motion/analytic_flow.c
    core/motion/sheet_aerodynamics.c
    core/particles/particle_system.c
    core/particles/particle_manager.c
    core/particles/gpu/particle_gpu_backend.c
    core/liquid/liquid_impact.c
    core/liquid/liquid_pbd.c
    core/liquid/liquid_pbd_gpu.c
    core/liquid/liquid_capture_cpu.c
    core/liquid/liquid_surface.c
    core/liquid/liquid_metaball3d.c
    core/liquid/liquid_flow.c
    core/liquid/liquid_swe.c
    core/liquid/liquid_mesh.c
    core/liquid/liquid_droplets.c
    core/granular/granular_sim.c
    core/granular/granular_gpu.c
    core/path_spline.c
    # --- Post Process ---
    post_process/post_fx.c
    post_process/taa.c
    post_process/smaa.c
    post_process/gtao.c
    post_process/hiz_pyramid.c
    post_process/contact_shadows.c
    post_process/ssr.c
    post_process/ssgi.c
    post_process/exposure_histogram.c
    post_process/dof.c
    post_process/motion_blur.c
    post_process/color_grade_lut.c
    post_process/scene_targets.c
    post_process/render_scale.c
    post_process/screen_distort.c
    post_process/camera_fx.c
    core/ribbon_strip.c
    core/lightning/lightning_stroke.c
    core/surface_material.c
    core/gfx_quality.c
    core/gfx_settings.c
    core/gfx_debug.c
    core/sprite_anim.c
    core/trails/trail_system.c
    core/trails/trail_ribbon.c
    core/trails/trail_ribbon_gpu.c
    core/utils_math.c
    core/vfx_light.c
    core/ibl_system.c
    core/clustered_lights.c
    core/vfx_contrast.c
    core/decals/decal_system.c
    core/geometry/procedural_mesh_utils.c
    core/geometry/mesh_cache.c
    core/geometry/sdf_capsule.c
    core/material/material_system.c
    core/composition/visual_composer.c
    core/composition/vfx_sequence.c
    core/presets/vfx_presets.c
    core/vfx_surface_registry.c
    core/time_fx.c
    core/motion_controller.c
    core/status_vfx.c
    core/afterimage.c
    core/vfx_model/vfx_model.c
    core/mesh_adjacency.c
    core/shading/shader_preprocessor.c
    core/metaball_fx.c
    core/debug_draw.c
    core/vulkan/wuxing_vulkan.c

    # --- Entities ---
    entities/entities.c
    ai/ai.c

    # --- Combat (Đấu Pháp: projectile registry + clash matrix) ---
    combat/combat.c

    # --- Control (player controller: intent layer) ---
    control/control.c

    # --- Boss (engine + one _def.c per boss) ---
    boss/boss_system.c
    boss/hac_dien_ton_gia_def.c
    boss/boss_moclinh_def.c

    # --- AI (minion brain — Module 8) ---
    ai/ai.c

    # --- UI (HUD + auto-targeting — Module 9) ---
    ui/ui.c
    ui/ui_theme.c
    ui/ui_lobby.c
    ui/ui_wardrobe.c
    ui/ui_hub.c
    ui/ui_char_create.c
    ui/ui_dev_drawer.c
    ui/ui_settings.c

    # --- Formations (Trận Pháp engine + one _def.c per formation — Module 10) ---
    formations/formation_system.c
    formations/cuu_thien_loi_dong_def.c
    formations/han_bang_thuy_tuyet_def.c

    # --- Net (wire-format core — Module 11; ENet transport gated on PvP) ---
    net/net.c
    net/net_prediction.c
    net/net_transport.c

    # --- Character (model + animation rendering, counterpart to entities/'s
    # pure gameplay logic) ---
    character/character_model.c
    character/compute_skinning.c
    character/modular_character.c
    character/face_morph.c
    character/face_detail.c
    character/appearance_recipe.c
    character/garment_fit.c
    character/wardrobe_system.c
    character/player_profile.c
    character/spring_bone.c
    character/weapon_trail.c

    # --- Game Screen & Open World (production-bound; sandbox/ stays the dev harness) ---
    game/game_screen.c
    game/bai_dau_episode.c
    game/tests/bai_dau_walkthrough.c
    game/match_layout.c
    game/game_rules.c
    game/quest_datau.c
    game/horde_renderer.c
    open_world/ow_world.c
    open_world/ow_autonav.c
    open_world/ow_cultivation.c
    open_world/ow_loot.c
    open_world/ow_npc.c
    open_world/ow_quest_npc.c
    open_world/ow_weather.c
    open_world/ow_sandbox_modes.c
    open_world/ow_settlement.c
    open_world/ow_story.c
    open_world/ow_story_data.c
    open_world/ow_story_ui.c
    # --- Serialized Novel / Story Module ("Sơn Hà Dị Truyện") ---
    story/story_novel.c
    story/story_loc.c
    story/story_name_subst.c
    open_world/realms/ow_desert_earth.c
    open_world/realms/ow_song_quao.c
    open_world/realms/ow_wuxing_realms.c

    # --- Sandbox & Test Simulator ---
    sandbox/sandbox_core.c
    sandbox/ui_panel.c
    sandbox/vfx_test.c
    sandbox/vfx_recorder.c
    sandbox/skill_debugger.c
    sandbox/auto_test.c
    sandbox/colour_probe.c
    sandbox/fresnel_probe.c
    sandbox/gradient_probe.c
    sandbox/auto_test_cases.c
    sandbox/visual_verify.c
    sandbox/pool_stats.c

    # --- Skills ---
    ${SKILL_SOURCES}
    # --- Maps ---
    ${MAP_SOURCES}
)

# Thêm root path để resolve includes có tiền tố core/ và skills/
target_include_directories(wuxing PRIVATE . post_process core/geometry core/material core/composition core/presets)
target_include_directories(wuxing SYSTEM PRIVATE ${raylib_SOURCE_DIR}/src/external)

if(WUXING_USE_VULKAN)
    target_include_directories(wuxing PRIVATE ${Vulkan_INCLUDE_DIRS})
endif()

# Tự động quét toàn bộ tài nguyên (Shaders/Textures) của kỹ năng và copy vào thư mục build
file(GLOB_RECURSE SKILL_ASSETS CONFIGURE_DEPENDS 
    "skills/**/*.fs"
    "skills/**/*.vs"
    "skills/**/*.png"
)
foreach(asset_path ${SKILL_ASSETS})
    file(RELATIVE_PATH rel_path ${CMAKE_CURRENT_SOURCE_DIR} ${asset_path})
    configure_file(${asset_path} ${CMAKE_CURRENT_BINARY_DIR}/${rel_path} COPYONLY)
endforeach()

# Tự động quét toàn bộ tài nguyên (Shaders/Textures) của map và copy vào thư mục build
file(GLOB_RECURSE MAP_ASSETS CONFIGURE_DEPENDS 
    "maps/**/*.fs"
    "maps/**/*.vs"
    "maps/**/*.glsl"
    "maps/**/*.comp"
    "maps/**/*.png"
)
foreach(asset_path ${MAP_ASSETS})
    file(RELATIVE_PATH rel_path ${CMAKE_CURRENT_SOURCE_DIR} ${asset_path})
    configure_file(${asset_path} ${CMAKE_CURRENT_BINARY_DIR}/${rel_path} COPYONLY)
endforeach()

# --- compute module shaders ---
foreach(shared_motion_shader
    core/particles/shaders/gpu/particle_motion.glsl
    core/motion/shaders/motion_fields.glsl
    core/motion/shaders/motion_wind_types.glsl
    core/motion/shaders/motion_wind_noise.glsl
    core/motion/shaders/motion_wind.glsl
    core/emitter/shaders/emitter_gpu.comp
    core/trails/shaders/trail_ribbon.comp
    core/trails/shaders/trail_ribbon_gpu.vs
    core/trails/shaders/trail_ribbon_material_gpu.vs
    core/trails/shaders/trail_ribbon_vertex.glsl
    core/trails/shaders/trail_ribbon_gpu.fs
    core/shaders/common/vfx_composite.glsl
    core/shaders/common/vfx_contrast.glsl
    core/shaders/common/sheet_deform.glsl
    core/shaders/talisman.vs
    core/shaders/talisman.fs)
    configure_file(${shared_motion_shader} ${CMAKE_CURRENT_BINARY_DIR}/${shared_motion_shader} COPYONLY)
endforeach()
configure_file(core/particles/shaders/gpu/particle_gpu.comp    ${CMAKE_CURRENT_BINARY_DIR}/core/particles/shaders/gpu/particle_gpu.comp    COPYONLY)
configure_file(core/particles/shaders/gpu/particle_gpu_ssbo.vs ${CMAKE_CURRENT_BINARY_DIR}/core/particles/shaders/gpu/particle_gpu_ssbo.vs COPYONLY)
configure_file(core/particles/shaders/gpu/liquid_surface_capture.vs ${CMAKE_CURRENT_BINARY_DIR}/core/particles/shaders/gpu/liquid_surface_capture.vs COPYONLY)
configure_file(core/liquid/shaders/liquid_pbd_gpu.comp ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_pbd_gpu.comp COPYONLY)
configure_file(core/liquid/shaders/liquid_pbd_surface.vs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_pbd_surface.vs COPYONLY)
configure_file(core/particles/shaders/gpu/particle_gpu.fs      ${CMAKE_CURRENT_BINARY_DIR}/core/particles/shaders/gpu/particle_gpu.fs      COPYONLY)
configure_file(core/shaders/taiji.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/taiji.fs COPYONLY)

# --- Cập nhật: Sao chép thư viện Shaders chuyên dụng Phase 1 và 2 vào thư mục shaders/ ---
configure_file(core/shaders/additive_soft.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/additive_soft.fs COPYONLY)
configure_file(core/shaders/rim_glow.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/rim_glow.fs COPYONLY)
configure_file(core/shaders/dissolve.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/dissolve.fs COPYONLY)
configure_file(core/shaders/flow_map.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/flow_map.fs COPYONLY)
configure_file(core/shaders/distortion.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/distortion.fs COPYONLY)

# --- Environment module shaders ---
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/environment/shaders)
configure_file(environment/shaders/atmo_transmittance.comp ${CMAKE_CURRENT_BINARY_DIR}/environment/shaders/atmo_transmittance.comp COPYONLY)
configure_file(environment/shaders/atmo_multiscatter.comp ${CMAKE_CURRENT_BINARY_DIR}/environment/shaders/atmo_multiscatter.comp COPYONLY)
configure_file(environment/shaders/atmo_skyview.comp ${CMAKE_CURRENT_BINARY_DIR}/environment/shaders/atmo_skyview.comp COPYONLY)
configure_file(environment/shaders/atmo_aerial_lut.comp ${CMAKE_CURRENT_BINARY_DIR}/environment/shaders/atmo_aerial_lut.comp COPYONLY)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/environment/volumetric/shaders)
configure_file(environment/volumetric/shaders/volumetric_fog.fs ${CMAKE_CURRENT_BINARY_DIR}/environment/volumetric/shaders/volumetric_fog.fs COPYONLY)
configure_file(environment/volumetric/shaders/froxel_inject.comp ${CMAKE_CURRENT_BINARY_DIR}/environment/volumetric/shaders/froxel_inject.comp COPYONLY)
configure_file(environment/volumetric/shaders/froxel_temporal.comp ${CMAKE_CURRENT_BINARY_DIR}/environment/volumetric/shaders/froxel_temporal.comp COPYONLY)
configure_file(environment/volumetric/shaders/froxel_scatter.comp ${CMAKE_CURRENT_BINARY_DIR}/environment/volumetric/shaders/froxel_scatter.comp COPYONLY)
configure_file(environment/volumetric/shaders/froxel_apply.glsl ${CMAKE_CURRENT_BINARY_DIR}/environment/volumetric/shaders/froxel_apply.glsl COPYONLY)
configure_file(environment/volumetric/shaders/volumetric_clouds.comp ${CMAKE_CURRENT_BINARY_DIR}/environment/volumetric/shaders/volumetric_clouds.comp COPYONLY)
configure_file(environment/volumetric/shaders/volumetric_composite.fs ${CMAKE_CURRENT_BINARY_DIR}/environment/volumetric/shaders/volumetric_composite.fs COPYONLY)
configure_file(environment/volumetric/shaders/height_fog.fs ${CMAKE_CURRENT_BINARY_DIR}/environment/volumetric/shaders/height_fog.fs COPYONLY)
configure_file(environment/volumetric/shaders/fog_media_common.glsl ${CMAKE_CURRENT_BINARY_DIR}/environment/volumetric/shaders/fog_media_common.glsl COPYONLY)
configure_file(environment/volumetric/shaders/gas_volume.fs ${CMAKE_CURRENT_BINARY_DIR}/environment/volumetric/shaders/gas_volume.fs COPYONLY)
configure_file(environment/volumetric/shaders/gas_denoise.fs ${CMAKE_CURRENT_BINARY_DIR}/environment/volumetric/shaders/gas_denoise.fs COPYONLY)
configure_file(core/shaders/surface_lit_skinned.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/surface_lit_skinned.vs COPYONLY)
configure_file(environment/shaders/shadow_depth_skinned.vs ${CMAKE_CURRENT_BINARY_DIR}/environment/shaders/shadow_depth_skinned.vs COPYONLY)
# Backward-compatibility copies for core/volumetric/shaders
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/core/volumetric/shaders)
configure_file(environment/volumetric/shaders/volumetric_fog.fs ${CMAKE_CURRENT_BINARY_DIR}/core/volumetric/shaders/volumetric_fog.fs COPYONLY)
configure_file(environment/volumetric/shaders/volumetric_composite.fs ${CMAKE_CURRENT_BINARY_DIR}/core/volumetric/shaders/volumetric_composite.fs COPYONLY)
configure_file(environment/volumetric/shaders/height_fog.fs ${CMAKE_CURRENT_BINARY_DIR}/core/volumetric/shaders/height_fog.fs COPYONLY)

# --- Post-process module shaders ---
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders)
configure_file(post_process/shaders/bloom_bright.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/bloom_bright.fs COPYONLY)
configure_file(post_process/shaders/bloom_downsample.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/bloom_downsample.fs COPYONLY)
configure_file(post_process/shaders/bloom_upsample.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/bloom_upsample.fs COPYONLY)
configure_file(post_process/shaders/post_process.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/post_process.fs COPYONLY)
configure_file(post_process/shaders/fxaa.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/fxaa.fs COPYONLY)
configure_file(post_process/shaders/smaa_edges.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/smaa_edges.fs COPYONLY)
configure_file(post_process/shaders/smaa_weights.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/smaa_weights.fs COPYONLY)
configure_file(post_process/shaders/smaa_blend.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/smaa_blend.fs COPYONLY)
configure_file(post_process/shaders/distortion.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/distortion.fs COPYONLY)
configure_file(post_process/shaders/distortion_mesh.vs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/distortion_mesh.vs COPYONLY)
configure_file(post_process/shaders/distortion_mesh.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/distortion_mesh.fs COPYONLY)
configure_file(post_process/shaders/depth_copy.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/depth_copy.fs COPYONLY)
configure_file(post_process/shaders/depth_copy_camera.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/depth_copy_camera.fs COPYONLY)
configure_file(post_process/shaders/taa.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/taa.fs COPYONLY)
configure_file(post_process/shaders/exposure.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/exposure.fs COPYONLY)
configure_file(post_process/shaders/bg_luma.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/bg_luma.fs COPYONLY)
configure_file(post_process/shaders/gtao.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/gtao.fs COPYONLY)
configure_file(post_process/shaders/gtao_denoise.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/gtao_denoise.fs COPYONLY)
configure_file(post_process/shaders/hiz_build.comp ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/hiz_build.comp COPYONLY)
configure_file(post_process/shaders/contact_shadows.comp ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/contact_shadows.comp COPYONLY)
configure_file(post_process/shaders/ssr_trace.comp ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/ssr_trace.comp COPYONLY)
configure_file(post_process/shaders/ssr_resolve.comp ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/ssr_resolve.comp COPYONLY)
configure_file(post_process/shaders/ssgi_trace.comp ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/ssgi_trace.comp COPYONLY)
configure_file(post_process/shaders/ssgi_denoise.comp ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/ssgi_denoise.comp COPYONLY)
configure_file(post_process/shaders/exposure_histogram.comp ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/exposure_histogram.comp COPYONLY)
configure_file(post_process/shaders/exposure_adapt.comp ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/exposure_adapt.comp COPYONLY)
configure_file(post_process/shaders/dof_gather.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/dof_gather.fs COPYONLY)
configure_file(post_process/shaders/motion_blur.fs ${CMAKE_CURRENT_BINARY_DIR}/post_process/shaders/motion_blur.fs COPYONLY)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/character/shaders)
configure_file(character/shaders/skin_morph.comp ${CMAKE_CURRENT_BINARY_DIR}/character/shaders/skin_morph.comp COPYONLY)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/common)
configure_file(core/shaders/common/soft_particle.glsl ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/common/soft_particle.glsl COPYONLY)
configure_file(core/shaders/common/pbr_wuxia.glsl ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/common/pbr_wuxia.glsl COPYONLY)
configure_file(core/shaders/common/clustered_lights.glsl ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/common/clustered_lights.glsl COPYONLY)
configure_file(core/shaders/gbuffer_prepass.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/gbuffer_prepass.vs COPYONLY)
configure_file(core/shaders/gbuffer_prepass_skinned.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/gbuffer_prepass_skinned.vs COPYONLY)
configure_file(core/shaders/gbuffer_prepass.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/gbuffer_prepass.fs COPYONLY)
configure_file(core/shaders/ibl_brdf_lut.comp ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/ibl_brdf_lut.comp COPYONLY)
configure_file(core/shaders/ibl_sky_bake.comp ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/ibl_sky_bake.comp COPYONLY)
configure_file(core/shaders/ibl_prefilter.comp ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/ibl_prefilter.comp COPYONLY)
configure_file(core/shaders/ibl_sh_reduce.comp ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/ibl_sh_reduce.comp COPYONLY)
configure_file(core/shaders/cluster_cull.comp ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/cluster_cull.comp COPYONLY)

# Backward-compatibility copies for core/shaders (and external visual tests)
configure_file(core/shaders/bloom_bright.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/bloom_bright.fs COPYONLY)
configure_file(core/shaders/bloom_blur.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/bloom_blur.fs COPYONLY)
configure_file(core/shaders/bloom_downsample.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/bloom_downsample.fs COPYONLY)
configure_file(core/shaders/bloom_upsample.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/bloom_upsample.fs COPYONLY)
configure_file(core/shaders/post_process.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/post_process.fs COPYONLY)
configure_file(core/shaders/fxaa.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/fxaa.fs COPYONLY)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/core/trails/shaders)
configure_file(core/trails/shaders/trail_glow.fs ${CMAKE_CURRENT_BINARY_DIR}/core/trails/shaders/trail_glow.fs COPYONLY)
# trail_body/trail_deform were missing here. A missing shader does NOT announce
# itself as a shader problem: TrailUsesDeformShader() falls back to the classic
# pipeline, so the trail keeps rendering — as the OLD effect — and every edit to
# trail_deform.fs appears to do nothing at all.
configure_file(core/trails/shaders/trail_body.fs ${CMAKE_CURRENT_BINARY_DIR}/core/trails/shaders/trail_body.fs COPYONLY)
configure_file(core/trails/shaders/trail_deform.vs ${CMAKE_CURRENT_BINARY_DIR}/core/trails/shaders/trail_deform.vs COPYONLY)
configure_file(core/trails/shaders/trail_deform.fs ${CMAKE_CURRENT_BINARY_DIR}/core/trails/shaders/trail_deform.fs COPYONLY)
configure_file(core/trails/shaders/trail_volume.vs ${CMAKE_CURRENT_BINARY_DIR}/core/trails/shaders/trail_volume.vs COPYONLY)
configure_file(core/trails/shaders/trail_volume.fs ${CMAKE_CURRENT_BINARY_DIR}/core/trails/shaders/trail_volume.fs COPYONLY)
configure_file(core/shaders/water_splash.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/water_splash.fs COPYONLY)
configure_file(core/shaders/tsunami_swe.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/tsunami_swe.fs COPYONLY)
configure_file(core/shaders/tsunami_swe.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/tsunami_swe.vs COPYONLY)
configure_file(core/shaders/freeze_patch.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/freeze_patch.fs COPYONLY)
configure_file(core/shaders/freeze_patch.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/freeze_patch.vs COPYONLY)
configure_file(core/shaders/surface_freeze.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/surface_freeze.fs COPYONLY)
configure_file(core/shaders/surface_freeze.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/surface_freeze.vs COPYONLY)
configure_file(core/shaders/volumetric_raymarch.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/volumetric_raymarch.vs COPYONLY)
configure_file(core/shaders/volumetric_qi_charge.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/volumetric_qi_charge.fs COPYONLY)
configure_file(core/shaders/volumetric_energy_burst.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/volumetric_energy_burst.fs COPYONLY)
configure_file(core/shaders/volumetric_energy_burst_refract.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/volumetric_energy_burst_refract.fs COPYONLY)
configure_file(core/shaders/volumetric_energy_burst_composite.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/volumetric_energy_burst_composite.fs COPYONLY)
configure_file(core/shaders/raymarch_shockwave.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/raymarch_shockwave.fs COPYONLY)
configure_file(core/shaders/raymarch_shockwave_refract.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/raymarch_shockwave_refract.fs COPYONLY)
configure_file(core/shaders/volumetric_qi_transfer.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/volumetric_qi_transfer.fs COPYONLY)
configure_file(core/shaders/volumetric_qi_transfer_overlay.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/volumetric_qi_transfer_overlay.vs COPYONLY)
configure_file(core/shaders/volumetric_qi_transfer_overlay.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/volumetric_qi_transfer_overlay.fs COPYONLY)
configure_file(core/shaders/volumetric_arcane_node.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/volumetric_arcane_node.fs COPYONLY)
configure_file(core/shaders/common/volumetric_raymarch.glsl ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/common/volumetric_raymarch.glsl COPYONLY)
configure_file(core/shaders/shockwave_sheet.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/shockwave_sheet.fs COPYONLY)
configure_file(core/shaders/shockwave_sheet.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/shockwave_sheet.vs COPYONLY)
configure_file(core/shaders/flash_fx.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/flash_fx.fs COPYONLY)
configure_file(core/shaders/flash_fx.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/flash_fx.vs COPYONLY)
configure_file(core/shaders/ground_pulse.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/ground_pulse.fs COPYONLY)
configure_file(core/shaders/ground_pulse.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/ground_pulse.vs COPYONLY)
configure_file(core/shaders/sword_fan.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/sword_fan.fs COPYONLY)
configure_file(core/shaders/sword_fan.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/sword_fan.vs COPYONLY)
configure_file(core/shaders/qi_sword_orbit.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/qi_sword_orbit.fs COPYONLY)
configure_file(core/shaders/qi_sword_orbit.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/qi_sword_orbit.vs COPYONLY)
configure_file(core/shaders/ten_rings.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/ten_rings.fs COPYONLY)
configure_file(core/shaders/ten_rings.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/ten_rings.vs COPYONLY)
configure_file(core/shaders/ten_rings_qi.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/ten_rings_qi.fs COPYONLY)
configure_file(core/shaders/ten_rings_qi.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/ten_rings_qi.vs COPYONLY)
configure_file(core/shaders/radiant_starburst.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/radiant_starburst.fs COPYONLY)
configure_file(core/shaders/ink_spread.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/ink_spread.vs COPYONLY)
configure_file(core/shaders/ink_spread.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/ink_spread.fs COPYONLY)
configure_file(core/shaders/qi_strands.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/qi_strands.vs COPYONLY)
configure_file(core/shaders/qi_strands.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/qi_strands.fs COPYONLY)
configure_file(core/shaders/strike_beam.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/strike_beam.vs COPYONLY)
configure_file(core/shaders/strike_beam.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/strike_beam.fs COPYONLY)
configure_file(core/shaders/common/shockwave_disc.glsl ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/common/shockwave_disc.glsl COPYONLY)
configure_file(core/shaders/glass_shell.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/glass_shell.fs COPYONLY)
configure_file(core/shaders/glass_shell.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/glass_shell.vs COPYONLY)
configure_file(core/shaders/mesh_surface_aura.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/mesh_surface_aura.fs COPYONLY)
configure_file(core/shaders/mesh_surface_aura.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/mesh_surface_aura.vs COPYONLY)
configure_file(core/shaders/wuxia_shield.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/wuxia_shield.fs COPYONLY)
configure_file(core/shaders/wuxia_shield_ground.vs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/wuxia_shield_ground.vs COPYONLY)
configure_file(core/shaders/wuxia_shield_ground.fs ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/wuxia_shield_ground.fs COPYONLY)
configure_file(core/liquid/shaders/liquid_occupancy.fs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_occupancy.fs COPYONLY)
configure_file(core/liquid/shaders/liquid_capture_ellipsoid.vs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_capture_ellipsoid.vs COPYONLY)
configure_file(core/liquid/shaders/liquid_capture_ellipsoid.fs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_capture_ellipsoid.fs COPYONLY)
configure_file(core/liquid/shaders/liquid_capture.fs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_capture.fs COPYONLY)
configure_file(core/liquid/shaders/liquid_capture_particle.fs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_capture_particle.fs COPYONLY)
configure_file(core/liquid/shaders/liquid_capture_back.fs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_capture_back.fs COPYONLY)
configure_file(core/liquid/shaders/liquid_capture_particle_back.fs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_capture_particle_back.fs COPYONLY)
configure_file(core/liquid/shaders/liquid_thickness_resolve.fs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_thickness_resolve.fs COPYONLY)
configure_file(core/liquid/shaders/liquid_thickness_blur.fs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_thickness_blur.fs COPYONLY)
configure_file(core/liquid/shaders/liquid_depth_narrow_range.fs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_depth_narrow_range.fs COPYONLY)
configure_file(core/liquid/shaders/liquid_surface.fs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_surface.fs COPYONLY)
configure_file(core/liquid/shaders/liquid_metaball3d.vs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_metaball3d.vs COPYONLY)
configure_file(core/liquid/shaders/liquid_metaball3d.fs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_metaball3d.fs COPYONLY)
configure_file(core/liquid/shaders/liquid_mesh.vs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_mesh.vs COPYONLY)
configure_file(core/liquid/shaders/liquid_mesh.fs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_mesh.fs COPYONLY)
configure_file(core/liquid/shaders/liquid_droplets.vs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_droplets.vs COPYONLY)
configure_file(core/liquid/shaders/liquid_droplets.fs ${CMAKE_CURRENT_BINARY_DIR}/core/liquid/shaders/liquid_droplets.fs COPYONLY)

configure_file(core/shaders/common/vs_header.glsl ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/common/vs_header.glsl COPYONLY)
configure_file(core/shaders/common/fs_header.glsl ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/common/fs_header.glsl COPYONLY)
configure_file(core/shaders/common/lighting.glsl ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/common/lighting.glsl COPYONLY)
configure_file(core/shaders/common/noise.glsl ${CMAKE_CURRENT_BINARY_DIR}/core/shaders/common/noise.glsl COPYONLY)

file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/core/lightning/shaders)
configure_file(core/lightning/shaders/lightning_stroke.vs ${CMAKE_CURRENT_BINARY_DIR}/core/lightning/shaders/lightning_stroke.vs COPYONLY)
configure_file(core/lightning/shaders/lightning_stroke.fs ${CMAKE_CURRENT_BINARY_DIR}/core/lightning/shaders/lightning_stroke.fs COPYONLY)

# core/uv shared includes. Same trap as the trails block above: these are
# #include'd by trail_deform.fs and aura_shell.fs, and a
# missing include does NOT announce itself as a shader problem — the shader
# fails to compile, raylib hands back the DEFAULT shader with a nonzero id, and
# the consumer's capability check passes while the effect renders as something
# else entirely. flow_map.glsl moved here from core/shaders/common/.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/core/uv/shaders)
configure_file(core/uv/shaders/uv_deform.glsl ${CMAKE_CURRENT_BINARY_DIR}/core/uv/shaders/uv_deform.glsl COPYONLY)
configure_file(core/uv/shaders/surface_flow.glsl ${CMAKE_CURRENT_BINARY_DIR}/core/uv/shaders/surface_flow.glsl COPYONLY)
configure_file(core/uv/shaders/uv_field.glsl ${CMAKE_CURRENT_BINARY_DIR}/core/uv/shaders/uv_field.glsl COPYONLY)
configure_file(core/uv/shaders/flow_map.glsl ${CMAKE_CURRENT_BINARY_DIR}/core/uv/shaders/flow_map.glsl COPYONLY)

# core/deform's own GLSL mirror (05/08/2026, first one — see that file's own
# header). Same missing-shader-file trap as the core/uv includes above.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/core/deform/shaders)
configure_file(core/deform/shaders/mesh_deform.glsl ${CMAKE_CURRENT_BINARY_DIR}/core/deform/shaders/mesh_deform.glsl COPYONLY)

file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/core/vfx_model/shaders)
configure_file(core/vfx_model/shaders/vfx_model.vs ${CMAKE_CURRENT_BINARY_DIR}/core/vfx_model/shaders/vfx_model.vs COPYONLY)
configure_file(core/vfx_model/shaders/vfx_model.fs ${CMAKE_CURRENT_BINARY_DIR}/core/vfx_model/shaders/vfx_model.fs COPYONLY)


# Liên kết tĩnh với thư viện Raylib vừa tải về
target_link_libraries(wuxing PRIVATE raylib enet)
if(WUXING_USE_VULKAN)
    target_link_libraries(wuxing PRIVATE Vulkan::Vulkan)
endif()

target_include_directories(wuxing PRIVATE ${enet_SOURCE_DIR}/include)

# EOS online backend (internet P2P qua ha tang free cua Epic — EOS_SETUP.md).
# Mac dinh ON tren macOS va Android; Linux giu OFF tru khi truyen -DWUXING_EOS=ON.
set(_WUXING_EOS_DEFAULT OFF)
if (APPLE OR ANDROID)
    set(_WUXING_EOS_DEFAULT ON)
endif()
option(WUXING_EOS "Build the EOS online backend (needs third_party/eos-sdk)" ${_WUXING_EOS_DEFAULT})
if (WUXING_EOS)
    target_sources(wuxing PRIVATE net/net_eos.c)
    target_include_directories(wuxing PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/eos-sdk/SDK/Include)
    if (APPLE)
        target_link_libraries(wuxing PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/eos-sdk/SDK/Bin/libEOSSDK-Mac-Shipping.dylib)
    elseif (ANDROID)
        target_link_libraries(wuxing PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/eos-sdk/SDK/Bin/Android/unpacked/jni/${ANDROID_ABI}/libEOSSDK.so)
    elseif (UNIX)
        target_link_libraries(wuxing PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/eos-sdk/SDK/Bin/libEOSSDK-Linux-Shipping.so)
    endif()
    if (NOT ANDROID)
        # Dylib install name la @rpath/... — tro rpath ve SDK/Bin de dyld tim thay
        set_target_properties(wuxing PROPERTIES
            BUILD_RPATH ${CMAKE_CURRENT_SOURCE_DIR}/third_party/eos-sdk/SDK/Bin)
    endif()
else()
    target_sources(wuxing PRIVATE net/net_eos_stub.c)
endif()

# Cấu hình các frameworks bắt buộc dành riêng cho macOS
if(APPLE)
    target_link_libraries(wuxing PRIVATE
        "-framework OpenGL"
        "-framework Cocoa"
        "-framework IOKit"
        "-framework CoreVideo"
    )
endif()

# make lint — runs lint_skill.py over all skills (exit non-zero on any FAIL)
add_custom_target(lint
    COMMAND ${CMAKE_COMMAND} -E env python3
        ${CMAKE_SOURCE_DIR}/scripts/lint_skill.py --all
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMENT "Linting all skills..."
)
