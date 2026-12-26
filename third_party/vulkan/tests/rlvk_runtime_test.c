// rlvk headless runtime test — exercises the Vulkan 1.1 retarget paths that need no
// window/swapchain: device init, texture staging upload+readback, SSBO roundtrip,
// compute dispatch (one-shot path), clean shutdown.
// Run with MoltenVK ICD + validation layers via env (see run script).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <time.h>
#include <vulkan/vulkan.h>

#include "raylib.h"

// rlvk logs through raylib's TraceLog; we are not linking raylib, so provide it
void TraceLog(int logLevel, const char *text, ...)
{
    static const char *names[] = { "ALL", "TRACE", "DEBUG", "INFO", "WARNING", "ERROR", "FATAL" };
    va_list args;
    va_start(args, text);
    printf("[%s] ", (logLevel >= 0 && logLevel <= 6) ? names[logLevel] : "?");
    vprintf(text, args);
    printf("\n");
    va_end(args);
}

enum BufferFailure { BUFFER_FAILURE_NONE, BUFFER_FAILURE_CREATE, BUFFER_FAILURE_ALLOCATE, BUFFER_FAILURE_BIND };
static enum BufferFailure bufferFailure;

static VkResult testCreateBuffer(VkDevice device, const VkBufferCreateInfo *info,
                                 const VkAllocationCallbacks *allocator, VkBuffer *buffer)
{
    if (bufferFailure == BUFFER_FAILURE_CREATE) return VK_ERROR_OUT_OF_HOST_MEMORY;
    return vkCreateBuffer(device, info, allocator, buffer);
}

static VkResult testAllocateMemory(VkDevice device, const VkMemoryAllocateInfo *info,
                                   const VkAllocationCallbacks *allocator, VkDeviceMemory *memory)
{
    if (bufferFailure == BUFFER_FAILURE_ALLOCATE) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    return vkAllocateMemory(device, info, allocator, memory);
}

static VkResult testBindBufferMemory(VkDevice device, VkBuffer buffer, VkDeviceMemory memory,
                                     VkDeviceSize offset)
{
    if (bufferFailure == BUFFER_FAILURE_BIND) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    return vkBindBufferMemory(device, buffer, memory, offset);
}

#define vkCreateBuffer testCreateBuffer
#define vkAllocateMemory testAllocateMemory
#define vkBindBufferMemory testBindBufferMemory
#define TRACELOG(level, ...) TraceLog(level, __VA_ARGS__)
#define RLVK_IMPLEMENTATION
#include "rlvk.h"
#undef vkBindBufferMemory
#undef vkAllocateMemory
#undef vkCreateBuffer

static int g_failures = 0;
#define CHECK(cond, name) do { \
    if (cond) printf("PASS: %s\n", name); \
    else { printf("FAIL: %s\n", name); g_failures++; } \
} while (0)

#include "rlvk_particle_motion_test.h"
#include "rlvk_ribbon_motion_test.h"
#include "rlvk_emitter_events_test.h"

static int countOccupiedBufferSlots(void)
{
    int occupied = 0;
    for (u32 i = 1; i < RLVK_MAX_BUFFER_SLOTS; i++)
        if (RLVK.bufferSlots[i].inUse) occupied++;
    return occupied;
}

static void testShaderBufferAllocationFailure(void)
{
    const int occupied = countOccupiedBufferSlots();
    const ill localBytes = s_memLocalBytes;

    bufferFailure = BUFFER_FAILURE_CREATE;
    CHECK(rlLoadShaderBuffer(64, NULL, RL_DYNAMIC_COPY) == 0, "SSBO create failure returns zero");
    bufferFailure = BUFFER_FAILURE_ALLOCATE;
    CHECK(rlLoadShaderBuffer(64, NULL, RL_DYNAMIC_COPY) == 0, "SSBO device memory failure returns zero");
    bufferFailure = BUFFER_FAILURE_BIND;
    CHECK(rlLoadShaderBuffer(64, NULL, RL_DYNAMIC_COPY) == 0, "SSBO bind failure returns zero");
    bufferFailure = BUFFER_FAILURE_NONE;

    CHECK(countOccupiedBufferSlots() == occupied, "failed SSBOs release their reserved slots");
    CHECK(s_memLocalBytes == localBytes, "failed SSBOs release their device memory accounting");
}

