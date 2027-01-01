// Open World meadow preview. Authored roots remain immutable so density edits
// select the same subset regardless of the order in which sliders were applied.

typedef struct MapFloraGrassEdit
{
    MapMeadowStyle authoredStyle;
    MapGrassEditSettings current;
    int rootCount;
    MapMeadowPlacement *roots;
    unsigned int *seeds;
} MapFloraGrassEdit;

static int Flora_MeadowBiomeForm(const MapMeadowStyle *style)
{
    switch (style->growthForm)
    {
        case MAP_MEADOW_GROWTH_XERIC_TUSSOCK: return 1;
        case MAP_MEADOW_GROWTH_ALPINE_MAT: return 2;
        case MAP_MEADOW_GROWTH_METALLIC_SEDGE: return 3;
        default: return 0;
    }
}

unsigned int MapProp_GetMeadowEditTierMask(const MapMeadowStyle *style)
{
    if (!style || style->growthForm == MAP_MEADOW_GROWTH_REED ||
        style->growthForm == MAP_MEADOW_GROWTH_PAMPAS)
        return 0;
    return style->useGrassTiers && Flora_MeadowBiomeForm(style) == 0 ? 0x7u : 0x2u;
}

bool MapProp_GetMeadowEditLimits(const MapMeadowStyle *style, int tier, MapGrassEditTier *out)
{
    if (!out || tier < 0 || tier >= MAP_GRASS_EDIT_TIER_COUNT) return false;
    const unsigned int mask = MapProp_GetMeadowEditTierMask(style);
    if (!(mask & (1u << tier))) return false;
    static const MapGrassEditTier tierLimits[] = {
        {MAP_GRASS_SHORT_HEIGHT_HARD_MIN, MAP_GRASS_SHORT_HEIGHT_HARD_MAX,
         MAP_GRASS_SHORT_WIDTH_HARD_MIN, MAP_GRASS_SHORT_WIDTH_HARD_MAX},
        {MAP_GRASS_MEDIUM_HEIGHT_HARD_MIN, MAP_GRASS_MEDIUM_HEIGHT_HARD_MAX,
         MAP_GRASS_MEDIUM_WIDTH_HARD_MIN, MAP_GRASS_MEDIUM_WIDTH_HARD_MAX},
        {MAP_GRASS_TALL_HEIGHT_HARD_MIN, MAP_GRASS_TALL_HEIGHT_HARD_MAX,
         MAP_GRASS_TALL_WIDTH_HARD_MIN, MAP_GRASS_TALL_WIDTH_HARD_MAX},
    };
    *out = mask == 0x2u
               ? (MapGrassEditTier){MAP_GRASS_BLADE_HEIGHT_HARD_MIN, MAP_GRASS_BLADE_HEIGHT_HARD_MAX,
                                    MAP_GRASS_BLADE_WIDTH_HARD_MIN, MAP_GRASS_BLADE_WIDTH_HARD_MAX}
               : tierLimits[tier];
    return true;
}

void MapProp_GetMeadowEditDefaults(const MapMeadowStyle *style, MapGrassEditSettings *out)
{
    if (!out) return;
    *out = (MapGrassEditSettings){.density = 1.0f};
    const unsigned int mask = MapProp_GetMeadowEditTierMask(style);
    if (mask == 0x2u)
    {
        MapGrassEditTier *tier = &out->tiers[MAP_GRASS_TIER_MEDIUM - 1];
        Nature_ResolveBladeBounds(*style, false, false, Flora_MeadowBiomeForm(style),
                                 &tier->minHeight, &tier->maxHeight, &tier->minWidth, &tier->maxWidth);
    }
    else if (mask == 0x7u)
    {
        for (int i = 0; i < MAP_GRASS_EDIT_TIER_COUNT; ++i)
        {
            const MapGrassTierSpec spec = Nature_ResolveTierSpec(*style, (MapGrassTier)(i + 1));
            out->tiers[i] = (MapGrassEditTier){spec.minBladeHeight, spec.maxBladeHeight,
                                              spec.minBladeWidth, spec.maxBladeWidth};
        }
    }
}

static void Flora_SetMeadowEditTier(MapMeadowStyle *style, MapGrassEditTier tier, int index, bool native)
{
    if (native)
    {
        style->minBladeHeight = tier.minHeight;
        style->maxBladeHeight = tier.maxHeight;
        style->minBladeWidth = tier.minWidth;
        style->maxBladeWidth = tier.maxWidth;
    }
    else
    {
        style->grassTiers[index].minBladeHeight = tier.minHeight;
        style->grassTiers[index].maxBladeHeight = tier.maxHeight;
        style->grassTiers[index].minBladeWidth = tier.minWidth;
        style->grassTiers[index].maxBladeWidth = tier.maxWidth;
    }
}

