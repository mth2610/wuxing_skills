#!/bin/bash
# macOS headless Vulkan check. Build the raylib cache with scripts/run_rlvk_visual_test.sh first.
set -euo pipefail
cd "$(dirname "$0")/../.."
cache="${RLVK_VISUAL_CACHE:-/tmp/rlvk_visual_cache}"
sdk="${VULKAN_SDK:-$(ls -d "$HOME"/VulkanSDK/*/macOS | sort | tail -1)}"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/hiz-gpu.XXXXXX")
cc -std=c99 -Wall -Wextra -DGRAPHICS_API_VULKAN -I. -I"$cache/raylib/src" \
   post_process/tests/hiz_pyramid_gpu.c post_process/hiz_pyramid.c \
   -L"$cache/raylib-build/raylib" -lraylib -L"$sdk/lib" -lvulkan -Wl,-rpath,"$sdk/lib" \
   -framework Cocoa -framework IOKit -framework CoreVideo -framework CoreFoundation \
   -framework QuartzCore -lm -o "$tmp/hiz_gpu"
export TMPDIR="$tmp" VK_ICD_FILENAMES="$sdk/share/vulkan/icd.d/MoltenVK_icd.json"
export VK_LAYER_PATH="$sdk/share/vulkan/explicit_layer.d" VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation
export DYLD_LIBRARY_PATH="$sdk/lib"
"$tmp/hiz_gpu" 2>&1 | tee "$tmp/results.log"
if grep -Eq 'Validation Error|VUID-' "$tmp/results.log"; then exit 1; fi
