//----------------------------------------------------------------------------------
// rlvk.h implementation fragment: VkPipeline state cache (GL-equivalent state baked into pipelines)
//
// Part of the rlvk single-header backend. NOT a standalone header - it is textually
// included by rlvk.h inside the ONE RLVK_IMPLEMENTATION translation unit. No include
// guard: order is fixed by the #include chain in rlvk.h. Do not #include directly.
//----------------------------------------------------------------------------------

// Pipeline cache management
//-----------------------------------------------------------------------------------------
// GL-equivalent state baked into VkPipelines keyed by rlvkPipelineKey, bound once per state
// combo; only viewport/scissor stay dynamic. The VkPipelineCache persists to disk across runs.

#if defined(_WIN32)
#include <process.h>
__declspec(dllimport) int __stdcall MoveFileExA(const char *lpExistingFileName, const char *lpNewFileName, unsigned int dwFlags);
#ifndef MOVEFILE_REPLACE_EXISTING
#define MOVEFILE_REPLACE_EXISTING 0x00000001u
#endif
#ifndef MOVEFILE_WRITE_THROUGH
#define MOVEFILE_WRITE_THROUGH 0x00000008u
#endif
#define RLVK_CACHE_PROCESS_ID _getpid()
#else
#include <unistd.h>
#define RLVK_CACHE_PROCESS_ID getpid()
#endif

#define RLVK_BLEND_DISABLED 0xFFu

typedef struct rlvkDiskPipelineCacheHeader
{
    u32 magic, version, headerSize, vendorID, deviceID, driverVersion;
    unsigned char uuid[VK_UUID_SIZE];
    u64 payloadSize, checksum;
} rlvkDiskPipelineCacheHeader;
typedef char rlvkDiskCacheHeaderLayout[(sizeof(rlvkDiskPipelineCacheHeader) == 56) ? 1 : -1];

#define RLVK_DISK_CACHE_MAGIC 0x524c564bu
#define RLVK_DISK_CACHE_VERSION 2u
#define RLVK_DISK_CACHE_MAX_BYTES (256u * 1024u * 1024u)

