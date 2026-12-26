//----------------------------------------------------------------------------------
// rlvk.h implementation fragment: Render-Pass Timing Telemetry (non-blocking GPU timestamps)
//
// Part of the rlvk single-header backend. NOT a standalone header - it is textually
// included by rlvk.h inside the ONE RLVK_IMPLEMENTATION translation unit. No include
// guard: order is fixed by the #include chain in rlvk.h. Do not #include directly.
//----------------------------------------------------------------------------------

#define RLVK_MAX_PASS_TIMERS 32

typedef struct rlvkPassTimerEntry
{
    const char *label;
    f64 cpuStartNs;
    f32 lastMs;
    bool hasGpu;
    u64 epoch;
} rlvkPassTimerEntry;

static struct
{
    VkQueryPool pools[RLVK_FRAME_INDEX_COUNT];
    f32 timestampPeriodNs;
    rlvkPassTimerEntry active[RLVK_FRAME_INDEX_COUNT][RLVK_MAX_PASS_TIMERS];
    int activeCount[RLVK_FRAME_INDEX_COUNT];
    int openIndex;
    const char *publishedLabels[RLVK_MAX_PASS_TIMERS];
    f32 publishedMs[RLVK_MAX_PASS_TIMERS];
    bool publishedGpu[RLVK_MAX_PASS_TIMERS];
    int publishedCount;
    bool initialized;
} s_passTimers;

static f64 rlvkPassNowNs(void)
{
#if defined(__APPLE__)
    static mach_timebase_info_data_t tb = {0};
    if (tb.denom == 0)
        mach_timebase_info(&tb);
    return (f64)mach_absolute_time() * (f64)tb.numer / (f64)tb.denom;
#elif defined(_WIN32)
    return rlvkProfileNow() * 1e6;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (f64)ts.tv_sec * 1e9 + (f64)ts.tv_nsec;
#endif
}

static void rlvkInitPassTimers(void)
{
    memset(&s_passTimers, 0, sizeof(s_passTimers));
    s_passTimers.openIndex = -1;
    if (!RLVK.device || !RLVK.physicalDevice)
        return;

    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(RLVK.physicalDevice, &props);
    s_passTimers.timestampPeriodNs = props.limits.timestampPeriod;
    if (RLVK.Caps.queueTimestamps && s_passTimers.timestampPeriodNs > 0.0f)
    {
        for (int i = 0; i < RLVK_FRAME_INDEX_COUNT; i++)
        {
            VkResult r = vkCreateQueryPool(RLVK.device,
                                           &(VkQueryPoolCreateInfo){
                                               VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
                                               .queryType = VK_QUERY_TYPE_TIMESTAMP,
                                               .queryCount = RLVK_MAX_PASS_TIMERS * 2,
                                           },
                                           RLVK_ALLOC, &s_passTimers.pools[i]);
            if (r != VK_SUCCESS)
                s_passTimers.pools[i] = VK_NULL_HANDLE;
        }
    }
    s_passTimers.initialized = true;
}

static void rlvkClosePassTimers(void)
{
    if (RLVK.device)
    {
        for (int i = 0; i < RLVK_FRAME_INDEX_COUNT; i++)
        {
            if (s_passTimers.pools[i] != VK_NULL_HANDLE)
                vkDestroyQueryPool(RLVK.device, s_passTimers.pools[i], RLVK_ALLOC);
        }
    }
    memset(&s_passTimers, 0, sizeof(s_passTimers));
    s_passTimers.openIndex = -1;
}

