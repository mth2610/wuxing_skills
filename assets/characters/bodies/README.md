# Bodies — organized by SKELETON TYPE (not by role)

Player, monster and boss meshes all live here. The only question is: **what body shape / rig is it?**
Each group shares one animation bank: `assets/characters/animations/<group>_anims.glb`.

| Folder | Body shape (examples) | Animation bank | Status |
|---|---|---|---|
| `humanoid/` | people, golems, humanoid bosses (male/female, Mộc Linh) | `humanoid_anims.glb` (+ `player_anims.json`) | READY |
| `quadruped/` | wolves, tigers, leapers, boars | `quadruped_anims.glb` | READY |
| `serpent/` | snakes, worms, centipede-like single chain | `serpent_anims.glb` | empty placeholder |
| `avian/` | birds, 2 legs + 2 wings (crane, eagle, phoenix) | `avian_anims.glb` | empty placeholder |
| `arthropod/` | scorpion, spider, crab, scarab (6–8+ jointed legs) | `arthropod_anims.glb` | empty placeholder |
| `aquatic/` | fish, turtle, eel, whale (swim rig, fins) | `aquatic_anims.glb` | empty placeholder |
| `dragon/` | Chinese dragon / wyvern (long spine + limbs + wings) | `dragon_anims.glb` | empty placeholder |
| `amorphous/` | slime, spirit, elemental orb, floating tree-core (no limbs) | `amorphous_anims.glb` | empty placeholder |

Rules:
- Model file naming: `<role>_<name>.glb` (`nt_*` = monster, `boss_*` = boss, `male_body`/`female_body` = hero bodies).
- Custom-rig bosses may ship decoupled: `<name>_mesh.glb` + `<name>_anims.glb` in the same group folder.
- Placeholder `*_anims.glb` files are 0 bytes: loaders must `GetFileLength() > 0` check (or `FileExists`) before use; overwrite them when the real bank is ready.
- Equipment (`../equipment/`) stays humanoid-only.