static u64 rlvkDiskCacheChecksum(const void *data, size_t size)
{
    const unsigned char *bytes = (const unsigned char *)data;
    u64 hash = 14695981039346656037ull;
    // Process 8 bytes at a time for large driver cache payloads
    size_t n8 = size >> 3;
    const u64 *words = (const u64 *)bytes;
    for (size_t i = 0; i < n8; i++)
    {
        hash ^= words[i];
        hash *= 1099511628211ull;
    }
    for (size_t i = n8 << 3; i < size; i++)
    {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

static bool rlvkDiskCacheHeaderMatches(const rlvkDiskPipelineCacheHeader *header,
                                       size_t fileSize, const VkPhysicalDeviceProperties *props)
{
    return header->magic == RLVK_DISK_CACHE_MAGIC && header->version == RLVK_DISK_CACHE_VERSION &&
           header->headerSize == sizeof(*header) && header->payloadSize >= sizeof(VkPipelineCacheHeaderVersionOne) &&
           header->payloadSize <= RLVK_DISK_CACHE_MAX_BYTES &&
           fileSize == sizeof(*header) + header->payloadSize &&
           header->vendorID == props->vendorID && header->deviceID == props->deviceID &&
           header->driverVersion == props->driverVersion &&
           memcmp(header->uuid, props->pipelineCacheUUID, VK_UUID_SIZE) == 0;
}

static bool rlvkDiskCachePayloadMatches(const rlvkDiskPipelineCacheHeader *header, const void *data)
{
    VkPipelineCacheHeaderVersionOne driverHeader;
    memcpy(&driverHeader, data, sizeof(driverHeader));
    return driverHeader.headerSize == sizeof(driverHeader) &&
           driverHeader.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE &&
           driverHeader.vendorID == header->vendorID && driverHeader.deviceID == header->deviceID &&
           memcmp(driverHeader.pipelineCacheUUID, header->uuid, VK_UUID_SIZE) == 0 &&
           rlvkDiskCacheChecksum(data, (size_t)header->payloadSize) == header->checksum;
}

// Fast 64-bit word-at-a-time FNV-1a hash for the 64-byte rlvkPipelineKey (8 iterations instead of 64)
static inline u64 rlvkHashPipelineKey(const rlvkPipelineKey *key)
{
    u64 hash = 14695981039346656037ull;
    for (size_t i = 0; i < sizeof(*key); i += sizeof(u64))
    {
        u64 word;
        memcpy(&word, (const unsigned char *)key + i, sizeof(word));
        hash = (hash ^ word) * 1099511628211ull;
    }
    return hash ^ (hash >> 32);
}

// Get the pipeline-cache file path (driver blob reused across runs for instant creation)
static const char *rlvkGetPipelineCachePath(void)
{
    static char path[512] = {0};
    if (path[0] == 0)
    {
        const char *tmp = getenv("TMPDIR");
        if (tmp == NULL)
            tmp = getenv("TEMP");
        if (tmp == NULL)
            tmp = getenv("TMP");
        if (tmp == NULL)
            tmp = ".";
        snprintf(path, sizeof(path), "%s/raylib_rlvk.pipelinecache", tmp);
    }
    return path;
}

// Initialize the driver pipeline cache, seeding it with the previous run's data when present
static void rlvkInitPipelineCache(void)
{
    void *data = NULL;
    size_t dataSize = 0;
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(RLVK.physicalDevice, &props);
    FILE *file = fopen(rlvkGetPipelineCachePath(), "rb");
    if (file != NULL)
    {
        fseek(file, 0, SEEK_END);
        long pos = ftell(file);
        if (pos >= (long)sizeof(rlvkDiskPipelineCacheHeader))
        {
            rlvkDiskPipelineCacheHeader header;
            fseek(file, 0, SEEK_SET);
            if (fread(&header, 1, sizeof(header), file) == sizeof(header) &&
                rlvkDiskCacheHeaderMatches(&header, (size_t)pos, &props))
            {
                dataSize = (size_t)header.payloadSize;
                data = RL_MALLOC((size_t)dataSize);
                if (!data || fread(data, 1, dataSize, file) != dataSize ||
                    !rlvkDiskCachePayloadMatches(&header, data))
                {
                    RL_FREE(data);
                    data = NULL;
                    dataSize = 0;
                }
            }
        }
        fclose(file);
        if (!data)
            TRACELOG(RL_LOG_WARNING, "RLVK: unverified, stale or corrupt pipeline cache ignored; rebuilding safely");
    }

    // A matching header can still contain truncated driver payload. Some drivers
    // reject that payload rather than treating it as an empty cache.
    VkPipelineCacheCreateInfo info = {
        VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO,
        .initialDataSize = (size_t)dataSize,
        .pInitialData = data,
    };
    RLVK.pipelineCache = VK_NULL_HANDLE;
    const bool profile = rlvkDebugFlag("RLVK_PROFILE", &s_dbgProfile);
    f64 start = profile ? rlvkProfileNow() : 0;
    (void)start;
    VkResult result = vkCreatePipelineCache(RLVK.device, &info, RLVK_ALLOC, &RLVK.pipelineCache);
    bool seeded = result == VK_SUCCESS && dataSize > 0;
    if (result != VK_SUCCESS && dataSize > 0)
    {
        TRACELOG(RL_LOG_WARNING, "RLVK: pipeline cache seed rejected (%llu bytes, result=%d); retrying empty", (ull)dataSize, (int)result);
        info.initialDataSize = 0;
        info.pInitialData = NULL;
        RLVK.pipelineCache = VK_NULL_HANDLE;
        result = vkCreatePipelineCache(RLVK.device, &info, RLVK_ALLOC, &RLVK.pipelineCache);
    }
    if (profile)
        TRACELOG(RL_LOG_WARNING, "VKPROFILE pipeline_cache_ms=%.3f seed_bytes=%llu", rlvkProfileNow() - start, (ull)dataSize);
    if (data != NULL)
        RL_FREE(data);
    if (result != VK_SUCCESS)
    {
        RLVK.pipelineCache = VK_NULL_HANDLE;
        TRACELOG(RL_LOG_WARNING, "RLVK: pipeline cache unavailable (result=%d); pipelines will compile without it", (int)result);
    }
    else if (seeded)
        TRACELOG(RL_LOG_INFO, "RLVK: pipeline cache seeded from verified disk payload (%llu bytes)", (ull)dataSize);
    else
        TRACELOG(RL_LOG_INFO, "RLVK: empty pipeline cache initialized");
}

// Save the driver pipeline cache to disk so the next run creates pipelines instantly
static void rlvkSavePipelineCache(void)
{
    if (RLVK.pipelineCache == VK_NULL_HANDLE)
        return;

    size_t dataSize = 0;
    vkGetPipelineCacheData(RLVK.device, RLVK.pipelineCache, &dataSize, NULL);
    if (dataSize == 0 || dataSize > RLVK_DISK_CACHE_MAX_BYTES)
        return;

    void *data = RL_MALLOC(dataSize);
    if (!data)
        return;
    if (vkGetPipelineCacheData(RLVK.device, RLVK.pipelineCache, &dataSize, data) == VK_SUCCESS)
    {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(RLVK.physicalDevice, &props);
        rlvkDiskPipelineCacheHeader header = {0};
        header.magic = RLVK_DISK_CACHE_MAGIC;
        header.version = RLVK_DISK_CACHE_VERSION;
        header.headerSize = sizeof(header);
        header.vendorID = props.vendorID;
        header.deviceID = props.deviceID;
        header.driverVersion = props.driverVersion;
        memcpy(header.uuid, props.pipelineCacheUUID, VK_UUID_SIZE);
        header.payloadSize = dataSize;
        header.checksum = rlvkDiskCacheChecksum(data, dataSize);
        char temporary[640];
        snprintf(temporary, sizeof(temporary), "%s.%lu.tmp", rlvkGetPipelineCachePath(), (unsigned long)RLVK_CACHE_PROCESS_ID);
        FILE *file = fopen(temporary, "wb");
        if (file != NULL)
        {
            bool complete = fwrite(&header, 1, sizeof(header), file) == sizeof(header) &&
                            fwrite(data, 1, dataSize, file) == dataSize;
            if (fclose(file) != 0)
                complete = false;
            bool replaced = false;
            if (complete)
            {
#if defined(_WIN32)
                replaced = MoveFileExA(temporary, rlvkGetPipelineCachePath(),
                                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
                replaced = rename(temporary, rlvkGetPipelineCachePath()) == 0;
#endif
            }
            if (replaced)
                TRACELOG(RL_LOG_INFO, "RLVK: verified pipeline cache saved atomically (%llu bytes)", (ull)dataSize);
            else
            {
                remove(temporary);
                TRACELOG(RL_LOG_WARNING, "RLVK: pipeline cache save skipped; previous file preserved");
            }
        }
    }
    RL_FREE(data);
}

// Get the blend attachment state for a pipeline key (same factor mapping as the GL backend)
static VkPipelineColorBlendAttachmentState rlvkGetBlendAttachmentState(const rlvkPipelineKey *key, bool blendEnabled)
{
    VkPipelineColorBlendAttachmentState state = {
        .blendEnable = blendEnabled ? VK_TRUE : VK_FALSE,
        .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
        .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .colorBlendOp = VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
        .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .alphaBlendOp = VK_BLEND_OP_ADD,
        .colorWriteMask = key->colorWriteMask,
    };

    if (!blendEnabled)
        return state;

    switch (key->blendMode)
    {
    case RL_BLEND_ALPHA:
        break; // defaults above
    case RL_BLEND_ADDITIVE:
        state.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        state.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        state.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        state.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        break;
    case RL_BLEND_MULTIPLIED:
        state.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
        state.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        state.srcAlphaBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
        state.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        break;
    case RL_BLEND_ADD_COLORS:
        state.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        state.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        state.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        state.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        break;
    case RL_BLEND_SUBTRACT_COLORS:
        state.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        state.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        state.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        state.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        state.colorBlendOp = VK_BLEND_OP_SUBTRACT;
        state.alphaBlendOp = VK_BLEND_OP_SUBTRACT;
        break;
    case RL_BLEND_ALPHA_PREMULTIPLY:
        state.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        state.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        state.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        state.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        break;
    case RL_BLEND_CUSTOM:
        state.srcColorBlendFactor = rlvkBlendFactorFromGL(key->blendSrcRGB);
        state.dstColorBlendFactor = rlvkBlendFactorFromGL(key->blendDstRGB);
        state.colorBlendOp = rlvkBlendOpFromGL(key->blendEqRGB);
        state.srcAlphaBlendFactor = state.srcColorBlendFactor;
        state.dstAlphaBlendFactor = state.dstColorBlendFactor;
        state.alphaBlendOp = state.colorBlendOp;
        break;
    case RL_BLEND_CUSTOM_SEPARATE:
        state.srcColorBlendFactor = rlvkBlendFactorFromGL(key->blendSrcRGB);
        state.dstColorBlendFactor = rlvkBlendFactorFromGL(key->blendDstRGB);
        state.colorBlendOp = rlvkBlendOpFromGL(key->blendEqRGB);
        state.srcAlphaBlendFactor = rlvkBlendFactorFromGL(key->blendSrcA);
        state.dstAlphaBlendFactor = rlvkBlendFactorFromGL(key->blendDstA);
        state.alphaBlendOp = rlvkBlendOpFromGL(key->blendEqA);
        break;
    default:
        break;
    }
    return state;
}

// Dummy-broadcast table for shader-declared attributes the layout doesn't feed: a pipeline
// must feed every consumed location, so uncovered ones get divisor-0 broadcasts (GL's generic
// vertex defaults); INSTANCE_TX exempt (instancing shaders always draw instanced in raylib)
static const struct
{
    unsigned char attrib;
    unsigned char dummyOffset;
    VkFormat format;
} rlvkDummyAttribs[] = {
    {RLVK_ATTRIB_TEXCOORD, 0, VK_FORMAT_R32G32_SFLOAT},           // vec2(0,0)
    {RLVK_ATTRIB_NORMAL, 12, VK_FORMAT_R32G32B32_SFLOAT},         // +Z
    {RLVK_ATTRIB_COLOR, 8, VK_FORMAT_R8G8B8A8_UNORM},             // opaque white
    {RLVK_ATTRIB_TANGENT, 28, VK_FORMAT_R32G32B32A32_SFLOAT},     // (0,0,0,1) GL default
    {RLVK_ATTRIB_TEXCOORD2, 0, VK_FORMAT_R32G32_SFLOAT},          // vec2(0,0)
    {RLVK_ATTRIB_BONEIDS, 24, VK_FORMAT_R8G8B8A8_USCALED},        // (0,0,0,1)
    {RLVK_ATTRIB_BONEWEIGHTS, 28, VK_FORMAT_R32G32B32A32_SFLOAT}, // (0,0,0,1)
};

// Which canonical attributes a vertex layout feeds, and the first binding index free for
// dummy broadcasts. Must mirror rlvkBuildVertexInput's binding assignment exactly.
static unsigned int rlvkLayoutCoverage(unsigned short vertexLayout, u32 *firstFreeBinding)
{
    if (vertexLayout == RLVK_VLAYOUT_NONE)
    {
        *firstFreeBinding = 0;
        return 0xFFFFFFFFu;
    }
    if (vertexLayout == RLVK_VLAYOUT_QUAD)
    {
        *firstFreeBinding = 1;
        return (1u << RLVK_ATTRIB_POSITION) | (1u << RLVK_ATTRIB_TEXCOORD);
    }
    unsigned int covered = (1u << RLVK_ATTRIB_POSITION) | (1u << RLVK_ATTRIB_TEXCOORD) |
                           (1u << RLVK_ATTRIB_NORMAL) | (1u << RLVK_ATTRIB_COLOR);
    if (vertexLayout == RLVK_VLAYOUT_BATCH)
    {
        *firstFreeBinding = 4;
        return covered;
    }

    u32 next = 4;
    if (vertexLayout & RLVK_VLAYOUT_MESH_UV2)
    {
        covered |= (1u << RLVK_ATTRIB_TEXCOORD2);
        next++;
    }
    if (vertexLayout & RLVK_VLAYOUT_MESH_TANGENT)
    {
        covered |= (1u << RLVK_ATTRIB_TANGENT);
        next++;
    }
    if (vertexLayout & (RLVK_VLAYOUT_MESH_BONES | RLVK_VLAYOUT_MESH_BONES_DUMMY))
    {
        covered |= (1u << RLVK_ATTRIB_BONEIDS) | (1u << RLVK_ATTRIB_BONEWEIGHTS);
        next += 2;
    }
    if (vertexLayout & RLVK_VLAYOUT_MESH_INSTANCED)
    {
        covered |= (1u << RLVK_ATTRIB_INSTANCE_TX);
        next++;
    }
    *firstFreeBinding = next;
    return covered;
}

// A missing attribute reads a constant record. Portability devices reject zero
// stride even for a missing mesh channel. Advance the repeated record per instance.
static VkVertexInputBindingDescription rlvkDefaultBinding(u32 binding, u32 realStride)
{
    VkVertexInputBindingDescription b = {.binding = binding, .stride = realStride, .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
#if defined(__APPLE__)
    if (!realStride)
    {
        b.stride = sizeof(rlvkDummyData);
        b.inputRate = VK_VERTEX_INPUT_RATE_INSTANCE;
    }
#endif
    return b;
}

static void rlvkAppendDummyAttribs(unsigned short vertexLayout, rlvkShaderSlot *shader,
                                   VkVertexInputBindingDescription *binds, u32 *bindCount,
                                   VkVertexInputAttributeDescription *attrs, u32 *attrCount)
{
    u32 dummyBinding = 0;
    unsigned int covered = rlvkLayoutCoverage(vertexLayout, &dummyBinding);
    for (int i = 0; i < (int)RLVK_COUNTOF(rlvkDummyAttribs); i++)
    {
        int idx = rlvkDummyAttribs[i].attrib;
        if ((covered & (1u << idx)) || (shader->attribLocs[idx] < 0))
            continue;
        binds[*bindCount] = rlvkDefaultBinding(dummyBinding, 0);
        attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[idx], .binding = dummyBinding, .format = rlvkDummyAttribs[i].format};
        (*bindCount)++;
        dummyBinding++;
    }
    if (!(covered & (1u << RLVK_ATTRIB_INSTANCE_TX)) && (shader->attribLocs[RLVK_ATTRIB_INSTANCE_TX] >= 0))
    {
        u32 base = (u32)shader->attribLocs[RLVK_ATTRIB_INSTANCE_TX];
        binds[*bindCount] = rlvkDefaultBinding(dummyBinding, 0);
        binds[*bindCount].inputRate = VK_VERTEX_INPUT_RATE_INSTANCE;
        for (u32 c = 0; c < 4; c++)
            attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = base + c, .binding = dummyBinding, .format = VK_FORMAT_R32G32B32A32_SFLOAT};
        (*bindCount)++;
        dummyBinding++;
    }
}

static void rlvkBuildVertexInput(const rlvkPipelineKey *key,
                                 VkVertexInputBindingDescription *binds, u32 *bindCount,
                                 VkVertexInputAttributeDescription *attrs, u32 *attrCount)
{
    *bindCount = 0;
    *attrCount = 0;
    if (key->vertexLayout == RLVK_VLAYOUT_NONE)
        return;

    rlvkShaderSlot *shader = &RLVK.shaderSlots[key->shaderSlot];

    if (key->vertexLayout == RLVK_VLAYOUT_QUAD)
    {
        binds[0] = (VkVertexInputBindingDescription){.binding = 0, .stride = 5 * sizeof(f32), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
        *bindCount = 1;
        if (shader->attribLocs[RLVK_ATTRIB_POSITION] >= 0)
            attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[RLVK_ATTRIB_POSITION], .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = 0};
        if (shader->attribLocs[RLVK_ATTRIB_TEXCOORD] >= 0)
            attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[RLVK_ATTRIB_TEXCOORD], .binding = 0, .format = VK_FORMAT_R32G32_SFLOAT, .offset = 3 * sizeof(f32)};
        rlvkAppendDummyAttribs(key->vertexLayout, shader, binds, bindCount, attrs, attrCount);
        return;
    }

    if (key->vertexLayout == RLVK_VLAYOUT_BATCH)
    {
        binds[0] = (VkVertexInputBindingDescription){.binding = 0, .stride = 3 * sizeof(f32), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
        binds[1] = (VkVertexInputBindingDescription){.binding = 1, .stride = 2 * sizeof(f32), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
        binds[2] = (VkVertexInputBindingDescription){.binding = 2, .stride = 3 * sizeof(f32), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
        binds[3] = (VkVertexInputBindingDescription){.binding = 3, .stride = 4 * sizeof(unsigned char), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
        *bindCount = 4;
        if (shader->attribLocs[RLVK_ATTRIB_POSITION] >= 0)
            attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[RLVK_ATTRIB_POSITION], .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT};
        if (shader->attribLocs[RLVK_ATTRIB_TEXCOORD] >= 0)
            attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[RLVK_ATTRIB_TEXCOORD], .binding = 1, .format = VK_FORMAT_R32G32_SFLOAT};
        if (shader->attribLocs[RLVK_ATTRIB_NORMAL] >= 0)
            attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[RLVK_ATTRIB_NORMAL], .binding = 2, .format = VK_FORMAT_R32G32B32_SFLOAT};
        if (shader->attribLocs[RLVK_ATTRIB_COLOR] >= 0)
            attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[RLVK_ATTRIB_COLOR], .binding = 3, .format = VK_FORMAT_R8G8B8A8_UNORM};
        rlvkAppendDummyAttribs(key->vertexLayout, shader, binds, bindCount, attrs, attrCount);
        return;
    }

    bool hasUV = (key->vertexLayout & RLVK_VLAYOUT_MESH_UV) != 0;
    bool hasNormal = (key->vertexLayout & RLVK_VLAYOUT_MESH_NORMAL) != 0;
    bool hasColor = (key->vertexLayout & RLVK_VLAYOUT_MESH_COLOR) != 0;

    binds[0] = (VkVertexInputBindingDescription){.binding = 0, .stride = 3 * sizeof(f32), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
    binds[1] = rlvkDefaultBinding(1, hasUV ? 2 * (u32)sizeof(f32) : 0u);
    binds[2] = rlvkDefaultBinding(2, hasNormal ? 3 * (u32)sizeof(f32) : 0u);
    binds[3] = rlvkDefaultBinding(3, hasColor ? 4 * (u32)sizeof(unsigned char) : 0u);
    *bindCount = 4;

    if (shader->attribLocs[RLVK_ATTRIB_POSITION] >= 0)
        attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[RLVK_ATTRIB_POSITION], .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT};
    if (shader->attribLocs[RLVK_ATTRIB_TEXCOORD] >= 0)
        attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[RLVK_ATTRIB_TEXCOORD], .binding = 1, .format = VK_FORMAT_R32G32_SFLOAT};
    if (shader->attribLocs[RLVK_ATTRIB_NORMAL] >= 0)
        attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[RLVK_ATTRIB_NORMAL], .binding = 2, .format = VK_FORMAT_R32G32B32_SFLOAT};
    if (shader->attribLocs[RLVK_ATTRIB_COLOR] >= 0)
        attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[RLVK_ATTRIB_COLOR], .binding = 3, .format = VK_FORMAT_R8G8B8A8_UNORM};

    u32 nextBinding = 4;
    if (key->vertexLayout & RLVK_VLAYOUT_MESH_UV2)
    {
        binds[*bindCount] = (VkVertexInputBindingDescription){.binding = nextBinding, .stride = 2 * sizeof(f32), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
        attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[RLVK_ATTRIB_TEXCOORD2], .binding = nextBinding, .format = VK_FORMAT_R32G32_SFLOAT};
        (*bindCount)++;
        nextBinding++;
    }
    if (key->vertexLayout & RLVK_VLAYOUT_MESH_TANGENT)
    {
        binds[*bindCount] = (VkVertexInputBindingDescription){.binding = nextBinding, .stride = 4 * sizeof(f32), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
        attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[RLVK_ATTRIB_TANGENT], .binding = nextBinding, .format = VK_FORMAT_R32G32B32A32_SFLOAT};
        (*bindCount)++;
        nextBinding++;
    }
    if (key->vertexLayout & (RLVK_VLAYOUT_MESH_BONES | RLVK_VLAYOUT_MESH_BONES_DUMMY))
    {
        bool realBones = (key->vertexLayout & RLVK_VLAYOUT_MESH_BONES) != 0;
        binds[*bindCount] = rlvkDefaultBinding(nextBinding, realBones ? 4u : 0u);
        attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[RLVK_ATTRIB_BONEIDS], .binding = nextBinding, .format = VK_FORMAT_R8G8B8A8_USCALED};
        (*bindCount)++;
        nextBinding++;
        binds[*bindCount] = rlvkDefaultBinding(nextBinding, realBones ? 4 * (u32)sizeof(f32) : 0u);
        attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = (u32)shader->attribLocs[RLVK_ATTRIB_BONEWEIGHTS], .binding = nextBinding, .format = VK_FORMAT_R32G32B32A32_SFLOAT};
        (*bindCount)++;
        nextBinding++;
    }
    if (key->vertexLayout & RLVK_VLAYOUT_MESH_INSTANCED)
    {
        u32 base = (u32)shader->attribLocs[RLVK_ATTRIB_INSTANCE_TX];
        binds[*bindCount] = (VkVertexInputBindingDescription){.binding = nextBinding, .stride = 16 * sizeof(f32), .inputRate = VK_VERTEX_INPUT_RATE_INSTANCE};
        for (u32 c = 0; c < 4; c++)
            attrs[(*attrCount)++] = (VkVertexInputAttributeDescription){.location = base + c, .binding = nextBinding, .format = VK_FORMAT_R32G32B32A32_SFLOAT, .offset = c * 4 * sizeof(f32)};
        (*bindCount)++;
        nextBinding++;
    }

    rlvkAppendDummyAttribs(key->vertexLayout, shader, binds, bindCount, attrs, attrCount);
}

