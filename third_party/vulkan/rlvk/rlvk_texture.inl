//----------------------------------------------------------------------------------
// rlvk.h implementation fragment: Host<->image staging transfer, textures, framebuffers (FBO)
//
// Part of the rlvk single-header backend. NOT a standalone header - it is textually
// included by rlvk.h inside the ONE RLVK_IMPLEMENTATION translation unit. No include
// guard: order is fixed by the #include chain in rlvk.h. Do not #include directly.
//----------------------------------------------------------------------------------

//----------------------------------------------------------------------------------
// Host <-> image transfer (Vulkan 1.1 baseline)
//----------------------------------------------------------------------------------

static VkCommandBuffer rlvkOneShotBegin(VkCommandPool *outPool)
{
    rlvkComputeBatchFlush();
    if (RLVK.frameFailed) return VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE;
    if (vkCreateCommandPool(RLVK.device,
                            &(VkCommandPoolCreateInfo){
                                VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
                                .queueFamilyIndex = RLVK.graphicsFamily,
                            },
                            RLVK_ALLOC, &pool) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    VkCommandBuffer cmdBuffer = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(RLVK.device,
                             &(VkCommandBufferAllocateInfo){
                                 VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                 .commandPool = pool,
                                 .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                 .commandBufferCount = 1,
                             },
                             &cmdBuffer) != VK_SUCCESS)
    {
        vkDestroyCommandPool(RLVK.device, pool, RLVK_ALLOC);
        return VK_NULL_HANDLE;
    }
    if (vk.BeginCommandBuffer(cmdBuffer, &(VkCommandBufferBeginInfo){
                                         VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                         .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT}) != VK_SUCCESS)
    {
        vkDestroyCommandPool(RLVK.device, pool, RLVK_ALLOC);
        return VK_NULL_HANDLE;
    }
    *outPool = pool;
    return cmdBuffer;
}

static bool rlvkOneShotEnd(VkCommandPool pool, VkCommandBuffer cmdBuffer)
{
    VkResult result = vk.EndCommandBuffer(cmdBuffer);
    if (result == VK_SUCCESS) result = vk.QueueSubmit2(RLVK.graphicsQueue, 1, &(VkSubmitInfo2){
                                               VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
                                               .commandBufferInfoCount = 1,
                                               .pCommandBufferInfos = &(VkCommandBufferSubmitInfo){VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = cmdBuffer},
                                           },
                    VK_NULL_HANDLE);

    bool profile = rlvkDebugFlag("RLVK_PROFILE", &s_dbgProfile);
    f64 profileTime = profile ? rlvkProfileNow() : 0;
    if (result == VK_SUCCESS) result = vkQueueWaitIdle(RLVK.graphicsQueue);
    if (profile)
        s_profileEndIdleMs += rlvkProfileNow() - profileTime;
    vkDestroyCommandPool(RLVK.device, pool, RLVK_ALLOC);
    if (result != VK_SUCCESS) rlvkStopFrame("one-shot submission");
    return result == VK_SUCCESS;
}

// Invalidate cached descriptor shadow entries referencing a dying view or sampler
static void rlvkInvalidateDescriptorShadow(VkImageView dyingView, VkSampler dyingSampler)
{
    bool touched = false;
    for (u32 b = 0; b < RLVK_MAX_TEXTURE_UNITS; b++)
    {
        if (dyingView && RLVK.pushedView[b] == dyingView)
        {
            RLVK.pushedView[b] = VK_NULL_HANDLE;
            touched = true;
        }
        if (dyingSampler && RLVK.pushedSampler[b] == dyingSampler)
        {
            RLVK.pushedSampler[b] = VK_NULL_HANDLE;
            touched = true;
        }
    }
    if (touched)
        RLVK.set0Dirty = true;
    s_bindingValid = false;
}

// Record oldLayout -> newLayout for the given mip/layer ranges into cmdBuffer
static void rlvkCmdTransitionImage(VkCommandBuffer cmdBuffer, VkImage image, VkImageAspectFlags aspect,
                                   u32 baseMip, u32 mipCount, u32 baseLayer, u32 layerCount, VkImageLayout oldLayout, VkImageLayout newLayout)
{
    vk.CmdPipelineBarrier2(cmdBuffer, &(VkDependencyInfo){
                                          VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                          .imageMemoryBarrierCount = 1,
                                          .pImageMemoryBarriers = &(VkImageMemoryBarrier2){
                                              VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                                              .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                                              .srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_MEMORY_READ_BIT,
                                              .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                                              .dstAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_MEMORY_READ_BIT,
                                              .oldLayout = oldLayout,
                                              .newLayout = newLayout,
                                              .image = image,
                                              .subresourceRange = {aspect, baseMip, mipCount, baseLayer, layerCount},
                                          },
                                      });
}

static bool rlvkStagingReadImage(VkImage image, VkImageAspectFlags aspect, u32 width, u32 height,
                                 VkImageLayout layout, void *out, VkDeviceSize bytes)
{
    if (!image || !out || !bytes || layout == VK_IMAGE_LAYOUT_UNDEFINED) return false;
    rlvkBatchBackingBuffer staging = {0};
    if (!rlvkCreateMappedBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, &staging)) return false;
    VkCommandPool pool;
    VkCommandBuffer cmd = rlvkOneShotBegin(&pool);
    bool ok = false;
    if (cmd)
    {
        rlvkCmdTransitionImage(cmd, image, aspect, 0, 1, 0, 1, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy copy = {.imageSubresource = {aspect, 0, 0, 1}, .imageExtent = {width,height,1}};
        vk.CmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, staging.buffer, 1, &copy);
        rlvkCmdTransitionImage(cmd, image, aspect, 0, 1, 0, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, layout);
        VkMemoryBarrier host = {VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                             0, 1, &host, 0, NULL, 0, NULL);
        ok = rlvkOneShotEnd(pool, cmd);
        if (ok) memcpy(out, staging.mapped, (size_t)bytes);
    }
    rlvkDestroyBatchBacking(&staging);
    return ok;
}

