// Timed volume emission along the source path. Older nodes are evaluated from
// their birth positions, so lift is independent of how often a frame is drawn.
static void TrailVolume_UpdateWake(int id, TrailEntity *entity, float dt)
{
    if (!isfinite(dt) || dt <= 0.0f) return;
    TrailVolumeWake *wake = entity->volumeWake;
    const double start = wake->time;
    wake->time += dt;

    const Matrix *source = entity->attachedTransform;
    if (source)
    {
        Vector3 tip = {source->m12, source->m13, source->m14};
        if (isfinite(tip.x) && isfinite(tip.y) && isfinite(tip.z))
        {
            float distance = Vector3Distance(entity->prevAttachPos, tip);
            float maxStep = entity->teleportSpeed * dt + entity->minVertexDistance;
            double interval = 1.0 / (double)entity->sampleHz;
            if (!entity->hasPrevAttach || (entity->teleportSpeed > 0.0f && distance > maxStep))
            {
                FollowerCut(entity, tip);
                entity->hasPrevAttach = true;
                wake->birth[0] = wake->time;
                wake->nextSample = wake->time + interval;
            }
            else if (distance > entity->idleSpeed * dt)
            {
                // On a hitch, use the latest bounded set of samples and their
                // real timestamps. A stationary emitter does not backfill.
                double earliest = fmax(start, wake->time - (TRAIL_SAMPLE_STEPS_MAX - 1) * interval);
                double sample = wake->nextSample;
                if (sample < earliest) sample += ceil((earliest - sample) / interval - 1e-8) * interval;
                for (int n = 0; n < TRAIL_SAMPLE_STEPS_MAX && sample <= wake->time + 1e-8; n++, sample += interval)
                {
                    float fraction = Clamp((float)((sample - start) / dt), 0.0f, 1.0f);
                    UpdateFollowerPosition(id, Vector3Lerp(entity->prevAttachPos, tip, fraction));
                    wake->birth[entity->historyHead] = fmin(wake->time, sample);
                }
                wake->nextSample = sample;
            }
            entity->prevAttachPos = tip;
        }
        else
        {
            // Clear the interpolation anchor until a finite transform returns.
            // Existing history ages without bridging the gap in the source.
            entity->hasPrevAttach = false;
        }

        while (entity->historyCount > 0)
        {
            int tail = (entity->historyHead + 1 - entity->historyCount + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT;
            if (wake->time - wake->birth[tail] <= wake->memory) break;
            entity->historyCount--;
        }
    }

    for (int ageIndex = 0; ageIndex < entity->historyCount; ageIndex++)
    {
        int index = (entity->historyHead - ageIndex + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT;
        float age = (float)(wake->time - wake->birth[index]);
        // Ease from zero lift velocity at birth towards the signed drift
        // velocity. A released head drifts with the rest of its wake.
        float rise = source && ageIndex == 0 ? 0.0f : wake->lift * age * (age / (age + 0.35f));
        entity->history[index] = entity->nodeHome[index];
        entity->history[index].y += rise;
    }
}