static void rlvkBindDummyAttribBuffers(VkCommandBuffer cmdBuffer, unsigned short vertexLayout, rlvkShaderSlot *shader)
{
    u32 dummyBinding = 0;
    unsigned int covered = rlvkLayoutCoverage(vertexLayout, &dummyBinding);
    VkBuffer dummyBufs[10];
    VkDeviceSize dummyOffs[10];
    u32 dummyCount = 0;
    VkBuffer dummyBuf = RLVK.bufferSlots[RLVK.dummyAttribSlot].buffer;
    for (int i = 0; i < (int)RLVK_COUNTOF(rlvkDummyAttribs); i++)
    {
        int idx = rlvkDummyAttribs[i].attrib;
        if ((covered & (1u << idx)) || (shader->attribLocs[idx] < 0))
            continue;
        dummyBufs[dummyCount] = dummyBuf;
        dummyOffs[dummyCount] = rlvkDummyAttribs[i].dummyOffset;
        dummyCount++;
    }
    if (!(covered & (1u << RLVK_ATTRIB_INSTANCE_TX)) && (shader->attribLocs[RLVK_ATTRIB_INSTANCE_TX] >= 0))
    {
        dummyBufs[dummyCount] = dummyBuf;
        dummyOffs[dummyCount] = 0;
        dummyCount++;
    }
    if (dummyCount > 0)
        vkCmdBindVertexBuffers(cmdBuffer, dummyBinding, dummyCount, dummyBufs, dummyOffs);
}