static void testDiskCacheContract(const char *rejectedFile)
{
    VkPhysicalDeviceProperties properties = {0};
    properties.vendorID = 0x8086; properties.deviceID = 0x1626; properties.driverVersion = 7;
    memset(properties.pipelineCacheUUID, 0x5a, VK_UUID_SIZE);
    unsigned char payload[sizeof(VkPipelineCacheHeaderVersionOne) + 16] = {0};
    VkPipelineCacheHeaderVersionOne driver = { sizeof(driver), VK_PIPELINE_CACHE_HEADER_VERSION_ONE, 0x8086, 0x1626, {0} };
    memcpy(driver.pipelineCacheUUID, properties.pipelineCacheUUID, VK_UUID_SIZE);
    memcpy(payload, &driver, sizeof(driver));
    rlvkDiskPipelineCacheHeader header = {0};
    header.magic = RLVK_DISK_CACHE_MAGIC; header.version = RLVK_DISK_CACHE_VERSION;
    header.headerSize = sizeof(header); header.vendorID = properties.vendorID;
    header.deviceID = properties.deviceID; header.driverVersion = properties.driverVersion;
    memcpy(header.uuid, properties.pipelineCacheUUID, VK_UUID_SIZE);
    header.payloadSize = sizeof(payload); header.checksum = rlvkDiskCacheChecksum(payload, sizeof(payload));
    CHECK(rlvkDiskCacheHeaderMatches(&header, sizeof(header) + sizeof(payload), &properties) &&
          rlvkDiskCachePayloadMatches(&header, payload), "verified cache accepts complete matching payload");
    CHECK(!rlvkDiskCacheHeaderMatches(&header, sizeof(header) + sizeof(payload) - 1, &properties),
          "verified cache rejects truncated file before driver access");
    header.payloadSize = (u64)RLVK_DISK_CACHE_MAX_BYTES + 1;
    CHECK(!rlvkDiskCacheHeaderMatches(&header, sizeof(header) + (size_t)header.payloadSize, &properties),
          "verified cache rejects oversized allocation before reading payload");
    header.payloadSize = sizeof(payload);
    properties.pipelineCacheUUID[0] ^= 1;
    CHECK(!rlvkDiskCacheHeaderMatches(&header, sizeof(header) + sizeof(payload), &properties),
          "verified cache rejects another cache UUID");
    properties.pipelineCacheUUID[0] ^= 1;
    properties.driverVersion++;
    CHECK(!rlvkDiskCacheHeaderMatches(&header, sizeof(header) + sizeof(payload), &properties),
          "verified cache rejects another driver version");
    properties.driverVersion--;
    payload[sizeof(payload) - 1] ^= 1;
    CHECK(!rlvkDiskCachePayloadMatches(&header, payload), "verified cache rejects corrupt payload checksum");
    payload[sizeof(payload) - 1] ^= 1;
    driver.deviceID++;
    memcpy(payload, &driver, sizeof(driver));
    header.checksum = rlvkDiskCacheChecksum(payload, sizeof(payload));
    CHECK(!rlvkDiskCachePayloadMatches(&header, payload), "verified cache rejects mismatching embedded driver header");
    if (rejectedFile)
    {
        size_t size = 0;
        unsigned char *raw = motionReadFile(rejectedFile, &size);
        CHECK(raw != NULL && size >= sizeof(header), "offending cache evidence loaded");
        if (raw && size >= sizeof(header))
        {
            memcpy(&header, raw, sizeof(header));
            CHECK(!rlvkDiskCacheHeaderMatches(&header, size, &properties),
                  "offending legacy cache rejected without calling driver");
        }
        free(raw);
    }
}

// Exercise the real mesh descriptor writer without a window. Capture just the
// stage ranges the command would bind, then inspect their immutable arena bytes.
static VkDescriptorBufferInfo capturedUbo[2];
static void VKAPI_CALL captureUboBindings(VkCommandBuffer command, VkPipelineBindPoint point,
                                          VkPipelineLayout layout, uint32_t set, uint32_t count,
                                          const VkWriteDescriptorSet *writes)
{
    (void)command;
    (void)point;
    (void)layout;
    (void)set;
    for (uint32_t i = 0; i < count; i++)
        capturedUbo[writes[i].dstBinding - RLVK_UBO_BINDING_VS] = *writes[i].pBufferInfo;
}

static void testUboSnapshotReuse(void)
{
    unsigned char bytes[4096] = {0};
    unsigned char aVs = 1, aFs = 2, bVs = 3, bFs = 4;
    rlvkShaderSlot a = {.usesUbo = true, .vsStage = &aVs, .fsStage = &aFs, .vsBlockSize = 1, .fsBlockSize = 1};
    rlvkShaderSlot b = {.usesUbo = true, .vsStage = &bVs, .fsStage = &bFs, .vsBlockSize = 1, .fsBlockSize = 1};
    PFN_vkCmdPushDescriptorSetKHR original = vk.CmdPushDescriptorSetKHR;
    vk.CmdPushDescriptorSetKHR = captureUboBindings;
    RLVK.arena[0].mapped = bytes;
    RLVK.arena[0].sizeBytes = sizeof(bytes);
    RLVK.State.cbEpoch = 1;

    rlvkBindShaderUbos(VK_NULL_HANDLE, &a);
    VkDeviceSize firstVs = capturedUbo[0].offset, firstFs = capturedUbo[1].offset;
    rlvkBindShaderUbos(VK_NULL_HANDLE, &b);
    VkDeviceSize afterSwitch = RLVK.arenaOffset[0];
    CHECK(bytes[capturedUbo[0].offset] == bVs && bytes[capturedUbo[1].offset] == bFs,
          "shader switch binds the second shader's stage data");
    rlvkBindShaderUbos(VK_NULL_HANDLE, &a);
    CHECK(RLVK.arenaOffset[0] == afterSwitch && capturedUbo[0].offset == firstVs &&
          capturedUbo[1].offset == firstFs, "switch back rebinds both original slices without arena growth");

    rlvkBindShaderUbos(VK_NULL_HANDLE, &b);
    rlvkUniform uniform = {.vsOffset = 0, .fsOffset = -1};
    a.uniforms = &uniform;
    a.uniformCount = 1;
    unsigned char changed = 5;
    rlvkShaderWriteUniform(&a, 0, &changed, sizeof(changed));
    rlvkBindShaderUbos(VK_NULL_HANDLE, &a);
    CHECK(capturedUbo[0].offset != firstVs && bytes[capturedUbo[0].offset] == changed &&
          bytes[firstVs] == 1 && capturedUbo[1].offset == firstFs,
          "changed vertex uniform snapshots fresh bytes and preserves the previous draw and fragment slice");

    // Same shader on the next command buffer. Start at a different aligned offset
    // and poison the old bytes as a frame-ring recycle or mid-frame drain could.
    RLVK.State.cbEpoch++;
    RLVK.arenaOffset[0] = 256;
    memset(bytes, 0, sizeof(bytes));
    rlvkBindShaderUbos(VK_NULL_HANDLE, &a);
    CHECK(capturedUbo[0].offset == 256 && bytes[capturedUbo[0].offset] == changed &&
          bytes[capturedUbo[1].offset] == aFs, "new command buffer snapshots both stages after arena reuse");

    vk.CmdPushDescriptorSetKHR = original;
    memset(&RLVK.arena[0], 0, sizeof(RLVK.arena[0]));
    RLVK.lastUboShader = NULL;
    RLVK.State.cbEpoch = 0;
    RLVK.arenaWanted[0] = RLVK.arenaOffset[0] = 0;
}