static void rlvkPassTimersBeginFrame(VkCommandBuffer cmdBuffer, u32 frameIndex)
{
    if (!s_passTimers.initialized)
        return;

    // Harvest completed results for this fence-waited frame slot before resetting its pool.
    int count = s_passTimers.activeCount[frameIndex];
    if (count > 0)
    {
        u64 raw[RLVK_MAX_PASS_TIMERS * 4]; // (timestamp, availability) pairs
        bool gpuValid = false;
        memset(raw, 0, sizeof(raw));
        if (s_passTimers.pools[frameIndex] != VK_NULL_HANDLE && s_passTimers.timestampPeriodNs > 0.0f)
        {
            VkResult qr = vkGetQueryPoolResults(RLVK.device, s_passTimers.pools[frameIndex], 0,
                                                (u32)(count * 2), sizeof(raw), raw, sizeof(u64) * 2,
                                                VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
            // A pass ending inside an open scope has no end timestamp.
            // Its unavailable pair must not discard other completed passes.
            gpuValid = (qr == VK_SUCCESS || qr == VK_NOT_READY);
        }
        s_passTimers.publishedCount = count;
        for (int i = 0; i < count; i++)
        {
            rlvkPassTimerEntry *e = &s_passTimers.active[frameIndex][i];
            s_passTimers.publishedLabels[i] = e->label;
            f32 ms = e->lastMs;
            s_passTimers.publishedGpu[i] = false;
            if (gpuValid && e->hasGpu && raw[i * 4 + 1] && raw[i * 4 + 3] && raw[i * 4 + 2] >= raw[i * 4 + 0])
            {
                u64 delta = raw[i * 4 + 2] - raw[i * 4 + 0];
                f32 gpuMs = (f32)((f64)delta * (f64)s_passTimers.timestampPeriodNs * 1e-6);
                if (gpuMs > 0.0f)
                {
                    ms = gpuMs;
                    s_passTimers.publishedGpu[i] = true;
                }
            }
            s_passTimers.publishedMs[i] = ms;
            if (rlvkDebugFlag("RLVK_PROFILE", &s_dbgProfile) && s_profileFrames == 59)
                TRACELOG(RL_LOG_WARNING, "VKPROFILE pass=%s source=%s sample_ms=%.3f", e->label,
                         s_passTimers.publishedGpu[i] ? "gpu" : "host", ms);
        }
    }

    s_passTimers.activeCount[frameIndex] = 0;
    s_passTimers.openIndex = -1;
    if (s_passTimers.pools[frameIndex] != VK_NULL_HANDLE)
        vkCmdResetQueryPool(cmdBuffer, s_passTimers.pools[frameIndex], 0, RLVK_MAX_PASS_TIMERS * 2);
}

void rlvkPassBegin(const char *label)
{
    if (!isGpuReady || !s_passTimers.initialized || !RLVK.frameActive || !label)
        return;
    u32 frameIndex = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
    int idx = s_passTimers.activeCount[frameIndex];
    if (idx >= RLVK_MAX_PASS_TIMERS)
        return;

    rlvkPassTimerEntry *e = &s_passTimers.active[frameIndex][idx];
    e->label = label;
    e->epoch = RLVK.State.cbEpoch;
    e->cpuStartNs = rlvkPassNowNs();
    e->lastMs = 0.0f;
    e->hasGpu = false;
    s_passTimers.activeCount[frameIndex] = idx + 1;
    s_passTimers.openIndex = idx;

    if (s_passTimers.pools[frameIndex] != VK_NULL_HANDLE && !RLVK.scopeOpen)
    {
        vkCmdWriteTimestamp(RLVK.cmdBuffers[frameIndex], VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                            s_passTimers.pools[frameIndex], (u32)(idx * 2));
        e->hasGpu = true;
    }
}

void rlvkPassEnd(void)
{
    if (!isGpuReady || !s_passTimers.initialized || !RLVK.frameActive || s_passTimers.openIndex < 0)
        return;
    u32 frameIndex = (u32)(RLVK.frameCounter % RLVK_FRAME_INDEX_COUNT);
    int idx = s_passTimers.openIndex;
    s_passTimers.openIndex = -1;
    if (idx >= s_passTimers.activeCount[frameIndex])
        return;

    rlvkPassTimerEntry *e = &s_passTimers.active[frameIndex][idx];
    f64 now = rlvkPassNowNs();
    if (now > e->cpuStartNs)
        e->lastMs = (f32)((now - e->cpuStartNs) * 1e-6);

    if (e->hasGpu && e->epoch == RLVK.State.cbEpoch && s_passTimers.pools[frameIndex] != VK_NULL_HANDLE && !RLVK.scopeOpen)
        vkCmdWriteTimestamp(RLVK.cmdBuffers[frameIndex], VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                            s_passTimers.pools[frameIndex], (u32)(idx * 2 + 1));
    else
        e->hasGpu = false;
}

bool rlvkPassTimingIsGpu(int index)
{
    return index >= 0 && index < s_passTimers.publishedCount && s_passTimers.publishedGpu[index];
}

int rlvkGetPassTimings(const char **outLabels, float *outMs, int maxEntries)
{
    if (!outLabels || !outMs || maxEntries <= 0)
        return s_passTimers.publishedCount;
    int n = (s_passTimers.publishedCount < maxEntries) ? s_passTimers.publishedCount : maxEntries;
    for (int i = 0; i < n; i++)
    {
        outLabels[i] = s_passTimers.publishedLabels[i];
        outMs[i] = s_passTimers.publishedMs[i];
    }
    return n;
}
