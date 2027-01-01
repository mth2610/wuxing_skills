//----------------------------------------------------------------------------------
// rlvk.h implementation fragment: Render-pass + framebuffer cache implementation
//
// Part of the rlvk single-header backend. NOT a standalone header - it is textually
// included by rlvk.h inside the ONE RLVK_IMPLEMENTATION translation unit. No include
// guard: order is fixed by the #include chain in rlvk.h. Do not #include directly.
//----------------------------------------------------------------------------------

//----------------------------------------------------------------------------------
// Render-pass + framebuffer cache implementation (Vulkan 1.1 baseline)
//----------------------------------------------------------------------------------

static void rlvkDeferDestroy(VkBuffer buffer, VkImage image, VkImageView view, VkSampler sampler, VkDeviceMemory memory, VkPipeline pipeline);
static void rlvkDeferDestroyFramebufferOnly(VkFramebuffer framebuffer);

// Get (or build and cache) the render pass for a scope-shape key. Attachment layouts are
// initial == final (rlvk transitions layouts with explicit barriers outside the pass), so a
// pass never changes an image's layout behind the manual tracking's back.
static VkRenderPass rlvkGetRenderPass(const rlvkRenderPassKey *key)
{
    const u32 count = RLVK.renderPassCount;
    for (u32 i = 0; i < count; i++)
    {
        const rlvkRenderPassKey *k = &RLVK.renderPasses[i].key;
        if ((k->colorCount == key->colorCount) &&
            (k->samples == key->samples) &&
            (k->colorLoad == key->colorLoad) &&
            (k->colorFormats[0] == key->colorFormats[0]) &&
            (k->depthFormat == key->depthFormat) &&
            (memcmp(k, key, sizeof(rlvkRenderPassKey)) == 0))
        {
            return RLVK.renderPasses[i].pass;
        }
    }

    if (count == RLVK.renderPassCapacity)
    {
        size_t capacity = count ? (size_t)count * 2 : RLVK_MAX_RENDER_PASSES;
        if (capacity <= count || capacity > INT32_MAX || capacity > SIZE_MAX/sizeof(*RLVK.renderPasses))
            return VK_NULL_HANDLE;
        rlvkRenderPassEntry *entries = RL_REALLOC(RLVK.renderPasses, capacity * sizeof(*entries));
        if (!entries) return VK_NULL_HANDLE;
        RLVK.renderPasses = entries;
        RLVK.renderPassCapacity = capacity;
    }

    VkSampleCountFlagBits samples = (key->samples > 1) ? (VkSampleCountFlagBits)key->samples : VK_SAMPLE_COUNT_1_BIT;
    bool hasDepth = (key->depthFormat != VK_FORMAT_UNDEFINED);
    u32 attCount = 0;
    // Reopening a render pass with LOAD must see the previous pass' stores,
    // including multisampled attachments whose layouts never change.
    const VkPipelineStageFlags stages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    const VkAccessFlags writes = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    const VkAccessFlags accesses = writes | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    const VkSubpassDependency dep = {VK_SUBPASS_EXTERNAL,0,stages,stages,writes,accesses,VK_DEPENDENCY_BY_REGION_BIT};
    VkAttachmentDescription atts[RLVK_MAX_SCOPE_ATTACHMENTS];
    VkAttachmentReference colorRefs[8], resolveRef, depthRef;

    for (u32 c = 0; c < key->colorCount; c++)
    {
        atts[attCount] = (VkAttachmentDescription){
            .format = key->colorFormats[c],
            .samples = samples,
            .loadOp = (VkAttachmentLoadOp)key->colorLoad,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        };
        colorRefs[c] = (VkAttachmentReference){attCount, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        attCount++;
    }
    if (key->hasResolve) // MSAA fixed-function resolve into a 1x attachment (single color scope only)
    {
        atts[attCount] = (VkAttachmentDescription){
            .format = key->colorFormats[0],
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        };
        resolveRef = (VkAttachmentReference){attCount, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        attCount++;
    }
    if (hasDepth)
    {
        atts[attCount] = (VkAttachmentDescription){
            .format = key->depthFormat,
            .samples = samples,
            .loadOp = (VkAttachmentLoadOp)key->depthLoad,
            .storeOp = (VkAttachmentStoreOp)key->depthStore,
            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        };
        depthRef = (VkAttachmentReference){attCount, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        attCount++;
    }

    // Offscreen MSAA with a depth attachment: the depth also has to come back to 1 sample, and
    // Vulkan 1.1 core has no way to do it - vkCmdResolveImage is colour-only and vkCmdCopyImage
    // rejects samples > 1, so the multisample depth is unreadable by anything downstream (the
    // soft-particle depth snapshot, the Caps.noSampledDepth twin bounce). The subpass depth
    // resolve of VK_KHR_depth_stencil_resolve is the one mechanism that can, and it is only
    // reachable through vkCreateRenderPass2. Same attachments, same subpass, restated in the
    // "2" structs; SAMPLE_ZERO because averaging depth is meaningless (the twin holds raw NDC
    // depth that depth_copy.fs linearizes) and SAMPLE_ZERO is the one mode the extension
    // guarantees. The 1x path below is untouched - this branch only runs for MSAA + depth.
    if (key->hasDepthResolve)
    {
        if ((vk.CreateRenderPass2KHR == NULL) || !hasDepth)
        {
            TRACELOG(RL_LOG_WARNING, "RLVK: depth-resolve render pass requested without the capability");
            return VK_NULL_HANDLE;
        }
        VkAttachmentDescription2 atts2[RLVK_MAX_SCOPE_ATTACHMENTS];
        for (u32 a = 0; a < attCount; a++)
            atts2[a] = (VkAttachmentDescription2){
                VK_STRUCTURE_TYPE_ATTACHMENT_DESCRIPTION_2,
                .format = atts[a].format,
                .samples = atts[a].samples,
                .loadOp = atts[a].loadOp,
                .storeOp = atts[a].storeOp,
                .stencilLoadOp = atts[a].stencilLoadOp,
                .stencilStoreOp = atts[a].stencilStoreOp,
                .initialLayout = atts[a].initialLayout,
                .finalLayout = atts[a].finalLayout,
            };
        // Depth-resolve destination: 1x, DONT_CARE load (the resolve overwrites it), STORE
        atts2[attCount] = (VkAttachmentDescription2){
            VK_STRUCTURE_TYPE_ATTACHMENT_DESCRIPTION_2,
            .format = key->depthFormat,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        };
        VkAttachmentReference2 colorRefs2[8], resolveRef2, depthRef2, depthResolveRef2;
        for (u32 c = 0; c < key->colorCount; c++)
            colorRefs2[c] = (VkAttachmentReference2){VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2, NULL,
                                                     colorRefs[c].attachment, colorRefs[c].layout, VK_IMAGE_ASPECT_COLOR_BIT};
        if (key->hasResolve)
            resolveRef2 = (VkAttachmentReference2){VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2, NULL,
                                                   resolveRef.attachment, resolveRef.layout, VK_IMAGE_ASPECT_COLOR_BIT};
        depthRef2 = (VkAttachmentReference2){VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2, NULL,
                                             depthRef.attachment, depthRef.layout, VK_IMAGE_ASPECT_DEPTH_BIT};
        depthResolveRef2 = (VkAttachmentReference2){VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2, NULL,
                                                    attCount, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT};
        VkSubpassDescriptionDepthStencilResolve dsResolve = {
            VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_DEPTH_STENCIL_RESOLVE,
            .depthResolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT,
            .stencilResolveMode = VK_RESOLVE_MODE_NONE,
            .pDepthStencilResolveAttachment = &depthResolveRef2,
        };
        VkSubpassDescription2 subpass2 = {
            VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_2,
            .pNext = &dsResolve,
            .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
            .colorAttachmentCount = key->colorCount,
            .pColorAttachments = key->colorCount ? colorRefs2 : NULL,
            .pResolveAttachments = key->hasResolve ? &resolveRef2 : NULL,
            .pDepthStencilAttachment = &depthRef2,
        };
        VkRenderPass pass2 = VK_NULL_HANDLE;
        VkResult res2 = vk.CreateRenderPass2KHR(RLVK.device,
                                                &(VkRenderPassCreateInfo2){
                                                    VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO_2,
                                                    .attachmentCount = attCount + 1,
                                                    .pAttachments = atts2,
                                                    .subpassCount = 1,
                                                    .pSubpasses = &subpass2,
                                                    .dependencyCount = 1,
                                                    .pDependencies = &(VkSubpassDependency2){
                                                        VK_STRUCTURE_TYPE_SUBPASS_DEPENDENCY_2, .srcSubpass = VK_SUBPASS_EXTERNAL,
                                                        .dstSubpass = 0, .srcStageMask = stages, .dstStageMask = stages,
                                                        .srcAccessMask = writes, .dstAccessMask = accesses,
                                                        .dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT},
                                                },
                                                RLVK_ALLOC, &pass2);
        if (res2 != VK_SUCCESS)
        {
            TRACELOG(RL_LOG_WARNING, "RLVK: vkCreateRenderPass2 => %d", (int)res2);
            return VK_NULL_HANDLE;
        }
        RLVK.renderPasses[RLVK.renderPassCount++] = (rlvkRenderPassEntry){pass2, *key};
        return pass2;
    }

    VkRenderPass pass = VK_NULL_HANDLE;
    VkResult res = vkCreateRenderPass(RLVK.device,
                                      &(VkRenderPassCreateInfo){
                                          VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
                                          .attachmentCount = attCount,
                                          .pAttachments = atts,
                                          .subpassCount = 1,
                                          .pSubpasses = &(VkSubpassDescription){
                                              .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                                              .colorAttachmentCount = key->colorCount,
                                              .pColorAttachments = key->colorCount ? colorRefs : NULL,
                                              .pResolveAttachments = key->hasResolve ? &resolveRef : NULL,
                                              .pDepthStencilAttachment = hasDepth ? &depthRef : NULL,
                                          },
                                          .dependencyCount = 1, .pDependencies = &dep,
                                      },
                                      RLVK_ALLOC, &pass);
    if (res != VK_SUCCESS)
    {
        TRACELOG(RL_LOG_WARNING, "RLVK: vkCreateRenderPass => %d", (int)res);
        return VK_NULL_HANDLE;
    }

    RLVK.renderPasses[RLVK.renderPassCount++] = (rlvkRenderPassEntry){pass, *key};
    return pass;
}

// Get (or build and cache) the framebuffer for a pass + attachment view set
static VkFramebuffer rlvkGetFramebuffer(VkRenderPass pass, const VkImageView *views, u32 viewCount, u32 width, u32 height)
{
    if (!viewCount || viewCount > RLVK_MAX_SCOPE_ATTACHMENTS || !width || !height) return VK_NULL_HANDLE;
    for (u32 v = 0; v < viewCount; v++) if (!views[v]) return VK_NULL_HANDLE;
    const u32 count = RLVK.framebufferCount;
    const VkImageView firstView = viewCount ? views[0] : VK_NULL_HANDLE;
    for (u32 i = 0; i < count; i++)
    {
        rlvkFramebufferEntry *e = &RLVK.framebuffers[i];
        if ((e->pass == pass) &&
            (e->viewCount == viewCount) &&
            (e->width == width) &&
            (e->height == height) &&
            (!viewCount || e->views[0] == firstView) &&
            (viewCount <= 1 || memcmp(e->views + 1, views + 1, (viewCount - 1) * sizeof(VkImageView)) == 0))
        {
            return e->framebuffer;
        }
    }

    if (RLVK.framebufferCount >= RLVK_MAX_CACHED_FRAMEBUFFERS)
    {
        // Evict the oldest cached framebuffer via fence-gated destruction rather than returning
        // VK_NULL_HANDLE (which would leave the command buffer outside a render pass).
        rlvkDeferDestroyFramebufferOnly(RLVK.framebuffers[0].framebuffer);
        RLVK.framebuffers[0] = RLVK.framebuffers[--RLVK.framebufferCount];
    }

    VkFramebuffer fb = VK_NULL_HANDLE;
    VkResult res = vkCreateFramebuffer(RLVK.device,
                                       &(VkFramebufferCreateInfo){
                                           VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                           .renderPass = pass,
                                           .attachmentCount = viewCount,
                                           .pAttachments = views,
                                           .width = width,
                                           .height = height,
                                           .layers = 1,
                                       },
                                       RLVK_ALLOC, &fb);
    if (res != VK_SUCCESS)
    {
        TRACELOG(RL_LOG_WARNING, "RLVK: vkCreateFramebuffer => %d", (int)res);
        return VK_NULL_HANDLE;
    }

    rlvkFramebufferEntry *e = &RLVK.framebuffers[RLVK.framebufferCount++];
    e->framebuffer = fb;
    e->pass = pass;
    e->viewCount = viewCount;
    e->width = width;
    e->height = height;
    memcpy(e->views, views, viewCount * sizeof(VkImageView));
    return fb;
}

// Evict every cached framebuffer that references a dying view. MUST run before the view is
// destroyed or queued for deferred destruction; the framebuffers ride the same fence-gated
// dead-resource ring so in-flight frames finish with them intact.
static void rlvkEvictFramebuffersForView(VkImageView view)
{
    if (view == VK_NULL_HANDLE)
        return;
    for (int i = 0; i < RLVK.framebufferCount;)
    {
        rlvkFramebufferEntry *e = &RLVK.framebuffers[i];
        bool hit = false;
        for (u32 v = 0; v < e->viewCount; v++)
            if (e->views[v] == view)
            {
                hit = true;
                break;
            }
        if (!hit)
        {
            i++;
            continue;
        }
        rlvkDeferDestroyFramebufferOnly(e->framebuffer);
        RLVK.framebuffers[i] = RLVK.framebuffers[--RLVK.framebufferCount]; // swap-remove
    }
}

// Open a rendering scope: cached render pass + cached framebuffer + vkCmdBeginRenderPass.
// clearColor/clearDepth are consumed only by CLEAR load ops of the key.
static void rlvkBeginScopeRenderPass(VkCommandBuffer cmdBuffer, const rlvkRenderPassKey *key,
                                     const VkImageView *views, u32 viewCount, u32 width, u32 height,
                                     const VkClearValue *clearColor, const VkClearValue *clearDepth, u32 profileSlot)
{
    VkRenderPass pass = rlvkGetRenderPass(key);
    if (pass == VK_NULL_HANDLE)
        return;
    VkFramebuffer fb = rlvkGetFramebuffer(pass, views, viewCount, width, height);
    if (fb == VK_NULL_HANDLE)
        return;

    // pClearValues is indexed by attachment: colors [0..colorCount), resolve, depth last
    VkClearValue clears[RLVK_MAX_SCOPE_ATTACHMENTS] = {0};
    if (clearColor)
        for (u32 c = 0; c < key->colorCount; c++)
            clears[c] = *clearColor;
    if (clearDepth)
        clears[key->colorCount + (key->hasResolve ? 1u : 0u)] = *clearDepth;

    vkCmdBeginRenderPass(cmdBuffer,
                         &(VkRenderPassBeginInfo){
                             VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                             .renderPass = pass,
                             .framebuffer = fb,
                             .renderArea = {{0, 0}, {width, height}},
                             .clearValueCount = viewCount, // >= highest CLEAR attachment index + 1
                             .pClearValues = clears,
                         },
                         VK_SUBPASS_CONTENTS_INLINE);
    RLVK.scopeOpen = true;
    rlvkProfileBeginScope(profileSlot, key, width, height);
}

// An opt-in writer preserves the attachment until a closed-source consumer requests its twin.
static bool rlvkDeferFramebufferDepthSample(u32 id)
{
    if (!id || id >= RLVK_MAX_FRAMEBUFFER_SLOTS)
        return false;
    rlvkFramebufferSlot *f = &RLVK.fbSlots[id];
    if (!f->depthSampleOnDemand || !f->hasDepth || !f->depthTexture || f->depthTexture >= RLVK_MAX_TEXTURE_SLOTS)
        return false;
    rlvkTextureSlot *depth = &RLVK.textureSlots[f->depthTexture];
    if (!depth->sampleImage)
        return false; // native sampled depth keeps the existing transitions
    if (depth->sampleDirty || depth->sampleLayout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
    {
        depth->sampleDeferredFb = id;
        s_bindingValid = false; // identical mesh/material draws must still resolve the deferred sampler
    }
    return true;
}

// Switch the rendering scope to a user framebuffer (render texture). The pending batch
// was already flushed by raylib's BeginTextureMode/EndTextureMode before this is called.
// Unlike rlDisableFramebuffer(), this keeps us inside an offscreen scope. The outgoing
// FBO's colours nevertheless become shader inputs before the next FBO opens: without
// this transition an FBO-to-FBO switch leaves the previous colour image in
// COLOR_ATTACHMENT_OPTIMAL and any compositor sampling it is undefined.
static u32 rlvkGetFramebufferAttachments(const rlvkFramebufferSlot *f, rlvkTextureSlot *colors[8],
                                          rlvkTextureSlot **depth)
{
    u32 colorCount = 0;
    for (u32 c = 0; c < f->colorCount && c < 8; c++)
    {
        const u32 slot = f->colorTextures[c];
        if (slot && slot < RLVK_MAX_TEXTURE_SLOTS && RLVK.textureSlots[slot].image)
            colors[colorCount++] = &RLVK.textureSlots[slot];
    }
    const u32 slot = f->depthTexture;
    *depth = (f->hasDepth && slot && slot < RLVK_MAX_TEXTURE_SLOTS && RLVK.textureSlots[slot].image)
                 ? &RLVK.textureSlots[slot] : NULL;
    return colorCount;
}

static bool rlvkFramebufferUsesMsaa(const rlvkFramebufferSlot *f, u32 colorCount, const rlvkTextureSlot *depth)
{
    return f->samples > 1 && f->msColorImage != VK_NULL_HANDLE && colorCount == 1 &&
           (!depth || f->msDepthImage != VK_NULL_HANDLE);
}

void rlEnableFramebuffer(unsigned int id)
{
    if (!isGpuReady || !id || id >= RLVK_MAX_FRAMEBUFFER_SLOTS || !rlvkFramebufferValid(&RLVK.fbSlots[id])) return;
    if (RLVK.scope.fbSlot == id && RLVK.frameActive)
        return; // this framebuffer's scope is already open

    rlvkBeginFrame(); // ensure a frame is active (opens the swapchain scope)
    if (!RLVK.frameActive)
        return;
    u32 frameIndex = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
    VkCommandBuffer cmdBuffer = RLVK.cmdBuffers[frameIndex];
    rlvkFramebufferSlot *f = &RLVK.fbSlots[id];
    rlvkTextureSlot *colors[8] = {0};
    rlvkTextureSlot *fbDepth = NULL;
    u32 colorCount = rlvkGetFramebufferAttachments(f, colors, &fbDepth);
    rlvkTextureSlot *color = colorCount ? colors[0] : NULL;
    if (!color && !fbDepth)
        return; // nothing attached yet

    if (RLVK.scope.fbSlot) rlDisableFramebuffer();
    if (!RLVK.scopeOpen && (RLVK.pendingClearColor || RLVK.pendingClearDepth))
        rlvkEnsureScopeOpen();
    rlvkCloseScopeIfOpen(cmdBuffer);
    RLVK.State.stateGeneration++;
    RLVK.State.currentFramebufferSlot = id;

    bool fbMsaa = rlvkFramebufferUsesMsaa(f, colorCount, fbDepth);
    int fbMip = color ? f->colorMips[0] : f->depthMip;
    int rawW = color ? color->width : fbDepth->width;
    int rawH = color ? color->height : fbDepth->height;
    int fbW = (rawW >> fbMip) > 1 ? (rawW >> fbMip) : 1;
    int fbH = (rawH >> fbMip) > 1 ? (rawH >> fbMip) : 1;

    // Defer attachment barriers + vkCmdBeginRenderPass until first draw/clear (R1/R2).
    RLVK.scope.fbSlot = id;
    RLVK.scope.width = (u32)fbW;
    RLVK.scope.height = (u32)fbH;
    RLVK.scope.colorCount = colorCount;
    for (u32 c = 0; c < colorCount; c++)
        RLVK.scope.colorFormats[c] = colors[c]->format;
    RLVK.scope.samples = fbMsaa ? f->samples : 1u;
    RLVK.scope.depthResolve = fbMsaa && fbDepth;
    RLVK.scope.flipY = false;
    RLVK.scopeOpen = false;
    RLVK.pendingClearColor = false;
    RLVK.pendingClearDepth = false;
}

// Copy after the depth/twin transfer-layout barriers; shared by default close and opt-in binds.
static void rlvkCopyDepthTwin(VkCommandBuffer cmdBuffer, rlvkTextureSlot *depth, u32 id)
{
    if (rlvkDebugFlag("RLVK_PROFILE", &s_dbgProfile) && id < RLVK_MAX_FRAMEBUFFER_SLOTS)
        s_profileScopes[id].twinPixels += (u64)depth->width * depth->height;
    // depth image (DEPTH aspect) -> scratch buffer -> twin (COLOR aspect), same 4 bytes/texel
    vk.CmdCopyImageToBuffer(cmdBuffer, depth->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                            depth->sampleScratch, 1,
                            &(VkBufferImageCopy){
                                .imageSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1},
                                .imageExtent = {(u32)depth->width, (u32)depth->height, 1},
                            });
    vk.CmdPipelineBarrier2(cmdBuffer, &(VkDependencyInfo){
                                          VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                          .bufferMemoryBarrierCount = 1,
                                          .pBufferMemoryBarriers = &(VkBufferMemoryBarrier2){
                                              VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2,
                                              .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
                                              .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                              .dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
                                              .dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT,
                                              .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                              .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                              .buffer = depth->sampleScratch,
                                              .size = VK_WHOLE_SIZE,
                                          },
                                      });
    vkCmdCopyBufferToImage(cmdBuffer, depth->sampleScratch, depth->sampleImage,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                           &(VkBufferImageCopy){
                               .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                               .imageExtent = {(u32)depth->width, (u32)depth->height, 1},
                           });
    vk.CmdPipelineBarrier2(cmdBuffer, &(VkDependencyInfo){
                                          VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                          .imageMemoryBarrierCount = 2,
                                          .pImageMemoryBarriers = (VkImageMemoryBarrier2[]){
                                              {
                                                  VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                                                  .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
                                                  .srcAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT,
                                                  .dstStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                                                  .dstAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                                                  .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                                  .newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                                                  .image = depth->image,
                                                  .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1},
                                              },
                                              {
                                                  VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                                                  .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
                                                  .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                                  .dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                                  .dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                                                  .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                                  .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                                  .image = depth->sampleImage,
                                                  .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
                                              },
                                          },
                                      });
    depth->currentLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depth->sampleLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    depth->sampleDirty = false;
    depth->sampleDeferredFb = 0;
}

// Back to the swapchain scope; the render texture becomes sampleable again
void rlDisableFramebuffer(void)
{
    RLVK.State.stateGeneration++;
    u32 id = RLVK.scope.fbSlot; // the scope actually open (bookkeeping may be stale)
    RLVK.State.currentFramebufferSlot = 0;
    if (!isGpuReady || id == 0 || id >= RLVK_MAX_FRAMEBUFFER_SLOTS || !RLVK.frameActive)
        return;

    u32 frameIndex = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
    VkCommandBuffer cmdBuffer = RLVK.cmdBuffers[frameIndex];
    rlvkFramebufferSlot *f = &RLVK.fbSlots[id];

    // If ClearBackground() was called with no subsequent draws, materialize it now.
    if (!RLVK.scopeOpen && (RLVK.pendingClearColor || RLVK.pendingClearDepth))
        rlvkEnsureScopeOpen();

    bool wasOpen = RLVK.scopeOpen;
    rlvkCloseScopeIfOpen(cmdBuffer);

    // Batched Pipeline Barriers
    VkImageMemoryBarrier2 batchedBarriers[10]; // max 8 colors + up to 2 for depth
    u32 barrierCount = 0;

    for (u32 c = 0; c < f->colorCount && c < 8; c++)
    {
        u32 texSlot = f->colorTextures[c];
        if (!texSlot || texSlot >= RLVK_MAX_TEXTURE_SLOTS)
            continue;
        rlvkTextureSlot *color = &RLVK.textureSlots[texSlot];
        if (!color->image)
            continue;
        if (color->currentLayout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL &&
            color->currentLayout != VK_IMAGE_LAYOUT_UNDEFINED)
            continue;

        bool wasUndefined = (color->currentLayout == VK_IMAGE_LAYOUT_UNDEFINED);
        batchedBarriers[barrierCount++] = (VkImageMemoryBarrier2){
            VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask = wasUndefined ? VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            .srcAccessMask = wasUndefined ? 0 : VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
            .dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
            .oldLayout = color->currentLayout,
            .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .image = color->image,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, (u32)(color->mipCount > 0 ? color->mipCount : 1), 0, (u32)(color->arrayLayers > 0 ? color->arrayLayers : 1)},
        };
        color->currentLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }

    // Make the depth texture sampleable for depth-render / shadowmap / soft-particle shaders.
    rlvkTextureSlot *depth = (f->hasDepth && f->depthTexture && f->depthTexture < RLVK_MAX_TEXTURE_SLOTS)
                                 ? &RLVK.textureSlots[f->depthTexture]
                                 : NULL;
    // The twin is refilled only while a bind is RECENT; see rlvkTextureSlot.sampleWantedFrame.
    bool deferred = rlvkDeferFramebufferDepthSample(id);
    bool twinWanted = wasOpen && !deferred && depth && depth->sampleWantedFrame &&
                      ((RLVK.frameCounter + 1 - depth->sampleWantedFrame) <= (u64)RLVK_TWIN_KEEPALIVE_FRAMES) &&
                      (depth->sampleDirty || depth->sampleLayout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    if (depth && depth->image)
    {
        if (depth->sampleImage && twinWanted)
        {
            // Caps.noSampledDepth (MoltenVK/Intel, §7.1): the attachment depth has no SAMPLED usage
            // (transitioning it to SHADER_READ_ONLY is even illegal — VUID-...-oldLayout-01211), and
            // Metal can't sample a depth-format texture via sampler2D anyway. Bounce the raw depth
            // through sampleScratch into the R32F color twin (buffer copies cross the depth/color
            // aspect that vkCmdCopyImage cannot); the attachment stays in its resting
            // DEPTH_STENCIL_ATTACHMENT_OPTIMAL (the scope-open guard then skips re-transitioning it).
            batchedBarriers[barrierCount++] = (VkImageMemoryBarrier2){
                VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                .srcStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                .srcAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                .dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
                .dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                .image = depth->image,
                .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1},
            };
            batchedBarriers[barrierCount++] = (VkImageMemoryBarrier2){
                VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                .srcStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                .srcAccessMask = 0,
                .dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
                .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, // prior twin contents are stale; discard
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .image = depth->sampleImage,
                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
            };
        }
        else if (depth->sampleImage)
        {
            // No recent consumer, or the sampled twin already holds the latest depth.
            // Keep the depth attachment in its resting layout and preserve the valid twin
            // without redundant depth->buffer->color copies. Dirty writes remain recorded
            // until a recent consumer requires a refresh; an uninitialized twin refreshes
            // on the next close after its first bind, preserving the existing warm-up rule.
        }
        else if (!depth->sampleImage && (wasOpen || depth->currentLayout == VK_IMAGE_LAYOUT_UNDEFINED))
        {
            // Healthy driver: the attachment depth carries SAMPLED — transition it directly.
            bool wasUndefined = (depth->currentLayout == VK_IMAGE_LAYOUT_UNDEFINED);
            batchedBarriers[barrierCount++] = (VkImageMemoryBarrier2){
                VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                .srcStageMask = wasUndefined ? VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT :
                    (VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT |
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT),
                .srcAccessMask = wasUndefined ? 0 :
                    (VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT),
                .dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                .dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                .oldLayout = depth->currentLayout,
                .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                .image = depth->image,
                .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, (u32)(depth->mipCount > 0 ? depth->mipCount : 1), 0, (u32)(depth->arrayLayers > 0 ? depth->arrayLayers : 1)},
            };
            depth->currentLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }
    }

    if (barrierCount > 0)
    {
        vk.CmdPipelineBarrier2(cmdBuffer, &(VkDependencyInfo){
                                              VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                              .imageMemoryBarrierCount = barrierCount,
                                              .pImageMemoryBarriers = batchedBarriers,
                                          });
    }

    if (depth && depth->image && depth->sampleImage && twinWanted)
        rlvkCopyDepthTwin(cmdBuffer, depth, id);

    // Return lazily to the swapchain scope (do NOT open VkRenderPass until first draw/clear).
    rlvkSetSwapchainScopeMeta();
    RLVK.scopeOpen = false;
    RLVK.pendingClearColor = false;
    RLVK.pendingClearDepth = false;
}

