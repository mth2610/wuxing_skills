// Timed volume emission along the source path. Older nodes are evaluated from
// their birth positions, so drift is independent of how often a frame is drawn.
static void TrailVolume_UpdateWake(int id, TrailEntity *entity, float dt)
{
    if (!isfinite(dt) || dt <= 0.0f) return;
    TrailVolumeWake *wake = entity->volumeWake;
    const double start = wake->time;
    wake->time += dt;

    const Matrix *source = entity->attachedTransform;
    if (source)
    {
        Vector3 lo = entity->attachLocalOffset;
        Vector3 tip = {
            source->m0 * lo.x + source->m4 * lo.y + source->m8 * lo.z + source->m12 + entity->lateralOffset.x,
            source->m1 * lo.x + source->m5 * lo.y + source->m9 * lo.z + source->m13 + entity->lateralOffset.y,
            source->m2 * lo.x + source->m6 * lo.y + source->m10 * lo.z + source->m14 + entity->lateralOffset.z
        };
        if (isfinite(tip.x) && isfinite(tip.y) && isfinite(tip.z))
        {
            float distance = Vector3Distance(entity->prevAttachPos, tip);
            float maxStep = entity->teleportSpeed * dt + entity->minVertexDistance;
            float hz = entity->sampleHz > 1.0f ? entity->sampleHz : 60.0f;
            double interval = 1.0 / (double)hz;
            if (!entity->hasPrevAttach || (entity->teleportSpeed > 0.0f && distance > maxStep))
            {
                FollowerCut(entity, tip);
                entity->tubeNoiseSpanLen = 0.0f;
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

    }
    // A detached source stops emitting, but its existing knots still expire.
    if (wake->memory > 0.0f) {
        while (entity->historyCount > 0) {
            int tail = (entity->historyHead + 1 - entity->historyCount + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT;
            if (wake->time - wake->birth[tail] <= wake->memory) break;
            entity->historyCount--;
        }
    }

    Vector3 driftVel = wake->hasCustomDrift ? wake->drift : (Vector3){0.0f, wake->lift, 0.0f};
    for (int ageIndex = 0; ageIndex < entity->historyCount; ageIndex++)
    {
        int index = (entity->historyHead - ageIndex + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT;
        float age = (float)(wake->time - wake->birth[index]);
        // Ease from zero drift velocity at birth towards the 3D drift velocity.
        // A released head drifts with the rest of its wake.
        float travel = source && entity->hasPrevAttach && ageIndex == 0 ? 0.0f : age * (age / (age + 0.35f));
        entity->history[index].x = entity->nodeHome[index].x + driftVel.x * travel;
        entity->history[index].y = entity->nodeHome[index].y + driftVel.y * travel;
        entity->history[index].z = entity->nodeHome[index].z + driftVel.z * travel;
    }
}