static VkPipeline rlvkBuildPipeline(const rlvkPipelineKey *key)
{
    if (key->shaderSlot >= RLVK_MAX_SHADER_SLOTS)
        return VK_NULL_HANDLE;
    VkShaderModule vertMod = RLVK.shaderSlots[key->shaderSlot].vertMod;
    VkShaderModule fragMod = RLVK.shaderSlots[key->shaderSlot].fragMod;
    if (vertMod == VK_NULL_HANDLE || fragMod == VK_NULL_HANDLE)
        return VK_NULL_HANDLE;

    VkPipelineShaderStageCreateInfo stages[2] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vertMod, .pName = "main"},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fragMod, .pName = "main"},
    };

    VkVertexInputBindingDescription binds[12];
    VkVertexInputAttributeDescription attrs[16];
    u32 bindCount = 0, attrCount = 0;
    rlvkBuildVertexInput(key, binds, &bindCount, attrs, &attrCount);

    VkPipelineVertexInputStateCreateInfo vertexInput = {
        VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = bindCount,
        .pVertexBindingDescriptions = binds,
        .vertexAttributeDescriptionCount = attrCount,
        .pVertexAttributeDescriptions = attrs,
    };

    bool blendEnabled = (key->blendMode != RLVK_BLEND_DISABLED);
    VkPipelineColorBlendAttachmentState blendAttachments[8];
    for (u32 a = 0; a < key->colorCount && a < 8; a++)
    {
        VkFormat fmt = key->colorFormats[a];
        bool attBlend = blendEnabled && !(fmt == VK_FORMAT_R32_SFLOAT && !RLVK.Caps.floatBlendR32);
        blendAttachments[a] = rlvkGetBlendAttachmentState(key, attBlend);
    }

    rlvkRenderPassKey rpKey = {0};
    for (u32 a = 0; a < key->colorCount && a < 8; a++)
        rpKey.colorFormats[a] = key->colorFormats[a];
    rpKey.depthFormat = key->depthFormat;
    rpKey.colorCount = key->colorCount;
    rpKey.samples = (key->samples > 1) ? key->samples : 1;
    rpKey.colorLoad = VK_ATTACHMENT_LOAD_OP_LOAD;
    rpKey.depthLoad = VK_ATTACHMENT_LOAD_OP_LOAD;
    rpKey.depthStore = VK_ATTACHMENT_STORE_OP_STORE;
    rpKey.hasResolve = (key->samples > 1) ? 1 : 0;
    // Render-pass COMPATIBILITY compares resolve attachment references too, so a pipeline meant
    // for an offscreen MSAA scope that resolves depth must be built against that same shape -
    // the swapchain's colour-only-resolve pass is a different compatibility class.
    rpKey.hasDepthResolve = (key->samples > 1) && key->depthResolve ? 1 : 0;
    VkRenderPass compatPass = rlvkGetRenderPass(&rpKey);
    if (compatPass == VK_NULL_HANDLE)
        return VK_NULL_HANDLE;

    VkPipeline pipeline = VK_NULL_HANDLE;
    VkResult result = vkCreateGraphicsPipelines(RLVK.device, RLVK.pipelineCache, 1,
                                                &(VkGraphicsPipelineCreateInfo){
                                                    VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
                                                    .stageCount = 2,
                                                    .pStages = stages,
                                                    .pVertexInputState = &vertexInput,
                                                    .pInputAssemblyState = &(VkPipelineInputAssemblyStateCreateInfo){
                                                        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                        .topology = (key->topology == 0) ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : (key->topology == 2) ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP
                                                                                                                                                  : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                                    },
                                                    .pViewportState = &(VkPipelineViewportStateCreateInfo){
                                                        VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
                                                        .viewportCount = 1,
                                                        .scissorCount = 1,
                                                    },
                                                    .pRasterizationState = &(VkPipelineRasterizationStateCreateInfo){
                                                        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
                                                        RLVK.Caps.bresenhamLines ? (const void *)&(VkPipelineRasterizationLineStateCreateInfoEXT){
                                                                                       VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_LINE_STATE_CREATE_INFO_EXT,
                                                                                       .lineRasterizationMode = (key->samples > 1) ? VK_LINE_RASTERIZATION_MODE_DEFAULT_EXT : VK_LINE_RASTERIZATION_MODE_BRESENHAM_EXT,
                                                                                   }
                                                                                 : NULL,
                                                        .polygonMode = (VkPolygonMode)key->polygonMode,
                                                        .cullMode = (VkCullModeFlags)key->cullMode,
                                                        .frontFace = VK_FRONT_FACE_CLOCKWISE,
                                                        .lineWidth = 1.0f,
                                                    },
                                                    .pMultisampleState = &(VkPipelineMultisampleStateCreateInfo){
                                                        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                                                        .rasterizationSamples = (key->samples > 1) ? (VkSampleCountFlagBits)key->samples : VK_SAMPLE_COUNT_1_BIT,
                                                    },
                                                    .pDepthStencilState = &(VkPipelineDepthStencilStateCreateInfo){
                                                        VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
                                                        .depthTestEnable = key->depthTest ? VK_TRUE : VK_FALSE,
                                                        .depthWriteEnable = key->depthWrite ? VK_TRUE : VK_FALSE,
                                                        .depthCompareOp = (key->depthCompareOp == RLVK_DEPTH_LESS)     ? VK_COMPARE_OP_LESS
                                                                          : (key->depthCompareOp == RLVK_DEPTH_EQUAL)  ? VK_COMPARE_OP_EQUAL
                                                                          : (key->depthCompareOp == RLVK_DEPTH_ALWAYS) ? VK_COMPARE_OP_ALWAYS
                                                                                                                       : VK_COMPARE_OP_LESS_OR_EQUAL,
                                                    },
                                                    .pColorBlendState = &(VkPipelineColorBlendStateCreateInfo){
                                                        VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
                                                        .attachmentCount = key->colorCount,
                                                        .pAttachments = blendAttachments,
                                                    },
                                                    .pDynamicState = &(VkPipelineDynamicStateCreateInfo){
                                                        VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
                                                        .dynamicStateCount = 2,
                                                        .pDynamicStates = (VkDynamicState[]){
                                                            VK_DYNAMIC_STATE_VIEWPORT,
                                                            VK_DYNAMIC_STATE_SCISSOR,
                                                        },
                                                    },
                                                    .layout = RLVK.pipelineLayout,
                                                    .renderPass = compatPass,
                                                    .subpass = 0,
                                                },
                                                RLVK_ALLOC, &pipeline);
    // A failed build must be LOUD: the draw sites skip drawing on NULL (correct - stale
    // pipelines render garbage), which makes a silent failure here pure invisibility.
    if (result != VK_SUCCESS)
        TRACELOG(RL_LOG_WARNING, "RLVK: vkCreateGraphicsPipelines => %d (shader slot %u, layout 0x%x) - draws with this state are SKIPPED",
                 (int)result, (unsigned int)key->shaderSlot, (unsigned int)key->vertexLayout);
    return pipeline;
}

