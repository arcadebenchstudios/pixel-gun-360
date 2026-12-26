# Pixel Gun 3D 2.7/2.8 — Native Xbox 360 Port

Native C17 Xbox 360 (RGH/JTAG) port of classic **Pixel Gun 3D 2.7/2.8**, targeting Aurora via [`xenosworks/xsdk`](https://github.com/xenosworks/xsdk) and the Xenos GPU, with **1P–4P local split-screen** across **Co-op Campaign**, **Deathmatch**, and **Capture the Flag**.

> **Important (Proprietary Assets):** This repository contains only the clean port runtime, asset converter, companion packager, build scripts, and documentation. Original game files (`upstream/`) and generated binary packs (`build/data/`, `dist/`) are **gitignored** and must NOT be redistributed. See [docs/PROVENANCE_AND_ASSESSMENT.md](docs/PROVENANCE_AND_ASSESSMENT.md).

## Quick Start for Players (No Compiler Required!)

You do **not** need to install GCC or build C code. Grab the prebuilt `pixelgun360.xex` from the **Releases** page, supply your own legally obtained game assets, and run the packager:

### Option 1 — Companion GUI App (Easiest)
```bash
python3 -m pip install -r tools/requirements.txt
python3 tools/packager.py
```
1. Select your **PG3D-2.7** folder (required — root or `Assets/`).
2. Optionally select **PG3D-2.8** (adds `ARENA`, `GLUK`, `PRISON 2`) and/or **extra weapons** (adds 8 classic weapons).
3. Click **1. Build Data Pack** — produces an Aurora-ready folder (`pixelgun360.xex` + `data/*.bin`).
4. Either copy that folder to USB / `Hdd1:\Games\PixelGun360\`, or enter your Xbox 360 IP and click **2. Send to Xbox 360 (FTP)**.

### Option 2 — One-Click Scripts
- **Linux / macOS:**
  ```bash
  ./scripts/build_data.sh /path/to/PG3D-2.7 [/path/to/PG3D-2.8] [/path/to/extra_weapons] [out_dir]
  ```
- **Windows:**
  ```bat
  scripts\build_data.bat C:\path\to\PG3D-2.7 [PG3D-2.8] [extra_weapons] [out_dir]
  ```

### Expected Console Layout (Aurora)
```text
Hdd1:\Games\PixelGun360\
├── pixelgun360.xex
└── data\
    ├── manifest.bin
    ├── audio.bin
    ├── ui.bin
    ├── weapons.bin
    ├── enemies.bin
    └── level_0.bin ... level_10.bin   (level_0..7 if PG3D-2.7 only)
```

---

## What Is Included

- **Asset Converter (`tools/pg3d_convert_v2.py`):**
  - Supports **PG3D-2.7** standalone (8 maps, 6 weapons) or full pack with optional **PG3D-2.8** (11 maps) and **extra classic weapons** (14 weapons total).
  - Imports baked `.exr` lightmaps + UV2 on campaign levels, articulated enemy rigs + `.anim` clips, `player.png` human character rig, audio (11,025 Hz mono s16 BE PCM), and UI/weapon icon textures.
- **Game Modes & Multiplayer (`src/pg3d_sim.c`):**
  - **Co-op Campaign**, **Deathmatch**, and **Capture the Flag** (Blue vs Red).
  - **1P / 2P / 3P / 4P local split-screen** with independent controllers, cameras, HUDs, weapons, ammo, and health.
  - **Toggleable human-like bots** (`OFF / 4 / 6 / 8`) with dual-height 8-direction obstacle avoidance, anti-stuck detour recovery, crosshair evasion, ranged weapons attached directly to the right hand, and balanced CTF offense/defense roles.
- **Native Xbox 360 Build (`build/x360/pixelgun360.xex`):**
  - ~606 KB XEX2, Title ID `0x50473336`, `image_size: 1.00 MiB`, 8 compiled Xenos shaders (`world`, `level`, `hud`, `ui_tex`), 0 warnings under `-Wall -Wextra -Werror`.

## Building from Source (Developers)

```bash
# 1. Build host preview & test suite
./scripts/build_host.sh
ctest --test-dir build/host --output-on-failure

# 2. Convert local assets (uses upstream/PG3D-2.7 + optional PG3D-2.8 / extra_weapons)
python3 tools/pg3d_convert_v2.py

# 3. Build native Xbox 360 .xex (requires xsdk-gcc toolchain)
./scripts/build_x360.sh
python3 tools/verify_xex.py build/x360/pixelgun360.xex

# 4. Deploy via FTP to Aurora
./scripts/deploy_ftp.sh <XBOX_IP> xboxftp xboxftp Hdd1/Games/PixelGun360
```

See [docs/BUILD_AND_DEPLOY.md](docs/BUILD_AND_DEPLOY.md) and [docs/CONTROLS.md](docs/CONTROLS.md).

---

## Like my work? Support me! / Gostou do meu trabalho? Me apoie!

If this project saved you time, helped you out, or just made your day a little better, consider tossing something into my donate box. Supporting also gives you access to my **bench**, where you can interact with me directly, chat, and get firsthand updates on my projects. Every bit helps keep these projects alive and free!

Se este projeto te economizou tempo, te ajudou ou apenas melhorou o seu dia, considere contribuir na minha vaquinha. Apoiar também te dá acesso à minha **bancada**, onde você pode interagir diretamente comigo, conversar e receber informações em primeira mão sobre os meus projetos. Qualquer ajuda mantém esses projetos vivos e gratuitos!

[![Support Me](https://img.shields.io/badge/Support%20Me-Donate%20Box-00b894?style=for-the-badge&logo=heart&logoColor=white)](https://vaquinha.arcadebench.workers.dev/)
[![Apoiar](https://img.shields.io/badge/Apoiar-Vaquinha-00b894?style=for-the-badge&logo=heart&logoColor=white)](https://vaquinha.arcadebench.workers.dev/)

> Directly / Diretamente: [Donate here / Doe aqui](https://vaquinha.arcadebench.workers.dev/)
