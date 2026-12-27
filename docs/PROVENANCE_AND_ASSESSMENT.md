# Phase A — Technical Assessment, Provenance & Porting Architecture

## 1. Existing Recreation Audit (Reusable vs Retired)

Prior work in this directory was a clean-room voxel recreation (`Pixel Pool`, procedural atlas, procedural SFX, invented Deathmatch). Per project directive, **that recreation is retired as the game foundation**.

| Component | Status | Reason |
|---|---|---|
| `third_party/xsdk` (`xenosworks/xsdk`) + `$HOME/xsdk-gcc` | **REUSED** | Verified native PowerPC GCC 15.3.0 toolchain, `glslang-xenon`, `libxsdk.a`, `host/libxsc.so`, XEX2 packer. |
| `cmake/xsdk_c_only.cmake`, `tools/verify_xex.py`, `scripts/deploy_ftp.sh`, `scripts/finish_c_toolchain.sh` | **REUSED** | Verified Linux → XEX2 build, validation, and Aurora FTP deployment pipeline. |
| `engine/input/pg_input.c` | **REUSED** | Clean 4-controller Xbox 360 `XamInputGetState(0..3)` + deadzone + rumble + host fallback. |
| `engine/filesystem/pg_io.h`, `engine/core/pg_math.h` | **REUSED & EXTENDED** | Endian-safe I/O, logging, math (extended with **left-handed Y-up** Unity camera & quaternion helpers). |
| `engine/audio/pg_audio.c` | **REPLACED** | Synthetic beep generator replaced by real 11,025 Hz PCM SFX + looping music mixer (`xsdk_audio` 48 kHz 6-ch feeder) playing **actual PG3D 2.7 `.wav`/`.mp3` audio**. |
| `game/maps/pg_map.c` (`Pixel Pool`) | **RETIRED** | Replaced by real original PG3D 2.7 `.unity` scenes (`Level1_cementery`, `Level2_maze`, `Level3_city`, `level4`, `level6`, `level1_prison`, `Level_Area51`). |
| `engine/rendering/pg_atlas.c`, `pg_mesher.c` | **RETIRED** | Replaced by real PG3D 2.7 `.asset` mesh & `.png` texture renderer (`src/pg3d_render_xsdk.c` & `src/pg3d_render_host.c`). |
| `game/weapons/pg_weapons.c`, `game/gamemodes/pg_game.c` | **RETIRED** | Replaced by direct C17 port of PG3D 2.7's original `Assembly-CSharp` scripts (`GlobalGameController`, `Switcher`, `WeaponManager`, `WeaponSounds`, `Player_move_c`, `ZombieCreator`, `BotAI`, `BotHealth`, `BotMovement`, `BonusCreator`, `GotToNextLevel`, `MainMenu`). |

## 2. Source Investigation & Version Comparison

| Repository | Contents | Status / Assessment |
|---|---|---|
| `PixelArchives/PG3D-1.0` (13 MB) | Early Unity dump, 1 scene (`Level2.unity`) | Too minimal; lacks full campaign maps & weapons. |
| `PixelArchives/PG3D-2.0` / `2.1` | Intermediate Unity dumps | Superseded by 2.5/2.7. |
| `PixelArchives/PG3D-2.5` (134 MB) | 7 scenes | Superseded by 2.7 (missing Area 51). |
| **`PixelArchives/PG3D-2.7` (89 MB)** | **Complete Unity project (YAML 1.1, uncompressed):** 8 scenes, 2,277 `.asset` meshes, 254 `.png` textures, 220 `.mat` materials, 73 `.anim` clips, 6 weapon prefabs, 8 enemy prefabs, 27 level-specific enemy skins, 24 `.wav` SFX, 8 `.mp3` music tracks, `PONDEROSA.ttf`, 35 `Assembly-CSharp` C# scripts. | **SELECTED BASELINE.** Marked `Finished` in `PG3D-Docs`. Complete, clean, uncompressed YAML, classic 2013 PG3D era. |
| `PixelArchives/PG3D-2.8` (84 MB) | 9 scenes (adds unfinished `Arena`, `Gluk`, `Hospital` rips), same 35 C# scripts | Marked `Unfinished` in `PG3D-Docs`. Candidate for future map expansion once 2.7 is fully ported. |
| `SMH01-MOD-NEXT/OLD-PIXEL-GUN-3D-ONLINE-PROJECT` (GPL-3.0, 1.1 MB) | Android IL2CPP Photon server-redirect hook (`.so`) for v12.5.0–16.1.0 | Server/network proxy only; not a game source/asset port. |
| `YeetDisDude/pg3d-tools` (Python, 4.9 MB) | Account/save/modding CLI & GUI utility | Not needed for offline Xbox 360 native campaign/split-screen. |
| `xenosworks/mono-xenon` (Mono 6.13 on `xsdk`) | Native Xbox 360 Mono JIT runtime (no AOT) | Technically promising but requires building full GCC C++ stage-2 + Mono 6.13 cross-compile + massive custom C# `UnityEngine.dll` shim; higher RAM/CPU cost on 512 MB console than native C17 port. |