// Refresh a CLOSED depth source without reopening its pass (or repeating its MSAA resolve).
static bool rlvkRefreshDepthTwin(u32 textureSlot, u32 profileSlot)
{
    if (!textureSlot || textureSlot >= RLVK_MAX_TEXTURE_SLOTS)
        return false;
    rlvkTextureSlot *depth = &RLVK.textureSlots[textureSlot];
    u32 openFb = RLVK.scope.fbSlot;
    if (RLVK.frameActive && openFb && openFb < RLVK_MAX_FRAMEBUFFER_SLOTS &&
        RLVK.fbSlots[openFb].hasDepth && RLVK.fbSlots[openFb].depthTexture == textureSlot)
        return false; // preserve the prior materialized snapshot while its source is open
    if (!depth->sampleImage)
        return true;
    if (!depth->sampleDirty && depth->sampleLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
    {
        depth->sampleDeferredFb = 0;
        return true;
    }
    if (!RLVK.frameActive || !depth->image || depth->currentLayout == VK_IMAGE_LAYOUT_UNDEFINED)
        return false;

    u32 frameIndex = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
    VkCommandBuffer cmdBuffer = RLVK.cmdBuffers[frameIndex];
    bool wasOpen = RLVK.scopeOpen;
    if (openFb)
        rlDisableFramebuffer();
    rlvkCloseScopeIfOpen(cmdBuffer);
    VkImageMemoryBarrier2 barriers[2] = {
        {
            VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            .srcAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
            .dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT,
            .oldLayout = depth->currentLayout,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            .image = depth->image,
            .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1},
        },
        {
            VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
            .srcAccessMask = depth->sampleLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT : 0,
            .dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
            .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .oldLayout = depth->sampleLayout,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .image = depth->sampleImage,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
        },
    };
    vk.CmdPipelineBarrier2(cmdBuffer, &(VkDependencyInfo){
                                          VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                          .imageMemoryBarrierCount = 2,
                                          .pImageMemoryBarriers = barriers,
                                      });
    rlvkCopyDepthTwin(cmdBuffer, depth, profileSlot);
    depth->sampleWantedFrame = RLVK.frameCounter + 1;
    if (openFb)
        rlEnableFramebuffer(openFb);
    if (wasOpen)
        rlvkEnsureScopeOpen();
    return true;
}