static void testDeferredRetirement(void)
{
    const VkSamplerCreateInfo samplerInfo = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
    };
    VkSampler samplers[RLVK_MAX_DEAD_RESOURCES + 8];
    size_t created = 0;
    for (; created < RLVK_COUNTOF(samplers); created++)
        if (vkCreateSampler(RLVK.device, &samplerInfo, RLVK_ALLOC, &samplers[created]) != VK_SUCCESS)
            break;

    CHECK(created == RLVK_COUNTOF(samplers), "retirement stress created enough real Vulkan samplers");

    // These samplers have no GPU users. Exercise the active-frame route, then
    // restore the headless state before manually releasing the slot.
    RLVK.frameActive = true;
    for (size_t i = 0; i < created; i++)
        rlvkDeferDestroy(VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, samplers[i],
                         VK_NULL_HANDLE, VK_NULL_HANDLE);
    RLVK.frameActive = false;

    const rlvkDeadResourceQueue *queue = &RLVK.deadResources[0];
    const size_t queued = queue->count;
    CHECK(queued == created, "active frame retains every retirement past initial queue capacity");
    bool ordered = queued <= created;
    for (size_t i = 0; ordered && i < queued; i++)
        ordered = queue->items[i].sampler == samplers[i];
    CHECK(ordered, "retirement preserves the order of all queued objects");
    rlvkDrainDeadResourcesForSlot(0);
    CHECK(queue->count == 0, "completed frame drains the entire retirement queue");
    for (size_t i = queued; i < created; i++)
        vkDestroySampler(RLVK.device, samplers[i], RLVK_ALLOC);
}