## 3. Porting Architecture Decision

**Selected Approach: Native C17 PG3D-2.7 Engine-Shim Runtime + Original Asset Pack Compiler (`tools/pg3d_convert.py`)**

- Zero Unity runtime dependency, zero JIT warmup, minimal RAM footprint (~60–110 MB total per active level vs 512 MB Xbox 360 unified RAM).
- Directly parses and packs **actual original PG3D-2.7 assets** into big-endian binary files loaded from `game:/data/` (or `build/data/` on Linux host).
- Preserves **actual original C# game logic** by porting `Assembly-CSharp/*.cs` 1:1 into C17, extended cleanly with a first-class **1P–4P local split-screen co-op/PvP system** (`Pg3dPlayer[4]`).
- Compiles natively on Linux with the already-verified `powerpc-xsdk-elf-gcc` + `xsdk` + Xenos GPU pipeline.

## 4. Licensing & Provenance

- `upstream/PG3D-2.7` originates from `PixelArchives/PG3D-2.7` (no open-source license; contains proprietary original game content owned by Rilisoft / Cubic Games).
- **`upstream/` and converted original asset packs (`build/data/`) are strictly excluded from version control (`.gitignore`) and must NOT be redistributed.** Users supply their own copy of `PG3D-2.7` locally and run `tools/pg3d_convert.py` to generate `data/` for their Xbox 360.
- All engine-shim runtime code and tools in this repository are original C17/Python code built on MIT-licensed `xenosworks/xsdk`.

## 5. Original PG3D-2.7 Systems Inventory

### Levels (in exact `Switcher.cs` order)
1. `Level1_cementery.unity` — Cemetery (204 meshes, 4 enemy zones, 1 portal, `level1_background.mp3`)
2. `Level2_maze.unity` — Maze (258 meshes, 11 enemy zones, 1 portal, `level2_background.mp3`)
3. `Level3_city.unity` — City (416 meshes, 10 enemy zones, 1 portal, `level3_background.mp3`)
4. `level4.unity` — Forest (346 meshes, 12 enemy zones, 1 portal, `level4_background.mp3`)
5. `level6.unity` — Hospital (291 meshes, 5 enemy zones, 1 portal, `level5_background.mp3`)
6. `level1_prison.unity` — Prison (48 meshes, 4 enemy zones, 1 portal, `level6_background.mp3`)
7. `Level_Area51.unity` — Area 51 (687 meshes, 8 enemy zones, 1 portal, `level7_background.mp3`)
8. Plus `Level2.unity` (classic bonus/early map)

### Weapons (exact `WeaponSounds` prefab stats)
- `Weapon1` (`FirstPistol` — Pixlgun): dmg `50 ±15`, clip `12`, init `24`, max `84`, prob `40`
- `Weapon2` (`FirstShotgun` — Remington 870): dmg `100 ±15`, clip `7`, init `14`, max `49`, prob `30`
- `Weapon3` (`UziWeapon` — Uzi, serial/auto): dmg `25 ±5`, clip `30`, init `30`, max `90`, prob `20`
- `Weapon4` (`Colt45Weapon` — Colt .45 Revolver): dmg `120 ±15`, clip `6`, init `12`, max `24`, prob `20`
- `Weapon5` (`M249MachinegunWeapon` — M249/M60, auto): dmg `35 ±5`, clip `100`, init `0`, max `100`, speed `0.625`, prob `10`
- `Weapon6` (`MinersWeapon` — Pickaxe, melee): dmg `100 ±15`, range `3.0`, speed `1.15`, prob `0`

