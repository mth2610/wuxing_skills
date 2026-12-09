# Story Module Agent

## Docs layout
- `docs/API.md` — pure interface (signatures, contracts, data format)
- `docs/LANDMINES.md` — distilled Symptom→Cause→Rule lessons

## Role
Owns the **Story** module (`story/`) and its serialized novel data under `assets/story/`.
Manages the long-form serialized novel (*Sơn Hà Dị Truyện*: Book → Chapter → Episode → Section),
World Codex (Characters, Locations, Mysteries), Memory-Anomaly state (`INTACT / FADING / ERASED`),
and Narrative-to-Gameplay Beat bindings.

## Scope
- **Read/write:** `story/`, `assets/story/`
- **Read (interface only):** `open_world/ow_story.h`, `character/player_profile.h`, `maps/map_manager.h`
- **Never touch:** rendering, shaders, `core/*.c`, `maps/*.c`, `skills/`, `build/`, `_deps/`, `android.wuxing_skills/`, `unreal-engine-starter-content-main/`

## Hard rules
- Strict C99, zero rendering or Raylib dependencies — `story/` is pure data & narrative state logic.
- Index structures live in static pools; only one active episode prose buffer is allocated on demand and freed via `StoryNovel_UnloadEpisodeText()` / `StoryNovel_Shutdown()`.
- Adding new episodes/chapters/books must be data-driven under `assets/story/` (via per-book `include = ...` manifests) without changing C code.
- Always preserve UTF-8 integrity when slicing or copying Vietnamese prose.