// One-based links let a zero-initialized table represent empty buckets.
static void rlvkIndexPipeline(u32 i)
{
    const u64 h = RLVK.pipelineHashes[i];
    const u32 bucket = (u32)((h ^ (h >> 17)) % RLVK_MAX_PIPELINES);
    RLVK.pipelineNext[i] = RLVK.pipelineHead[bucket];
    RLVK.pipelineHead[bucket] = i + 1;
}

static void rlvkReindexPipelines(void)
{
    memset(RLVK.pipelineHead, 0, sizeof(RLVK.pipelineHead));
    for (int i = 0; i < RLVK.pipelineCount; i++)
        rlvkIndexPipeline((u32)i);
}

// Get (or build and cache) the pipeline for a state key. A prewarm may use only
// part of the table so uncommon runtime variants keep space for lazy creation.
static VkPipeline rlvkGetPipeline(const rlvkPipelineKey *key, rlvkPipelinePrewarmResult *prewarm)
{
    const int count = RLVK.pipelineCount;
    const u64 hash = rlvkHashPipelineKey(key);
    const u32 bucket = (u32)((hash ^ (hash >> 17)) % RLVK_MAX_PIPELINES);
    for (u32 link = RLVK.pipelineHead[bucket]; link; link = RLVK.pipelineNext[link - 1])
    {
        const u32 i = link - 1;
        if (RLVK.pipelineHashes[i] == hash && memcmp(&RLVK.pipelines[i].key, key, sizeof(*key)) == 0)
        {
            if (rlvkDebugFlag("RLVK_PROFILE", &s_dbgProfile))
                s_profileOps.pipelineHits++;
            if (prewarm)
                *prewarm = RLVK_PREWARM_PIPELINE_HIT;
            return RLVK.pipelines[i].pipeline;
        }
    }

    if (prewarm && count >= RLVK_MAX_PIPELINES - RLVK_MAX_PIPELINES / 4)
        return VK_NULL_HANDLE;

    bool profile = rlvkDebugFlag("RLVK_PROFILE", &s_dbgProfile);
    f64 start = profile ? rlvkProfileNow() : 0;
    VkPipeline pipeline = rlvkBuildPipeline(key);
    if (profile)
    {
        s_profileOps.pipelineBuilds++;
        s_profileOps.graphicsMs += rlvkProfileNow() - start;
    }
    if (pipeline == VK_NULL_HANDLE)
        return VK_NULL_HANDLE;

    const bool full = count == RLVK_MAX_PIPELINES;
    const u32 i = full ? RLVK.pipelineVictim : (u32)RLVK.pipelineCount++;
    if (full)
    {
        // Recorded draws may still reference this handle until the frame fence signals.
        // Remove only the victim from its collision chain.
        u64 oldHash = RLVK.pipelineHashes[i];
        u32 *link = &RLVK.pipelineHead[(oldHash ^ (oldHash >> 17)) % RLVK_MAX_PIPELINES];
        while (*link && *link != i + 1) link = &RLVK.pipelineNext[*link - 1];
        if (*link) *link = RLVK.pipelineNext[i];
        VkPipeline old = RLVK.pipelines[i].pipeline;
        if (RLVK.boundPipeline == old)
        {
            RLVK.boundPipeline = VK_NULL_HANDLE;
            s_pipelineFastValid = false;
        }
        rlvkDeferDestroy(VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, old);
        RLVK.pipelineVictim = (i + 1) % RLVK_MAX_PIPELINES;
    }
    RLVK.pipelines[i].key = *key;
    RLVK.pipelines[i].pipeline = pipeline;
    RLVK.pipelineHashes[i] = hash;
    rlvkIndexPipeline(i);
    if (prewarm)
        *prewarm = RLVK_PREWARM_PIPELINE_CREATED;
    return pipeline;
}