### Enemies (exact `Sounds` prefab stats + level skins)
- `Zomb1` (`hp=100, spd=1, dmg=1, score=50`)
- `Enemy2_go` (`hp=150, spd=2, dmg=2, score=100`)
- `Enemy3` (`hp=50, spd=4, dmg=1, score=150`)
- `Enemy4_go` (`hp=100, spd=1, dmg=1, score=50`)
- `Enemy6_go` (`hp=400, spd=2, dmg=3, score=500`)
- `Enemy7_go` (`hp=50, spd=3.5, dmg=1, score=75`)
- `Enemy8_go` (`hp=100, spd=5, dmg=1, score=75`)

### Intentional Replacements / Adaptations for Xbox 360
- Touch joysticks (`LeftTouchPad`/`RightTouchPad`) & swipe weapon switching → Xbox 360 dual analog sticks, `RT` fire, `X` reload, `Y`/`LB`/`RB`/`D-Pad` weapon switch, `A` jump, `Start` pause.
- Unity `NavMeshAgent` → direct steering + local obstacle avoidance + vertical height tracking over actual scene `MeshCollider`/`BoxCollider` geometry.
- Unity `GameCenter` / iOS/Android In-App Purchases / Facebook / Twitter buttons → omitted (offline console title; `MinerWeapon` / Pickaxe & all 6 original weapons obtainable via in-game drops & optional split-screen loadout selector).
- Added: First-class **1P / 2P / 3P / 4P local split-screen** co-op campaign (plus optional PvP friendly-fire mode) across all 7 original PG3D-2.7 maps!


---

## Verified Build & Test Results (2026-12-25)

- **Asset Conversion (`tools/pg3d_convert.py`):** Exited `0`, generated `42.47 MB` in `build/data/` covering all 8 original scenes (`level_0..7.bin`), 6 weapons (with real `Texture2D/player.png` arm fallback for untextured `player*.mat` materials), 7 enemies + 25 level skins, 32 original audio clips (11,025 Hz mono BE PCM), and 25 UI textures.
- **Host Tests (`tests/test_pg3d_port.c` via `ctest`):** **137 passed, 0 failed** (1.13s). Verified core loading, all 8 level packs, all 25 UI keys, 6 weapons, 7 enemies, 1P–4P non-overlapping full-coverage viewports, independent movement/aiming for all 4 local players, shooting ammo consumption, zombie wave spawning capped at 25, and portal activation at 50 kills.
- **Host OpenGL Screenshot Verification:** Captured & inspected `menu.png`, `loading.png`, `cemetery_1p.png`, `city_2p.png`, `prison_3p_v2.png`, `area51_4p.png`, and `farm_pickaxe.png`. Confirmed real textures, aligned 1P weapon viewmodels + real player arms, skeleton enemy skin/grounding, crisp HUD overlay, and 1P/2P/3P/4P split-screen layouts.
- **Native Xbox 360 `.xex` Build (`scripts/build_x360.sh`):** Compiled cleanly under `-Wall -Wextra -Werror` with all 6 Xenos shaders (`world`, `hud`, `ui_tex`). Output `build/x360/pixelgun360.xex` (`557,056` bytes, Title ID `0x50473336`, `image_size: 0.94 MiB`), **PASS** from `tools/verify_xex.py`.
- **Retired Recreation Cleanup:** Removed obsolete `Pixel Pool` recreation sources (`engine/audio/`, `engine/physics/`, `engine/rendering/`, `engine/ui/`, `game/gamemodes/`, `game/maps/`, `game/players/`, `game/weapons/`, `game/main.c`, `tests/test_simulation.c`).
- **Pending / Not Yet Tested:** Physical RGH/JTAG Xbox 360 hardware execution (awaits console IP/FTP access), original `.anim` skeletal/keyframe clip playback, and `.exr` lightmap baking.


---

## v2 Upgrade — Verified Results & Provenance (2026-12-26)