static u32 rlvkCreateVBO(const void *data, int size, bool isIndex, bool dynamic)
{
    if (!isGpuReady || size <= 0)
        return RLVK_INVALID_SLOT;

    if (dynamic)
        for (u32 i = 1; i < RLVK_MAX_BUFFER_SLOTS; i++)
        {
            rlvkBufferSlot *p = &RLVK.bufferSlots[i];
            if (p->inUse || (p->buffer == VK_NULL_HANDLE) || (p->mapped == NULL))
                continue;
            if ((p->isIndex != isIndex) || (p->capacityBytes < (u32)size) || (p->capacityBytes > 4ull * (u32)size))
                continue;
            if (p->freedFrame + RLVK_FRAME_INDEX_COUNT > RLVK.frameCounter)
                continue;
            // Frame age alone is not a fence, particularly before the next acquire.
            VkFence owner = RLVK.frameFences[p->freedFrame % RLVK_FRAME_INDEX_COUNT];
            if (owner && vkGetFenceStatus(RLVK.device, owner) != VK_SUCCESS) continue;
            p->sizeBytes = (u32)size;
            p->inUse = true;
            s_vboReuseCount++;
            if (data)
                memcpy(p->mapped, data, (size_t)size);
            return i;
        }

    u32 slot = rlvkAllocBufferSlot();
    if (slot == RLVK_INVALID_SLOT)
        return RLVK_INVALID_SLOT;
    rlvkBufferSlot *b = &RLVK.bufferSlots[slot];
    if (b->buffer != VK_NULL_HANDLE)
    {
        if (b->mapped && b->memory)
            vkUnmapMemory(RLVK.device, b->memory);
        rlvkDeferDestroy(b->buffer, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, b->memory, VK_NULL_HANDLE);
    }
    s_vboCreateCount++;
    *b = (rlvkBufferSlot){.inUse = true, .sizeBytes = (u32)size, .capacityBytes = (u32)size};
    b->isIndex = isIndex;
    b->indirect = false;
    VkBufferUsageFlags usage =
        (isIndex ? VK_BUFFER_USAGE_INDEX_BUFFER_BIT
                 : (VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT));

    usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (vkCreateBuffer(RLVK.device,
                      &(VkBufferCreateInfo){VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                          .size = (VkDeviceSize)size, .usage = usage, .sharingMode = VK_SHARING_MODE_EXCLUSIVE},
                      RLVK_ALLOC, &b->buffer) != VK_SUCCESS) goto fail;
    VkMemoryRequirements memReq;
    vkGetBufferMemoryRequirements(RLVK.device, b->buffer, &memReq);
    VkMemoryPropertyFlags properties = dynamic ? (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
                                                : rlvkInitialBufferProperties(memReq, data);
    b->memory = rlvkAllocMemory(memReq, properties);
    if (!b->memory || vkBindBufferMemory(RLVK.device, b->buffer, b->memory, 0) != VK_SUCCESS) goto fail;
    if (dynamic)
    {
        if (vkMapMemory(RLVK.device, b->memory, 0, (VkDeviceSize)size, 0, &b->mapped) != VK_SUCCESS) goto fail;
        if (data)
            memcpy(b->mapped, data, (size_t)size);
    }
    else
    {
        b->mapped = NULL;
        if (data)
            rlvkInitializeBuffer(b->buffer, b->memory, properties, data, (u32)size);
    }
    return slot;
fail:
    if (b->buffer) vkDestroyBuffer(RLVK.device, b->buffer, RLVK_ALLOC);
    if (b->memory) vkFreeMemory(RLVK.device, b->memory, RLVK_ALLOC);
    *b = (rlvkBufferSlot){0};
    return 0;
}

// Load vertex array object (VAO)
unsigned int rlLoadVertexArray(void)
{
    if (!isGpuReady)
        return 0;
    for (u32 i = 1; i < RLVK_MAX_VAO_SLOTS; i++)
    {
        if (!RLVK.vertexArrays[i].inUse)
        {
            memset(&RLVK.vertexArrays[i], 0, sizeof(rlvkVertexArray));
            RLVK.vertexArrays[i].inUse = true;
            RLVK.State.currentVAO = i;
            return i;
        }
    }
    return 0;
}

// Load a new attributes buffer
unsigned int rlLoadVertexBuffer(const void *data, int size, bool dynamic)
{
    u32 slot = rlvkCreateVBO(data, size, false, dynamic);
    if (slot == RLVK_INVALID_SLOT)
        return 0;
    RLVK.State.currentVBO = slot;
    return slot;
}

// Load a new attributes element buffer
unsigned int rlLoadVertexBufferElement(const void *data, int size, bool dynamic)
{
    u32 slot = rlvkCreateVBO(data, size, true, dynamic);
    if (slot == RLVK_INVALID_SLOT)
        return 0;
    rlEnableVertexBufferElement(slot);
    return slot;
}

// Update vertex buffer with new data
void rlUpdateVertexBuffer(unsigned int id, const void *d, int s, int o)
{
    if (!id || id >= RLVK_MAX_BUFFER_SLOTS || !d || s <= 0 || o < 0)
        return;
    rlvkBufferSlot *b = &RLVK.bufferSlots[id];
    if (!b->inUse || !b->buffer || (u32)o > b->sizeBytes || (u32)s > b->sizeBytes - (u32)o)
        return;
    // Updating a mapped buffer after recording a draw would also change the
    // earlier draw. Stage the update in queue order, including dynamic buffers.
    rlvkUploadBuffer(b->buffer, (u32)o, d, (u32)s, true);
}

// Update vertex buffer elements with new data
void rlUpdateVertexBufferElements(unsigned int id, const void *d, int s, int o) { rlUpdateVertexBuffer(id, d, s, o); }

void rlUnloadVertexArray(unsigned int id)
{
    if (id && id < RLVK_MAX_VAO_SLOTS)
    {
        RLVK.vertexArrays[id].inUse = false;
        if (RLVK.State.currentVAO == id)
            RLVK.State.currentVAO = 0;
        s_bindingValid = false;
    }
}

// Unload vertex buffer (VBO)
void rlUnloadVertexBuffer(unsigned int id)
{
    if (id && id < RLVK_MAX_BUFFER_SLOTS)
    {
        rlvkBufferSlot *b = &RLVK.bufferSlots[id];
        if (!b->inUse || id == RLVK.dummyAttribSlot) return;
        rlvkDetachBufferFromVaos(id);
        if (RLVK.quadVbo == id) RLVK.quadVbo = 0;
        for (u32 i = 0; i < RLVK_COMP_SSBO_COUNT; i++)
            if (RLVK.computeSSBO[i] == id)
            {
                RLVK.computeSSBO[i] = 0;
                RLVK.pushedSsbo[i] = UINT32_MAX;
                RLVK.set0Dirty = true;
            }
        b->inUse = false;
        b->freedFrame = RLVK.frameCounter;
        s_bindingValid = false;

        // Static DEVICE_LOCAL buffers are not reused by the dynamic pool: queue for destruction
        if (b->mapped == NULL && b->buffer != VK_NULL_HANDLE)
        {
            rlvkDeferDestroy(b->buffer, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, b->memory, VK_NULL_HANDLE);
            b->buffer = VK_NULL_HANDLE;
            b->memory = VK_NULL_HANDLE;
            b->sizeBytes = 0;
        }
    }
}

// Set vertex attribute
void rlSetVertexAttribute(unsigned int idx, int compCount, int type, bool norm, int stride, int offset)
{
    (void)compCount;
    (void)type;
    (void)norm;
    (void)stride;
    u32 vao = RLVK.State.currentVAO;
    if (!vao || vao >= RLVK_MAX_VAO_SLOTS)
        return;
    rlvkVertexArray *a = &RLVK.vertexArrays[vao];
    u32 vbo = (RLVK.State.currentVBO < RLVK_MAX_BUFFER_SLOTS) ? RLVK.State.currentVBO : 0;

    if (vbo && (offset < 0 || !RLVK.bufferSlots[vbo].inUse || RLVK.bufferSlots[vbo].isIndex ||
                (u32)offset >= RLVK.bufferSlots[vbo].sizeBytes)) return;
    rlvkMarkVaoOwner(vbo, vao);
    switch (idx)
    {
    case 0:
        a->posSlot = vbo;
        a->posOffset = (u32)offset;
        break;
    case 1:
        a->uvSlot = vbo;
        a->uvOffset = (u32)offset;
        break;
    case 2:
        a->normalSlot = vbo;
        a->normalOffset = (u32)offset;
        break;
    case 3:
        a->colorSlot = vbo;
        a->colorOffset = (u32)offset;
        break;
    case 4:
        a->tangentSlot = vbo;
        a->tangentOffset = (u32)offset;
        break;
    case 5:
        a->uv2Slot = vbo;
        a->uv2Offset = (u32)offset;
        break;
    case 7:
        a->boneIdSlot = vbo;
        a->boneIdOffset = (u32)offset;
        if (rlvkDebugFlag("RLVK_DEBUG_VAO", &s_dbgVao))
            TRACELOG(RL_LOG_WARNING, "VKDBG vao=%u boneIds vbo=%u", vao, vbo);
        break;
    case 8:
        a->boneWtSlot = vbo;
        a->boneWtOffset = (u32)offset;
        if (rlvkDebugFlag("RLVK_DEBUG_VAO", &s_dbgVao))
            TRACELOG(RL_LOG_WARNING, "VKDBG vao=%u boneWts vbo=%u", vao, vbo);
        break;
    case 9:
        if (offset == 0)
        {
            a->instSlot = vbo;
            a->instOffset = 0;
        }
        break;
    default:
        break;
    }
}

void rlSetVertexAttributeDivisor(unsigned int idx, int d)
{
    (void)idx;
    (void)d;
}
void rlSetVertexAttributeDefault(int loc, const void *v, int t, int c)
{
    (void)loc;
    (void)v;
    (void)t;
    (void)c;
}

static bool rlvkMeshBufferReady(u32 slot)
{
    return slot && slot < RLVK_MAX_BUFFER_SLOTS && RLVK.bufferSlots[slot].inUse && RLVK.bufferSlots[slot].buffer != VK_NULL_HANDLE;
}

static unsigned short rlvkGetMeshVertexLayout(const rlvkVertexArray *vao, const rlvkShaderSlot *shader, int instances)
{
    unsigned short layout = RLVK_VLAYOUT_MESH;
    if (rlvkMeshBufferReady(vao->uvSlot))
        layout |= RLVK_VLAYOUT_MESH_UV;
    if (rlvkMeshBufferReady(vao->normalSlot))
        layout |= RLVK_VLAYOUT_MESH_NORMAL;
    if (rlvkMeshBufferReady(vao->colorSlot))
        layout |= RLVK_VLAYOUT_MESH_COLOR;

    if (instances >= 1 && rlvkMeshBufferReady(vao->instSlot) && shader->attribLocs[RLVK_ATTRIB_INSTANCE_TX] >= 0)
        layout |= RLVK_VLAYOUT_MESH_INSTANCED;
    if (shader->attribLocs[RLVK_ATTRIB_BONEIDS] >= 0 && shader->attribLocs[RLVK_ATTRIB_BONEWEIGHTS] >= 0)
    {
        const bool realBones = rlvkMeshBufferReady(vao->boneIdSlot) && rlvkMeshBufferReady(vao->boneWtSlot);
        layout |= (realBones ? RLVK_VLAYOUT_MESH_BONES : RLVK_VLAYOUT_MESH_BONES_DUMMY);
    }
    if (rlvkMeshBufferReady(vao->uv2Slot) && shader->attribLocs[RLVK_ATTRIB_TEXCOORD2] >= 0)
        layout |= RLVK_VLAYOUT_MESH_UV2;
    if (rlvkMeshBufferReady(vao->tangentSlot) && shader->attribLocs[RLVK_ATTRIB_TANGENT] >= 0)
        layout |= RLVK_VLAYOUT_MESH_TANGENT;
    return layout;
}

// Record a mesh draw (DrawMesh path, direct or indirect)
static void rlvkDrawMeshInternal(int offset, int count, bool indexed, int instances, u32 indirectSsboId, u32 indirectOffsetBytes, u32 commandCount)
{
    if (!isGpuReady || offset < 0 || instances <= 0 || (indirectSsboId == 0 && count <= 0))
        return;
    if (indirectSsboId != 0 && (indirectSsboId >= RLVK_MAX_BUFFER_SLOTS || RLVK.bufferSlots[indirectSsboId].buffer == VK_NULL_HANDLE))
        return;
    u32 vao = RLVK.State.currentVAO;
    if (!vao || vao >= RLVK_MAX_VAO_SLOTS || !RLVK.vertexArrays[vao].inUse)
        return;
    rlvkVertexArray *a = &RLVK.vertexArrays[vao];
    if (!rlvkMeshBufferReady(a->posSlot) || a->posOffset >= RLVK.bufferSlots[a->posSlot].sizeBytes)
        return;
    if (indexed)
    {
        if (!rlvkMeshBufferReady(a->indexSlot) || !RLVK.bufferSlots[a->indexSlot].isIndex) return;
        if (!indirectSsboId && (u64)offset + count > RLVK.bufferSlots[a->indexSlot].sizeBytes / 2u) return;
    }
    else if ((u64)offset + count > (RLVK.bufferSlots[a->posSlot].sizeBytes - a->posOffset) / (3*sizeof(f32)))
        return;

    rlvkBeginFrame();
    if (!RLVK.frameActive)
        return;
    u32 frameIndex = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
    VkCommandBuffer cmdBuffer = RLVK.cmdBuffers[frameIndex];

    VkBuffer dummy = RLVK.bufferSlots[RLVK.dummyAttribSlot].buffer;

    rlvkShaderSlot *shader = &RLVK.shaderSlots[RLVK.State.activeShaderSlot];

    if (shader->usesUbo && RLVK.frameActive)
    {
        VkDeviceSize need = 0;
        if (shader->vsBlockSize)
            need += ((VkDeviceSize)shader->vsBlockSize + 255) & ~(VkDeviceSize)255;
        if (shader->fsBlockSize)
            need += ((VkDeviceSize)shader->fsBlockSize + 255) & ~(VkDeviceSize)255;
        if (need)
        {
            need += 256;
            if (!rlvkReserveArena(frameIndex, need)) return;
        }
    }

    const unsigned short vertexLayout = rlvkGetMeshVertexLayout(a, shader, instances);
    const bool hasUV = (vertexLayout & RLVK_VLAYOUT_MESH_UV) != 0;
    const bool hasNormal = (vertexLayout & RLVK_VLAYOUT_MESH_NORMAL) != 0;
    const bool hasColor = (vertexLayout & RLVK_VLAYOUT_MESH_COLOR) != 0;
    const bool wantInst = (vertexLayout & RLVK_VLAYOUT_MESH_INSTANCED) != 0;
    const bool realBones = (vertexLayout & RLVK_VLAYOUT_MESH_BONES) != 0;
    const bool wantBones = realBones || (vertexLayout & RLVK_VLAYOUT_MESH_BONES_DUMMY) != 0;
    const bool wantUV2 = (vertexLayout & RLVK_VLAYOUT_MESH_UV2) != 0;
    const bool wantTan = (vertexLayout & RLVK_VLAYOUT_MESH_TANGENT) != 0;

    int rlvkTexSlot = RLVK.State.activeTextureSlots[0] ? (int)RLVK.State.activeTextureSlots[0] : (int)RLVK.State.currentTextureSlot;
    rlvkBindingSig bsig = {
        .shaderSlot = (int)RLVK.State.activeShaderSlot,
        .texSlot = rlvkTexSlot,
        .posSlot = (int)a->posSlot,
        .uvSlot = (int)a->uvSlot,
        .normalSlot = (int)a->normalSlot,
        .colorSlot = (int)a->colorSlot,
        .uv2Slot = (int)a->uv2Slot,
        .tangentSlot = (int)a->tangentSlot,
        .boneIdSlot = (int)a->boneIdSlot,
        .boneWtSlot = (int)a->boneWtSlot,
        .posOff = (ull)a->posOffset,
        .uvOff = (ull)a->uvOffset,
        .normalOff = (ull)a->normalOffset,
        .colorOff = (ull)a->colorOffset,
        .uv2Off = (ull)a->uv2Offset,
        .tangentOff = (ull)a->tangentOffset,
        .boneIdOff = (ull)a->boneIdOffset,
        .boneWtOff = (ull)a->boneWtOffset,
        .instSlot = wantInst ? (int)a->instSlot : 0,
        .indexSlot = indexed ? (int)a->indexSlot : 0,
        .instOff = wantInst ? (ull)a->instOffset : 0,
    };
    bool sameBinding = (s_bindingValid && (memcmp(&bsig, &s_bindingSig, sizeof(bsig)) == 0));
    if (!sameBinding)
    {
        s_bindingSig = bsig;
        s_bindingValid = true;
    }

    rlvkEnsureScopeOpen();
    if (!rlvkBindPipeline(cmdBuffer, 1, vertexLayout, RLVK.State.activeShaderSlot))
    {
        s_bindingValid = false;
        return;
    }

    if (!sameBinding)
        vkCmdBindVertexBuffers(cmdBuffer, 0, 4,
                               (VkBuffer[]){
                                   RLVK.bufferSlots[a->posSlot].buffer,
                                   hasUV ? RLVK.bufferSlots[a->uvSlot].buffer : dummy,
                                   hasNormal ? RLVK.bufferSlots[a->normalSlot].buffer : dummy,
                                   hasColor ? RLVK.bufferSlots[a->colorSlot].buffer : dummy,
                               },
                               (VkDeviceSize[]){
                                   a->posOffset,
                                   hasUV ? a->uvOffset : 0,
                                   hasNormal ? a->normalOffset : 12,
                                   hasColor ? a->colorOffset : 8,
                               });

    if (shader->usesUbo)
    {
        rlvkBindShaderUbos(cmdBuffer, shader);
        rlvkBindShaderSsbos(cmdBuffer, shader);
        if (!sameBinding)
            rlvkBindShaderSamplers(cmdBuffer, shader, true);
    }
    else
    {
        rlvkPushConstants pc;
        Matrix m = RLVK.State.meshMVP;
        pc.mvp[0] = m.m0;
        pc.mvp[1] = m.m1;
        pc.mvp[2] = m.m2;
        pc.mvp[3] = m.m3;
        pc.mvp[4] = m.m4;
        pc.mvp[5] = m.m5;
        pc.mvp[6] = m.m6;
        pc.mvp[7] = m.m7;
        pc.mvp[8] = m.m8;
        pc.mvp[9] = m.m9;
        pc.mvp[10] = m.m10;
        pc.mvp[11] = m.m11;
        pc.mvp[12] = m.m12;
        pc.mvp[13] = m.m13;
        pc.mvp[14] = m.m14;
        pc.mvp[15] = m.m15;
        memcpy(pc.colDiffuse, RLVK.State.meshColDiffuse, sizeof(f32) * 4);
        rlvkPushDefaultConstants(cmdBuffer, &pc);
        if (!sameBinding)
            rlvkPushTexture(cmdBuffer, 0, (u32)rlvkTexSlot);
    }

    if (!sameBinding && (wantUV2 || wantTan || wantBones || wantInst))
    {
        VkBuffer extraBufs[5];
        VkDeviceSize extraOffs[5];
        u32 extraCount = 0;
        if (wantUV2)
        {
            extraBufs[extraCount] = RLVK.bufferSlots[a->uv2Slot].buffer;
            extraOffs[extraCount] = a->uv2Offset;
            extraCount++;
        }
        if (wantTan)
        {
            extraBufs[extraCount] = RLVK.bufferSlots[a->tangentSlot].buffer;
            extraOffs[extraCount] = a->tangentOffset;
            extraCount++;
        }
        if (wantBones)
        {
            if (rlvkDebugFlag("RLVK_DEBUG_VAO", &s_dbgVao))
                TRACELOG(RL_LOG_WARNING, "VKDBG draw vao=%u realBones=%d idSlot=%u wtSlot=%u", RLVK.State.currentVAO, (int)realBones, a->boneIdSlot, a->boneWtSlot);
            extraBufs[extraCount] = realBones ? RLVK.bufferSlots[a->boneIdSlot].buffer : dummy;
            extraOffs[extraCount] = realBones ? (VkDeviceSize)a->boneIdOffset : 24;
            extraCount++;
            extraBufs[extraCount] = realBones ? RLVK.bufferSlots[a->boneWtSlot].buffer : dummy;
            extraOffs[extraCount] = realBones ? (VkDeviceSize)a->boneWtOffset : 28;
            extraCount++;
        }
        if (wantInst)
        {
            extraBufs[extraCount] = RLVK.bufferSlots[a->instSlot].buffer;
            extraOffs[extraCount] = a->instOffset;
            extraCount++;
        }
        vkCmdBindVertexBuffers(cmdBuffer, 4, extraCount, extraBufs, extraOffs);
    }

    if (!sameBinding)
        rlvkBindDummyAttribBuffers(cmdBuffer, vertexLayout, shader);

    if (!rlvkFlushSet0(cmdBuffer)) { s_bindingValid = false; return; }
    rlvkProfileDraw();
    if (indexed && a->indexSlot && a->indexSlot < RLVK_MAX_BUFFER_SLOTS && RLVK.bufferSlots[a->indexSlot].buffer != VK_NULL_HANDLE)
    {
        if (!sameBinding)
            vkCmdBindIndexBuffer(cmdBuffer, RLVK.bufferSlots[a->indexSlot].buffer, 0, VK_INDEX_TYPE_UINT16);
        if (indirectSsboId != 0)
        {
            const u32 stride = sizeof(VkDrawIndexedIndirectCommand);
            u32 limit = RLVK.Caps.indirectLimit ? RLVK.Caps.indirectLimit : 1;
            while (commandCount)
            {
                u32 chunk = commandCount < limit ? commandCount : limit;
                vk.CmdDrawIndexedIndirect(cmdBuffer, RLVK.bufferSlots[indirectSsboId].buffer,
                                          (VkDeviceSize)indirectOffsetBytes, chunk, stride);
                rlvkPassDraw(0, 0, 0, true);
                if (rlvkDebugFlag("RLVK_PROFILE", &s_dbgProfile))
                {
                    s_profileOps.indirectCalls++;
                    s_profileOps.indirectCommands += chunk;
                }
                indirectOffsetBytes += chunk * stride;
                commandCount -= chunk;
            }
        }
        else
        {
            vk.CmdDrawIndexed(cmdBuffer, count, (instances > 0) ? instances : 1, offset, 0, 0);
            rlvkPassDraw(count, count / 3, (instances > 0) ? instances : 1, false);
        }
    }
    else if (indirectSsboId == 0)
    {
        vk.CmdDraw(cmdBuffer, count, (instances > 0) ? instances : 1, offset, 0);
        rlvkPassDraw(count, count / 3, (instances > 0) ? instances : 1, false);
    }
}

static void rlvkDrawMesh(int offset, int count, bool indexed, int instances)
{
    rlvkDrawMeshInternal(offset, count, indexed, instances, 0, 0, 0);
}

void rlvkDrawVertexArrayElementsIndirect(unsigned int indirectSsboId, unsigned int offsetBytes)
{
    rlvkDrawVertexArrayElementsIndirectBatch(indirectSsboId, offsetBytes, 1);
}

void rlvkDrawVertexArrayElementsIndirectBatch(unsigned int id, unsigned int offset, unsigned int commands)
{
    if (!id || id >= RLVK_MAX_BUFFER_SLOTS || !commands || (offset & 3u))
        return;
    const rlvkBufferSlot *buffer = &RLVK.bufferSlots[id];
    if (!buffer->inUse || !buffer->indirect || offset > buffer->sizeBytes ||
        commands > (buffer->sizeBytes - offset) / sizeof(VkDrawIndexedIndirectCommand))
        return;
    rlvkDrawMeshInternal(0, 0, true, 1, id, offset, commands);
}

void rlDrawVertexArray(int offset, int count) { rlvkDrawMesh(offset, count, false, 1); }
void rlDrawVertexArrayElements(int offset, int count, const void *b)
{
    (void)b;
    rlvkDrawMesh(offset, count, true, 1);
}
void rlDrawVertexArrayInstanced(int offset, int count, int instances) { rlvkDrawMesh(offset, count, false, instances); }
void rlDrawVertexArrayElementsInstanced(int offset, int count, const void *b, int instances)
{
    (void)b;
    rlvkDrawMesh(offset, count, true, instances);
}

//-----------------------------------------------------------------------------------------
// Textures data management
//-----------------------------------------------------------------------------------------

static int rlvkMaxLevels(int w, int h, int d)
{
    int n = 1;
    for (int dim = w | h | d; dim > 1; dim >>= 1) n++;
    return n;
}

// Convert directly into staging memory. Byte copies also handle unaligned source data.
static void rlvkPackPixels(unsigned char *dst, const unsigned char *src, size_t bytes, int format, int storage)
{
    if (format == storage)
    {
        memcpy(dst, src, bytes);
        return;
    }
    if (format == RL_PIXELFORMAT_UNCOMPRESSED_GRAYSCALE || format == RL_PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA)
    {
        const bool alpha = format == RL_PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA;
        for (size_t i = 0; i < bytes; i += 4)
        {
            dst[i] = dst[i+1] = dst[i+2] = *src++;
            dst[i+3] = alpha ? *src++ : 255;
        }
        return;
    }
    const unsigned char full = 255;
    const unsigned short halfOne = 0x3c00;
    const float one = 1.0f;
    const size_t channel = storage == RL_PIXELFORMAT_UNCOMPRESSED_R32G32B32A32 ? 4 :
                           storage == RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16 ? 2 : 1;
    const void *alpha = channel == 4 ? (const void *)&one : channel == 2 ? (const void *)&halfOne : &full;
    for (size_t i = 0; i < bytes; i += channel * 4)
    {
        memcpy(dst+i, src, channel*3);
        memcpy(dst+i+channel*3, alpha, channel);
        src += channel*3;
    }
}

// One copy command for a tightly packed chain. Each level contains all its faces.
// Existing images are updated in command order, preserving previously recorded reads.
static bool rlvkWriteImage(rlvkTextureSlot *t, int x, int y, int w, int h, int first, int levels,
                           int layers, int format, const void *data)
{
    const int storage = rlvkGetVkTextureFormat(format) == t->format ? format : rlvkStorageFormat(format);
    if (rlvkGetVkTextureFormat(storage) != t->format || levels < 1 || levels > 32) return false;
    const VkImageAspectFlags aspect = t->isDepthFormat ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    const VkImageLayout final = t->isDepthFormat && RLVK.Caps.noSampledDepth ?
        VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkBufferImageCopy copies[32];
    VkDeviceSize bytes = 0;
    if (data)
    {
        for (int m = 0; m < levels; m++)
        {
            int size = rlvkGetPixelDataSize(w,h,storage);
            if (!size) return false;
            bytes = ((bytes + 47) / 48) * 48; // multiple of 4 and every supported texel/block size
            copies[m] = (VkBufferImageCopy){.bufferOffset = bytes,
                .imageSubresource = {aspect, (u32)(first+m), 0, (u32)layers},
                .imageOffset = {x,y,0}, .imageExtent = {(u32)w,(u32)h,1}};
            bytes += (VkDeviceSize)size * layers;
            if (bytes > UINT32_MAX) return false;
            w = w > 1 ? w/2 : 1;
            h = h > 1 ? h/2 : 1;
        }
    }
    const u32 fi = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
    rlvkBatchBackingBuffer temp = {0}, *buf = &temp;
    VkDeviceSize base = 0;
    VkCommandBuffer cmd;
    VkCommandPool pool = VK_NULL_HANDLE;
    u32 fb = 0;
    if (RLVK.frameActive)
    {
        if (bytes)
        {
            if (!rlvkReserveArena(fi, bytes + 47)) return false;
            base = ((RLVK.arenaOffset[fi]+47)/48)*48;
            buf = &RLVK.arena[fi];
            RLVK.arenaOffset[fi] = base + bytes;
        }
        fb = RLVK.scope.fbSlot;
        if (fb) rlDisableFramebuffer();
        cmd = RLVK.cmdBuffers[fi];
        rlvkCloseScopeIfOpen(cmd);
    }
    else
    {
        if (bytes && !rlvkCreateMappedBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, buf)) return false;
        cmd = rlvkOneShotBegin(&pool);
        if (!cmd) { rlvkDestroyBatchBacking(&temp); return false; }
    }
    VkImageLayout old = t->currentLayout;
    // Layout is tracked once per image. Bring untouched subresources into
    // the same layout when updating only a mip or layer after compute use.
    if (old != final && (levels != t->mipCount || layers != t->arrayLayers))
    {
        rlvkCmdTransitionImage(cmd, t->image, aspect, 0, t->mipCount, 0, t->arrayLayers, old, final);
        old = final;
    }
    if (data)
    {
        const unsigned char *src = data;
        for (int m = 0; m < levels; m++)
        {
            w = (int)copies[m].imageExtent.width;
            h = (int)copies[m].imageExtent.height;
            copies[m].bufferOffset += base;
            rlvkPackPixels((unsigned char *)buf->mapped + copies[m].bufferOffset, src,
                (size_t)rlvkGetPixelDataSize(w,h,storage)*layers, format, storage);
            src += (size_t)rlvkGetPixelDataSize(w,h,format)*layers;
        }
        rlvkCmdTransitionImage(cmd, t->image, aspect, first, levels, 0, layers, old, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdCopyBufferToImage(cmd, buf->buffer, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, levels, copies);
        old = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        if (rlvkDebugFlag("RLVK_PROFILE", &s_dbgProfile))
        {
            s_profileTextureUploads++;
            s_profileTextureBytes += bytes;
            if (!pool) s_profileTextureAsync++;
        }
    }
    rlvkCmdTransitionImage(cmd, t->image, aspect, first, levels, 0, layers, old, final);
    if (pool)
    {
        bool ok = rlvkOneShotEnd(pool, cmd);
        rlvkDestroyBatchBacking(&temp);
        if (!ok) return false;
    }
    t->currentLayout = final;
    if (fb) rlEnableFramebuffer(fb);
    return true;
}

static bool rlvkImageSupported(const VkImageCreateInfo *info)
{
    VkImageFormatProperties p;
    if (info->format == VK_FORMAT_UNDEFINED ||
        vkGetPhysicalDeviceImageFormatProperties(RLVK.physicalDevice, info->format, info->imageType,
            info->tiling, info->usage, info->flags, &p) != VK_SUCCESS) return false;
    return info->extent.width <= p.maxExtent.width && info->extent.height <= p.maxExtent.height &&
        info->extent.depth <= p.maxExtent.depth && info->mipLevels <= p.maxMipLevels &&
        info->arrayLayers <= p.maxArrayLayers && (p.sampleCounts & info->samples);
}

static unsigned int rlvkLoadPixels(const void *data, int width, int height, int format, int levels, int layers)
{
    if (!isGpuReady || width <= 0 || height <= 0 || levels > rlvkMaxLevels(width,height,1)) return 0;
    if (levels < 1) levels = 1;
    const bool depth = format == RLVK_PIXELFORMAT_D32F;
    if (depth && !data && levels == 1 && layers == 1) return rlLoadTextureDepth(width,height,false);
    int storage = rlvkStorageFormat(format);
    VkFormat fmt = rlvkGetVkTextureFormat(storage);
    if (fmt == VK_FORMAT_UNDEFINED || !rlvkGetPixelDataSize(width,height,storage)) return 0;
    VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    VkFormatFeatureFlags features = rlvkQueryFormatFeatures(format);
    if (!depth || !RLVK.Caps.noSampledDepth) usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if (depth) usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    else
    {
        if (features & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (!data && (features & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT)) usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    }
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .flags = layers == 6 ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0,
        .imageType = VK_IMAGE_TYPE_2D, .format = fmt, .extent = {(u32)width,(u32)height,1},
        .mipLevels = (u32)levels, .arrayLayers = (u32)layers, .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = usage};
    if (!rlvkImageSupported(&ci)) return 0;
    u32 slot = rlvkAllocTextureSlot();
    if (!slot) return 0;
    rlvkTextureSlot *t = &RLVK.textureSlots[slot];
    t->format = fmt;
    t->rlFormat = format;
    t->width = width;
    t->height = height;
    t->depth = 1;
    t->arrayLayers = layers;
    t->mipCount = levels;
    t->isDepthFormat = depth;
    t->isStorageImage = (usage & VK_IMAGE_USAGE_STORAGE_BIT) != 0;
    t->viewType = layers == 6 ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
    if (vkCreateImage(RLVK.device, &ci, RLVK_ALLOC, &t->image) != VK_SUCCESS) goto fail;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(RLVK.device,t->image,&req);
    t->memory = rlvkAllocMemory(req,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!t->memory || vkBindImageMemory(RLVK.device,t->image,t->memory,0) != VK_SUCCESS) goto fail;
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = t->image,
        .viewType = t->viewType, .format = fmt,
        .subresourceRange = {depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT,0,(u32)levels,0,(u32)layers}};
    if (vkCreateImageView(RLVK.device,&vi,RLVK_ALLOC,&t->view) != VK_SUCCESS) goto fail;
    t->minFilter = t->magFilter = layers == 6 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    t->wrapS = t->wrapT = layers == 6 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
    t->mipMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    t->mipEnabled = levels > 1;
    VkSamplerCreateInfo si = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = t->magFilter,
        .minFilter = t->minFilter, .mipmapMode = t->mipMode, .addressModeU = t->wrapS,
        .addressModeV = t->wrapT, .addressModeW = t->wrapT, .maxLod = (f32)(levels-1)};
    if (vkCreateSampler(RLVK.device,&si,RLVK_ALLOC,&t->sampler) != VK_SUCCESS ||
        !rlvkWriteImage(t,0,0,width,height,0,levels,layers,format,data)) goto fail;
    return slot;