bool rlvkRefreshFramebufferDepthTexture(unsigned int fbId)
{
    if (!isGpuReady || fbId == 0 || fbId >= RLVK_MAX_FRAMEBUFFER_SLOTS)
        return false;
    rlvkFramebufferSlot *f = &RLVK.fbSlots[fbId];
    if (!f->inUse || !f->hasDepth || !f->depthTexture ||
        f->depthTexture >= RLVK_MAX_TEXTURE_SLOTS || !RLVK.textureSlots[f->depthTexture].image)
        return false;
    return rlvkRefreshDepthTwin(f->depthTexture, fbId);
}

static void rlvkCloseScopeIfOpen(VkCommandBuffer cmdBuffer)
{
    if (!RLVK.scopeOpen)
        return;
    rlvkProfileEndScope();
    vkCmdEndRenderPass(cmdBuffer);
    RLVK.scopeOpen = false;
}

static void rlvkSetSwapchainScopeMeta(void)
{
    RLVK.scope.fbSlot = 0;
    RLVK.scope.width = RLVK.swapchainExtent.width;
    RLVK.scope.height = RLVK.swapchainExtent.height;
    RLVK.scope.colorCount = 1;
    RLVK.scope.colorFormats[0] = RLVK.swapchainFormat;
    RLVK.scope.samples = (u32)RLVK.msaaSamples;
    RLVK.scope.depthResolve = false;
    RLVK.scope.flipY = false;
}

