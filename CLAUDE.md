# Wuxing Skills — Root Agent Guide

C / Raylib 6.0 game project. Rendering backend: **Vulkan 1.1 via `rlvk` (priority)**, with OpenGL 3.3 Core / GLES 3.x as fallback paths (see `third_party/vulkan/docs/HANDOFF.md`). Isometric Night-time Arena. 6 elements: Water, Wood, Fire, Earth, Metal, Taiji.

## Reference docs
- `DOC_ARCHITECTURE.md` — **How docs are organized** (2 archetypes: API/LANDMINES, per-module placement, cross-cutting landmine promotion). Read before adding/moving any doc.
- `DOC_MAINTENANCE.md` — How to WRITE a doc (ground-truth vs inferred, patch log).
- `ENGINE_LANDMINES.md` — **Cross-cutting traps** every module can hit (read before touching GL/shaders or the Android build).
- `core/docs/API.md` — Full engine API (particle, trail, force field, shader, mesh...)
- `third_party/vulkan/docs/BRIGHT_BACKGROUND_VFX_SPEC.md` — **how a VFX must behave on bright
  scenery**, and §11b the harness that measures whether yours does. Read §5 before authoring
  any effect's coverage/emission split.
- `skills/docs/RECIPE.md` — **One-prompt skill creation guide** (archetype picker, command sequence, element presets, scale rules, aesthetic checklist)
- `core/particles/docs/GPU_BACKEND_API.md` — internal GPU particle backend
- `environment/docs/API.md` — Lighting, shadow, fog system
- `maps/docs/API.md` — Map creation & management
- `entities/docs/API.md` — Agent pool, teams, mana/Thiền Định, Vô Hệ, Thái Cực state, vertical physics, damage entry point
- `combat/docs/API.md` — Đấu Pháp: projectile registry + 5x5 clash matrix
- `control/docs/API.md` — Player controller (PlayerIntent input/intent split)
- `boss/docs/API.md` — Boss engine/data split (BossDef)
- `game/docs/API.md` — Match state machine + zone modifier rule table
- `ai/docs/API.md` — Minion brain (march + self-destruct, explosion events)
- `ui/docs/API.md` — HUD + auto-targeting (đối-đòn priority)
- `formations/docs/API.md` — Trận Pháp engine/data split + zone resonance
- `net/docs/API.md` — PlayerIntent/snapshot wire formats (transport gated)
- `third_party/vulkan/docs/HANDOFF.md` — rlvk Vulkan 1.1 backend (architecture + §7 debugging case studies); `docs/LANDMINES.md` = trap index
- `core/docs/VFX_ARCHITECTURE.md` — Overall VFX architecture
- `WUXING_ART_DIRECTION.md` — Art style and aesthetic laws
- `assets/TEXTURE_PACKING.md` — **What each RGBA channel of a VFX sheet may carry.** Normative and machine-enforced (`scripts/validate_vfx_surface_registry.py` runs at CMake configure time and fails the build). Read before adding or changing any texture in `assets/vfx_surface_profiles.json`.
- `nguhanhtyvo_kehoach.md` — Game design doc (source of truth for gameplay intent)

## Agent working protocol

### What to read first (in order — stop once you have enough)
1. **This root `CLAUDE.md`** — project map, ownership, shared rules.
2. **Your module's `CLAUDE.md`** (`<module>/CLAUDE.md`) — your scope, what you own, what you may read.
3. **Your module's `docs/API.md`** — the signature index (*what exists*). For *how to use* it: `core/docs/API_GUIDE.md`, or the module's own usage notes. Struct fields / full behavior live in the `.h`.
4. **`ENGINE_LANDMINES.md`** — **before touching GL/shaders, rendering, or the Vulkan/Android build.** Cross-cutting traps every module can repeat.
5. **Your module's `docs/LANDMINES.md`** — module-local traps.
6. **`AGENT_CODE_STANDARD.md`** — **before writing any code** (C99, memory, meter-scale, shaders, backend rules).

Then **grep the actual `.h` for ground truth** — docs can lag; source wins (`DOC_MAINTENANCE.md` §5). Read with intent: don't read a whole file when a grep + one section will do; only read another module's `.h` when you need its signature (see "Token-efficiency rules" below).

### Verifying a VFX on a bright background (MANDATORY before calling one done)
Every module that produces an effect — `core/`, `core/composition/`, `skills/`, `third_party/vulkan/` —
verifies it the same way, because "looks right in the night arena" has repeatedly meant "invisible
or flat in daylight":

```bash
scripts/render_vfx_matrix.sh "FLAME VOLUME" 40 90 140   # name, not index
```

Renders the fixture across dark / mid / white / warm / cool backgrounds at **identical camera,
frame and resolution**, plus a background plate per colour, and reports footprint, **darken%**
(does it attenuate the background at all, or only add light), **structure** (internal contrast),
and chroma. Read the result against `BRIGHT_BACKGROUND_VFX_SPEC.md` §11b, which also records what
the first three measured effects scored. **Cite fixtures by NAME, never by index** —
NEWFX indices are positional, so pruning one entry renumbers every entry after it and any
document holding a number silently starts pointing at a different effect
(`scripts/vfx_fixture_index.py --list` resolves them).