fail:
    rlUnloadTexture(slot);
    return 0;
}

unsigned int rlLoadTexture(const void *data, int width, int height, int format, int mipmapCount)
{
    return rlvkLoadPixels(data,width,height,format,mipmapCount,1);
}

static VkResult rlvkCreateTextureImage(VkDevice device, const VkImageCreateInfo *ci,
                                      const VkAllocationCallbacks *alloc, VkImage *out);

unsigned int rlLoadTextureDepth(int width, int height, bool useRenderBuffer)
{
    (void)useRenderBuffer;
    if (!isGpuReady || width <= 0 || height <= 0)
        return RLVK_INVALID_SLOT;
    u32 slot = rlvkAllocTextureSlot();
    if (slot == RLVK_INVALID_SLOT)
        return RLVK_INVALID_SLOT;
    rlvkTextureSlot *t = &RLVK.textureSlots[slot];
    t->width = width;
    t->height = height;
    t->depth = 1;
    t->arrayLayers = 1;
    t->mipCount = 1;
    t->viewType = VK_IMAGE_VIEW_TYPE_2D;
    t->isDepthFormat = true;
    t->rlFormat = RLVK_PIXELFORMAT_D32F;
    t->format = VK_FORMAT_D32_SFLOAT;

    if (rlvkCreateTextureImage(RLVK.device,
                             &(VkImageCreateInfo){
                                 VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                                 .imageType = VK_IMAGE_TYPE_2D,
                                 .format = t->format,
                                 .extent = {(u32)width, (u32)height, 1},
                                 .mipLevels = 1,
                                 .arrayLayers = 1,
                                 .samples = VK_SAMPLE_COUNT_1_BIT,
                                 .tiling = VK_IMAGE_TILING_OPTIMAL,
                                 .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | (RLVK.Caps.noSampledDepth ? 0 : VK_IMAGE_USAGE_SAMPLED_BIT),
                                 .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                             },
                             RLVK_ALLOC, &t->image) != VK_SUCCESS) goto failed;
    VkMemoryRequirements memReq;
    vkGetImageMemoryRequirements(RLVK.device, t->image, &memReq);
    t->memory = rlvkAllocMemory(memReq, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!t->memory) goto failed;
    if (vkBindImageMemory(RLVK.device, t->image, t->memory, 0) != VK_SUCCESS) goto failed;
    if (vkCreateImageView(RLVK.device,
                                 &(VkImageViewCreateInfo){
                                     VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                     .image = t->image,
                                     .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                     .format = t->format,
                                     .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1},
                                 },
                                 RLVK_ALLOC, &t->view) != VK_SUCCESS) goto failed;
    t->minFilter = VK_FILTER_NEAREST;
    t->mipMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    t->mipEnabled = false;
    t->magFilter = VK_FILTER_NEAREST;
    t->wrapS = t->wrapT = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(RLVK.device,
                               &(VkSamplerCreateInfo){
                                   VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                   .magFilter = t->magFilter,
                                   .minFilter = t->minFilter,
                                   .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
                                   .addressModeU = t->wrapS,
                                   .addressModeV = t->wrapT,
                                   .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                   .maxLod = 1.0f,
                               },
                               RLVK_ALLOC, &t->sampler) != VK_SUCCESS) goto failed;
    t->currentLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    if (RLVK.Caps.noSampledDepth)
    {
        if (rlvkCreateTextureImage(RLVK.device,
                                 &(VkImageCreateInfo){
                                     VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                                     .imageType = VK_IMAGE_TYPE_2D,
                                     .format = VK_FORMAT_R32_SFLOAT,
                                     .extent = {(u32)width, (u32)height, 1},
                                     .mipLevels = 1,
                                     .arrayLayers = 1,
                                     .samples = VK_SAMPLE_COUNT_1_BIT,
                                     .tiling = VK_IMAGE_TILING_OPTIMAL,
                                     .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                     .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                 },
                                 RLVK_ALLOC, &t->sampleImage) != VK_SUCCESS) goto failed;
        VkMemoryRequirements smReq;
        vkGetImageMemoryRequirements(RLVK.device, t->sampleImage, &smReq);
        t->sampleMemory = rlvkAllocMemory(smReq, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (!t->sampleMemory) goto failed;
        if (vkBindImageMemory(RLVK.device, t->sampleImage, t->sampleMemory, 0) != VK_SUCCESS) goto failed;
        if (vkCreateImageView(RLVK.device,
                                     &(VkImageViewCreateInfo){
                                         VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                         .image = t->sampleImage,
                                         .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                         .format = VK_FORMAT_R32_SFLOAT,
                                         .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
                                     },
                                     RLVK_ALLOC, &t->sampleView) != VK_SUCCESS) goto failed;
        t->sampleLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateBuffer(RLVK.device,
                                  &(VkBufferCreateInfo){
                                      VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                      .size = (VkDeviceSize)width * height * 4,
                                      .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                      .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                                  },
                                  RLVK_ALLOC, &t->sampleScratch) != VK_SUCCESS) goto failed;
        VkMemoryRequirements sbReq;
        vkGetBufferMemoryRequirements(RLVK.device, t->sampleScratch, &sbReq);
        t->sampleScratchMemory = rlvkAllocMemory(sbReq, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (!t->sampleScratchMemory) goto failed;
        if (vkBindBufferMemory(RLVK.device, t->sampleScratch, t->sampleScratchMemory, 0) != VK_SUCCESS) goto failed;
    }
    return slot;

failed:
    rlUnloadTexture(slot);
    return 0;
}