static void rlvkOpenSwapchainScope(VkCommandBuffer cmdBuffer)
{
    u32 frameIndex = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
    bool msaa = (RLVK.msaaSamples > 1);
    VkImageView scopeViews[3];
    u32 scopeViewCount = 0;
    scopeViews[scopeViewCount++] = msaa ? RLVK.msaaView[frameIndex] : RLVK.interView[frameIndex];
    if (msaa)
        scopeViews[scopeViewCount++] = RLVK.interView[frameIndex];
    scopeViews[scopeViewCount++] = RLVK.depthView[frameIndex];

    bool firstOpen = !RLVK.swapchainInitialized;
    bool clearColor = firstOpen || RLVK.pendingClearColor;
    bool clearDepth = firstOpen || RLVK.pendingClearDepth;

    rlvkRenderPassKey rpKey = {0};
    rpKey.colorFormats[0] = RLVK.swapchainFormat;
    rpKey.depthFormat = RLVK.depthFormat;
    rpKey.colorCount = 1;
    rpKey.samples = msaa ? 4 : 1;
    rpKey.colorLoad = clearColor ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    rpKey.depthLoad = clearDepth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    rpKey.depthStore = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    rpKey.hasResolve = msaa ? 1 : 0;

    VkClearValue clearColorVal = {.color = {.float32 = {
                                                RLVK.pendingClearColor ? RLVK.pendingClearColorValue[0] : RLVK.State.clearR / 255.0f,
                                                RLVK.pendingClearColor ? RLVK.pendingClearColorValue[1] : RLVK.State.clearG / 255.0f,
                                                RLVK.pendingClearColor ? RLVK.pendingClearColorValue[2] : RLVK.State.clearB / 255.0f,
                                                RLVK.pendingClearColor ? RLVK.pendingClearColorValue[3] : RLVK.State.clearA / 255.0f}}};
    VkClearValue clearDepthVal = {.depthStencil = {1.0f, 0}};

    rlvkBeginScopeRenderPass(cmdBuffer, &rpKey, scopeViews, scopeViewCount,
                             RLVK.swapchainExtent.width, RLVK.swapchainExtent.height,
                             clearColor ? &clearColorVal : NULL,
                             clearDepth ? &clearDepthVal : NULL, 0);
    rlvkSetSwapchainScopeMeta();
    if (!RLVK.scopeOpen) return;
    RLVK.swapchainInitialized = true;
    RLVK.pendingClearColor = false;
    RLVK.pendingClearDepth = false;
    if (rlvkDebugFlag("RLVK_DEBUG_FBO", &s_dbgFbo))
        TRACELOG(RL_LOG_WARNING, "VKDBG frameOPEN fc=%llu img=%u", (ull)RLVK.frameCounter, RLVK.currentImageIndex);
}