Two rules the harness exists to enforce, both of which produced wrong conclusions here first:
- **Never compare screenshots at different apparent size** — background and scale become
  inseparable, and at a smaller size every structure merges.
- **The background reference is a rendered plate**, never derived from the frame: the
  background's own bloom breaks any in-frame estimate.

### Where to write
- **No progress / status / backlog / plan / spec / handoff docs.** They were deleted on
  20/08/2026 and are not to be recreated: they went stale faster than the code and every
  session paid to re-read them. Session state belongs in the session. Only two doc
  archetypes survive — **API** (what exists) and **LANDMINES** (traps already paid for).
- **A reusable lesson learned from a bug** → your module's **`docs/LANDMINES.md`**, as **Symptom → Cause → Rule**. If another module could hit it, **promote to `ENGINE_LANDMINES.md`** (leave a one-line pointer behind).
- **API changed** (signature/struct/enum) → edit the `.h`. `core/docs/API.md` is **generated** (`scripts/gen_core_api_index.sh`) — never hand-edit it; usage prose goes in `core/docs/API_GUIDE.md`. Other modules' `API.md` are hand-written — edit the specific section, never rewrite the file.
- **A new code rule / gotcha for all agents** → `AGENT_CODE_STANDARD.md` (same turn as the code).
- *How to WRITE a doc* (fact vs inferred, patch log, edit scope): `DOC_MAINTENANCE.md`. *How docs are ORGANIZED* (the 2 archetypes, placement): `DOC_ARCHITECTURE.md`.

Never edit another module's files — ask that module's agent. Never read/list/touch `build/`, `_deps/`, `android.wuxing_skills/`, and never read/list/touch `unreal-engine-starter-content-main/` unless explicitly permitted by the user.

## Module Agents — Ownership split

| Agent | Owns | Extra read access |
|---|---|---|
| **Core Agent** | `core/` | `.h` headers of skills, maps, environment |
| **Core Agent** | `core/particles/` | `core/particles/docs/GPU_BACKEND_API.md`, `core/resource_manager.h` |
| **Skills Agent** | `skills/`, `core/docs/API.md` (shared write w/ Core Agent) | `core/*.h`, `environment/environment_system.h`, `assets/` |
| **Map Agent** | `maps/` | `environment/environment_system.h`, `skills/skill_manager.h`, `assets/` |
| **Environment Agent** | `environment/` | `core/decals/decal_system.h`, `skills/skill_manager.h`, `core/particles/particle_manager.h` |
| **Audio Agent** | `audio/` | `core/resource_manager.h`, `assets/audio/` — see `audio/CLAUDE.md` |
| **Entities Agent** | `entities/` | `skills/skill_manager.h`, `entities/docs/API.md` — teams/mana/Vô Hệ/Thái Cực state, see `entities/CLAUDE.md` |
| **Combat Agent** | `combat/` | `entities/entities.h`, `maps/map_manager.h`, `combat/docs/API.md` — Đấu Pháp registry + clash matrix, see `combat/CLAUDE.md` |
| **Control Agent** | `control/` | `entities/entities.h`, `skills/skill_manager.h`, `combat/combat.h`, `control/docs/API.md` — PlayerIntent layer, see `control/CLAUDE.md` |
| **Boss Agent** | `boss/` | `entities/entities.h`, `combat/combat.h`, `skills/skill_manager.h`, core VFX `.h` (chỉ trong `_def.c`), `boss/docs/API.md` — see `boss/CLAUDE.md` |
| **AI Agent** | `ai/` | `entities/entities.h`, `combat/combat.h`, `ai/docs/API.md` — minion brain, see `ai/CLAUDE.md` |
| **UI Agent** | `ui/` | `entities/entities.h`, `combat/combat.h`, `boss/boss_system.h`, `skills/skill_manager.h`, `ui/docs/API.md` — HUD + auto-target, see `ui/CLAUDE.md` |
| **Formations Agent** | `formations/` | `entities/entities.h`, `combat/combat.h`, `maps/map_manager.h`, core VFX `.h` (chỉ trong `_def.c`), `formations/docs/API.md` — see `formations/CLAUDE.md` |
| **Net Agent** | `net/` | `control/control.h`, `entities/entities.h`, `net/docs/API.md` — wire formats (ENet transport gated), see `net/CLAUDE.md` |
| **Character Agent** | `character/` | `core/resource_manager.h` — model/animation rendering, counterpart to `entities/`'s pure logic, see `character/CLAUDE.md` |
| **Game Agent** | `game/` | `entities/entities.h`, `environment/environment_system.h`, `maps/map_manager.h`, `sandbox/sandbox_core.h`, `character/character_model.h`, `control/control.h`, `boss/boss_system.h`, `game/docs/API.md` — match state machine + zone rule table, see `game/CLAUDE.md` |
| **Post-Process Agent** | `post_process/` | `core/tuning.h`, `core/gfx_quality.h` — see `post_process/CLAUDE.md` |
| **Sandbox Agent** | `sandbox/` | `.h` headers of ALL modules (dev/test integration harness, not shipped gameplay) — see `sandbox/CLAUDE.md` |
| **Renderer Agent (rlvk)** | `third_party/vulkan/` (umbrella + `rlvk/*.inl` + tests), `scripts/*rlvk*` | `third_party/vulkan/docs/HANDOFF.md` — Vulkan 1.1 backend; 3-tier test ladder (compile/headless/visual), never debugs via the game first — see `third_party/vulkan/CLAUDE.md` |
| **Perf Optimizer** | `.agents/skills/perf-optimizer/` (cross-cutting profiling & zero-visual-loss perf passes) | `ENGINE_LANDMINES.md`, `scripts/profile_bai_dau.sh`, `scripts/summarize_frame_profile.py` — see `.agents/skills/perf-optimizer/SKILL.md` |