unsigned int rlLoadTextureCubemap(const void *data, int size, int format, int mipmapCount)
{
    return rlvkLoadPixels(data,size,size,format,mipmapCount,6);
}

void rlUpdateTexture(unsigned int id, int x, int y, int w, int h, int format, const void *data)
{
    if (!id || id >= RLVK_MAX_TEXTURE_SLOTS || !data || x < 0 || y < 0 || w <= 0 || h <= 0) return;
    rlvkTextureSlot *t = &RLVK.textureSlots[id];
    if (!t->inUse || !t->image || t->isDepthFormat || t->viewType != VK_IMAGE_VIEW_TYPE_2D ||
        w > t->width || h > t->height || x > t->width-w || y > t->height-h) return;
    if (format >= RL_PIXELFORMAT_COMPRESSED_DXT1_RGB && format <= RL_PIXELFORMAT_COMPRESSED_ASTC_8x8_RGBA)
    {
        int block = format == RL_PIXELFORMAT_COMPRESSED_ASTC_8x8_RGBA ? 8 : 4;
        if ((x % block) || (y % block) || ((w % block) && x+w != t->width) ||
            ((h % block) && y+h != t->height)) return;
    }
    if (!RLVK.frameActive && RLVK.swapchain && RLVK.frameCounter) rlvkBeginFrame();
    if (!rlvkWriteImage(t,x,y,w,h,0,1,1,format,data))
        TRACELOG(RL_LOG_WARNING, "RLVK: texture update rejected for slot %u", id);
}

void rlGetGlTextureFormats(int format, unsigned int *glInternal, unsigned int *glFormat, unsigned int *glType)
{
    *glInternal = 0;
    *glFormat = 0;
    *glType = 0;
    switch (format)
    {
    case RL_PIXELFORMAT_UNCOMPRESSED_GRAYSCALE:
        *glInternal = 0x8229;
        *glFormat = 0x1903;
        *glType = 0x1401;
        break;
    case RL_PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA:
        *glInternal = 0x822B;
        *glFormat = 0x8227;
        *glType = 0x1401;
        break;
    case RL_PIXELFORMAT_UNCOMPRESSED_R5G6B5:
        *glInternal = 0x8D62;
        *glFormat = 0x1907;
        *glType = 0x8363;
        break;
    case RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8:
        *glInternal = 0x8051;
        *glFormat = 0x1907;
        *glType = 0x1401;
        break;
    case RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8:
        *glInternal = 0x8058;
        *glFormat = 0x1908;
        *glType = 0x1401;
        break;
    case RL_PIXELFORMAT_UNCOMPRESSED_R32:
        *glInternal = 0x822E;
        *glFormat = 0x1903;
        *glType = 0x1406;
        break;
    case RL_PIXELFORMAT_UNCOMPRESSED_R32G32B32A32:
        *glInternal = 0x8814;
        *glFormat = 0x1908;
        *glType = 0x1406;
        break;
    default:
        break;
    }
}

const char *rlGetPixelFormatName(unsigned int format)
{
    switch (format)
    {
    case RL_PIXELFORMAT_UNCOMPRESSED_GRAYSCALE:
        return "GRAYSCALE";
    case RL_PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA:
        return "GRAY_ALPHA";
    case RL_PIXELFORMAT_UNCOMPRESSED_R5G6B5:
        return "R5G6B5";
    case RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8:
        return "R8G8B8";
    case RL_PIXELFORMAT_UNCOMPRESSED_R5G5B5A1:
        return "R5G5B5A1";
    case RL_PIXELFORMAT_UNCOMPRESSED_R4G4B4A4:
        return "R4G4B4A4";
    case RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8:
        return "R8G8B8A8";
    case RL_PIXELFORMAT_UNCOMPRESSED_R32:
        return "R32";
    case RL_PIXELFORMAT_UNCOMPRESSED_R32G32B32:
        return "R32G32B32";
    case RL_PIXELFORMAT_UNCOMPRESSED_R32G32B32A32:
        return "R32G32B32A32";
    case RL_PIXELFORMAT_UNCOMPRESSED_R16:
        return "R16";
    case RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16:
        return "R16G16B16";
    case RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16:
        return "R16G16B16A16";
    case RL_PIXELFORMAT_COMPRESSED_DXT1_RGB:
        return "DXT1_RGB";
    case RL_PIXELFORMAT_COMPRESSED_DXT1_RGBA:
        return "DXT1_RGBA";
    case RL_PIXELFORMAT_COMPRESSED_DXT3_RGBA:
        return "DXT3_RGBA";
    case RL_PIXELFORMAT_COMPRESSED_DXT5_RGBA:
        return "DXT5_RGBA";
    case RL_PIXELFORMAT_COMPRESSED_ETC1_RGB:
        return "ETC1_RGB";
    case RL_PIXELFORMAT_COMPRESSED_ETC2_RGB:
        return "ETC2_RGB";
    case RL_PIXELFORMAT_COMPRESSED_ETC2_EAC_RGBA:
        return "ETC2_EAC_RGBA";
    case RL_PIXELFORMAT_COMPRESSED_PVRT_RGB:
        return "PVRT_RGB";
    case RL_PIXELFORMAT_COMPRESSED_PVRT_RGBA:
        return "PVRT_RGBA";
    case RL_PIXELFORMAT_COMPRESSED_ASTC_4x4_RGBA:
        return "ASTC_4x4_RGBA";
    case RL_PIXELFORMAT_COMPRESSED_ASTC_8x8_RGBA:
        return "ASTC_8x8_RGBA";
    default:
        return "UNKNOWN";
    }
}