static void rlvkOpenFboScope(VkCommandBuffer cmdBuffer, u32 id)
{
    rlvkFramebufferSlot *f = &RLVK.fbSlots[id];
    rlvkTextureSlot *colors[8] = {0};
    rlvkTextureSlot *depth = NULL;
    u32 colorCount = rlvkGetFramebufferAttachments(f, colors, &depth);
    rlvkTextureSlot *color = colorCount ? colors[0] : NULL;
    if (!color && !depth)
        return;

    VkImageMemoryBarrier2 batchedBarriers[11];
    u32 barrierCount = 0;

    bool fbMsaa = rlvkFramebufferUsesMsaa(f, colorCount, depth);
    if (fbMsaa)
    {
        if (f->msColorLayout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
        {
            batchedBarriers[barrierCount++] = (VkImageMemoryBarrier2){
                VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                .srcAccessMask = 0,
                .dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                .dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                .oldLayout = f->msColorLayout,
                .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                .image = f->msColorImage,
                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
            };
            f->msColorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
        if (f->msDepthImage && (f->msDepthLayout != VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL))
        {
            batchedBarriers[barrierCount++] = (VkImageMemoryBarrier2){
                VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                .srcStageMask = VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                .srcAccessMask = 0,
                .dstStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                .dstAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                .oldLayout = f->msDepthLayout,
                .newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                .image = f->msDepthImage,
                .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1},
            };
            f->msDepthLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        }
    }

    for (u32 c = 0; c < colorCount; c++)
    {
        if (colors[c]->currentLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
            continue;
        VkImageLayout oldL = colors[c]->currentLayout;
        bool wasRead = (oldL == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        bool wasGeneral = (oldL == VK_IMAGE_LAYOUT_GENERAL);
        batchedBarriers[barrierCount++] = (VkImageMemoryBarrier2){
            VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask = wasGeneral ? VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT
                            : wasRead  ? (VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT)
                                       : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
            .srcAccessMask = wasGeneral ? (VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT)
                             : wasRead  ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT
                                        : 0,
            .dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            .dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
            .oldLayout = oldL,
            .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .image = colors[c]->image,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, (u32)(colors[c]->mipCount > 0 ? colors[c]->mipCount : 1), 0, (u32)(colors[c]->arrayLayers > 0 ? colors[c]->arrayLayers : 1)},
        };
        colors[c]->currentLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }

    if (depth && depth->image && depth->currentLayout != VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL)
    {
        bool wasSampled = (depth->currentLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        batchedBarriers[barrierCount++] = (VkImageMemoryBarrier2){
            VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask = wasSampled
                                ? (VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT)
                                : (VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT),
            .srcAccessMask = wasSampled ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT : 0,
            // Depth resolve writes execute in COLOR_ATTACHMENT_OUTPUT.
            .dstStageMask = fbMsaa ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT :
                VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
            .dstAccessMask = fbMsaa ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT :
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            .oldLayout = wasSampled ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            .image = depth->image,
            .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, (u32)(depth->mipCount > 0 ? depth->mipCount : 1), 0, (u32)(depth->arrayLayers > 0 ? depth->arrayLayers : 1)},
        };
        depth->currentLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    }

    if (barrierCount > 0)
    {
        vk.CmdPipelineBarrier2(cmdBuffer, &(VkDependencyInfo){
                                              VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                              .imageMemoryBarrierCount = barrierCount,
                                              .pImageMemoryBarriers = batchedBarriers,
                                          });
    }

    int fbMip = color ? f->colorMips[0] : f->depthMip;
    int rawW = color ? color->width : depth->width;
    int rawH = color ? color->height : depth->height;
    int fbW = (rawW >> fbMip) > 1 ? (rawW >> fbMip) : 1;
    int fbH = (rawH >> fbMip) > 1 ? (rawH >> fbMip) : 1;
    bool fbHasDepth = (depth && depth->image);
    VkImageView scopeViews[RLVK_MAX_SCOPE_ATTACHMENTS];
    u32 scopeViewCount = 0;

    rlvkRenderPassKey rpKey = {0};
    if (fbMsaa)
    {
        scopeViews[scopeViewCount++] = f->msColorView;
        rpKey.colorFormats[0] = colors[0]->format;
        scopeViews[scopeViewCount++] = (f->colorLayers[0] >= 0 || f->colorMips[0] > 0 || colors[0]->mipCount > 1 || colors[0]->arrayLayers > 1)
                                           ? rlvkGetTextureLayerView(colors[0], f->colorMips[0], f->colorLayers[0] >= 0 ? f->colorLayers[0] : 0)
                                           : colors[0]->view;
    }
    else
    {
        for (u32 c = 0; c < colorCount; c++)
        {
            // Match actual channel index in f->colorTextures for layer/mip metadata
            int layer = f->colorLayers[c];
            int mip = f->colorMips[c];
            VkImageView cv = (layer >= 0 || colors[c]->mipCount > 1 || colors[c]->viewType == VK_IMAGE_VIEW_TYPE_CUBE || colors[c]->viewType == VK_IMAGE_VIEW_TYPE_2D_ARRAY)
                                 ? rlvkGetTextureLayerView(colors[c], mip, layer >= 0 ? layer : 0)
                                 : colors[c]->view;
            scopeViews[scopeViewCount++] = cv;
            rpKey.colorFormats[c] = colors[c]->format;
        }
    }
    bool fbMsaaDepth = fbMsaa && fbHasDepth && (f->msDepthImage != VK_NULL_HANDLE);
    VkImageView dv = VK_NULL_HANDLE;
    if (fbHasDepth)
    {
        dv = (f->depthLayer >= 0 || depth->mipCount > 1 || depth->viewType == VK_IMAGE_VIEW_TYPE_2D_ARRAY)
                 ? rlvkGetTextureLayerView(depth, f->depthMip, f->depthLayer >= 0 ? f->depthLayer : 0)
                 : depth->view;
    }
    if (fbMsaaDepth)
    {
        scopeViews[scopeViewCount++] = f->msDepthView;
        scopeViews[scopeViewCount++] = dv;
    }
    else if (fbHasDepth)
        scopeViews[scopeViewCount++] = dv;

    rpKey.depthFormat = fbHasDepth ? depth->format : VK_FORMAT_UNDEFINED;
    rpKey.colorCount = (unsigned char)colorCount;
    rpKey.samples = fbMsaa ? f->samples : 1;
    rpKey.hasResolve = fbMsaa ? 1 : 0;
    rpKey.hasDepthResolve = fbMsaaDepth ? 1 : 0;
    rpKey.colorLoad = RLVK.pendingClearColor ? VK_ATTACHMENT_LOAD_OP_CLEAR
                      : f->discardOnBegin    ? VK_ATTACHMENT_LOAD_OP_DONT_CARE
                                             : VK_ATTACHMENT_LOAD_OP_LOAD;
    rpKey.depthLoad = RLVK.pendingClearDepth ? VK_ATTACHMENT_LOAD_OP_CLEAR
                      : f->discardOnBegin    ? VK_ATTACHMENT_LOAD_OP_DONT_CARE
                                             : VK_ATTACHMENT_LOAD_OP_LOAD;
    rpKey.depthStore = VK_ATTACHMENT_STORE_OP_STORE;

    VkClearValue clearColorVal = {.color = {.float32 = {
                                                RLVK.pendingClearColorValue[0], RLVK.pendingClearColorValue[1],
                                                RLVK.pendingClearColorValue[2], RLVK.pendingClearColorValue[3]}}};
    VkClearValue clearDepthVal = {.depthStencil = {1.0f, 0}};

    rlvkBeginScopeRenderPass(cmdBuffer, &rpKey, scopeViews, scopeViewCount, (u32)fbW, (u32)fbH,
                             RLVK.pendingClearColor ? &clearColorVal : NULL,
                             RLVK.pendingClearDepth ? &clearDepthVal : NULL, id);
    if (!RLVK.scopeOpen) return;
    RLVK.pendingClearColor = false;
    RLVK.pendingClearDepth = false;
}

static void rlvkEnsureScopeOpen(void)
{
    if (RLVK.scopeOpen || !RLVK.frameActive)
        return;
    u32 frameIndex = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
    VkCommandBuffer cmdBuffer = RLVK.cmdBuffers[frameIndex];
    if (RLVK.scope.fbSlot == 0)
        rlvkOpenSwapchainScope(cmdBuffer);
    else
        rlvkOpenFboScope(cmdBuffer, RLVK.scope.fbSlot);
}

// Wait only for submitted slots. A failed submit can leave a fence unsignaled forever.
static void rlvkWaitInFlightFrames(void)
{
    if (RLVK.frameFailed) return;
    u32 recording = RLVK.frameActive ? (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT) : UINT32_MAX;
    for (u32 i = 0; i < RLVK_FRAME_INDEX_COUNT; i++)
        if ((i != recording) && (RLVK.frameFences[i] != VK_NULL_HANDLE))
            if (rlvkProfileWaitFences(RLVK.device, 1, &RLVK.frameFences[i], VK_TRUE, UINT64_MAX) != VK_SUCCESS)
            { rlvkStopFrame("fence wait"); return; }
}

// Submit the current recording, wait for it, resume recording in the same frame (same arena and
// swapchain image). Host reads of GPU-written resources need every RECORDED command executed
// first, matching GL's in-order reads; vkDeviceWaitIdle cannot run work that was never submitted.
static void rlvkFlushFrame(void)
{
    if (!RLVK.frameActive)
        return;
    u32 frameIndex = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
    if (s_gpuPool != VK_NULL_HANDLE)
        s_gpuFragmented[frameIndex] = true;
    VkCommandBuffer cmdBuffer = RLVK.cmdBuffers[frameIndex];

    // Close any open FBO scope through its normal path (attachment layout transitions), then
    // suspend the swapchain scope
    u32 openFb = RLVK.scope.fbSlot;
    if (openFb)
        rlDisableFramebuffer();
    rlvkCloseScopeIfOpen(cmdBuffer);
    if (vk.EndCommandBuffer(cmdBuffer) != VK_SUCCESS ||
        vkResetFences(RLVK.device, 1, &RLVK.frameFences[frameIndex]) != VK_SUCCESS)
    { rlvkStopFrame("flush end"); return; }
    // The acquired image is only used by the final blit, so wait at presentation.
    if (vk.QueueSubmit2(RLVK.graphicsQueue, 1, &(VkSubmitInfo2){
                                               VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
                                               .commandBufferInfoCount = 1,
                                               .pCommandBufferInfos = &(VkCommandBufferSubmitInfo){VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = cmdBuffer},
                                           },
                    RLVK.frameFences[frameIndex]) != VK_SUCCESS ||
        rlvkProfileWaitFences(RLVK.device, 1, &RLVK.frameFences[frameIndex], VK_TRUE, UINT64_MAX) != VK_SUCCESS)
    { rlvkStopFrame("flush submit/wait"); return; }
    RLVK.arenaOffset[frameIndex] = 0; // the drained submission consumed all arena data: reuse from the start

    // Resume recording into the same frame: fresh command buffer, content preserved (LOAD)
    if (vkResetCommandPool(RLVK.device, RLVK.cmdPools[frameIndex], 0) != VK_SUCCESS ||
        vk.BeginCommandBuffer(cmdBuffer, &(VkCommandBufferBeginInfo){
                                         VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT}) != VK_SUCCESS)
    { rlvkStopFrame("resume"); return; }
    RLVK.boundPipeline = VK_NULL_HANDLE;                    // pipeline binding is command-buffer state too
    memset(RLVK.pushedView, 0, sizeof(RLVK.pushedView));    // push-descriptor state resets with the command buffer
    memset(RLVK.pushedSsbo, 0xFF, sizeof(RLVK.pushedSsbo)); // graphics-SSBO pushes die with the cb too (0xFF = never pushed)
    s_pipelineFastValid = false;
    RLVK.State.cbEpoch++;
    memset(RLVK.pushedSampler, 0, sizeof(RLVK.pushedSampler));
    s_viewportValid = false;
    s_bindingValid = false;
    // Pool-ring fallback: the drained submission released every snapshot set; the arena reset
    // also invalidated the shadowed UBO regions
    memset(RLVK.shadowUbo, 0, sizeof(RLVK.shadowUbo));
    RLVK.set0Dirty = true;
    rlvkResetGraphicsPool(frameIndex);
    rlvkResetComputeCache();
    if (RLVK.computeDescPools[frameIndex])
        vkResetDescriptorPool(RLVK.device, RLVK.computeDescPools[frameIndex], 0);
    if (RLVK.computeImageDescPools[frameIndex])
        vkResetDescriptorPool(RLVK.device, RLVK.computeImageDescPools[frameIndex], 0);

    // Host writes made after this point (arena bump continues) must be visible again
    vk.CmdPipelineBarrier2(cmdBuffer, &(VkDependencyInfo){
                                          VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                          .memoryBarrierCount = 1,
                                          .pMemoryBarriers = &(VkMemoryBarrier2){
                                              VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
                                              .srcStageMask = VK_PIPELINE_STAGE_2_HOST_BIT,
                                              .srcAccessMask = VK_ACCESS_2_HOST_WRITE_BIT,
                                              .dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT | VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                              .dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT,
                                          },
                                      });

    if (openFb)
        rlEnableFramebuffer(openFb);
    else
        rlvkSetSwapchainScopeMeta();
}

// PASS MARK (RLVK_PASS_MARK env, off by default): per-pass GPU cost where timestamp queries are
// useless (MoltenVK/Intel returns all-zero timestamps, see RLVK_GPU_TRACE). Each mark submits the
// recording and waits for the GPU, so the CPU wall time since the previous mark IS that pass's GPU
// time. The frame total is inflated (pipeline serialized) — read the ratios, not the sum.
// Call between passes; an open FBO scope is closed and reopened by rlvkFlushFrame. A mark labelled
// "frame_end" every 120th hit prints the averaged table and resets it.
#define RLVK_PASS_MARK_MAX 64
typedef struct rlvkPassGeometry
{
    u64 draws, indirect, vertices, triangles;
} rlvkPassGeometry;

static int s_dbgMark = -1;
static rlvkPassGeometry s_markGeometry;

// Count commands actually emitted. Indexed vertices are submitted references,
// not unique vertices or VS invocations. Never stall to read indirect buffers.
static inline void rlvkPassDraw(u32 vertices, u32 triangles, u32 instances, bool indirect)
{
    if (s_dbgMark != 1) return;
    s_markGeometry.draws++;
    s_markGeometry.indirect += indirect;
    s_markGeometry.vertices += (u64)vertices * instances;
    s_markGeometry.triangles += (u64)triangles * instances;
}

void rlvkPassMark(const char *label)
{
    static struct
    {
        char name[48];
        f64 sumMs;
        u32 hits;
        rlvkPassGeometry geometry;
    } s_marks[RLVK_PASS_MARK_MAX];
    static int s_markCount = 0;
    static u32 s_endHits = 0;
    static f64 s_last = 0.0;
    if (!rlvkDebugFlag("RLVK_PASS_MARK", &s_dbgMark) || !RLVK.frameActive || !label)
        return;

    rlDrawRenderBatchActive();
    rlvkWaitInFlightFrames();
    rlvkFlushFrame();
    f64 now = rlvkProfileNow();

    if (strcmp(label, "frame_start") != 0 && s_last > 0.0)
    {
        int i = 0;
        while (i < s_markCount && strcmp(s_marks[i].name, label) != 0)
            i++;
        if (i == s_markCount && s_markCount < RLVK_PASS_MARK_MAX)
        {
            strncpy(s_marks[i].name, label, sizeof(s_marks[i].name) - 1);
            s_marks[i].name[sizeof(s_marks[i].name) - 1] = '\0';
            s_markCount++;
        }
        if (i < s_markCount)
        {
            s_marks[i].sumMs += now - s_last;
            s_marks[i].hits++;
            s_marks[i].geometry.draws += s_markGeometry.draws;
            s_marks[i].geometry.indirect += s_markGeometry.indirect;
            s_marks[i].geometry.vertices += s_markGeometry.vertices;
            s_marks[i].geometry.triangles += s_markGeometry.triangles;
        }
    }
    // The first mark and frame_start establish boundaries. Discard only
    // out-of-interval geometry there, retaining all measured label totals.
    s_markGeometry = (rlvkPassGeometry){0};
    if (strcmp(label, "frame_end") == 0 && ++s_endHits >= 120)
    {
        f64 total = 0.0;
        for (int i = 0; i < s_markCount; i++)
            total += s_marks[i].sumMs / (s_marks[i].hits ? s_marks[i].hits : 1);
        TRACELOG(RL_LOG_WARNING, "VKPASS drained total=%.2fms (serialized; compare ratios)", total);
        for (int i = 0; i < s_markCount; i++)
        {
            f64 ms = s_marks[i].sumMs / (s_marks[i].hits ? s_marks[i].hits : 1);
            (void)ms;
            TRACELOG(RL_LOG_WARNING, "VKPASS %-16s %7.3f ms %5.1f%%", s_marks[i].name, ms, total > 0.0 ? 100.0 * ms / total : 0.0);
            TRACELOG(RL_LOG_WARNING, "VKGEOM %s hits=%u draws=%llu indirect=%llu vertices=%llu triangles=%llu",
                     s_marks[i].name, s_marks[i].hits, (unsigned long long)s_marks[i].geometry.draws,
                     (unsigned long long)s_marks[i].geometry.indirect, (unsigned long long)s_marks[i].geometry.vertices,
                     (unsigned long long)s_marks[i].geometry.triangles);
            s_marks[i].geometry = (rlvkPassGeometry){0};
            s_marks[i].sumMs = 0.0;
            s_marks[i].hits = 0;
        }
        s_endHits = 0;
    }
    s_last = rlvkProfileNow();
}

// return the active render texture (fbo)
unsigned int rlGetActiveFramebuffer(void) { return RLVK.State.currentFramebufferSlot; }
// Activate multiple draw color buffers
// NOTE: One color buffer is always active by default
void rlActiveDrawBuffers(int count) { (void)count; }
// Depth-only blit (GL_DEPTH_BUFFER_BIT) from the READ framebuffer's depth texture into the
// current scope's depth target - deferred rendering copies gbuffer depth to the backbuffer so
// forward geometry depth-tests against it. Color blits unimplemented (nothing exercises them).
void rlBlitFramebuffer(int srcX, int srcY, int srcWidth, int srcHeight, int dstX, int dstY, int dstWidth, int dstHeight, int bufferMask)
{
    (void)srcX;
    (void)srcY;
    (void)dstX;
    (void)dstY;
    if (!(bufferMask & 0x00000100))
        return; // GL_DEPTH_BUFFER_BIT only
    if (!RLVK.frameActive || RLVK.blitReadFb == 0 || RLVK.blitReadFb >= RLVK_MAX_FRAMEBUFFER_SLOTS)
        return;
    // vkCmdBlitImage forbids multisampled destination images (VUID-vkCmdBlitImage-dstImage-00234)
    if (RLVK.scope.fbSlot != 0 || RLVK.msaaSamples > 1)
        return;
    rlvkFramebufferSlot *src = &RLVK.fbSlots[RLVK.blitReadFb];
    if (!src->hasDepth || !src->depthTexture || src->depthTexture >= RLVK_MAX_TEXTURE_SLOTS)
        return;
    rlvkTextureSlot *srcDepth = &RLVK.textureSlots[src->depthTexture];
    if (!srcDepth->image || srcDepth->currentLayout == VK_IMAGE_LAYOUT_UNDEFINED)
        return;

    u32 frameIndex = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
    VkCommandBuffer cmdBuffer = RLVK.cmdBuffers[frameIndex];

    if (!RLVK.swapchainInitialized)
        rlvkEnsureScopeOpen();
    rlvkCloseScopeIfOpen(cmdBuffer);

    VkImageLayout originalSrcLayout = srcDepth->currentLayout;
    bool wasAttachment = (originalSrcLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);

    vk.CmdPipelineBarrier2(cmdBuffer, &(VkDependencyInfo){
                                          VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                          .imageMemoryBarrierCount = 2,
                                          .pImageMemoryBarriers = (VkImageMemoryBarrier2[]){
                                              {
                                                  VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                                                  .srcStageMask = wasAttachment ? (VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT) : VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                                  .srcAccessMask = wasAttachment ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT : VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                                                  .dstStageMask = VK_PIPELINE_STAGE_2_BLIT_BIT,
                                                  .dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT,
                                                  .oldLayout = originalSrcLayout,
                                                  .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                                  .image = srcDepth->image,
                                                  .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1},
                                              },
                                              {
                                                  VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                                                  .srcStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                                  .srcAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                                                  .dstStageMask = VK_PIPELINE_STAGE_2_BLIT_BIT,
                                                  .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                                  .oldLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                                                  .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                                  .image = RLVK.depthImage[frameIndex],
                                                  .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1},
                                              },
                                          },
                                      });

    vk.CmdBlitImage(cmdBuffer, srcDepth->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    RLVK.depthImage[frameIndex], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                    &(VkImageBlit){
                        .srcSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1},
                        .srcOffsets = {{0, 0, 0}, {srcWidth, srcHeight, 1}},
                        .dstSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1},
                        .dstOffsets = {{0, 0, 0}, {dstWidth, dstHeight, 1}},
                    },
                    VK_FILTER_NEAREST);

    vk.CmdPipelineBarrier2(cmdBuffer, &(VkDependencyInfo){
                                          VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                          .imageMemoryBarrierCount = 2,
                                          .pImageMemoryBarriers = (VkImageMemoryBarrier2[]){
                                              {
                                                  VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                                                  .srcStageMask = VK_PIPELINE_STAGE_2_BLIT_BIT,
                                                  .srcAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT,
                                                  .dstStageMask = wasAttachment ? (VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT) : VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                                  .dstAccessMask = wasAttachment ? (VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT) : VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                                                  .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                                  .newLayout = originalSrcLayout,
                                                  .image = srcDepth->image,
                                                  .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1},
                                              },
                                              {
                                                  VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                                                  .srcStageMask = VK_PIPELINE_STAGE_2_BLIT_BIT,
                                                  .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                                  .dstStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                                                  .dstAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                                                  .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                                  .newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                                                  .image = RLVK.depthImage[frameIndex],
                                                  .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1},
                                              },
                                          },
                                      });

    srcDepth->currentLayout = originalSrcLayout;
    RLVK.swapchainInitialized = true;
    RLVK.blitReadFb = 0;
}
// Bind framebuffer object (fbo)
void rlBindFramebuffer(unsigned int target, unsigned int fb)
{
    if (target == RL_READ_FRAMEBUFFER)
        RLVK.blitReadFb = fb; // source for rlBlitFramebuffer
    else if (fb == 0)
        rlDisableFramebuffer();
    else
        rlEnableFramebuffer(fb);
}

