# Bodies — organized by SKELETON TYPE (not by role)

Player, monster and boss meshes all live here. The only question is: **what body shape / rig is it?**
Each group shares one animation bank: `assets/characters/animations/<group>_anims.glb`.

| Folder | Body shape (examples) | Animation bank | Status |
|---|---|---|---|
| `humanoid/` | people, golems, humanoid bosses (male/female, Mộc Linh) | `humanoid_anims.glb` (+ `player_anims.json`) | READY |
| `quadruped/` | wolves, tigers, leapers, boars | `quadruped_anims.glb` | READY |
| `serpent/` | snakes, worms, centipede-like single chain | — | pending |
| `avian/` | birds, 2 legs + 2 wings (crane, eagle, phoenix) | `avian_anims.glb` | READY |
| `arthropod/` | scorpion, spider, crab, scarab (6–8+ jointed legs) | `arthropod_anims.glb` | READY |
| `aquatic/` | fish, turtle, eel, whale (swim rig, fins) | — | pending |
| `dragon/` | Chinese dragon / wyvern (long spine + limbs + wings) | — | pending |
| `amorphous/` | slime, spirit, elemental orb, floating tree-core (no limbs) | — | pending |

Rules:
- Model file naming: `<role>_<name>.glb` (`nt_*` = monster, `boss_*` = boss, `male_body`/`female_body` = hero bodies).
- Custom-rig bosses may ship decoupled: `<name>_mesh.glb` + `<name>_anims.glb` in the same group folder.
- Equipment (`../equipment/`) stays humanoid-only.

## Patch Log

| Date | Editor | Section edited | Based on | Tier |
|---|---|---|---|---|
| 2026-12-08 | Codex | Animation bank inventory | `game/horde_renderer.c` | Ground-truth |