static void testPipelinePrewarm(void)
{
    const float triangle[] = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
    const unsigned int vao = rlLoadVertexArray();
    const unsigned int vbo = rlLoadVertexBuffer(triangle, sizeof(triangle), false);
    rlEnableVertexArray(vao);
    rlEnableVertexBuffer(vbo);
    rlSetVertexAttribute(0, 3, RL_FLOAT, false, 0, 0);
    rlDisableVertexBuffer();
    rlDisableVertexArray();

    const unsigned int fb = rlLoadFramebuffer();
    const unsigned int color = rlLoadTexture(NULL, 16, 16, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1);
    const unsigned int depth = rlLoadTextureDepth(16, 16, false);
    rlFramebufferAttach(fb, color, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
    rlFramebufferAttach(fb, depth, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
    const int samples = rlvkSetFramebufferSamples(fb, 4);

    unsigned char drawState[sizeof(RLVK.State)];
    memcpy(drawState, &RLVK.State, sizeof(drawState));
    const struct rlvkScope previousScope = RLVK.scope;
    const int beforeCount = RLVK.pipelineCount;
    CHECK(rlvkPrewarmMeshPipeline(0, vao, fb, true, true, RL_BLEND_ALPHA, RL_CULL_FACE_BACK) ==
              RLVK_PREWARM_PIPELINE_CREATED && RLVK.pipelineCount == beforeCount + 1,
          "mesh prewarm creates a compatible pipeline without a surface");
    CHECK(rlvkPrewarmMeshPipeline(0, vao, fb, true, true, RL_BLEND_ALPHA, RL_CULL_FACE_BACK) ==
              RLVK_PREWARM_PIPELINE_HIT && RLVK.pipelineCount == beforeCount + 1,
          "repeated mesh prewarm reuses the cached pipeline");
    CHECK(rlvkPrewarmMeshPipeline(0, 0, fb, true, true, RL_BLEND_ALPHA, RL_CULL_FACE_BACK) ==
              RLVK_PREWARM_PIPELINE_SKIPPED && RLVK.pipelineCount == beforeCount + 1,
          "invalid prewarm request leaves the pipeline cache intact");
    CHECK(memcmp(drawState, &RLVK.State, sizeof(drawState)) == 0 &&
          memcmp(&previousScope, &RLVK.scope, sizeof(previousScope)) == 0 &&
          !RLVK.frameActive && !RLVK.scopeOpen,
          "prewarm preserves draw state and leaves command recording closed");

    RLVK.scope.fbSlot = fb;
    RLVK.scope.colorFormats[0] = RLVK.textureSlots[color].format;
    RLVK.scope.colorCount = 1;
    RLVK.scope.samples = samples;
    RLVK.scope.depthResolve = samples > 1;
    RLVK.State.cullEnabled = true;
    RLVK.State.cullMode = RL_CULL_FACE_BACK;
    RLVK.State.depthTest = true;
    RLVK.State.depthWrite = true;
    RLVK.State.colorBlendEnabled = true;
    RLVK.State.blendMode = RL_BLEND_ALPHA;
    const unsigned short layout =
        rlvkGetMeshVertexLayout(&RLVK.vertexArrays[vao], &RLVK.shaderSlots[RLVK.defaultShaderSlot], 1);
    const rlvkPipelineKey meshKey = rlvkCurrentPipelineKey(1, layout, RLVK.defaultShaderSlot);
    VkVertexInputBindingDescription bindings[12];
    VkVertexInputAttributeDescription attributes[16];
    u32 bindingCount, attributeCount;
    rlvkBuildVertexInput(&meshKey, bindings, &bindingCount, attributes, &attributeCount);
    CHECK(bindingCount >= 4 && bindings[0].inputRate == VK_VERTEX_INPUT_RATE_VERTEX &&
          bindings[0].stride == 3 * sizeof(float), "position stream stays per vertex");
#if defined(__APPLE__)
    CHECK(bindingCount >= 4 && bindings[1].stride == sizeof(rlvkDummyData) &&
          bindings[3].stride == sizeof(rlvkDummyData) &&
          bindings[1].inputRate == VK_VERTEX_INPUT_RATE_INSTANCE &&
          bindings[3].inputRate == VK_VERTEX_INPUT_RATE_INSTANCE,
          "missing UV and color use portable constant records on MoltenVK");
#endif
    CHECK(rlvkGetPipeline(&meshKey, NULL) != VK_NULL_HANDLE && RLVK.pipelineCount == beforeCount + 1,
          "normal mesh lookup reuses the prewarmed depth/MSAA variant");

    const unsigned int shadow = rlLoadFramebuffer();
    rlFramebufferAttach(shadow, color, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
    CHECK(rlvkPrewarmBatchPipeline(0, shadow, false, false, RLVK_PREWARM_BLEND_MIN, RLVK_PREWARM_CULL_DISABLED) ==
              RLVK_PREWARM_PIPELINE_CREATED && RLVK.pipelineCount == beforeCount + 2,
          "batch prewarm creates the MIN blend variant");
    RLVK.scope.fbSlot = shadow;
    RLVK.scope.samples = 1;
    RLVK.scope.depthResolve = false;
    RLVK.State.cullEnabled = false;
    RLVK.State.depthTest = false;
    RLVK.State.depthWrite = false;
    RLVK.State.blendMode = RL_BLEND_CUSTOM;
    RLVK.State.blendSrc = 1;
    RLVK.State.blendDst = 0;
    RLVK.State.blendEq = 0x8007;
    const rlvkPipelineKey batchKey = rlvkCurrentPipelineKey(1, RLVK_VLAYOUT_BATCH, RLVK.defaultShaderSlot);
    CHECK(rlvkGetPipeline(&batchKey, NULL) != VK_NULL_HANDLE && RLVK.pipelineCount == beforeCount + 2,
          "normal batch lookup reuses the prewarmed MIN blend variant");

    memcpy(&RLVK.State, drawState, sizeof(drawState));
    RLVK.scope = previousScope;
    rlUnloadFramebuffer(shadow);
    rlUnloadFramebuffer(fb);
    rlUnloadTexture(depth);
    rlUnloadTexture(color);
    rlUnloadVertexBuffer(vbo);
    rlUnloadVertexArray(vao);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("=== rlvk headless runtime test ===\n");
    testDiskCacheContract(argc >= 2 && strcmp(argv[1], "--cache-contract-only") == 0 && argc == 3 ? argv[2] : NULL);
    if (argc >= 2 && strcmp(argv[1], "--cache-contract-only") == 0) return g_failures ? 1 : 0;

    testUboSnapshotReuse();

    // Zero/coarse timestamps and host-drained frames must never enter the GPU
    // average denominator. A fresh window cannot inherit a startup sample sum.
    {
        rlvkGpuTraceWindow window = {0};
        u64 valid[3] = {1000000, 3000000, 4000000}, zero[3] = {5000000, 5000000, 5000000};
        CHECK(rlvkGpuTraceRecord(&window, valid, 1, true, false), "GPU trace accepts ordered nonzero spans");
        CHECK(!rlvkGpuTraceRecord(&window, zero, 1, true, false), "GPU trace rejects available zero spans");
        CHECK(!rlvkGpuTraceRecord(&window, valid, 1, true, true), "GPU trace rejects host-drained frames");
        CHECK(!rlvkGpuTraceRecord(&window, valid, 1, false, false), "GPU trace rejects unavailable queries");
        CHECK(window.frames==4 && window.valid==1 && window.sceneMs==2 && window.presentMs==1,
              "GPU trace averages only valid samples");
        memset(&window, 0, sizeof(window));
        rlvkGpuTraceRecord(&window, zero, 1, true, false);
        CHECK(window.valid==0 && window.sceneMs==0 && window.presentMs==0,
              "GPU trace window does not inherit startup timing");
    }

    // 1. Device bring-up (instance, physical device pick, logical device, caps, frame ring)
    rlglInit(640, 480);
    CHECK(rlGetVersion() >= 0, "rlglInit survived");
    CHECK(RLVK.pipelineCache != VK_NULL_HANDLE, "pipeline cache initialized after optional disk seed");
    testShaderBufferAllocationFailure();
    testDeferredRetirement();
    testPipelinePrewarm();

    // 2. Texture staging roundtrip: upload a deterministic RGBA8 pattern, read it back
    {
        enum { W = 64, H = 64 };
        static unsigned char src[W*H*4], *back = NULL;
        for (int i = 0; i < W*H; i++)
        {
            src[i*4+0] = (unsigned char)(i & 0xFF);
            src[i*4+1] = (unsigned char)((i >> 8) & 0xFF);
            src[i*4+2] = (unsigned char)(i*7 & 0xFF);
            src[i*4+3] = 255;
        }
        unsigned int tex = rlLoadTexture(src, W, H, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1);
        CHECK(tex != 0 && tex != 0xFFFFFFFFu, "rlLoadTexture");
        back = (unsigned char *)rlReadTexturePixels(tex, W, H, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        CHECK(back != NULL, "rlReadTexturePixels returned data");
        if (back) CHECK(memcmp(src, back, sizeof(src)) == 0, "texture roundtrip bytes match");
        if (back) free(back);

        // Partial update: overwrite an 8x8 block at (16,16), re-read, verify both regions
        static unsigned char patch[8*8*4];
        memset(patch, 0xAB, sizeof(patch));
        rlUpdateTexture(tex, 16, 16, 8, 8, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, patch);
        back = (unsigned char *)rlReadTexturePixels(tex, W, H, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        int patched_ok = back && (back[((17*W)+17)*4] == 0xAB);
        int outside_ok = back && (memcmp(back, src, 16*4) == 0);   // first row untouched
        CHECK(patched_ok, "rlUpdateTexture patched region");
        CHECK(outside_ok, "rlUpdateTexture left outside intact");
        if (back) free(back);
        rlUnloadTexture(tex);
    }

    // 3. RGB8 expansion path (3-channel -> RGBA staging conversion + repack on read)
    {
        enum { W = 16, H = 16 };
        static unsigned char rgb[W*H*3];
        for (int i = 0; i < W*H*3; i++) rgb[i] = (unsigned char)(i & 0xFF);
        unsigned int tex = rlLoadTexture(rgb, W, H, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8, 1);
        unsigned char *back = (unsigned char *)rlReadTexturePixels(tex, W, H, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8);
        CHECK(back && memcmp(rgb, back, sizeof(rgb)) == 0, "RGB8 expand/repack roundtrip");
        if (back) free(back);
        rlUnloadTexture(tex);
    }

    // 4. SSBO roundtrip + partial update + GPU-side copy
    {
        enum { N = 256 };
        static float data[N], readback[N];
        for (int i = 0; i < N; i++) data[i] = (float)i*0.5f;
        unsigned int ssbo = rlLoadShaderBuffer(sizeof(data), data, RL_DYNAMIC_COPY);
        CHECK(ssbo != 0 && ssbo != 0xFFFFFFFFu, "rlLoadShaderBuffer");
        CHECK(rlGetShaderBufferSize(ssbo) == sizeof(data), "rlGetShaderBufferSize");
        memset(readback, 0, sizeof(readback));
        rlReadShaderBuffer(ssbo, readback, sizeof(readback), 0);
        CHECK(memcmp(data, readback, sizeof(data)) == 0, "SSBO upload/readback match");

        float patch[4] = { 111.0f, 222.0f, 333.0f, 444.0f };
        rlUpdateShaderBuffer(ssbo, patch, sizeof(patch), 64*sizeof(float));
        rlReadShaderBuffer(ssbo, readback, sizeof(readback), 0);
        CHECK(readback[64] == 111.0f && readback[67] == 444.0f && readback[63] == data[63],
              "SSBO partial update");

        unsigned int ssbo2 = rlLoadShaderBuffer(sizeof(data), NULL, RL_DYNAMIC_COPY);
        rlCopyShaderBuffer(ssbo2, ssbo, 0, 0, sizeof(data));
        memset(readback, 0, sizeof(readback));
        rlReadShaderBuffer(ssbo2, readback, sizeof(readback), 0);
        CHECK(readback[0] == 0.0f && readback[64] == 111.0f, "rlCopyShaderBuffer GPU copy");
        rlUnloadShaderBuffer(ssbo2);

        // 5a. Bisect: compute WITHOUT uniforms (pure SSBO add) - separates SSBO-write
        //     correctness from loose-uniform delivery
        {
            const char *cs0 =
                "#version 430\n"
                "layout(local_size_x = 64) in;\n"
                "layout(std430, binding = 0) buffer Data { float v[]; };\n"
                "void main() { v[gl_GlobalInvocationID.x] += 10.0; }\n";
            unsigned int cs0Id = rlLoadShader(cs0, RL_COMPUTE_SHADER);
            unsigned int prog0 = rlLoadShaderProgramCompute(cs0Id);
            CHECK(prog0 != 0 && prog0 != 0xFFFFFFFFu, "no-uniform compute compiled");
            rlEnableShader(prog0);
            rlBindShaderBuffer(ssbo, 0);
            rlComputeShaderDispatch(N/64, 1, 1);
            rlDisableShader();
            memset(readback, 0, sizeof(readback));
            rlReadShaderBuffer(ssbo, readback, sizeof(readback), 0);
            CHECK(readback[1] == data[1] + 10.0f && readback[100] == data[100] + 10.0f,
                  "no-uniform compute result (+10)");
            // undo so the next test's expectations stay simple
            for (int i = 0; i < N; i++) readback[i] -= 10.0f;
            (void)readback;
            float minus[N]; for (int i = 0; i < N; i++) minus[i] = -10.0f;
            (void)minus;
            rlUnloadShader(prog0);
            // restore original contents (plus the earlier patch at 64..67)
            rlUpdateShaderBuffer(ssbo, data, sizeof(data), 0);
            float patch2[4] = { 111.0f, 222.0f, 333.0f, 444.0f };
            rlUpdateShaderBuffer(ssbo, patch2, sizeof(patch2), 64*sizeof(float));
        }

        // NOTE: explicit `layout(binding=N) uniform` blocks are NOT supported in compute:
        // shaderc's auto_bind_uniforms rebases even explicitly-bound UBOs (N + base). Loose
        // uniforms (the GL-style path) are the supported pattern.

        // 5. Compute dispatch: multiply every element by a loose uniform, verify on CPU
        const char *cs =
            "#version 430\n"
            "layout(local_size_x = 64) in;\n"
            "layout(std430, binding = 0) buffer Data { float v[]; };\n"
            "uniform float mulFactor;\n"
            "void main() { v[gl_GlobalInvocationID.x] *= mulFactor; }\n";
        unsigned int csId = rlLoadShader(cs, RL_COMPUTE_SHADER);
        CHECK(csId != 0 && csId != 0xFFFFFFFFu, "rlLoadShader(compute) stashed");
        unsigned int prog = rlLoadShaderProgramCompute(csId);
        CHECK(prog != 0 && prog != 0xFFFFFFFFu, "rlLoadShaderProgramCompute compiled");
        if (prog != 0 && prog != 0xFFFFFFFFu)
        {
            int loc = rlGetLocationUniform(prog, "mulFactor");
            CHECK(loc >= 0, "compute loose uniform reflected");
            rlEnableShader(prog);
            float factor = 3.0f;
            rlSetUniform(loc, &factor, RL_SHADER_UNIFORM_FLOAT, 1);
            rlBindShaderBuffer(ssbo, 0);
            rlComputeShaderDispatch(N/64, 1, 1);
            rlDisableShader();

            memset(readback, 0, sizeof(readback));
            rlReadShaderBuffer(ssbo, readback, sizeof(readback), 0);
            int ok = 1;
            for (int i = 0; i < N; i++)
            {
                float expect = (i >= 64 && i < 68) ?
                    ((float[]){111.0f,222.0f,333.0f,444.0f})[i-64]*3.0f : (float)i*0.5f*3.0f;
                if (readback[i] != expect) { ok = 0; printf("  mismatch [%d]: got %f want %f\n", i, readback[i], expect); break; }
            }
            CHECK(ok, "compute dispatch result correct");
            // Two dispatches in one recording share the descriptor, never the UBO value.
            rlEnableShader(prog);
            rlBindShaderBuffer(ssbo, 0);
            factor = 2.0f;
            rlSetUniform(loc, &factor, RL_SHADER_UNIFORM_FLOAT, 1);
            rlComputeShaderDispatch(N/64, 1, 1);
            factor = 4.0f;
            rlSetUniform(loc, &factor, RL_SHADER_UNIFORM_FLOAT, 1);
            rlComputeShaderDispatch(N/64, 1, 1);
            CHECK(RLVK.computeCache.sets == 1, "compute reuses immutable set across dynamic uniform offsets");
            rlDisableShader();
            float previous = readback[65];
            rlReadShaderBuffer(ssbo, readback, sizeof(readback), 0);
            CHECK(readback[65] == previous*8.0f, "cached set preserves both compute uniform snapshots");
            rlUnloadShader(prog);
        }
        rlUnloadShaderBuffer(ssbo);
    }

    // 6. Graphics shader compile (shaderc relaxed rules + clip-z epilogue injection)
    {
        const char *vs =
            "#version 330\n"
            "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec4 vertexColor;\n"
            "out vec2 fragTexCoord; out vec4 fragColor;\n"
            "uniform mat4 mvp; uniform float wobble;\n"
            "void main(){ fragTexCoord=vertexTexCoord; fragColor=vertexColor;\n"
            "  gl_Position = mvp*vec4(vertexPosition + vec3(0,wobble,0), 1.0); }\n";
        const char *fs =
            "#version 330\n"
            "in vec2 fragTexCoord; in vec4 fragColor; out vec4 finalColor;\n"
            "uniform sampler2D texture0; uniform vec4 colDiffuse;\n"
            "void main(){ finalColor = texture(texture0, fragTexCoord)*colDiffuse*fragColor; }\n";
        unsigned int prog = rlLoadShaderProgram(vs, fs);
        CHECK(prog != 0 && prog != 0xFFFFFFFFu && prog != rlGetShaderIdDefault(), "rlLoadShaderProgram (GLSL 330 via shaderc)");
        if (prog && prog != rlGetShaderIdDefault())
        {
            CHECK(rlGetLocationUniform(prog, "wobble") >= 0, "graphics loose uniform reflected");
            rlUnloadShader(prog);
        }
    }

    // Uniform-rich vegetation puts camera/LOD controls after the first 32 members.
    // Reflect the complete block, including conditional declarations and shared stages.
    {
        char vs[8192];
        size_t used = (size_t)snprintf(vs,sizeof(vs),
            "#version 330\nin vec3 vertexPosition; uniform mat4 mvp;\n");
        for (int i = 0; i < 40; i++)
            used += (size_t)snprintf(vs+used,sizeof(vs)-used,"uniform float padding%d;\n",i);
        used += (size_t)snprintf(vs+used,sizeof(vs)-used,
            "#define VISIBLE_LOD\n#ifdef VISIBLE_LOD\n"
            "uniform vec3 cameraTail; uniform int lodTail;\n#endif\n"
            "void main(){float displacement=0.0;\n");
        for (int i = 0; i < 40; i++)
            used += (size_t)snprintf(vs+used,sizeof(vs)-used,"displacement+=padding%d;\n",i);
        snprintf(vs+used,sizeof(vs)-used,
            "gl_Position=mvp*vec4(vertexPosition+cameraTail*float(lodTail)+vec3(displacement),1.0);}\n");
        const char *fs = "#version 330\nuniform vec3 cameraTail; out vec4 finalColor;\n"
                         "void main(){finalColor=vec4(cameraTail,1.0);}\n";
        unsigned int prog = rlLoadShaderProgram(vs,fs);
        CHECK(prog && prog != rlGetShaderIdDefault(),"uniform-rich shader compiles");
        if (prog && prog != rlGetShaderIdDefault()) {
            int tail = rlGetLocationUniform(prog,"lodTail");
            int cameraLoc = rlGetLocationUniform(prog,"cameraTail");
            CHECK(tail >= 0,"conditional uniform after member32 reflected");
            rlvkShaderSlot *shader = &RLVK.shaderSlots[prog];
            bool both = cameraLoc >= 0 && shader->uniforms[cameraLoc].vsOffset >= 0 &&
                        shader->uniforms[cameraLoc].fsOffset >= 0;
            CHECK(both,"late shared camera reflected in both stages");
            if (both) {
                const float cameraValue[3] = {65.0f,13.0f,35.5f};
                rlEnableShader(prog);
                rlSetUniform(cameraLoc,cameraValue,RL_SHADER_UNIFORM_VEC3,1);
                rlvkUniform *u = &shader->uniforms[cameraLoc];
                CHECK(memcmp(shader->vsStage+u->vsOffset,cameraValue,sizeof(cameraValue)) == 0 &&
                      memcmp(shader->fsStage+u->fsOffset,cameraValue,sizeof(cameraValue)) == 0,
                      "late shared camera upload reaches both stage blocks");
                rlDisableShader();
            }
            rlUnloadShader(prog);
        }
    }

    // 8. Format capability query. The spec's Mandatory Format Support tables are the
    //    oracle here: R16_SFLOAT must support linear filtering and blending, R32_SFLOAT
    //    need not. So the R16 answers are conformance assertions (a false there means the
    //    query is wired wrong, not that the device is exotic), while the R32 answers are
    //    only required to be self-consistent with what init cached and to be honest about
    //    an attachment format the engine's screen-space passes already use.
    {
        CHECK(rlvkFormatSupportsColorAttachment(RL_PIXELFORMAT_UNCOMPRESSED_R32),
              "R32F is a colour attachment (spec-mandatory)");
        CHECK(rlvkFormatSupportsColorAttachment(RL_PIXELFORMAT_UNCOMPRESSED_R16),
              "R16F is a colour attachment (spec-mandatory)");
        CHECK(rlvkFormatSupportsBlend(RL_PIXELFORMAT_UNCOMPRESSED_R16),
              "R16F supports blending (spec-mandatory)");
        CHECK(rlvkFormatSupportsLinearFilter(RL_PIXELFORMAT_UNCOMPRESSED_R16),
              "R16F supports LINEAR filtering (spec-mandatory)");
        CHECK(rlvkFormatSupportsBlend(RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8),
              "RGBA8 supports blending (spec-mandatory)");
        CHECK(rlvkFormatSupportsBlend(RL_PIXELFORMAT_UNCOMPRESSED_R32) == RLVK.Caps.floatBlendR32 &&
              rlvkFormatSupportsLinearFilter(RL_PIXELFORMAT_UNCOMPRESSED_R32) == RLVK.Caps.floatFilterR32,
              "R32F caps cached at init match a live query");
        // Report the optional answers rather than asserting them: this line is the point
        // of the whole section when the suite is later run on a mobile driver.
        printf("      R32F on this device: blend=%d linearFilter=%d\n",
               (int)RLVK.Caps.floatBlendR32, (int)RLVK.Caps.floatFilterR32);
    }

    // 9. AAA Phase 1 extensions: extended formats, 2D array, cubemap, 3D texture,
    //    MoltenVK-safe Set-1 compute storage image + Set-0 UBO + sampler3D round-trip.
    {
        CHECK(rlvkGetMaxGraphicsSSBOs() >= 4, "maxGraphicsSSBOs >= 4");
        CHECK(rlvkFormatSupportsColorAttachment(RLVK_PIXELFORMAT_R16G16F), "R16G16F supports color attachment");
        CHECK(rlvkFormatSupportsLinearFilter(RLVK_PIXELFORMAT_R16G16F), "R16G16F supports linear filter");
        CHECK(rlvkFormatSupportsStorageImage(RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16), "RGBA16F supports compute storage image");

        unsigned int arrTex = rlvkLoadTexture2DArray(32, 32, 4, RL_PIXELFORMAT_UNCOMPRESSED_R32, 1);
        CHECK(arrTex != 0, "rlvkLoadTexture2DArray (4 layers) created");
        if (arrTex)
        {
            unsigned int fb = rlLoadFramebuffer();
            rlvkFramebufferAttachLayer(fb, arrTex, RL_ATTACHMENT_COLOR_CHANNEL0, 0, 2);
            CHECK(rlFramebufferComplete(fb), "layered FBO attachment complete");
            rlUnloadFramebuffer(fb);
            rlUnloadTexture(arrTex);
        }

        unsigned int cubeTex = rlvkLoadTextureCubemapEmpty(32, RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 4);
        CHECK(cubeTex != 0, "rlvkLoadTextureCubemapEmpty (4 mips) created");
        if (cubeTex)
            rlUnloadTexture(cubeTex);

        // Live GPU round-trip: compute #1 writes 3D storage image in Set 1 using a Set-0 UBO
        // float (proves MoltenVK does NOT zero the UBO when Set 1 carries storage images);
        // compute #2 samples the 3D texture via sampler3D in Set 0 and writes to an SSBO.
        unsigned int tex3d = rlvkLoadTexture3D(4, 4, 4, RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 1);
        CHECK(tex3d != 0, "rlvkLoadTexture3D (4x4x4 RGBA16F) created");
        if (tex3d)
        {
            const char *writeSrc =
                "#version 430\n"
                "layout(local_size_x = 1, local_size_y = 1, local_size_z = 1) in;\n"
                "layout(set = 1, binding = 0, rgba16f) uniform writeonly image3D u_volOut;\n"
                "uniform float u_val;\n"
                "void main() {\n"
                "    ivec3 p = ivec3(gl_GlobalInvocationID.xyz);\n"
                "    imageStore(u_volOut, p, vec4(u_val, float(p.x) * 0.25, float(p.z) * 0.25, 1.0));\n"
                "}\n";
            const char *readSrc =
                "#version 430\n"
                "layout(local_size_x = 1) in;\n"
                "layout(std430, binding = 0) buffer OutBuf { vec4 res[]; };\n"
                "uniform sampler3D u_volIn;\n"
                "void main() {\n"
                "    res[0] = textureLod(u_volIn, vec3(0.625, 0.125, 0.875), 0.0);\n"
                "}\n";
            unsigned int csW = rlLoadShader(writeSrc, RL_COMPUTE_SHADER);
            unsigned int progW = rlLoadShaderProgramCompute(csW);
            unsigned int csR = rlLoadShader(readSrc, RL_COMPUTE_SHADER);
            unsigned int progR = rlLoadShaderProgramCompute(csR);
            CHECK(progW != 0 && RLVK.shaderSlots[progW].hasStorageImages, "Set-1 image3D compute compiled & reflected");
            CHECK(progR != 0 && !RLVK.shaderSlots[progR].hasStorageImages, "Set-0 sampler3D compute compiled");
            if (progW && progR)
            {
                float val = 3.5f;
                int locVal = rlGetLocationUniform(progW, "u_val");
                CHECK(locVal >= 0, "Set-0 UBO uniform reflected alongside Set-1 image3D");
                rlEnableShader(progW);
                rlSetUniform(locVal, &val, RL_SHADER_UNIFORM_FLOAT, 1);
                rlvkBindComputeStorageImage(0, tex3d, 0, true);
                rlComputeShaderDispatch(4, 4, 4);
                rlDisableShader();

                rlvkMemoryBarrierImage(tex3d, true);

                float zero[4] = {0, 0, 0, 0};
                unsigned int ssbo = rlLoadShaderBuffer(sizeof(zero), zero, RL_DYNAMIC_COPY);
                int locSam = rlGetLocationUniform(progR, "u_volIn");
                CHECK(locSam >= 0, "compute sampler3D reflected");
                rlEnableShader(progR);
                rlSetUniformSampler(locSam, tex3d);
                rlBindShaderBuffer(ssbo, 0);
                rlComputeShaderDispatch(1, 1, 1);
                rlDisableShader();

                float out[4] = {0, 0, 0, 0};
                rlReadShaderBuffer(ssbo, out, sizeof(out), 0);
                bool match = fabsf(out[0] - 3.5f) < 0.05f && fabsf(out[1] - 0.5f) < 0.05f &&
                             fabsf(out[2] - 0.75f) < 0.05f && fabsf(out[3] - 1.0f) < 0.05f;
                CHECK(match, "Set-1 image3D + Set-0 UBO -> sampler3D round-trip values match");
                if (!match)
                    printf("      got (%.3f, %.3f, %.3f, %.3f), expected (3.5, 0.5, 0.75, 1.0)\n",
                           out[0], out[1], out[2], out[3]);
                rlUnloadShaderBuffer(ssbo);
            }
            if (progW) rlUnloadShaderProgram(progW);
            if (progR) rlUnloadShaderProgram(progR);
            rlUnloadTexture(tex3d);
        }

        rlvkSetDepthCompareOp(RLVK_DEPTH_EQUAL);
        CHECK(RLVK.State.depthCompareOp == RLVK_DEPTH_EQUAL, "rlvkSetDepthCompareOp updates state");
        rlvkSetDepthCompareOp(RLVK_DEPTH_LEQUAL);
    }

    if (argc == 4 && strcmp(argv[1], "--particle-motion") == 0)
        runParticleMotionParity(argv[2], argv[3]);
    else if (argc == 4 && strcmp(argv[1], "--ribbon-motion") == 0)
        runRibbonMotionParity(argv[2], argv[3]);
    else if (argc == 4 && strcmp(argv[1], "--emitter-events") == 0)
        runEmitterEventsParity(argv[2], argv[3]);
    else if (argc != 1)
        CHECK(0, "usage: runtime_test [--particle-motion|--ribbon-motion|--emitter-events REPO_ROOT FIXTURE_DIR]");

    rlglClose();
    printf("=== done: %d failure(s) ===\n", g_failures);
    return g_failures ? 1 : 0;
}