// Enable color blending
void rlEnableColorBlend(void)
{
    if (!RLVK.State.colorBlendEnabled)
    {
        RLVK.State.colorBlendEnabled = true;
        RLVK.State.stateGeneration++;
    }
}
// Disable color blending
void rlDisableColorBlend(void)
{
    if (RLVK.State.colorBlendEnabled)
    {
        RLVK.State.colorBlendEnabled = false;
        RLVK.State.stateGeneration++;
    }
}
// Enable depth test
void rlEnableDepthTest(void)
{
    if (!RLVK.State.depthTest)
    {
        RLVK.State.depthTest = true;
        RLVK.State.stateGeneration++;
    }
}
// Disable depth test
void rlDisableDepthTest(void)
{
    if (RLVK.State.depthTest)
    {
        RLVK.State.depthTest = false;
        RLVK.State.stateGeneration++;
    }
}
// Enable depth write
void rlEnableDepthMask(void)
{
    if (!RLVK.State.depthWrite)
    {
        RLVK.State.depthWrite = true;
        RLVK.State.stateGeneration++;
    }
}
// Disable depth write
void rlDisableDepthMask(void)
{
    if (RLVK.State.depthWrite)
    {
        RLVK.State.depthWrite = false;
        RLVK.State.stateGeneration++;
    }
}
// Enable backface culling
void rlEnableBackfaceCulling(void)
{
    if (!RLVK.State.cullEnabled)
    {
        RLVK.State.cullEnabled = true;
        RLVK.State.stateGeneration++;
    }
}
// Disable backface culling
void rlDisableBackfaceCulling(void)
{
    if (RLVK.State.cullEnabled)
    {
        RLVK.State.cullEnabled = false;
        RLVK.State.stateGeneration++;
    }
}
// Set color mask active for screen read/draw
void rlColorMask(bool r, bool g, bool b, bool a)
{
    if (RLVK.State.colorMask[0] == r && RLVK.State.colorMask[1] == g &&
        RLVK.State.colorMask[2] == b && RLVK.State.colorMask[3] == a)
        return;
    if (RLVK.State.vertexCounter) rlDrawRenderBatchActive();
    RLVK.State.stateGeneration++;
    RLVK.State.colorMask[0] = r;
    RLVK.State.colorMask[1] = g;
    RLVK.State.colorMask[2] = b;
    RLVK.State.colorMask[3] = a;
}
// Set face culling mode
void rlSetCullFace(int mode)
{
    if (RLVK.State.cullMode != mode)
    {
        RLVK.State.cullMode = mode;
        RLVK.State.stateGeneration++;
    }
}
// Enable scissor test
void rlEnableScissorTest(void)
{
    if (!RLVK.State.scissorEnabled)
    {
        RLVK.State.scissorEnabled = true;
        RLVK.State.stateGeneration++;
    }
}
// Disable scissor test
void rlDisableScissorTest(void)
{
    if (RLVK.State.scissorEnabled)
    {
        RLVK.State.scissorEnabled = false;
        RLVK.State.stateGeneration++;
    }
}
// Scissor test
void rlScissor(int x, int y, int w, int h)
{
    if (RLVK.State.scissorX != x || RLVK.State.scissorY != y || RLVK.State.scissorW != w || RLVK.State.scissorH != h)
    {
        RLVK.State.scissorX = x;
        RLVK.State.scissorY = y;
        RLVK.State.scissorW = w;
        RLVK.State.scissorH = h;
        RLVK.State.stateGeneration++;
    }
}
// Enable point mode
void rlEnablePointMode(void)
{
    if (!RLVK.State.pointMode)
    {
        RLVK.State.pointMode = true;
        RLVK.State.stateGeneration++;
    }
}
// Disable point mode
void rlDisablePointMode(void)
{
    if (RLVK.State.pointMode)
    {
        RLVK.State.pointMode = false;
        RLVK.State.stateGeneration++;
    }
}
// Set the point drawing size
void rlSetPointSize(f32 s) { RLVK.State.pointSize = s; }
// Get the point drawing size
f32 rlGetPointSize(void) { return RLVK.State.pointSize; }
// Enable wire mode
void rlEnableWireMode(void)
{
    if (!RLVK.State.wireMode)
    {
        RLVK.State.wireMode = true;
        RLVK.State.stateGeneration++;
    }
}
// Disable wire mode
void rlDisableWireMode(void)
{
    if (RLVK.State.wireMode)
    {
        RLVK.State.wireMode = false;
        RLVK.State.stateGeneration++;
    }
}
// Set the line drawing width
void rlSetLineWidth(f32 w) { RLVK.State.lineWidth = w; }
// Get the line drawing width
f32 rlGetLineWidth(void) { return RLVK.State.lineWidth; }
// Enable line aliasing
void rlEnableSmoothLines(void) { RLVK.State.smoothLines = true; }
// Disable line aliasing
void rlDisableSmoothLines(void) { RLVK.State.smoothLines = false; }
// Enable stereo rendering
void rlEnableStereoRender(void) { RLVK.State.stereoRender = true; }
// Disable stereo rendering
void rlDisableStereoRender(void) { RLVK.State.stereoRender = false; }
// Check if stereo render is enabled
bool rlIsStereoRenderEnabled(void) { return RLVK.State.stereoRender; }

