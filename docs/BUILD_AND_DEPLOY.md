# Build & Deploy Guide (Linux)

## Requirements

Host: Linux x86_64 (tested on Ubuntu/Mint 24.04). No Windows VM or Microsoft XDK is required.

- `gcc`, `g++`, `make`, `patch`, `curl`, `xz-utils`, `m4`, `perl`, `git`, `python3` (3.11+)
- Python packages: `Pillow`, `PyYAML`, plus `ffmpeg` (for decoding original WAV/MP3 audio to 11,025 Hz mono BE PCM)
- `cmake` (3.25+) and `ninja`
- For the optional Linux host OpenGL preview: `libsdl2-dev`, `libgl1-mesa-dev`

`setup_toolchain.sh` downloads GMP/MPFR/MPC/ISL in-tree via GCC's `contrib/download_prerequisites`, so **root/sudo is not required**. By default it installs into `$HOME/xsdk-gcc` (override with `PREFIX=` and `WORK=`).

> **Fast C-only path:** Since both `libxsdk.a` and this port are pure C17, `scripts/finish_c_toolchain.sh` reuses `binutils` + `gcc-stage1` + `newlib` and skips the lengthy C++ stage-2 GCC build, paired with `cmake/xsdk_c_only.cmake`.

## 1. Set Up Toolchain & `libxsdk.a`

```bash
./scripts/setup_toolchain.sh
```

## 2. Convert User-Supplied PG3D-2.7 (+ Optional 2.8 / Extra Weapons) Assets

Supply your own local copy of `PG3D-2.7` (and optional `PG3D-2.8` / `extra_weapons`) in `upstream/` (gitignored) or pass custom paths via flags, then run:

```bash
python3 tools/pg3d_convert_v2.py
# Or use the companion GUI/CLI packager:
python3 tools/packager.py
```

Outputs `build/data/` (big-endian binary packs; ~48–50 MB for the curated 8-map pack):
- `manifest.bin` (`PGMF`)
- `audio.bin` (`PGAU`, 32 clips, 16.65 MB)
- `ui.bin` (`PGUI`, 25 base or 33 total UI/weapon-icon textures)
- `weapons.bin` (`PGW2`, 6 base or 14 total weapons with `.anim` motion curves)
- `enemies.bin` (`PGE2`, 7 XZ-centered animated enemies + `player_rig` + 25 level skins)
- `level_0.bin`..`level_7.bin` (`PGL2`, 6 base PG3D-2.7 maps + 2 optional PG3D-2.8 maps with baked `.exr` lightmaps & UV2)

## 3. Build Native Xbox 360 `.xex`

```bash
./scripts/build_x360.sh
```

Outputs:
- `build/x360/pixelgun360` (PowerPC64 ELF)
- `build/x360/pixelgun360_shaders.h` (6 compiled Xenos shaders: `world`, `hud`, `ui_tex`)
- `build/x360/pixelgun360.xex` (557,056 bytes, Title ID `0x50473336`, verified by `tools/verify_xex.py`)

## 4. Deploy & Launch via Aurora

```bash
./scripts/deploy_ftp.sh <XBOX_IP> xboxftp xboxftp Hdd1/Games/PixelGun360
```

This uploads both `pixelgun360.xex` and `build/data/*.bin` into `Hdd1/Games/PixelGun360/data/` (`game:/data/` at runtime). Launch `pixelgun360.xex` from Aurora. Logs are written next to the executable via `xsdk_log_path()`.

## 5. Host Preview & Automated Tests

```bash
./scripts/build_host.sh
./build/host/pixelgun360 --play --level 0 --players 1
```

CLI preview options on host: `--menu`, `--lobby`, `--loading`, `--play`, `--level 0..7`, `--players 1|2|3|4`, `--weapon 0..5`, `--pvp`, `--unlock`, `--frames N`, `--screenshot path.ppm --shot-frame N`.