void rlUnloadTexture(unsigned int id)
{
    if (!id || id >= RLVK_MAX_TEXTURE_SLOTS || id == RLVK.defaultTextureSlot) return;
    rlvkTextureSlot *t = &RLVK.textureSlots[id];
    if (!t->inUse) return;
    if (RLVK.State.currentTextureSlot == id) RLVK.State.currentTextureSlot = RLVK.defaultTextureSlot;
    for (u32 unit = 0; unit < RLVK_MAX_TEXTURE_UNITS; unit++)
        if (RLVK.State.activeTextureSlots[unit] == id) RLVK.State.activeTextureSlots[unit] = 0;
    for (u32 binding = 0; binding < RLVK_COMP_IMAGE_COUNT; binding++)
        if (RLVK.computeImage[binding] == id) RLVK.computeImage[binding] = 0;
    for (u32 fb = 1; fb < RLVK_MAX_FRAMEBUFFER_SLOTS; fb++)
    {
        rlvkFramebufferSlot *f = &RLVK.fbSlots[fb];
        if (!f->inUse) continue;
        for (u32 i = 0; i < f->colorCount; i++)
            if (f->colorTextures[i] == id) rlFramebufferAttach(fb,0,RL_ATTACHMENT_COLOR_CHANNEL0+i,RL_ATTACHMENT_TEXTURE2D,0);
        if (f->depthTexture == id) rlFramebufferAttach(fb,0,RL_ATTACHMENT_DEPTH,RL_ATTACHMENT_TEXTURE2D,0);
        if (f->stencilTexture == id) rlFramebufferAttach(fb,0,RL_ATTACHMENT_STENCIL,RL_ATTACHMENT_TEXTURE2D,0);
    }
    rlvkInvalidateDescriptorShadow(t->view, t->sampler);
    if (t->sampleView)
        rlvkInvalidateDescriptorShadow(t->sampleView, VK_NULL_HANDLE);
    if (t->compareSampler)
        rlvkInvalidateDescriptorShadow(VK_NULL_HANDLE, t->compareSampler);

    rlvkDestroyTextureExtraViews(t, true);
    rlvkDeferDestroy(VK_NULL_HANDLE, t->image, t->view, t->sampler, t->memory, VK_NULL_HANDLE);
    if (t->sampleImage)
        rlvkDeferDestroy(VK_NULL_HANDLE, t->sampleImage, t->sampleView, VK_NULL_HANDLE, t->sampleMemory, VK_NULL_HANDLE);
    if (t->sampleScratch)
        rlvkDeferDestroy(t->sampleScratch, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, t->sampleScratchMemory, VK_NULL_HANDLE);
    memset(t, 0, sizeof(*t));
}

//-----------------------------------------------------------------------------------------
// AAA Texture Extensions (2D Arrays, 3D Textures, Empty Cubemaps w/ Mips, Views, Compare)
//-----------------------------------------------------------------------------------------

static VkImageView rlvkGetTextureLayerView(rlvkTextureSlot *t, int mip, int layer)
{
    if (!t || !t->image)
        return VK_NULL_HANDLE;
    int mips = (t->mipCount > 0) ? t->mipCount : 1;
    int layers = (t->arrayLayers > 0) ? t->arrayLayers : 1;
    if (mip < 0 || mip >= mips || layer < 0 || layer >= layers)
        return VK_NULL_HANDLE;
    if (mips == 1 && layers == 1 && t->viewType == VK_IMAGE_VIEW_TYPE_2D)
        return t->view;
    if (!t->layerViews)
        t->layerViews = (VkImageView *)RL_CALLOC((size_t)(layers * mips), sizeof(VkImageView));
    if (!t->layerViews)
        return VK_NULL_HANDLE;
    int idx = layer * mips + mip;
    if (t->layerViews[idx] == VK_NULL_HANDLE)
    {
        VkImageAspectFlags aspect = t->isDepthFormat ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
        if (vkCreateImageView(RLVK.device,
                                     &(VkImageViewCreateInfo){
                                         VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                         .image = t->image,
                                         .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                         .format = t->format,
                                         .subresourceRange = {aspect, (u32)mip, 1, (u32)layer, 1},
                                     },
                                     RLVK_ALLOC, &t->layerViews[idx]) != VK_SUCCESS) return VK_NULL_HANDLE;
    }
    return t->layerViews[idx];
}

static VkImageView rlvkGetTextureMipView(rlvkTextureSlot *t, int mip, bool layered)
{
    if (!t || !t->image)
        return VK_NULL_HANDLE;
    int mips = (t->mipCount > 0) ? t->mipCount : 1;
    if (mip < 0 || mip >= mips)
        return VK_NULL_HANDLE;
    if (!layered && (t->viewType == VK_IMAGE_VIEW_TYPE_2D_ARRAY || t->viewType == VK_IMAGE_VIEW_TYPE_CUBE))
        return rlvkGetTextureLayerView(t,mip,0);
    if (mips == 1 && t->viewType != VK_IMAGE_VIEW_TYPE_CUBE)
        return t->view;
    if (!t->mipViews)
        t->mipViews = (VkImageView *)RL_CALLOC((size_t)mips, sizeof(VkImageView));
    if (!t->mipViews)
        return VK_NULL_HANDLE;
    if (t->mipViews[mip] == VK_NULL_HANDLE)
    {
        VkImageViewType vt = VK_IMAGE_VIEW_TYPE_2D;
        u32 layerCount = 1;
        if (t->viewType == VK_IMAGE_VIEW_TYPE_3D)
            vt = VK_IMAGE_VIEW_TYPE_3D;
        else if (t->viewType == VK_IMAGE_VIEW_TYPE_CUBE || t->viewType == VK_IMAGE_VIEW_TYPE_2D_ARRAY)
        {
            vt = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
            layerCount = (u32)(t->arrayLayers > 0 ? t->arrayLayers : 1);
        }
        VkImageAspectFlags aspect = t->isDepthFormat ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
        if (vkCreateImageView(RLVK.device,
                                     &(VkImageViewCreateInfo){
                                         VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                         .image = t->image,
                                         .viewType = vt,
                                         .format = t->format,
                                         .subresourceRange = {aspect, (u32)mip, 1, 0, layerCount},
                                     },
                                     RLVK_ALLOC, &t->mipViews[mip]) != VK_SUCCESS) return VK_NULL_HANDLE;
    }
    return t->mipViews[mip];
}

static void rlvkDestroyTextureExtraViews(rlvkTextureSlot *t, bool defer)
{
    if (!t)
        return;
    int mips = (t->mipCount > 0) ? t->mipCount : 1;
    int layers = (t->arrayLayers > 0) ? t->arrayLayers : 1;
    if (t->layerViews)
    {
        for (int i = 0; i < layers * mips; i++)
        {
            if (!t->layerViews[i])
                continue;
            rlvkEvictFramebuffersForView(t->layerViews[i]);
            if (defer)
                rlvkDeferDestroy(VK_NULL_HANDLE, VK_NULL_HANDLE, t->layerViews[i], VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
            else
                vkDestroyImageView(RLVK.device, t->layerViews[i], RLVK_ALLOC);
        }
        RL_FREE(t->layerViews);
        t->layerViews = NULL;
    }
    if (t->mipViews)
    {
        for (int i = 0; i < mips; i++)
        {
            if (!t->mipViews[i])
                continue;
            if (defer)
                rlvkDeferDestroy(VK_NULL_HANDLE, VK_NULL_HANDLE, t->mipViews[i], VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
            else
                vkDestroyImageView(RLVK.device, t->mipViews[i], RLVK_ALLOC);
        }
        RL_FREE(t->mipViews);
        t->mipViews = NULL;
    }
    if (t->compareSampler)
    {
        if (defer)
            rlvkDeferDestroy(VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, t->compareSampler, VK_NULL_HANDLE, VK_NULL_HANDLE);
        else
            vkDestroySampler(RLVK.device, t->compareSampler, RLVK_ALLOC);
        t->compareSampler = VK_NULL_HANDLE;
    }
}

static VkResult rlvkCreateTextureImage(VkDevice device, const VkImageCreateInfo *ci,
                                      const VkAllocationCallbacks *alloc, VkImage *out)
{
    if (!rlvkImageSupported(ci)) return VK_ERROR_FORMAT_NOT_SUPPORTED;
    return vkCreateImage(device, ci, alloc, out);
}

unsigned int rlvkLoadTexture2DMips(int width, int height, int format, int mipmaps)
{
    if (!isGpuReady || width <= 0 || height <= 0)
        return RLVK_INVALID_SLOT;
    if (mipmaps < 1)
        mipmaps = 1;
    if (mipmaps > rlvkMaxLevels(width,height,1) || format == RLVK_PIXELFORMAT_D32F) return 0;
    u32 slot = rlvkAllocTextureSlot();
    if (slot == RLVK_INVALID_SLOT)
        return RLVK_INVALID_SLOT;

    rlvkTextureSlot *t = &RLVK.textureSlots[slot];
    VkFormat vkfmt = rlvkGetVkTextureFormat(rlvkStorageFormat(format));
    t->width = width;
    t->height = height;
    t->depth = 1;
    t->arrayLayers = 1;
    t->mipCount = mipmaps;
    t->rlFormat = format;
    t->format = vkfmt;
    t->viewType = VK_IMAGE_VIEW_TYPE_2D;
    t->isDepthFormat = false;

    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (rlvkFormatSupportsColorAttachment(format))
        usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (rlvkFormatSupportsStorageImage(format))
    {
        usage |= VK_IMAGE_USAGE_STORAGE_BIT;
        t->isStorageImage = true;
    }

    if (rlvkCreateTextureImage(RLVK.device,
                             &(VkImageCreateInfo){
                                 VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                                 .imageType = VK_IMAGE_TYPE_2D,
                                 .format = vkfmt,
                                 .extent = {(u32)width, (u32)height, 1},
                                 .mipLevels = (u32)mipmaps,
                                 .arrayLayers = 1,
                                 .samples = VK_SAMPLE_COUNT_1_BIT,
                                 .tiling = VK_IMAGE_TILING_OPTIMAL,
                                 .usage = usage,
                                 .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                             },
                             RLVK_ALLOC, &t->image) != VK_SUCCESS) goto failed;
    VkMemoryRequirements memReq;
    vkGetImageMemoryRequirements(RLVK.device, t->image, &memReq);
    t->memory = rlvkAllocMemory(memReq, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!t->memory) goto failed;
    if (vkBindImageMemory(RLVK.device, t->image, t->memory, 0) != VK_SUCCESS) goto failed;

    if (vkCreateImageView(RLVK.device,
                                 &(VkImageViewCreateInfo){
                                     VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                     .image = t->image,
                                     .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                     .format = vkfmt,
                                     .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, (u32)mipmaps, 0, 1},
                                 },
                                 RLVK_ALLOC, &t->view) != VK_SUCCESS) goto failed;

    bool canLin = rlvkFormatSupportsLinearFilter(format);
    t->minFilter = canLin ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    t->magFilter = canLin ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    t->mipMode = canLin ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    t->mipEnabled = (mipmaps > 1);
    t->wrapS = t->wrapT = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(RLVK.device,
                               &(VkSamplerCreateInfo){
                                   VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                   .magFilter = t->magFilter,
                                   .minFilter = t->minFilter,
                                   .mipmapMode = t->mipMode,
                                   .addressModeU = t->wrapS,
                                   .addressModeV = t->wrapT,
                                   .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                   .maxLod = (f32)mipmaps,
                               },
                               RLVK_ALLOC, &t->sampler) != VK_SUCCESS) goto failed;
    if (!rlvkWriteImage(t,0,0,t->width,t->height,0,t->mipCount,t->arrayLayers,format,NULL)) goto failed;
    t->currentLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    return slot;

failed:
    rlUnloadTexture(slot);
    return 0;
}

