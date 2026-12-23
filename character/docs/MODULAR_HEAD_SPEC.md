# Modular Head Specification (Tier 2 & Tier 3 — *Where Winds Meet* Pipeline)

This spec defines the exact input requirements for **AI-generated head models** (Tripo, Meshy, Rodin, Hunyuan3D, etc.) and the engine-standard output format produced by [`tools/process_ai_head.py`](../../tools/process_ai_head.py).

Why separate heads matter:
- Current `male_body.glb` / `female_body.glb` allocate only **~94×94 px (`0.86%`)** / **~102×102 px (`0.99%`)** of a `1024×1024` sheet to the front face (~815–833 tris, no separate eyeballs, no morph targets).
- A dedicated `MODULAR_SLOT_HEAD` mesh puts **100% of a `1024×1024` or `2048×2048` texture** on the face (~**100× more texels**) with **4k–12k triangles**, separate glossy eyeballs, and alpha-cutout eyelashes/brows.
- Base bodies (`male_body.glb`, `female_body.glb`) stay unchanged: when a `MODULAR_SLOT_HEAD` item is equipped, `modular_character.c` automatically collapses the base body's built-in head vertices above the neck cut plane (`y > headCutY`).

---

## 1. What to Generate With Generative AI (Input Requirements)

Generate **only the head + neck bust** — never a full body or torso/clothes.

| Requirement | Mandatory Rule | Why |
|---|---|---|
| **Framing** | Head + full neck down to collarbone base (~4–6 cm below jaw). No shoulders, no robe collar. | Clean overlap with `male_body` / `female_body` neck & `ao_*` collars. |
| **Hair** | **Bald or smooth pulled-back skull** (no bangs, no loose strands, no buns, no hats). | Modular hair (`MODULAR_SLOT_HAIR`) swaps freely on top without clipping. |
| **Facial hair** | Clean-shaven (even for elders). | Modular beards/brows (`MODULAR_SLOT_BEARD`, `MODULAR_SLOT_EYEBROWS`) layer separately. |
| **Expression** | Neutral, relaxed, closed mouth, both eyes open looking straight ahead. | Prevents baked-in grimace when morphs or animations run. |
| **Pose / Facing** | Upright, zero head tilt, zero turn, symmetric, facing **front (+Z preferred; `--yaw` fixes others)**. | Matches Mixamo rig and symmetric morph channels. |
| **Lighting / Texture** | Matte, even studio/albedo lighting (**no hard baked shadows under nose/eyes**). | Engine supplies real-time 3-point portrait lighting + SSS + rim light. |
| **Polycount** | **4,000 – 12,000 triangles** for skin mesh (decimate in AI tool or Blender if > 20k). | Matches `character/docs/LANDMINES.md` §11 budget. |
| **Format** | `.glb` (embedded PNG/JPG albedo, optional normal map). | Direct input to `tools/process_ai_head.py`. |

### Copy-Paste AI Prompt Templates

**Male Wuxia Archetype (base prompt — swap bracketed trait):**
> Stylized-realistic Eastern Wuxia 3D character head bust only, `[young handsome swordsman / refined pale scholar / stern weathered warrior / gentle village elder with subtle age lines]`, bald smooth head with no hair and no hat, clean-shaven face, neutral calm expression, closed mouth, symmetrical almond eyes open looking straight forward, refined nose bridge and defined jawline, full neck ending cleanly at base of neck with no shoulders or clothes, soft matte even albedo skin texture with subtle natural lips and clean unshadowed lighting, front-facing symmetrical T-pose bust, game-ready clean topology, PBR texture 1024x1024.

**Female Wuxia Archetype (base prompt — swap bracketed trait):**
> Stylized-realistic Eastern Wuxia 3D female character head bust only, `[graceful young heroine / noble refined lady / warm village woman / aloof cold beauty / dignified grandmother with soft age lines]`, completely bald smooth scalp with no hair and no hairpins, neutral serene expression, closed lips with subtle natural tint, symmetrical clear phoenix/almond eyes open looking straight forward, delicate nose and smooth oval/heart jawline, full neck ending cleanly at base of neck with no shoulders or clothes, soft matte even albedo skin texture with no harsh shadows, front-facing symmetrical bust, game-ready clean topology, PBR texture 1024x1024.

*(If your AI tool can export separate eye spheres and eyelash cards, keep them as separate primitives — `process_ai_head.py` preserves them! If not, pass `--auto-eyes` to generate glossy eye spheres automatically.)*

---

## 2. Engine Standard Output Format (`.glb`)

Produced automatically by `tools/process_ai_head.py`:

- **File path:** `assets/characters/equipment/head/<id>.glb`
- **Units & alignment:** `1 unit = 1 meter`, centered `X = 0`, facing `+Z`.
  - `male_body` target: `head_height = 0.2536 m`, `chin_y = 1.5864 m`, `neck_cut_y = 1.5450 m`, `top_y = 1.8400 m`.
  - `female_body` target: `head_height = 0.2329 m`, `chin_y = 1.6072 m`, `neck_cut_y = 1.5650 m`, `top_y = 1.8401 m`.
- **Skeleton / Skinning:**
  - Exact Mixamo bone hierarchy + `IBM = inv(globalRest)` copied from `male_body.glb` / `female_body.glb`.
  - Bottom `3.5 cm` neck strip linearly blends `mixamorig:Neck` (bottom) → `mixamorig:Head` (top) so turning the head never opens a gap.
- **Materials (max 3 primitives — `character/docs/LANDMINES.md` §11):**
  - `prim[0]` **`MAT_Head_Skin`**: Dedicated `1024×1024` or `2048×2048` face albedo (+ optional normal map). Rendered with matte skin spec (`0.14`, shininess `22`), warm peach SSS (`0.52`, power `2.4`), and skin-tone tint.
  - `prim[1]` **`MAT_Head_Eyes`** *(optional)*: Glossy eyeballs (`specStrength = 0.95`, `shininess = 180`, no SSS, untinted so sclera/iris stay bright).
  - `prim[2]` **`MAT_Head_Lashes`** *(optional)*: Alpha-cutout eyelashes/brows (`u_alphaCutoff = 0.45`, tinted with hair color, no SSS).
- **Paired generated sidecars:**
  - `assets/characters/morphs/<id>_morphs.bin` — `WFM1` sparse morph bank (11 channels, `0.000 m` neck seam displacement).
  - `assets/characters/face_details/<id>_{elder,scar,weathered,blush,gaunt}.png` — UV-aligned detail decals rasterized directly onto `<id>.glb`'s `TEXCOORD_0` islands.

---

## 3. Processing Command

```bash
# Basic conversion (from raw AI .glb -> engine-ready head + morphs + decals)
python3 tools/process_ai_head.py \
  --input /path/to/raw_ai_head.glb \
  --id head_m_hero \
  --body male \
  --yaw 0 \
  --auto-eyes

# Optional flags:
#   --yaw 90 / 180 / -90    Rotate raw AI bust to face +Z
#   --target-height 0.254   Override crown-to-neck height in meters
#   --neck-trim 0.08        Trim bottom fraction (if bust includes shoulders/chest)
#   --no-details            Skip generating face_details/*.png overlays
#   --self-test             Run synthetic end-to-end validator without touching assets/
```

Once generated, **no C edits are needed**:
- `wardrobe_system.c` auto-discovers `assets/characters/equipment/head/*.glb`.
- `face_morph.c` auto-loads `assets/characters/morphs/<id>_morphs.bin`.
- `face_detail.c` auto-prefers `assets/characters/face_details/<id>_*.png`.
- `ui_char_create.c` lists it immediately under **`KHUÔN MẶT (HEAD)`**.
- Matching presets and Bãi Dâu NPCs upgrade automatically when their archetype ID appears.

---

## 4. Tier 3 Archetype IDs (6 Male + 6 Female)

| Archetype ID | Body | Vietnamese Name | Used By (Default Preset / Bãi Dâu NPC) |
|---|---|---|---|
| `head_m_youth` | `male` | Thiếu Niên | Preset `Thiếu Hiệp` · NPC `Tí` |
| `head_m_scholar` | `male` | Thư Sinh | Preset `Thư Sinh` · NPC `Còi` |
| `head_m_hero` | `male` | Đại Hiệp | Hero archetype (Player) |
| `head_m_wanderer` | `male` | Lãng Tử | Preset `Lãng Tử` · NPC `Tư` |
| `head_m_rugged` | `male` | Tráng Hán | Preset `Thôn Dân` / `Tướng Quân` · NPC `Đực`, `Ông Phác` |
| `head_m_elder` | `male` | Bô Lão | Preset `Bô Lão` · NPC `Ông Từ` |
| `head_f_maiden` | `female` | Thiếu Nữ | Preset `Nữ Hiệp` |
| `head_f_noble` | `female` | Khuê Tú | Preset `Thanh Tú` |
| `head_f_heroine` | `female` | Nữ Hiệp | Preset `Anh Khí` |
| `head_f_village` | `female` | Thôn Nữ | Preset `Thôn Nữ` · NPC `Hạnh`, `Bà Chín` |
| `head_f_cold` | `female` | Lãnh Diễm | Preset `Phượng Mi` |
| `head_f_elder` | `female` | Bà Lão | Preset `Bà Lão` · NPC `Bà Lựu` |
