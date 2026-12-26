# Build & Deploy Guide (Linux)

## Requirements

Host: Linux x86_64 (tested on Ubuntu/Mint 24.04). No Windows VM or Microsoft XDK is required.

- `gcc`, `g++`, `make`, `patch`, `curl`, `xz-utils`, `m4`, `perl`, `git`, `python3` (3.11+)
- Python packages: `Pillow`, `PyYAML`, plus `ffmpeg` (for decoding original WAV/MP3 audio to 11,025 Hz mono BE PCM)
- `cmake` (3.25+) and `ninja`
- For the optional Linux host OpenGL preview: `libsdl2-dev`, `libgl1-mesa-dev`

`setup_toolchain.sh` downloads GMP/MPFR/MPC/ISL in-tree via GCC's `contrib/download_prerequisites`, so **root/sudo is not required**. By default it installs into `/media/miguel/Leonida/xsdk-gcc` (override with `PREFIX=` and `WORK=`).

> **Fast C-only path:** Since both `libxsdk.a` and this port are pure C17, `scripts/finish_c_toolchain.sh` reuses `binutils` + `gcc-stage1` + `newlib` and skips the lengthy C++ stage-2 GCC build, paired with `cmake/xsdk_c_only.cmake`.

## 1. Set Up Toolchain & `libxsdk.a`

```bash
./scripts/setup_toolchain.sh
```

## 2. Convert Original PG3D-2.7 Assets

Clone `PixelArchives/PG3D-2.7` into `upstream/PG3D-2.7` (gitignored), then run:

```bash
python3 tools/pg3d_convert.py
```

Outputs `build/data/` (`42.47 MB` total, big-endian binary packs):
- `manifest.bin` (`PGMF`)
- `audio.bin` (`PGAU`, 32 clips, 16.65 MB)
- `ui.bin` (`PGUI`, 25 UI textures, 6.27 MB)
- `weapons.bin` (`PGWP`, 6 weapons + real `player.png` arm fallback, 0.88 MB)
- `enemies.bin` (`PGEN`, 7 enemies + 25 level skins, 0.55 MB)
- `level_0.bin`..`level_7.bin` (`PGLV`, 8 scenes)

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