- **Enemy Movement / Tracking Fix:** Root cause identified — original Unity enemy prefabs (`Zomb1`, `Enemy2..8`) had baked root world XZ offsets up to `81.5m` (`Enemy8: x=-80.71, y=75.57, z=11.65`) AND renderers passed `pg_mat4_rotate_y(-e->yaw)` instead of `+e->yaw`. Fixed by zeroing `part[0]`'s baked root offset in `tools/pg3d_convert_v2.py` (removing double-subtraction in `src/pg3d_anim.h`) and flipping to `pg_mat4_rotate_y(e->yaw)`. Confirmed visually in `arena_railgun.png` and `farm_knife.png` (enemies face straight at the player and pivot around their own feet on their exact hitbox).
- **Real Articulated Player Model (`player_rig`):** Added the 8-part PG3D-2.7 character rig textured with `Texture2D/player.png` in `enemies.bin` (`PGE2`), animated via `Zombie_Walk.anim` for 2P–4P split-screen teammates with P1–P4 color indicator diamonds (`area51_4p_v2.png`).
- **Real `.anim` Keyframe Clip Playback (`src/pg3d_anim.h`):** Parsed uncompressed Unity YAML `m_RotationCurves` + `m_PositionCurves` for all 7 enemies (`walk`, `attack`, `dead`) and weapons (`Shoot`/`Reload` curves), evaluated via quaternion `slerp` + linear position lerp on both OpenGL and Xenos GPU.
- **Baked `.exr` Lightmaps (`PGL2`):** Binary parser extracts `m_LightmappedRendererData` + `m_LightmappedRendererDataIDs` from Unity 2017 `LightingData.asset` (`195` objs in Cemetery, `252` Maze, `411` City, `338` Forest, `284` Hospital, `38` Prison, `602` Area 51); `ffmpeg` decodes `Lightmap-N_comp_light.exr` to 256×256 ARGB textures with UV2 (`a_uv2`) sampled on slot 1 via new `shaders/level.vert` & `shaders/level.frag` (verified in `cemetery_v3.png`, `city_v3.png`, `area51_4p_v2.png`).
- **Curated Playable Map Roster (8 maps):** Audited all 11 scenes visually and against both `Switcher.cs` tables (`PG3D-2.7` & `PG3D-2.8`):
  - **6 clean PG3D-2.7 maps:** `CEMETERY` (`Level1_cementery.unity`), `MAZE` (`Level2_maze.unity`), `CITY` (`Level3_city.unity`), `HOSPITAL` (`level4.unity`, interior Reception spawn fixed), `GLUK` (`level6.unity`), `AREA 51` (`Level_Area51.unity`).
  - **2 clean PG3D-2.8 maps:** `ARENA` (`Arena.unity`, replacing broken/garbled `level1_prison.unity`) and `GLUK DAY` (`Gluk.unity`).
  - **Removed unplayable scenes:** `Level2.unity` (untextured prototype with `0` collision tris), `level1_prison.unity` (missing/garbled textures), and `level_jail_2.unity` (exports rotated sideways at 220k tris / 22 MB).
- **Extra Weapons (`harunuysali07/pixel-gun-3d-assets`, optional local pack in gitignored `upstream/extra_weapons`):** Added `AK-47`, `MP5`, `DESERT EAGLE`, `COMBAT KNIFE`, `MINIGUN`, `RAILGUN`, `GLOCK 18`, and `M16 RIFLE` (`.obj` + diffuse `.png` + icons). Total: **14 weapons** (`weapons.bin` `PGW2`), with graceful 6-weapon fallback when omitted.
- **Additional Features & Fixes:**
  - Human FPS pose (`pg3d_eval_human_rig`) replacing zombie walk shamble on `player_rig`; weapons attached directly to the right-hand grip matrix (`out_hand_world`).
  - Capture the Flag mode + toggleable human-like bots (`OFF / 4 / 6 / 8`) with dual-height 8-direction obstacle avoidance, crosshair evasion, and balanced CTF offense/defense roles.
  - Upright Combat Knife viewmodel hold & diagonal slash animation.
  - Radial stick deadzones (`8689` move / `10500` look) fixing resting drift on worn P2–P4 controllers.
  - UTF-8 5×10 bitmap font (`src/pg3d_font.h`) + localization tables (`src/pg3d_loc.h`) for **English**, **Brazilian Portuguese (`PT-BR`)**, and experimental **Russian (`РУССКИЙ (БЕТА)`)**.
  - Cross-platform GUI/CLI companion packager (`tools/packager.py`) + one-click scripts (`scripts/build_data.sh`, `scripts/build_data.bat`).
- **Remaining Notes:** `.obj` extra weapon icons reuse `glock_icon`/`spas_icon` where individual icons were absent; baked image buttons (`start_btn`, `pause_title`, `gameover`) remain English sprites from `ui.bin`; language/sensitivity settings do not yet persist across launches.