unsigned int rlvkLoadTexture2DArray(int width, int height, int layers, int format, int mipmaps)
{
    if (!isGpuReady || width <= 0 || height <= 0 || layers <= 0)
        return RLVK_INVALID_SLOT;
    if (mipmaps < 1)
        mipmaps = 1;
    if (mipmaps > rlvkMaxLevels(width,height,1)) return 0;
    u32 slot = rlvkAllocTextureSlot();
    if (slot == RLVK_INVALID_SLOT)
        return RLVK_INVALID_SLOT;

    rlvkTextureSlot *t = &RLVK.textureSlots[slot];
    bool isDepth = (format == RLVK_PIXELFORMAT_D32F);
    VkFormat vkfmt = rlvkGetVkTextureFormat(rlvkStorageFormat(format));
    t->width = width;
    t->height = height;
    t->depth = 1;
    t->arrayLayers = layers;
    t->mipCount = mipmaps;
    t->rlFormat = format;
    t->format = vkfmt;
    t->viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    t->isDepthFormat = isDepth;

    VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (isDepth)
    {
        usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        if (!RLVK.Caps.noSampledDepth)
            usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    }
    else
    {
        usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
        if (rlvkFormatSupportsColorAttachment(format))
            usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (rlvkFormatSupportsStorageImage(format))
        {
            usage |= VK_IMAGE_USAGE_STORAGE_BIT;
            t->isStorageImage = true;
        }
    }

    if (rlvkCreateTextureImage(RLVK.device,
                             &(VkImageCreateInfo){
                                 VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                                 .imageType = VK_IMAGE_TYPE_2D,
                                 .format = vkfmt,
                                 .extent = {(u32)width, (u32)height, 1},
                                 .mipLevels = (u32)mipmaps,
                                 .arrayLayers = (u32)layers,
                                 .samples = VK_SAMPLE_COUNT_1_BIT,
                                 .tiling = VK_IMAGE_TILING_OPTIMAL,
                                 .usage = usage,
                                 .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                             },
                             RLVK_ALLOC, &t->image) != VK_SUCCESS) goto failed;
    VkMemoryRequirements memReq;
    vkGetImageMemoryRequirements(RLVK.device, t->image, &memReq);
    t->memory = rlvkAllocMemory(memReq, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!t->memory) goto failed;
    if (vkBindImageMemory(RLVK.device, t->image, t->memory, 0) != VK_SUCCESS) goto failed;

    VkImageAspectFlags aspect = isDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    if (vkCreateImageView(RLVK.device,
                                 &(VkImageViewCreateInfo){
                                     VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                     .image = t->image,
                                     .viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY,
                                     .format = vkfmt,
                                     .subresourceRange = {aspect, 0, (u32)mipmaps, 0, (u32)layers},
                                 },
                                 RLVK_ALLOC, &t->view) != VK_SUCCESS) goto failed;

    bool canLin = !isDepth && rlvkFormatSupportsLinearFilter(format);
    t->minFilter = canLin ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    t->magFilter = canLin ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    t->mipMode = canLin ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    t->mipEnabled = (mipmaps > 1);
    t->wrapS = t->wrapT = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(RLVK.device,
                               &(VkSamplerCreateInfo){
                                   VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                   .magFilter = t->magFilter,
                                   .minFilter = t->minFilter,
                                   .mipmapMode = t->mipMode,
                                   .addressModeU = t->wrapS,
                                   .addressModeV = t->wrapT,
                                   .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                   .maxLod = (f32)mipmaps,
                               },
                               RLVK_ALLOC, &t->sampler) != VK_SUCCESS) goto failed;
    if (!isDepth || !RLVK.Caps.noSampledDepth)
    {
        if (!rlvkWriteImage(t,0,0,t->width,t->height,0,t->mipCount,t->arrayLayers,format,NULL)) goto failed;
        t->currentLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    else
        t->currentLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    return slot;

failed:
    rlUnloadTexture(slot);
    return 0;
}

unsigned int rlvkLoadTexture3D(int width, int height, int depth, int format, int mipmaps)
{
    if (!isGpuReady || width <= 0 || height <= 0 || depth <= 0)
        return RLVK_INVALID_SLOT;
    if (mipmaps < 1)
        mipmaps = 1;
    if (mipmaps > rlvkMaxLevels(width,height,depth) || format == RLVK_PIXELFORMAT_D32F) return 0;
    u32 slot = rlvkAllocTextureSlot();
    if (slot == RLVK_INVALID_SLOT)
        return RLVK_INVALID_SLOT;

    rlvkTextureSlot *t = &RLVK.textureSlots[slot];
    VkFormat vkfmt = rlvkGetVkTextureFormat(rlvkStorageFormat(format));
    t->width = width;
    t->height = height;
    t->depth = depth;
    t->arrayLayers = 1;
    t->mipCount = mipmaps;
    t->rlFormat = format;
    t->format = vkfmt;
    t->viewType = VK_IMAGE_VIEW_TYPE_3D;
    t->isDepthFormat = false;

    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (rlvkFormatSupportsStorageImage(format))
    {
        usage |= VK_IMAGE_USAGE_STORAGE_BIT;
        t->isStorageImage = true;
    }
    if (rlvkCreateTextureImage(RLVK.device,
                             &(VkImageCreateInfo){
                                 VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                                 .imageType = VK_IMAGE_TYPE_3D,
                                 .format = vkfmt,
                                 .extent = {(u32)width, (u32)height, (u32)depth},
                                 .mipLevels = (u32)mipmaps,
                                 .arrayLayers = 1,
                                 .samples = VK_SAMPLE_COUNT_1_BIT,
                                 .tiling = VK_IMAGE_TILING_OPTIMAL,
                                 .usage = usage,
                                 .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                             },
                             RLVK_ALLOC, &t->image) != VK_SUCCESS) goto failed;
    VkMemoryRequirements memReq;
    vkGetImageMemoryRequirements(RLVK.device, t->image, &memReq);
    t->memory = rlvkAllocMemory(memReq, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!t->memory) goto failed;
    if (vkBindImageMemory(RLVK.device, t->image, t->memory, 0) != VK_SUCCESS) goto failed;

    if (vkCreateImageView(RLVK.device,
                                 &(VkImageViewCreateInfo){
                                     VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                     .image = t->image,
                                     .viewType = VK_IMAGE_VIEW_TYPE_3D,
                                     .format = vkfmt,
                                     .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, (u32)mipmaps, 0, 1},
                                 },
                                 RLVK_ALLOC, &t->view) != VK_SUCCESS) goto failed;

    bool canLin = rlvkFormatSupportsLinearFilter(format);
    t->minFilter = canLin ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    t->magFilter = canLin ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    t->mipMode = canLin ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    t->mipEnabled = (mipmaps > 1);
    t->wrapS = t->wrapT = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(RLVK.device,
                               &(VkSamplerCreateInfo){
                                   VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                   .magFilter = t->magFilter,
                                   .minFilter = t->minFilter,
                                   .mipmapMode = t->mipMode,
                                   .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                   .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                   .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                   .maxLod = (f32)mipmaps,
                               },
                               RLVK_ALLOC, &t->sampler) != VK_SUCCESS) goto failed;
    if (!rlvkWriteImage(t,0,0,t->width,t->height,0,t->mipCount,t->arrayLayers,format,NULL)) goto failed;
    t->currentLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    return slot;

failed:
    rlUnloadTexture(slot);
    return 0;
}

unsigned int rlvkLoadTextureCubemapEmpty(int size, int format, int mipmaps)
{
    if (!isGpuReady || size <= 0)
        return RLVK_INVALID_SLOT;
    if (mipmaps < 1)
        mipmaps = 1;
    if (mipmaps > rlvkMaxLevels(size,size,1) || format == RLVK_PIXELFORMAT_D32F) return 0;
    u32 slot = rlvkAllocTextureSlot();
    if (slot == RLVK_INVALID_SLOT)
        return RLVK_INVALID_SLOT;

    rlvkTextureSlot *t = &RLVK.textureSlots[slot];
    VkFormat vkfmt = rlvkGetVkTextureFormat(rlvkStorageFormat(format));
    t->width = size;
    t->height = size;
    t->depth = 1;
    t->arrayLayers = 6;
    t->mipCount = mipmaps;
    t->rlFormat = format;
    t->format = vkfmt;
    t->viewType = VK_IMAGE_VIEW_TYPE_CUBE;
    t->isDepthFormat = false;

    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (rlvkFormatSupportsColorAttachment(format))
        usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (rlvkFormatSupportsStorageImage(format))
    {
        usage |= VK_IMAGE_USAGE_STORAGE_BIT;
        t->isStorageImage = true;
    }

    if (rlvkCreateTextureImage(RLVK.device,
                             &(VkImageCreateInfo){
                                 VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                                 .flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT,
                                 .imageType = VK_IMAGE_TYPE_2D,
                                 .format = vkfmt,
                                 .extent = {(u32)size, (u32)size, 1},
                                 .mipLevels = (u32)mipmaps,
                                 .arrayLayers = 6,
                                 .samples = VK_SAMPLE_COUNT_1_BIT,
                                 .tiling = VK_IMAGE_TILING_OPTIMAL,
                                 .usage = usage,
                                 .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                             },
                             RLVK_ALLOC, &t->image) != VK_SUCCESS) goto failed;
    VkMemoryRequirements memReq;
    vkGetImageMemoryRequirements(RLVK.device, t->image, &memReq);
    t->memory = rlvkAllocMemory(memReq, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!t->memory) goto failed;
    if (vkBindImageMemory(RLVK.device, t->image, t->memory, 0) != VK_SUCCESS) goto failed;

    if (vkCreateImageView(RLVK.device,
                                 &(VkImageViewCreateInfo){
                                     VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                     .image = t->image,
                                     .viewType = VK_IMAGE_VIEW_TYPE_CUBE,
                                     .format = vkfmt,
                                     .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, (u32)mipmaps, 0, 6},
                                 },
                                 RLVK_ALLOC, &t->view) != VK_SUCCESS) goto failed;

    bool canLin = rlvkFormatSupportsLinearFilter(format);
    t->minFilter = canLin ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    t->magFilter = canLin ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    t->mipMode = canLin ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    t->mipEnabled = (mipmaps > 1);
    t->wrapS = t->wrapT = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(RLVK.device,
                               &(VkSamplerCreateInfo){
                                   VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                   .magFilter = t->magFilter,
                                   .minFilter = t->minFilter,
                                   .mipmapMode = t->mipMode,
                                   .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                   .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                   .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                   .maxLod = (f32)mipmaps,
                               },
                               RLVK_ALLOC, &t->sampler) != VK_SUCCESS) goto failed;
    if (!rlvkWriteImage(t,0,0,t->width,t->height,0,t->mipCount,t->arrayLayers,format,NULL)) goto failed;
    t->currentLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    return slot;

failed:
    rlUnloadTexture(slot);
    return 0;
}

void rlvkSetTextureCompareMode(unsigned int texId, bool enableLessEqual)
{
    if (!isGpuReady || texId == 0 || texId >= RLVK_MAX_TEXTURE_SLOTS)
        return;
    rlvkTextureSlot *t = &RLVK.textureSlots[texId];
    if (!t->inUse || !t->image)
        return;
    if (enableLessEqual && (!t->isDepthFormat || !RLVK.Caps.depthCompareSampler))
        return; // MoltenVK/Intel noSampledDepth fallback keeps non-compare sampling
    if (t->compareEnable == enableLessEqual) return;
    t->compareEnable = enableLessEqual;
    if (enableLessEqual && t->compareSampler == VK_NULL_HANDLE)
    {
        if (vkCreateSampler(RLVK.device,
                                   &(VkSamplerCreateInfo){
                                       VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                       .magFilter = VK_FILTER_LINEAR,
                                       .minFilter = VK_FILTER_LINEAR,
                                       .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
                                       .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                       .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                       .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                       .compareEnable = VK_TRUE,
                                       .compareOp = VK_COMPARE_OP_LESS_OR_EQUAL,
                                       .maxLod = (f32)(t->mipCount > 0 ? t->mipCount : 1),
                                   },
                                   RLVK_ALLOC, &t->compareSampler) != VK_SUCCESS) t->compareEnable = false;
    }
    rlvkInvalidateDescriptorShadow(t->view, t->sampler);
}

int rlvkGetMaxGraphicsSSBOs(void)
{
    return (int)(RLVK.Caps.maxGraphicsSSBOs ? RLVK.Caps.maxGraphicsSSBOs : 4u);
}

bool rlvkSupportsNativeDepthCompare(void)
{
    return RLVK.Caps.depthCompareSampler;
}

