# Shared models (not tied to one map)

Drop `.glb` files in the folders below with the exact names. Missing files fall back to procedural drawing.
Prompts: `assets/story/book01/bai_dau_3d_model_prompts.md`. Meters, Y up, origin at bottom center, front faces +Z.

## story/book01/ (story-specific props, loaded by game/bai_dau_episode.c)
banh_gai_wrapped, banh_gai_open, mask_joy, mask_anger, mask_sorrow, mask_fear, mask_surprise,
mask_sixth_noon, mask_sixth_night, tieu_linh, root_creature, root_sprout, ti_bamboo_flute,
gai_basket, gai_basket_filled, gai_cluster, song_chu_boat, song_chu_pole, song_chu_paddle,
mask_sixth_discard, procession_robe

## props/ (generic props; bronze_mirror, lantern, incense_stick, ointment_jar_closed wired in game/bai_dau_episode.c)
leaf_knife, leaf_knife_sheath, la_gai_plant, guava_ripe, guava_unripe, bronze_mirror,
chisel_flat, chisel_gouge, chisel_point, oil_lamp, gourd_flask, ointment_jar_closed,
ointment_jar_open, incense_bowl, incense_stick, lantern, festival_drum, rice_pot, rice_bowl,
meal_tray, mortar_pestle, firewood_bundle, clog_ong_tu, river_pole, river_paddle

## architecture/ (village building kit; Bãi Dâu uses it via maps/worlds/bai_dau/bai_dau.c)
door_leaf, shutter_bamboo_closed, shutter_bamboo_open, shutter_workshop_closed,
shutter_workshop_open, roof_end_ornament, roof_ridge_cap, dinh, dinh_altar_table,
dinh_knee_bracket, veranda_water_jar, cake_hearth

## ../textures/village/ (PNG, seamless; not under models/)
wall_wattle, roof_thatch, roof_tile, wood_plank, yard_earth, woven_mat, foundation_stone, split_bamboo