// Clear color buffer with color
void rlClearColor(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    RLVK.State.clearR = r;
    RLVK.State.clearG = g;
    RLVK.State.clearB = b;
    RLVK.State.clearA = a;
}

// Clear used screen buffers. Like glClear(), the active write masks apply:
// a colour-only layer clear must not erase a shared scene depth attachment.
void rlClearScreenBuffers(void)
{
    if (!RLVK.frameActive)
        return;
    u32 frameIndex = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
    VkCommandBuffer cmdBuffer = RLVK.cmdBuffers[frameIndex];
    // Build the clear list from what the current scope actually has attached: the swapchain
    // scope always has color+depth; an FBO may lack either (depth-only shadowmaps have no color)
    bool hasColor = true, hasDepth = true;
    if (RLVK.scope.fbSlot != 0 && RLVK.scope.fbSlot < RLVK_MAX_FRAMEBUFFER_SLOTS)
    {
        rlvkFramebufferSlot *f = &RLVK.fbSlots[RLVK.scope.fbSlot];
        hasColor = (f->colorCount > 0) && (f->colorTextures[0] < RLVK_MAX_TEXTURE_SLOTS) && RLVK.textureSlots[f->colorTextures[0]].image;
        hasDepth = f->hasDepth && (f->depthTexture < RLVK_MAX_TEXTURE_SLOTS) && RLVK.textureSlots[f->depthTexture].image;
    }
    // R2: If the scope render pass hasn't opened yet, fuse ClearBackground() into LOAD_OP_CLEAR.
    if (!RLVK.scopeOpen)
    {
        if (hasColor)
        {
            RLVK.pendingClearColor = true;
            RLVK.pendingClearColorValue[0] = RLVK.State.clearR / 255.0f;
            RLVK.pendingClearColorValue[1] = RLVK.State.clearG / 255.0f;
            RLVK.pendingClearColorValue[2] = RLVK.State.clearB / 255.0f;
            RLVK.pendingClearColorValue[3] = RLVK.State.clearA / 255.0f;
        }
        if (hasDepth && RLVK.State.depthWrite)
        {
            rlvkRecordDepthWrite();
            RLVK.pendingClearDepth = true;
        }
        return;
    }
    VkClearAttachment clears[9];
    u32 clearCount = 0;
    if (hasColor)
        for (u32 c = 0; c < RLVK.scope.colorCount && c < 8; c++)
            clears[clearCount++] = (VkClearAttachment){
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .colorAttachment = c,
                .clearValue = {.color = {.float32 = {
                                             RLVK.State.clearR / 255.0f, RLVK.State.clearG / 255.0f,
                                             RLVK.State.clearB / 255.0f, RLVK.State.clearA / 255.0f}}}};
    if (hasDepth && RLVK.State.depthWrite)
    {
        rlvkRecordDepthWrite();
        clears[clearCount++] = (VkClearAttachment){
            .aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
            .clearValue = {.depthStencil = {1.0f, 0}}};
    }
    if (clearCount)
        vkCmdClearAttachments(cmdBuffer, clearCount, clears,
                              1, &(VkClearRect){{{0, 0}, {RLVK.scope.width, RLVK.scope.height}}, 0, 1});
}