static rlvkPipelinePrewarmResult rlvkPrewarmPipeline(u32 shaderSlot, unsigned short vertexLayout,
                                                     u32 framebufferId, bool depthTest, bool depthWrite,
                                                     int blendMode, int cullFace)
{
    if (!isGpuReady || shaderSlot >= RLVK_MAX_SHADER_SLOTS || !RLVK.shaderSlots[shaderSlot].inUse ||
        !RLVK.shaderSlots[shaderSlot].vertMod || !RLVK.shaderSlots[shaderSlot].fragMod ||
        framebufferId >= RLVK_MAX_FRAMEBUFFER_SLOTS ||
        (cullFace != RL_CULL_FACE_FRONT && cullFace != RL_CULL_FACE_BACK && cullFace != RLVK_PREWARM_CULL_DISABLED) ||
        (blendMode != RLVK_PREWARM_BLEND_MIN && blendMode != RLVK_PREWARM_BLEND_DISABLED &&
         (blendMode < RL_BLEND_ALPHA || blendMode > RL_BLEND_ALPHA_PREMULTIPLY)))
        return RLVK_PREWARM_PIPELINE_SKIPPED;

    rlvkPipelineKey key = {0};
    if (framebufferId == 0)
    {
        if (!RLVK.swapchain)
            return RLVK_PREWARM_PIPELINE_SKIPPED;
        key.colorFormats[0] = RLVK.swapchainFormat;
        key.colorCount = 1;
        key.depthFormat = RLVK.depthFormat ? RLVK.depthFormat : VK_FORMAT_D32_SFLOAT;
        key.samples = (unsigned char)RLVK.msaaSamples;
    }
    else
    {
        const rlvkFramebufferSlot *fb = &RLVK.fbSlots[framebufferId];
        if (!rlvkFramebufferValid(fb))
            return RLVK_PREWARM_PIPELINE_SKIPPED;
        rlvkTextureSlot *colors[8] = {0};
        rlvkTextureSlot *depth = NULL;
        const u32 colorCount = rlvkGetFramebufferAttachments(fb, colors, &depth);
        if (!colorCount && !depth)
            return RLVK_PREWARM_PIPELINE_SKIPPED;
        for (u32 a = 0; a < colorCount; ++a)
            key.colorFormats[a] = colors[a]->format;
        const bool msaa = rlvkFramebufferUsesMsaa(fb, colorCount, depth);
        key.colorCount = (unsigned char)colorCount;
        key.depthFormat = depth ? depth->format : VK_FORMAT_UNDEFINED;
        key.samples = msaa ? fb->samples : 1u;
        key.depthResolve = msaa && depth;
    }

    key.colorWriteMask = (unsigned char)(RLVK.State.colorMask[0] | (RLVK.State.colorMask[1] << 1) |
                                         (RLVK.State.colorMask[2] << 2) | (RLVK.State.colorMask[3] << 3));
    key.shaderSlot = (unsigned short)shaderSlot;
    key.topology = 1; // triangle list
    key.vertexLayout = vertexLayout;
    key.cullMode = cullFace == RLVK_PREWARM_CULL_DISABLED ? VK_CULL_MODE_NONE :
                   (cullFace == RL_CULL_FACE_FRONT ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_BACK_BIT);
    key.polygonMode = VK_POLYGON_MODE_FILL;
    key.depthTest = depthTest;
    key.depthWrite = depthWrite;
    key.depthCompareOp = RLVK.State.depthCompareOp;
    if (blendMode == RLVK_PREWARM_BLEND_MIN)
    {
        key.blendMode = RL_BLEND_CUSTOM;
        key.blendSrcRGB = 1; // GL_ONE
        key.blendDstRGB = 0; // GL_ZERO
        key.blendEqRGB = 0x8007; // GL_MIN
    }
    else
        key.blendMode = (blendMode == RLVK_PREWARM_BLEND_DISABLED) ? RLVK_BLEND_DISABLED : (unsigned char)blendMode;

    rlvkPipelinePrewarmResult prewarm = RLVK_PREWARM_PIPELINE_SKIPPED;
    (void)rlvkGetPipeline(&key, &prewarm);
    return prewarm;
}

rlvkPipelinePrewarmResult rlvkPrewarmMeshPipeline(unsigned int shaderId, unsigned int vaoId,
                                                    unsigned int framebufferId, bool depthTest, bool depthWrite,
                                                    int blendMode, int cullFace)
{
    const u32 shaderSlot = shaderId ? shaderId : RLVK.defaultShaderSlot;
    if (shaderSlot >= RLVK_MAX_SHADER_SLOTS || vaoId == 0 || vaoId >= RLVK_MAX_VAO_SLOTS ||
        !RLVK.vertexArrays[vaoId].inUse || !rlvkMeshBufferReady(RLVK.vertexArrays[vaoId].posSlot))
        return RLVK_PREWARM_PIPELINE_SKIPPED;
    const unsigned short layout = rlvkGetMeshVertexLayout(&RLVK.vertexArrays[vaoId], &RLVK.shaderSlots[shaderSlot], 1);
    if (layout & RLVK_VLAYOUT_MESH_INSTANCED)
        return RLVK_PREWARM_PIPELINE_SKIPPED;
    return rlvkPrewarmPipeline(shaderSlot, layout, framebufferId, depthTest, depthWrite, blendMode, cullFace);
}

rlvkPipelinePrewarmResult rlvkPrewarmBatchPipeline(unsigned int shaderId, unsigned int framebufferId,
                                                     bool depthTest, bool depthWrite, int blendMode, int cullFace)
{
    const u32 shaderSlot = shaderId ? shaderId : RLVK.defaultShaderSlot;
    return rlvkPrewarmPipeline(shaderSlot, RLVK_VLAYOUT_BATCH, framebufferId, depthTest, depthWrite, blendMode, cullFace);
}

static rlvkPipelineKey rlvkCurrentPipelineKey(unsigned char topology, unsigned short vertexLayout, u32 shaderSlot)
{
    VkFormat scopeDepthFormat = RLVK.depthFormat ? RLVK.depthFormat : VK_FORMAT_D32_SFLOAT;
    bool scopeHasDepth = true;
    if (RLVK.scope.fbSlot != 0 && RLVK.scope.fbSlot < RLVK_MAX_FRAMEBUFFER_SLOTS)
    {
        rlvkFramebufferSlot *fb = &RLVK.fbSlots[RLVK.scope.fbSlot];
        if (fb->hasDepth && fb->depthTexture && fb->depthTexture < RLVK_MAX_TEXTURE_SLOTS &&
            RLVK.textureSlots[fb->depthTexture].image != VK_NULL_HANDLE)
        {
            scopeHasDepth = true;
            scopeDepthFormat = RLVK.textureSlots[fb->depthTexture].format;
        }
        else
        {
            scopeHasDepth = false;
        }
    }

    rlvkPipelineKey key = {0};
    for (u32 a = 0; a < RLVK.scope.colorCount && a < 8; a++)
        key.colorFormats[a] = RLVK.scope.colorFormats[a];
    key.depthFormat = scopeHasDepth ? scopeDepthFormat : VK_FORMAT_UNDEFINED;
    key.colorWriteMask = (unsigned char)(RLVK.State.colorMask[0] | (RLVK.State.colorMask[1] << 1) |
                                         (RLVK.State.colorMask[2] << 2) | (RLVK.State.colorMask[3] << 3));
    key.shaderSlot = (unsigned short)shaderSlot;
    key.topology = topology;
    key.vertexLayout = vertexLayout;
    key.cullMode = (unsigned char)(RLVK.State.cullEnabled ? ((RLVK.State.cullMode == RL_CULL_FACE_FRONT) ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_BACK_BIT) : VK_CULL_MODE_NONE);
    key.polygonMode = (unsigned char)((RLVK.Caps.fillModeNonSolid && RLVK.State.pointMode) ? VK_POLYGON_MODE_POINT : (RLVK.Caps.fillModeNonSolid && RLVK.State.wireMode) ? VK_POLYGON_MODE_LINE
                                                                                                                                                                         : VK_POLYGON_MODE_FILL);
    key.samples = (unsigned char)RLVK.scope.samples;
    key.depthResolve = (unsigned char)(RLVK.scope.depthResolve ? 1 : 0);
    key.colorCount = (unsigned char)RLVK.scope.colorCount;
    key.depthTest = RLVK.State.depthTest ? 1 : 0;
    key.depthWrite = RLVK.State.depthWrite ? 1 : 0;
    key.depthCompareOp = RLVK.State.depthCompareOp;
    key.blendMode = RLVK.State.colorBlendEnabled ? (unsigned char)RLVK.State.blendMode : RLVK_BLEND_DISABLED;
    if (RLVK.State.colorBlendEnabled)
    {
        if (RLVK.State.blendMode == RL_BLEND_CUSTOM)
        {
            key.blendSrcRGB = (unsigned short)RLVK.State.blendSrc;
            key.blendDstRGB = (unsigned short)RLVK.State.blendDst;
            key.blendEqRGB = (unsigned short)RLVK.State.blendEq;
        }
        else if (RLVK.State.blendMode == RL_BLEND_CUSTOM_SEPARATE)
        {
            key.blendSrcRGB = (unsigned short)RLVK.State.blendSrcRGB;
            key.blendDstRGB = (unsigned short)RLVK.State.blendDstRGB;
            key.blendEqRGB = (unsigned short)RLVK.State.blendEqRGB;
            key.blendSrcA = (unsigned short)RLVK.State.blendSrcA;
            key.blendDstA = (unsigned short)RLVK.State.blendDstA;
            key.blendEqA = (unsigned short)RLVK.State.blendEqA;
        }
    }

    return key;
}