## Directories FORBIDDEN to every agent
```
build/
_deps/
android.wuxing_skills/
unreal-engine-starter-content-main/
```
Never read, list, index, or touch any file under these (`unreal-engine-starter-content-main/` is strictly forbidden unless explicitly permitted by the user).

## Cross-module rules
- A module agent only reads `.h` (interface) of other modules — **never `.c`**
- Need to change a file owned by another module → ask that module's agent to do it
- Breaking API changes must be documented before being applied

## Build
Out-of-source, everything (CMake cache, `_deps` incl. raylib checkout, object
files, binary) lives under `build/` — keeps the repo root clean. `build/`
(like `_deps/`, `android.wuxing_skills/`) is off-limits to agents to read/
list/touch — that has not changed. **Agents MAY run the build commands below**
(19/08/2026): several harnesses refuse to run against a stale binary on purpose
(`render_vfx_matrix.sh` guards `main.c`, `core/`, `skills/`, `sandbox/`), so
stopping to ask for a rebuild between measurements stalls the work. Report build
failures; never work around them.
```bash
cmake -S . -B build         # Configure once (or after CMakeLists.txt changes)
cmake --build build -j4     # Build the whole project
./build/wuxing               # Run the game
# Key K: cycle through maps
```

## Standard coordinates & scale
Real-world-scaled: **1 unit = 1 meter** (rescaled from the old de facto 1 unit = 1cm — see `entities/entities.c`, `sandbox/sandbox_core.c`, `maps/*/`, `main.c` camera clip planes). `PHYSICS_GRAVITY_MPS2 = 9.81f` is the real-world reference every force/gravity value should be judged against when tuning a skill (see `core/tuning.h` §3b and `RegisterSkillTunables` in `core/skill_manager.h` for the sandbox live-tuning UI that makes this practical).
- Arena center: `(6.0f, 0.0f, 4.4f)`, radius: `18.0f`
- Y = 0.0f: ground level
- Mesh radii: 0.10–0.20f | Force/gravity: 3.0–7.0f (compare against real gravity 9.81f) | Particle speed: 1.0–3.0f

Conversion complete engine-wide: `entities/entities.c`, `sandbox/sandbox_core.c`, `main.c`, `maps/*/`, and every skill under `skills/` are now on this 1-unit-1-meter scale. Any **new** skill must be authored meter-scaled from the start — never introduce 1cm-scale (old ×100) numbers.

## Token-efficiency rules for every agent (MANDATORY)

Each sub-module `CLAUDE.md` (`core/`, `skills/`, `maps/`, `environment/`) has its own "Token-efficiency rules" block — always apply it. General principles for cross-agent coordination:

1. **Read with intent, not exploratory reads.** Grep/find the symbol first, read the full file only if truly needed.
2. **Don't re-read a file already read this session** unless it was edited or may have changed externally.
3. **Narrow lookup → grep/find directly. Broad search (>3 lookups) → spawn the `Explore` agent.** Don't spawn an agent for what one shell command can do.
4. **Cross-module communication: answer the question, don't hand over the file.** When an agent needs info from another module, the owning agent answers directly (signature, value, location) instead of pasting the whole file.
5. **Don't dump full code/files into responses.** Cite `path:line`, paste only the directly relevant snippet.
6. **Batch independent tool calls in one message** instead of calling them sequentially.
7. **Skip generated/build-output files** (`*_generated.h`, `*_config.h`, anything under `build/`, `_deps/`, `android.wuxing_skills/`, `unreal-engine-starter-content-main/`) unless debugging something specific to them — and never read the forbidden directories.
8. **Summarize, don't re-list.** Report findings from multi-file surveys as key takeaways, not a replay of everything read.

## Agent response rules (MANDATORY)

1. **Respond in English**, not Vietnamese — fewer tokens for the same content.
2. **Be terse.** No restating the task, no filler intros ("Sure, I'll..."), no trailing summaries unless asked.
3. **Lead with the answer/result**, then justify only if non-obvious.
4. **No verbose prose for simple facts.** A one-line answer beats a paragraph.