bool MapProp_ResolveMeadowEdit(MapMeadowStyle *style, const MapGrassEditSettings *requested,
                              MapGrassEditSettings *resolved)
{
    const unsigned int mask = MapProp_GetMeadowEditTierMask(style);
    if (!mask || !requested || !resolved || !isfinite(requested->density)) return false;
    MapMeadowStyle target = *style;
    for (int i = 0; i < MAP_GRASS_EDIT_TIER_COUNT; ++i)
    {
        if (!(mask & (1u << i))) continue;
        const MapGrassEditTier tier = requested->tiers[i];
        if (!isfinite(tier.minHeight) || !isfinite(tier.maxHeight) ||
            !isfinite(tier.minWidth) || !isfinite(tier.maxWidth) ||
            tier.minHeight <= 0.0f || tier.maxHeight <= 0.0f ||
            tier.minWidth <= 0.0f || tier.maxWidth <= 0.0f)
            return false;
        Flora_SetMeadowEditTier(&target, tier, i, mask == 0x2u);
    }
    const float density = requested->density;
    MapProp_GetMeadowEditDefaults(&target, resolved);
    resolved->density = fminf(1.0f, fmaxf(0.0f, density));
    for (int i = 0; i < MAP_GRASS_EDIT_TIER_COUNT; ++i)
        if (mask & (1u << i)) Flora_SetMeadowEditTier(&target, resolved->tiers[i], i, mask == 0x2u);
    *style = target;
    return true;
}

static void Flora_DestroyGrassEdit(MapFloraGrassEdit *edit)
{
    if (!edit) return;
    RL_FREE(edit->roots);
    RL_FREE(edit->seeds);
    RL_FREE(edit);
}

static MapFloraGrassEdit *Flora_CreateGrassEdit(const MapMeadowPlacement *roots, int count,
                                                MapMeadowStyle style)
{
    if (!roots || count <= 0 || (size_t)count > SIZE_MAX / sizeof(*roots) || !MapProp_GetMeadowEditTierMask(&style))
        return NULL;
    MapFloraGrassEdit *edit = RL_CALLOC(1, sizeof(*edit));
    if (!edit) return NULL;
    edit->roots = RL_MALLOC((size_t)count * sizeof(*roots));
    if (style.placementSeeds)
        edit->seeds = RL_MALLOC((size_t)count * sizeof(*edit->seeds));
    if (!edit->roots || (style.placementSeeds && !edit->seeds))
    {
        Flora_DestroyGrassEdit(edit);
        return NULL;
    }
    memcpy(edit->roots, roots, (size_t)count * sizeof(*roots));
    if (edit->seeds)
        memcpy(edit->seeds, style.placementSeeds, (size_t)count * sizeof(*edit->seeds));
    edit->rootCount = count;
    edit->authoredStyle = style;
    edit->authoredStyle.placementSeeds = edit->seeds;
    MapProp_GetMeadowEditDefaults(&style, &edit->current);
    return edit;
}

const MapMeadowStyle *MapProp_GetFloraGrassEditStyle(const MapFloraSystem *flora)
{
    return flora && flora->grassEdit ? &flora->grassEdit->authoredStyle : NULL;
}

void MapProp_GetFloraGrassEditSettings(const MapFloraSystem *flora, MapGrassEditSettings *out)
{
    if (flora && flora->grassEdit && out) *out = flora->grassEdit->current;
}

bool MapProp_ApplyFloraGrassEdit(MapFloraSystem *flora, const MapGrassEditSettings *settings)
{
    if (!flora || !flora->grassEdit) return false;
    MapFloraGrassEdit *edit = flora->grassEdit;
    MapMeadowStyle style = edit->authoredStyle;
    MapGrassEditSettings next;
    if (!MapProp_ResolveMeadowEdit(&style, settings, &next)) return false;
    if (memcmp(&edit->current, &next, sizeof(next)) == 0) return true;

    const MapMeadowPlacement *roots = edit->roots;
    MapMeadowPlacement *subset = NULL;
    unsigned int *seeds = NULL;
    int count = next.density > 0.0f ? edit->rootCount : 0;
    if (next.density > 0.0f && next.density < 1.0f)
    {
        subset = RL_MALLOC((size_t)count * sizeof(*subset));
        seeds = RL_MALLOC((size_t)count * sizeof(*seeds));
        if (!subset || !seeds)
        {
            RL_FREE(subset);
            RL_FREE(seeds);
            return false;
        }
        count = 0;
        for (int i = 0; i < edit->rootCount; ++i)
        {
            const unsigned int seed = edit->seeds ? edit->seeds[i] : (unsigned int)i;
            if (Nature_Hash01(seed ^ 0x8789db4bu) >= next.density) continue;
            subset[count] = roots[i];
            seeds[count++] = seed;
        }
        roots = subset;
        style.placementSeeds = seeds;
    }

    const MapGrassCondition liveCondition = MapProp_GetGrassCondition();
    MapMeadowSurface meadow = count > 0 ? MapProp_CreateMeadow(roots, count, style) : (MapMeadowSurface){0};
    MapProp_SetGrassCondition(liveCondition);
    RL_FREE(subset);
    RL_FREE(seeds);
    if (count > 0 && !meadow.ready) return false;

    MapProp_UnloadMeadow(&flora->valleyMeadow);
    flora->valleyMeadow = meadow;
    flora->valleyGrassCount = count;
    edit->current = next;
    return true;
}