// Check and log OpenGL error codes
void rlCheckErrors(void)
{
    // TODO(vk): drain VK_DEBUG_UTILS messenger callbacks.
}

// Set blend mode
void rlSetBlendMode(int mode)
{
    if ((RLVK.State.blendMode != mode) || ((mode == RL_BLEND_CUSTOM || mode == RL_BLEND_CUSTOM_SEPARATE) && RLVK.State.customBlendModified))
    {
        RLVK.State.stateGeneration++;
        rlDrawRenderBatch(RLVK.currentBatch); // flush geometry drawn with the previous mode
        RLVK.State.blendMode = mode;
        RLVK.State.customBlendModified = false;
    }
}
// Set blending mode factor and equation
void rlSetBlendFactors(int srcF, int dstF, int eq)
{
    if (RLVK.State.blendSrc != srcF || RLVK.State.blendDst != dstF || RLVK.State.blendEq != eq)
    {
        RLVK.State.stateGeneration++;
        RLVK.State.blendSrc = srcF;
        RLVK.State.blendDst = dstF;
        RLVK.State.blendEq = eq;
        RLVK.State.customBlendModified = true;
    }
}
// Set blending mode factor and equation separately for RGB and alpha
void rlSetBlendFactorsSeparate(int srcRGB, int dstRGB, int srcA, int dstA, int eqRGB, int eqA)
{
    if (RLVK.State.blendSrcRGB != srcRGB || RLVK.State.blendDstRGB != dstRGB ||
        RLVK.State.blendSrcA != srcA || RLVK.State.blendDstA != dstA ||
        RLVK.State.blendEqRGB != eqRGB || RLVK.State.blendEqA != eqA)
    {
        RLVK.State.stateGeneration++;
        RLVK.State.blendSrcRGB = srcRGB;
        RLVK.State.blendDstRGB = dstRGB;
        RLVK.State.blendSrcA = srcA;
        RLVK.State.blendDstA = dstA;
        RLVK.State.blendEqRGB = eqRGB;
        RLVK.State.blendEqA = eqA;
        RLVK.State.customBlendModified = true;
    }
}