void rlGenTextureMipmaps(unsigned int id, int w, int h, int format, int *mipmaps)
{
    if (mipmaps)
        *mipmaps = 1;
    if (id == 0 || id >= RLVK_MAX_TEXTURE_SLOTS || w <= 0 || h <= 0)
        return;
    rlvkTextureSlot *t = &RLVK.textureSlots[id];
    if (mipmaps && t->inUse) *mipmaps = t->mipCount;
    if (!t->image || t->format != VK_FORMAT_R8G8B8A8_UNORM || t->viewType != VK_IMAGE_VIEW_TYPE_2D ||
        t->width != w || t->height != h || id == RLVK.defaultTextureSlot)
        return;
    (void)format;

    VkFormatProperties properties;
    vkGetPhysicalDeviceFormatProperties(RLVK.physicalDevice, t->format, &properties);
    VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT |
                                  VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    if ((properties.optimalTilingFeatures & needed) != needed)
    {
        TRACELOG(RL_LOG_WARNING, "RLVK: [ID %u] linear mip blits unsupported; retaining existing levels", id);
        if (mipmaps)
            *mipmaps = t->mipCount;
        return;
    }

    rlvkFlushFrame();
    rlvkWaitInFlightFrames();
    if (RLVK.frameFailed) return;

    int mipCount = 1;
    int mw = w, mh = h;
    while (mw > 1 || mh > 1)
    {
        mw = (mw > 1) ? mw / 2 : 1;
        mh = (mh > 1) ? mh / 2 : 1;
        mipCount++;
    }

    VkImageView newView = VK_NULL_HANDLE;
    VkSampler newSampler = VK_NULL_HANDLE;
    VkImage newImage = VK_NULL_HANDLE;
    VkDeviceMemory newMemory = VK_NULL_HANDLE;
    if (vkCreateImage(RLVK.device,
                             &(VkImageCreateInfo){
                                 VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                                 .imageType = VK_IMAGE_TYPE_2D,
                                 .format = t->format,
                                 .extent = {(u32)w, (u32)h, 1},
                                 .mipLevels = (u32)mipCount,
                                 .arrayLayers = 1,
                                 .samples = VK_SAMPLE_COUNT_1_BIT,
                                 .tiling = VK_IMAGE_TILING_OPTIMAL,
                                 .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                          (t->isStorageImage ? VK_IMAGE_USAGE_STORAGE_BIT : 0),
                                 .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                             },
                             RLVK_ALLOC, &newImage) != VK_SUCCESS) goto failed;

    VkMemoryRequirements memReq;
    vkGetImageMemoryRequirements(RLVK.device, newImage, &memReq);
    newMemory = rlvkAllocMemory(memReq, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!newMemory) goto failed;
    if (vkBindImageMemory(RLVK.device, newImage, newMemory, 0) != VK_SUCCESS) goto failed;

    if (vkCreateImageView(RLVK.device,
                                 &(VkImageViewCreateInfo){
                                     VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                     .image = newImage,
                                     .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                     .format = t->format,
                                     .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, (u32)mipCount, 0, 1},
                                 },
                                 RLVK_ALLOC, &newView) != VK_SUCCESS) goto failed;

    f32 mipBias = rlvkEffectiveMipBias(t);
    if (vkCreateSampler(RLVK.device,
                               &(VkSamplerCreateInfo){
                                   VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                   .magFilter = t->magFilter,
                                   .minFilter = t->minFilter,
                                   .mipmapMode = t->mipMode,
                                   .addressModeU = t->wrapS,
                                   .addressModeV = t->wrapT,
                                   .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                   .mipLodBias = mipBias,
                                   .anisotropyEnable = (RLVK.Caps.samplerAnisotropy && t->maxAniso > 1.0f) ? VK_TRUE : VK_FALSE,
                                   .maxAnisotropy = (RLVK.Caps.samplerAnisotropy && t->maxAniso > 1.0f) ? t->maxAniso : 1.0f,
                                   .maxLod = t->mipEnabled ? (f32)(mipCount - 1) : 0.0f,
                               },
                               RLVK_ALLOC, &newSampler) != VK_SUCCESS) goto failed;

    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd = rlvkOneShotBegin(&pool);
    if (!cmd) goto failed;

    {
        rlvkCmdTransitionImage(cmd, t->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1, t->currentLayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        rlvkCmdTransitionImage(cmd, newImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, (u32)mipCount, 0, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

        vkCmdCopyImage(cmd, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, newImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                       &(VkImageCopy){
                           .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                           .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                           .extent = {(u32)w, (u32)h, 1}});

        int mipWidth = w;
        int mipHeight = h;
        for (int i = 1; i < mipCount; i++)
        {
            rlvkCmdTransitionImage(cmd, newImage, VK_IMAGE_ASPECT_COLOR_BIT, (u32)(i - 1), 1, 0, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);

            VkImageBlit blit = {
                .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, (u32)(i - 1), 0, 1},
                .srcOffsets[0] = {0, 0, 0},
                .srcOffsets[1] = {mipWidth, mipHeight, 1},
                .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, (u32)i, 0, 1},
                .dstOffsets[0] = {0, 0, 0},
                .dstOffsets[1] = {mipWidth > 1 ? mipWidth / 2 : 1, mipHeight > 1 ? mipHeight / 2 : 1, 1}};

            vk.CmdBlitImage(cmd, newImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, newImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);

            rlvkCmdTransitionImage(cmd, newImage, VK_IMAGE_ASPECT_COLOR_BIT, (u32)(i - 1), 1, 0, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

            if (mipWidth > 1)
                mipWidth /= 2;
            if (mipHeight > 1)
                mipHeight /= 2;
        }

        rlvkCmdTransitionImage(cmd, newImage, VK_IMAGE_ASPECT_COLOR_BIT, (u32)(mipCount - 1), 1, 0, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        if (!rlvkOneShotEnd(pool, cmd)) goto failed;
    }

    rlvkInvalidateDescriptorShadow(t->view, t->sampler);
    // Free the old view arrays using the old mip count.
    rlvkDestroyTextureExtraViews(t, true);
    rlvkDeferDestroy(VK_NULL_HANDLE, t->image, t->view, t->sampler, t->memory, VK_NULL_HANDLE);
    t->image = newImage;
    t->memory = newMemory;
    t->view = newView;
    t->sampler = newSampler;
    t->mipLodBias = mipBias;
    t->mipCount = mipCount;
    t->currentLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    if (mipmaps)
        *mipmaps = mipCount;
    return;
failed:
    if (newSampler) vkDestroySampler(RLVK.device, newSampler, RLVK_ALLOC);
    if (newView) vkDestroyImageView(RLVK.device, newView, RLVK_ALLOC);
    if (newImage) vkDestroyImage(RLVK.device, newImage, RLVK_ALLOC);
    if (newMemory) vkFreeMemory(RLVK.device, newMemory, RLVK_ALLOC);
}

bool rlvkUploadTextureMipLevel(unsigned int id, int mipLevel, const void *rgbaData, int width, int height)
{
    if (id == 0 || id >= RLVK_MAX_TEXTURE_SLOTS || !rgbaData || width <= 0 || height <= 0 || mipLevel < 0)
        return false;
    rlvkTextureSlot *t = &RLVK.textureSlots[id];
    if (!t->image || t->format != VK_FORMAT_R8G8B8A8_UNORM || mipLevel >= t->mipCount)
        return false;

    int expectedW = t->width >> mipLevel;
    int expectedH = t->height >> mipLevel;
    if (expectedW < 1) expectedW = 1;
    if (expectedH < 1) expectedH = 1;
    if (width != expectedW || height != expectedH)
        return false;

    return t->viewType == VK_IMAGE_VIEW_TYPE_2D &&
        rlvkWriteImage(t,0,0,width,height,mipLevel,1,1,RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,rgbaData);
}

void *rlReadTexturePixels(unsigned int id, int width, int height, int format)
{
    if (!id || id >= RLVK_MAX_TEXTURE_SLOTS || width <= 0 || height <= 0) return NULL;
    rlvkTextureSlot *t = &RLVK.textureSlots[id];
    if (!t->image || width != t->width || height != t->height) return NULL;
    const int storage = rlvkGetVkTextureFormat(format) == t->format ? format : rlvkStorageFormat(format);
    if (rlvkGetVkTextureFormat(storage) != t->format) return NULL;
    int bytes = rlvkGetPixelDataSize(width,height,storage);
    if (bytes <= 0) return NULL;
    unsigned char *out = RL_MALLOC((size_t)bytes);
    if (!out) return NULL;
    rlvkFlushFrame();
    if (!rlvkStagingReadImage(t->image, t->isDepthFormat ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT,
                              width, height, t->currentLayout, out, (VkDeviceSize)bytes))
    {
        RL_FREE(out);
        return NULL;
    }
    if (format == storage) return out;
    // Compact in place. All supported conversions shrink, so unread pixels remain intact.
    const size_t count = (size_t)width*height;
    size_t step = (size_t)bytes/count;
    size_t dst = (size_t)rlvkGetPixelDataSize(width,height,format)/count;
    for (size_t i = 0; i < count; i++)
    {
        if (format == RL_PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA)
        {
            out[2*i] = out[4*i];
            out[2*i+1] = out[4*i+3];
        }
        else memmove(out + dst*i, out + step*i, dst);
    }
    return out;
}

static inline uint32_t rlvkSwizzleScreenPixel(uint32_t px, bool bgra)
{
    if (bgra)
        return (px & 0x0000FF00u) | ((px & 0x00FF0000u) >> 16) | ((px & 0x000000FFu) << 16) | 0xFF000000u;
    return px | 0xFF000000u;
}

unsigned char *rlReadScreenPixels(int width, int height)
{
    if (!isGpuReady || !RLVK.swapchain || RLVK.frameFailed ||
        (RLVK.swapchainFormat != VK_FORMAT_B8G8R8A8_UNORM && RLVK.swapchainFormat != VK_FORMAT_R8G8B8A8_UNORM &&
         RLVK.swapchainFormat != VK_FORMAT_B8G8R8A8_SRGB && RLVK.swapchainFormat != VK_FORMAT_R8G8B8A8_SRGB)) return NULL;
    u32 w = RLVK.swapchainExtent.width, h = RLVK.swapchainExtent.height;
    if (width <= 0 || height <= 0 || (u32)width != w || (u32)height != h ||
        (u64)w*h > UINT32_MAX/4u) return NULL;
    // Read the unmirrored intermediate in both cases. An in-frame screenshot
    // preserves recording and never consumes another acquire or present.
    u32 prev;
    VkImageLayout layout;
    if (RLVK.frameActive)
    {
        if (RLVK.State.vertexCounter) rlDrawRenderBatchActive();
        u32 fb = RLVK.scope.fbSlot;
        if (fb) rlDisableFramebuffer();
        if (!RLVK.swapchainInitialized || RLVK.pendingClearColor || RLVK.pendingClearDepth)
            rlvkEnsureScopeOpen();
        rlvkFlushFrame();
        if (!RLVK.frameActive) return NULL;
        if (fb) rlEnableFramebuffer(fb);
        prev = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
        layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    else
    {
        if (!RLVK.havePresented) return NULL;
        prev = (u32)((RLVK.frameCounter - 1) % RLVK_FRAME_INDEX_COUNT);
        layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    }
    unsigned char *out = RL_MALLOC((size_t)w*h*4);
    if (!out || !rlvkStagingReadImage(RLVK.interImage[prev],VK_IMAGE_ASPECT_COLOR_BIT,w,h,
                                      layout,out,(VkDeviceSize)w*h*4))
    {
        RL_FREE(out);
        return NULL;
    }
    bool bgraPrev = (RLVK.swapchainFormat == VK_FORMAT_B8G8R8A8_UNORM) || (RLVK.swapchainFormat == VK_FORMAT_B8G8R8A8_SRGB);
    uint32_t *pixels32 = (uint32_t *)out;
    u32 halfH = h / 2;
    for (u32 y = 0; y < halfH; y++)
    {
        uint32_t *topRow = pixels32 + (size_t)y * w;
        uint32_t *botRow = pixels32 + (size_t)(h - 1 - y) * w;
        for (u32 x = 0; x < w; x++)
        {
            uint32_t topPx = rlvkSwizzleScreenPixel(topRow[x], bgraPrev);
            uint32_t botPx = rlvkSwizzleScreenPixel(botRow[x], bgraPrev);
            topRow[x] = botPx;
            botRow[x] = topPx;
        }
    }
    if (h & 1u)
    {
        uint32_t *midRow = pixels32 + (size_t)halfH * w;
        for (u32 x = 0; x < w; x++)
            midRow[x] = rlvkSwizzleScreenPixel(midRow[x], bgraPrev);
    }
    return out;
}

//-----------------------------------------------------------------------------------------
// Framebuffer management (fbo)
//-----------------------------------------------------------------------------------------

unsigned int rlLoadFramebuffer(void)
{
    u32 slot = rlvkAllocFramebufferSlot();
    if (slot == RLVK_INVALID_SLOT)
        return RLVK_INVALID_SLOT;
    rlvkFramebufferSlot *f = &RLVK.fbSlots[slot];
    for (int i = 0; i < 8; i++)
    {
        f->colorLayers[i] = -1;
        f->colorMips[i] = 0;
    }
    f->depthLayer = -1;
    f->depthMip = 0;
    return slot;
}

static void rlvkReleaseFramebufferMsaa(rlvkFramebufferSlot *f);

static bool rlvkFramebufferValid(const rlvkFramebufferSlot *f)
{
    if (!f->inUse || (!f->colorCount && !f->hasDepth) || f->hasStencil ||
        f->colorCount > 8 || f->colorCount > RLVK.limits.maxColorAttachments) return false;
    for (u32 i = 0; i < f->colorCount + (u32)f->hasDepth; i++)
    {
        bool depth = i == f->colorCount;
        u32 slot = depth ? f->depthTexture : f->colorTextures[i];
        int mip = depth ? f->depthMip : f->colorMips[i];
        if (!slot || slot >= RLVK_MAX_TEXTURE_SLOTS) return false;
        const rlvkTextureSlot *t = &RLVK.textureSlots[slot];
        if (!t->inUse || !t->image || depth != t->isDepthFormat || mip < 0 || mip >= t->mipCount) return false;
        u32 w = (u32)t->width >> mip, h = (u32)t->height >> mip;
        if ((w ? w : 1) != f->width || (h ? h : 1) != f->height) return false;
    }
    return true;
}

void rlvkFramebufferAttachLayer(unsigned int fb, unsigned int texId, int attachType, int mipLevel, int layer)
{
    if (fb == 0 || fb >= RLVK_MAX_FRAMEBUFFER_SLOTS)
        return;
    rlvkFramebufferSlot *f = &RLVK.fbSlots[fb];
    if (!f->inUse || texId >= RLVK_MAX_TEXTURE_SLOTS || mipLevel < 0 || layer < -1) return;
    if (texId)
    {
        rlvkTextureSlot *t = &RLVK.textureSlots[texId];
        if (!t->inUse || !t->image || mipLevel >= t->mipCount || layer >= t->arrayLayers ||
            t->viewType == VK_IMAGE_VIEW_TYPE_3D || (attachType == RL_ATTACHMENT_DEPTH) != t->isDepthFormat) return;
        if (!t->isDepthFormat)
        {
            VkFormatProperties props;
            vkGetPhysicalDeviceFormatProperties(RLVK.physicalDevice,t->format,&props);
            if (!(props.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT)) return;
        }
    }
    if (RLVK.frameActive && RLVK.scope.fbSlot == fb) rlDisableFramebuffer();
    if (f->samples > 1) rlvkReleaseFramebufferMsaa(f);

    if (attachType >= RL_ATTACHMENT_COLOR_CHANNEL0 && attachType <= RL_ATTACHMENT_COLOR_CHANNEL7)
    {
        f->colorTextures[attachType] = texId;
        f->colorLayers[attachType] = layer;
        f->colorMips[attachType] = mipLevel;
        if (texId != 0 && (u32)(attachType + 1) > f->colorCount)
            f->colorCount = attachType + 1;
    }
    else if (attachType == RL_ATTACHMENT_DEPTH)
    {
        f->depthTexture = texId;
        f->depthLayer = layer;
        f->depthMip = mipLevel;
        f->hasDepth = (texId != 0);
    }
    else if (attachType == RL_ATTACHMENT_STENCIL)
    {
        f->stencilTexture = texId;
        f->hasStencil = (texId != 0);
    }
    while (f->colorCount && !f->colorTextures[f->colorCount-1]) f->colorCount--;
    u32 primary = f->colorCount ? f->colorTextures[0] : f->depthTexture;
    int level = f->colorCount ? f->colorMips[0] : f->depthMip;
    f->width = f->height = 0;
    if (primary)
    {
        u32 w = (u32)RLVK.textureSlots[primary].width >> level;
        u32 h = (u32)RLVK.textureSlots[primary].height >> level;
        f->width = w ? w : 1;
        f->height = h ? h : 1;
    }
}

void rlFramebufferAttach(unsigned int fb, unsigned int texId, int attachType, int texType, int mipLevel)
{
    int layer = -1;
    if (texType >= RL_ATTACHMENT_CUBEMAP_POSITIVE_X && texType <= RL_ATTACHMENT_CUBEMAP_NEGATIVE_Z)
        layer = texType - RL_ATTACHMENT_CUBEMAP_POSITIVE_X;
    rlvkFramebufferAttachLayer(fb, texId, attachType, mipLevel, layer);
}

bool rlvkSetFramebufferDepthSampleOnDemand(unsigned int fbId, bool enabled)
{
    if (!isGpuReady || fbId == 0 || fbId >= RLVK_MAX_FRAMEBUFFER_SLOTS)
        return false;
    rlvkFramebufferSlot *f = &RLVK.fbSlots[fbId];
    if (!f->inUse || !f->hasDepth || !f->depthTexture ||
        f->depthTexture >= RLVK_MAX_TEXTURE_SLOTS ||
        !RLVK.textureSlots[f->depthTexture].image ||
        (RLVK.frameActive && RLVK.scope.fbSlot == fbId))
        return false;
    f->depthSampleOnDemand = enabled;
    return true;
}

bool rlvkSetFramebufferDiscardOnBegin(unsigned int fbId, bool discard)
{
    if (!isGpuReady || fbId == 0 || fbId >= RLVK_MAX_FRAMEBUFFER_SLOTS)
        return false;
    rlvkFramebufferSlot *f = &RLVK.fbSlots[fbId];
    if (!f->inUse)
        return false;
    f->discardOnBegin = discard;
    return true;
}

static void rlvkReleaseFramebufferMsaa(rlvkFramebufferSlot *f)
{
    if (f->msColorView)
        rlvkEvictFramebuffersForView(f->msColorView);
    if (f->msDepthView)
        rlvkEvictFramebuffersForView(f->msDepthView);
    rlvkDeferDestroy(VK_NULL_HANDLE, f->msColorImage, f->msColorView, VK_NULL_HANDLE, f->msColorMemory, VK_NULL_HANDLE);
    rlvkDeferDestroy(VK_NULL_HANDLE, f->msDepthImage, f->msDepthView, VK_NULL_HANDLE, f->msDepthMemory, VK_NULL_HANDLE);
    f->msColorImage = VK_NULL_HANDLE;
    f->msColorView = VK_NULL_HANDLE;
    f->msColorMemory = VK_NULL_HANDLE;
    f->msColorLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    f->msDepthImage = VK_NULL_HANDLE;
    f->msDepthView = VK_NULL_HANDLE;
    f->msDepthMemory = VK_NULL_HANDLE;
    f->msDepthLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    f->samples = 1;
}

static bool rlvkCreateMsaaAttachment(u32 width, u32 height, VkFormat format, bool isDepth, int samples,
                                     VkImage *outImage, VkImageView *outView, VkDeviceMemory *outMemory)
{
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkResult res = vkCreateImage(RLVK.device,
                                 &(VkImageCreateInfo){
                                     VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                                     .imageType = VK_IMAGE_TYPE_2D,
                                     .format = format,
                                     .extent = {width, height, 1},
                                     .mipLevels = 1,
                                     .arrayLayers = 1,
                                     .samples = (VkSampleCountFlagBits)samples,
                                     .tiling = VK_IMAGE_TILING_OPTIMAL,
                                     .usage = isDepth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                                     .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                 },
                                 RLVK_ALLOC, &image);
    if (res != VK_SUCCESS)
        return false;
    VkMemoryRequirements memReq;
    vkGetImageMemoryRequirements(RLVK.device, image, &memReq);
    memory = rlvkAllocMemory(memReq, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if ((memory == VK_NULL_HANDLE) || (vkBindImageMemory(RLVK.device, image, memory, 0) != VK_SUCCESS))
    {
        vkDestroyImage(RLVK.device, image, RLVK_ALLOC);
        if (memory)
        {
            vkFreeMemory(RLVK.device, memory, RLVK_ALLOC);
            s_memLocalBytes -= (ill)memReq.size;
        }
        return false;
    }
    res = vkCreateImageView(RLVK.device,
                            &(VkImageViewCreateInfo){
                                VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                .image = image,
                                .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                .format = format,
                                .subresourceRange = {isDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
                            },
                            RLVK_ALLOC, &view);
    if (res != VK_SUCCESS)
    {
        vkDestroyImage(RLVK.device, image, RLVK_ALLOC);
        vkFreeMemory(RLVK.device, memory, RLVK_ALLOC);
        s_memLocalBytes -= (ill)memReq.size;
        return false;
    }
    *outImage = image;
    *outView = view;
    *outMemory = memory;
    return true;
}

int rlvkSetFramebufferSamples(unsigned int fbId, int samples)
{
    if (!isGpuReady || fbId == 0 || fbId >= RLVK_MAX_FRAMEBUFFER_SLOTS)
        return 1;
    rlvkFramebufferSlot *f = &RLVK.fbSlots[fbId];
    if (!f->inUse)
        return 1;
    int want = (samples >= 4) ? 4 : ((samples >= 2) ? 2 : 1);
    if (want == 1)
    {
        if (f->samples > 1)
            rlvkReleaseFramebufferMsaa(f);
        f->samples = 1;
        return 1;
    }
    if (f->samples == want)
        return want;
    if (f->samples > 1)
        rlvkReleaseFramebufferMsaa(f);

    rlvkTextureSlot *color = (f->colorCount == 1 && f->colorTextures[0] < RLVK_MAX_TEXTURE_SLOTS)
                                 ? &RLVK.textureSlots[f->colorTextures[0]]
                                 : NULL;
    rlvkTextureSlot *depth = (f->hasDepth && f->depthTexture < RLVK_MAX_TEXTURE_SLOTS)
                                 ? &RLVK.textureSlots[f->depthTexture]
                                 : NULL;
    if ((want == 4 && !RLVK.Caps.msaa4x) || !color || !color->image || (f->colorCount != 1))
    {
        TRACELOG(RL_LOG_INFO, "RLVK: offscreen MSAA declined for fb %u (msaa4x=%d colorCount=%u)",
                 fbId, (int)RLVK.Caps.msaa4x, f->colorCount);
        return 1;
    }
    if (depth && depth->image && !RLVK.Caps.depthResolve)
    {
        TRACELOG(RL_LOG_INFO, "RLVK: offscreen MSAA declined for fb %u (no VK_KHR_depth_stencil_resolve)", fbId);
        return 1;
    }

    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(RLVK.physicalDevice, &props);
    VkSampleCountFlags supported = props.limits.framebufferColorSampleCounts;
    rlvkTextureSlot *attachments[2] = {color, depth};
    for (int a = 0; a < 2; a++)
    {
        if (!attachments[a] || !attachments[a]->image)
            continue;
        if (a == 1)
            supported &= props.limits.framebufferDepthSampleCounts;
        VkImageFormatProperties imageProps;
        VkResult result = vkGetPhysicalDeviceImageFormatProperties(RLVK.physicalDevice,
                                                                   attachments[a]->format, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                                                                   a == 1 ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                                                                   0, &imageProps);
        if (result != VK_SUCCESS || (u32)attachments[a]->width > imageProps.maxExtent.width ||
            (u32)attachments[a]->height > imageProps.maxExtent.height)
            supported = 0;
        else
            supported &= imageProps.sampleCounts;
    }
    if (!(supported & (VkSampleCountFlags)want))
    {
        TRACELOG(RL_LOG_INFO, "RLVK: offscreen MSAA x%d declined for fb %u (attachment sample mask=0x%x)",
                 want, fbId, (unsigned int)supported);
        return 1;
    }
    if (!rlvkCreateMsaaAttachment((u32)color->width, (u32)color->height, color->format, false, want,
                                  &f->msColorImage, &f->msColorView, &f->msColorMemory))
    {
        TRACELOG(RL_LOG_WARNING, "RLVK: offscreen MSAA colour target allocation failed for fb %u", fbId);
        return 1;
    }
    if (depth && depth->image &&
        !rlvkCreateMsaaAttachment((u32)depth->width, (u32)depth->height, depth->format, true, want,
                                  &f->msDepthImage, &f->msDepthView, &f->msDepthMemory))
    {
        TRACELOG(RL_LOG_WARNING, "RLVK: offscreen MSAA depth target allocation failed for fb %u", fbId);
        rlvkReleaseFramebufferMsaa(f);
        return 1;
    }
    f->msColorLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    f->msDepthLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    f->samples = (unsigned char)want;
    TRACELOG(RL_LOG_INFO, "RLVK: offscreen MSAA x%d active on fb %u (%dx%d, depth resolve=%d)",
             want, fbId, color->width, color->height, (int)(f->msDepthImage != VK_NULL_HANDLE));
    return want;
}

bool rlFramebufferComplete(unsigned int fb)
{
    if (fb == 0 || fb >= RLVK_MAX_FRAMEBUFFER_SLOTS)
        return false;
    rlvkFramebufferSlot *f = &RLVK.fbSlots[fb];
    return rlvkFramebufferValid(f);
}

void rlUnloadFramebuffer(unsigned int fb)
{
    if (fb == 0 || fb >= RLVK_MAX_FRAMEBUFFER_SLOTS)
        return;
    if (RLVK.frameActive && RLVK.scope.fbSlot == fb)
        rlDisableFramebuffer();
    if (RLVK.blitReadFb == fb)
        RLVK.blitReadFb = 0;

    rlvkFramebufferSlot *slot = &RLVK.fbSlots[fb];
    if (slot->samples > 1)
        rlvkReleaseFramebufferMsaa(slot);
    if (slot->hasDepth && slot->depthTexture)
        rlUnloadTexture(slot->depthTexture);
    if (slot->hasStencil && slot->stencilTexture && (slot->stencilTexture != slot->depthTexture))
        rlUnloadTexture(slot->stencilTexture);
    memset(slot, 0, sizeof(rlvkFramebufferSlot));
}

void rlCopyFramebuffer(int x, int y, int w, int h, int f, void *p)
{
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    (void)f;
    (void)p;
}
void rlResizeFramebuffer(int w, int h)
{
    (void)w;
    (void)h;
}