static bool rlvkBindPipeline(VkCommandBuffer cmdBuffer, unsigned char topology, unsigned short vertexLayout, u32 shaderSlot)
{
    if (!RLVK.scopeOpen || shaderSlot >= RLVK_MAX_SHADER_SLOTS ||
        !RLVK.shaderSlots[shaderSlot].vertMod || !RLVK.shaderSlots[shaderSlot].fragMod)
        return false;
    if (s_pipelineFastValid && (RLVK.State.stateGeneration == s_lastGeneration) &&
        (shaderSlot == s_lastShaderSlot) && (vertexLayout == s_lastVertexLayout) && (topology == s_lastTopology))
    {
        if (rlvkDebugFlag("RLVK_PROFILE", &s_dbgProfile))
            s_profileOps.pipelineFast++;
        return true;
    }

    const rlvkPipelineKey key = rlvkCurrentPipelineKey(topology, vertexLayout, shaderSlot);
    VkPipeline pipeline = rlvkGetPipeline(&key, NULL);
    if (pipeline == VK_NULL_HANDLE)
        return false;

    if (pipeline != RLVK.boundPipeline)
    {
        vkCmdBindPipeline(cmdBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        RLVK.boundPipeline = pipeline;
    }

    rlvkViewportSig vpSig = {
        .vx = RLVK.State.viewportX,
        .vy = RLVK.State.viewportY,
        .vw = RLVK.State.viewportW,
        .vh = RLVK.State.viewportH,
        .scEn = RLVK.State.scissorEnabled ? 1 : 0,
        .scx = RLVK.State.scissorX,
        .scy = RLVK.State.scissorY,
        .scw = RLVK.State.scissorW,
        .sch = RLVK.State.scissorH,
        .scopeW = (int)RLVK.scope.width,
        .scopeH = (int)RLVK.scope.height,
        .flipY = RLVK.scope.flipY ? 1 : 0,
    };
    s_pipelineFastValid = true;
    s_lastGeneration = RLVK.State.stateGeneration;
    s_lastShaderSlot = shaderSlot;
    s_lastVertexLayout = vertexLayout;
    s_lastTopology = topology;

    if (s_viewportValid && (memcmp(&vpSig, &s_viewportSig, sizeof(vpSig)) == 0))
        return true;
    s_viewportSig = vpSig;
    s_viewportValid = true;

    f32 vx = (f32)RLVK.State.viewportX, vy = (f32)RLVK.State.viewportY;
    f32 vw = (f32)RLVK.State.viewportW, vh = (f32)RLVK.State.viewportH;
    if (vw <= 0.0f || vh <= 0.0f)
    {
        vw = (f32)RLVK.scope.width;
        vh = (f32)RLVK.scope.height;
    }
    if (RLVK.scope.flipY)
    {
        vkCmdSetViewport(cmdBuffer, 0, 1, &(VkViewport){vx, vy + vh, vw, -vh, 0.0f, 1.0f});
    }
    else
        vkCmdSetViewport(cmdBuffer, 0, 1, &(VkViewport){vx, vy, vw, vh, 0.0f, 1.0f});

    if (RLVK.State.scissorEnabled)
    {
        ill sx = RLVK.State.scissorX;
        ill sy = RLVK.scope.flipY ? ((ill)RLVK.scope.height - ((ill)RLVK.State.scissorY + RLVK.State.scissorH)) : RLVK.State.scissorY;
        ill scw = RLVK.State.scissorW, sch = RLVK.State.scissorH;
        if (sx < 0)
        {
            scw += sx;
            sx = 0;
        }
        if (sy < 0)
        {
            sch += sy;
            sy = 0;
        }
        if (sx + scw > (int)RLVK.scope.width)
            scw = (int)RLVK.scope.width - sx;
        if (sy + sch > (int)RLVK.scope.height)
            sch = (int)RLVK.scope.height - sy;
        if (scw < 0)
            scw = 0;
        if (sch < 0)
            sch = 0;
        vkCmdSetScissor(cmdBuffer, 0, 1, &(VkRect2D){{sx, sy}, {(u32)scw, (u32)sch}});
    }
    else
        vkCmdSetScissor(cmdBuffer, 0, 1, &(VkRect2D){{0, 0}, {RLVK.scope.width, RLVK.scope.height}});

    return true;
}

void rlvkSetDepthCompareOp(int compareOp)
{
    unsigned char op = (compareOp >= 0 && compareOp <= RLVK_DEPTH_ALWAYS) ? (unsigned char)compareOp : (unsigned char)RLVK_DEPTH_LEQUAL;
    if (RLVK.State.depthCompareOp != op)
    {
        RLVK.State.depthCompareOp = op;
        RLVK.State.stateGeneration++;
    }
}

static void rlvkFlipToSwapchain(VkCommandBuffer cmdBuffer)
{
    u32 frameIndex = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
    u32 imageIndex = RLVK.currentImageIndex;
    int w = (int)RLVK.swapchainExtent.width, h = (int)RLVK.swapchainExtent.height;

    vk.CmdPipelineBarrier2(cmdBuffer, &(VkDependencyInfo){
                                          VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                          .imageMemoryBarrierCount = 2,
                                          .pImageMemoryBarriers = (VkImageMemoryBarrier2[]){
                                              {
                                                  VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                                                  .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                                  .srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                                                  .dstStageMask = VK_PIPELINE_STAGE_2_BLIT_BIT,
                                                  .dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT,
                                                  .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                                  .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                                  .image = RLVK.interImage[frameIndex],
                                                  .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
                                              },
                                              {
                                                  VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                                                  .srcStageMask = VK_PIPELINE_STAGE_2_BLIT_BIT,
                                                  .dstStageMask = VK_PIPELINE_STAGE_2_BLIT_BIT,
                                                  .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                                  .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                                  .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                                  .image = RLVK.swapchainImages[imageIndex],
                                                  .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
                                              },
                                          },
                                      });

    vk.CmdBlitImage(cmdBuffer, RLVK.interImage[frameIndex], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    RLVK.swapchainImages[imageIndex], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                    &(VkImageBlit){
                        .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                        .srcOffsets = {{0, h, 0}, {w, 0, 1}},
                        .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                        .dstOffsets = {{0, 0, 0}, {w, h, 1}},
                    },
                    VK_FILTER_NEAREST);

    vk.CmdPipelineBarrier2(cmdBuffer, &(VkDependencyInfo){
                                          VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                          .imageMemoryBarrierCount = 1,
                                          .pImageMemoryBarriers = &(VkImageMemoryBarrier2){
                                              VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                                              .srcStageMask = VK_PIPELINE_STAGE_2_BLIT_BIT,
                                              .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                              .dstStageMask = VK_PIPELINE_STAGE_2_NONE,
                                              .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                              .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                                              .image = RLVK.swapchainImages[imageIndex],
                                              .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
                                          },
                                      });
}

// LINKAGE FIX: Xóa từ khóa static để rcore.c có thể gọi được hàm này
void rlvkFinishSwapchainImage(VkCommandBuffer cmdBuffer)
{
    u32 gpuFrame = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
    bool gpuTrace = rlvkDebugFlag("RLVK_GPU_TRACE", &s_dbgGpu) && (s_gpuPool != VK_NULL_HANDLE);
    if (gpuTrace)
        vkCmdWriteTimestamp(cmdBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s_gpuPool, gpuFrame * 3 + 1);

    rlvkFlipToSwapchain(cmdBuffer);

    if (gpuTrace)
        vkCmdWriteTimestamp(cmdBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s_gpuPool, gpuFrame * 3 + 2);
}

// LINKAGE FIX: Xóa từ khóa static
bool rlvkInitFrameRing(void)
{
    for (int i = 0; i < RLVK_FRAME_INDEX_COUNT; i++)
    {
        if (vkCreateCommandPool(RLVK.device,
                                       &(VkCommandPoolCreateInfo){
                                           VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                           .queueFamilyIndex = RLVK.graphicsFamily,
                                       },
                                       RLVK_ALLOC, &RLVK.cmdPools[i]) != VK_SUCCESS) return false;

        if (vkAllocateCommandBuffers(RLVK.device,
                                            &(VkCommandBufferAllocateInfo){
                                                VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                                .commandPool = RLVK.cmdPools[i],
                                                .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                                .commandBufferCount = 1,
                                            },
                                            &RLVK.cmdBuffers[i]) != VK_SUCCESS) return false;

        if (!RLVK.Caps.pushDescriptor && !rlvkCreateGraphicsPool(&RLVK.descPools[i]))
            return false;
    }
    return true;
}

static bool rlvkCreateMappedBuffer(VkDeviceSize size, VkBufferUsageFlags usage, rlvkBatchBackingBuffer *out)
{
    if (!size || size > UINT32_MAX || size > SIZE_MAX)
        return false;
    rlvkBatchBackingBuffer b = {0};
    VkBufferCreateInfo info = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size,
                               .usage = usage, .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    if (vkCreateBuffer(RLVK.device, &info, RLVK_ALLOC, &b.buffer) != VK_SUCCESS)
        return false;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(RLVK.device, b.buffer, &req);
    b.memory = rlvkAllocMemory(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (!b.memory || vkBindBufferMemory(RLVK.device, b.buffer, b.memory, 0) != VK_SUCCESS ||
        vkMapMemory(RLVK.device, b.memory, 0, size, 0, &b.mapped) != VK_SUCCESS)
    {
        vkDestroyBuffer(RLVK.device, b.buffer, RLVK_ALLOC);
        if (b.memory) vkFreeMemory(RLVK.device, b.memory, RLVK_ALLOC);
        return false;
    }
    b.sizeBytes = (u32)size;
    *out = b;
    return true;
}

bool rlvkCreateBatchBacking(int elements, rlvkBatchBackingBuffer *out)
{
    return elements > 0 && rlvkCreateMappedBuffer((VkDeviceSize)elements * 168u,
        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
        VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT, out);
}

void rlvkDestroyBatchBacking(rlvkBatchBackingBuffer *b)
{
    if (b->mapped) vkUnmapMemory(RLVK.device, b->memory);
    if (b->buffer) vkDestroyBuffer(RLVK.device, b->buffer, RLVK_ALLOC);
    if (b->memory) vkFreeMemory(RLVK.device, b->memory, RLVK_ALLOC);
    memset(b, 0, sizeof(*b));
}

// Grow without submitting the frame. Previously recorded draws keep the old allocation.
// A new epoch forces the next UBO snapshot to use the new buffer, even for unchanged data.
static bool rlvkReserveArena(u32 frame, VkDeviceSize bytes)
{
    rlvkBatchBackingBuffer *arena = &RLVK.arena[frame];
    if (RLVK.arenaOffset[frame] + bytes <= arena->sizeBytes)
        return true;
    const VkDeviceSize maxBytes = (UINT32_MAX / 168u) * 168u;
    VkDeviceSize target = (VkDeviceSize)arena->sizeBytes * 2;
    if (target < bytes) target = bytes;
    if (target > maxBytes) target = maxBytes;
    rlvkBatchBackingBuffer next = {0};
    if (bytes <= maxBytes && rlvkCreateBatchBacking((int)((target + 167) / 168), &next))
    {
        rlvkDeferDestroy(arena->buffer, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, arena->memory, VK_NULL_HANDLE);
        *arena = next;
        RLVK.arenaOffset[frame] = 0;
        RLVK.State.cbEpoch++;
        RLVK.lastUboShader = NULL;
        return true;
    }
    if (bytes > arena->sizeBytes) return false;
    rlvkFlushFrame();
    return RLVK.frameActive;
}

static u32 rlvkFindMemoryType(u32 typeBits, VkMemoryPropertyFlags wanted)
{
    const VkPhysicalDeviceMemoryProperties *props = &RLVK.memoryProperties;
    for (u32 i = 0; i < props->memoryTypeCount; i++)
        if ((typeBits & (1u << i)) && (props->memoryTypes[i].propertyFlags & wanted) == wanted)
            return i;
    return UINT32_MAX;
}


// LINKAGE FIX: Xóa từ khóa static
VkDeviceMemory rlvkAllocMemory(VkMemoryRequirements memReq, VkMemoryPropertyFlags props)
{
    VkMemoryPropertyFlags effectiveProps = props;
    if (effectiveProps & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
    {
        if (rlvkFindMemoryType(memReq.memoryTypeBits, effectiveProps | VK_MEMORY_PROPERTY_HOST_CACHED_BIT) != UINT32_MAX)
            effectiveProps |= VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    }

    u32 memTypeIndex = rlvkFindMemoryType(memReq.memoryTypeBits, effectiveProps);
    if (memTypeIndex == UINT32_MAX)
        memTypeIndex = rlvkFindMemoryType(memReq.memoryTypeBits, props & ~VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (memTypeIndex == UINT32_MAX)
        return VK_NULL_HANDLE;

    VkMemoryPriorityAllocateInfoEXT priorityInfo = {
        VK_STRUCTURE_TYPE_MEMORY_PRIORITY_ALLOCATE_INFO_EXT,
        .priority = (props & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) ? 1.0f : 0.5f,
    };
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkResult res = vkAllocateMemory(RLVK.device,
                                    &(VkMemoryAllocateInfo){
                                        VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                        RLVK.Caps.memoryPriority ? (void *)&priorityInfo : NULL,
                                        .allocationSize = memReq.size,
                                        .memoryTypeIndex = memTypeIndex,
                                    },
                                    RLVK_ALLOC, &memory);
    if (res != VK_SUCCESS)
    {
        TRACELOG(RL_LOG_ERROR, "VK: vkAllocateMemory(%llu bytes) => %d", (ull)memReq.size, (int)res);
        return VK_NULL_HANDLE;
    }
    if (props & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
        s_memLocalBytes += (ill)memReq.size;
    else
        s_memHostBytes += (ill)memReq.size;
    s_memAllocCount++;
    return memory;
}

// LINKAGE FIX: Xóa từ khóa static
u32 rlvkAllocTextureSlot(void)
{
    static u32 s_nextTexSlot = 1;
    if (s_nextTexSlot >= RLVK_MAX_TEXTURE_SLOTS || (!RLVK.textureSlots[1].inUse && RLVK.frameCounter == 0))
        s_nextTexSlot = 1;

    for (u32 n = 1; n < RLVK_MAX_TEXTURE_SLOTS; n++)
    {
        u32 i = s_nextTexSlot;
        s_nextTexSlot = (i + 1 < RLVK_MAX_TEXTURE_SLOTS) ? (i + 1) : 1;
        if (!RLVK.textureSlots[i].inUse)
        {
            RLVK.textureSlots[i].inUse = true;
            return i;
        }
    }
    return RLVK_INVALID_SLOT;
}

// LINKAGE FIX: Xóa từ khóa static
u32 rlvkAllocShaderSlot(void)
{
    for (u32 i = 1; i < RLVK_MAX_SHADER_SLOTS; i++)
        if (!RLVK.shaderSlots[i].inUse)
        {
            RLVK.shaderSlots[i].inUse = true;
            return i;
        }
    return RLVK_INVALID_SLOT;
}

// LINKAGE FIX: Xóa từ khóa static
u32 rlvkAllocFramebufferSlot(void)
{
    for (u32 i = 1; i < RLVK_MAX_FRAMEBUFFER_SLOTS; i++)
        if (!RLVK.fbSlots[i].inUse)
        {
            RLVK.fbSlots[i].inUse = true;
            return i;
        }
    return RLVK_INVALID_SLOT;
}

// LINKAGE FIX: Xóa từ khóa static
u32 rlvkAllocBufferSlot(void)
{
    static u32 s_nextFreshBufSlot = 1;
    if (s_nextFreshBufSlot >= RLVK_MAX_BUFFER_SLOTS || (!RLVK.bufferSlots[1].inUse && RLVK.frameCounter == 0))
        s_nextFreshBufSlot = 1;

    for (u32 n = 1; n < RLVK_MAX_BUFFER_SLOTS; n++)
    {
        u32 i = s_nextFreshBufSlot;
        s_nextFreshBufSlot = (i + 1 < RLVK_MAX_BUFFER_SLOTS) ? (i + 1) : 1;
        if (!RLVK.bufferSlots[i].inUse && (RLVK.bufferSlots[i].buffer == VK_NULL_HANDLE))
        {
            RLVK.bufferSlots[i].inUse = true;
            return i;
        }
    }
    for (u32 i = 1; i < RLVK_MAX_BUFFER_SLOTS; i++)
        if (!RLVK.bufferSlots[i].inUse)
        {
            RLVK.bufferSlots[i].inUse = true;
            return i;
        }
    return RLVK_INVALID_SLOT;
}