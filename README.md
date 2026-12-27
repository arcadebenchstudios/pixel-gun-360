# Pixel Gun 3D 2.7/2.8 — Native Xbox 360 Port

Native C17 Xbox 360 (RGH/JTAG) port of classic **Pixel Gun 3D 2.7/2.8**, targeting Aurora via [`xenosworks/xsdk`](https://github.com/xenosworks/xsdk) and the Xenos GPU, with **1P–4P local split-screen** across **Co-op Campaign**, **Deathmatch**, and **Capture the Flag**, plus **English**, **Brazilian Portuguese (`PT-BR`)**, and experimental **Russian (`RU`)** locales.

> **Disclaimer & Proprietary Assets:** This is an **unofficial fan-made port** and is not affiliated with or endorsed by the original developers or publishers. This repository contains **only** the clean port runtime, asset converter, companion packager, build scripts, and documentation. Original game files (`upstream/`) and generated binary packs (`build/data/`, `dist/`) are **gitignored** and are NOT included or redistributed. Users must supply their own legally obtained assets. See [docs/PROVENANCE_AND_ASSESSMENT.md](docs/PROVENANCE_AND_ASSESSMENT.md).

## Quick Start for Players (No Compiler Required!)

You do **not** need to install GCC or build C code. Grab the prebuilt `pixelgun360.xex` from the **Releases** page, supply your own legally obtained game assets, and run the packager:

### Prerequisites
- **Python 3.10+** with Pillow (`python3 -m pip install -r tools/requirements.txt`)
- **`ffmpeg`** installed and on `PATH` (used to decode audio clips and baked `.exr` lightmaps)
  - Linux: `sudo apt install ffmpeg` | macOS: `brew install ffmpeg` | Windows: `winget install Gyan.FFmpeg`

### Required Game Data
The converter reads **extracted Unity project folders** (not raw `.apk` files — export your legally obtained copy with **AssetRipper** into a Unity project containing `Assets/`, `.unity`, `.prefab`, `.anim`, `.exr`, and `.meta` files).

| Pack | Status | What It Adds | Expected Contents |
|---|---|---|---|
| **PG3D-2.7** *(Unity project)* | **Required** | 6 maps (`CEMETERY`, `MAZE`, `CITY`, `HOSPITAL`, `GLUK`, `AREA 51`), 6 base weapons, 7 enemies, player rig, 25 skins, 32 audio clips, 25 UI textures | Root or `Assets/` with `Resources/Weapons/`, `GameObject/`, `Texture2D/player.png`, `Resources/skins/`, `AnimationClip/`, `AudioClip/`, `Scenes/`, lightmaps & `.meta` files |
| **PG3D-2.8** *(Unity project)* | Optional | 2 extra maps: `ARENA` and `GLUK DAY` | Root or `Assets/` with `Arena.unity`, `Gluk.unity`, referenced assets & `.meta` files |
| **Extra Weapons** *(flat folder)* | Optional | 8 classic weapons (`AK-47`, `MP5`, `DESERT EAGLE`, `COMBAT KNIFE`, `MINIGUN`, `RAILGUN`, `GLOCK 18`, `M16 RIFLE`) | `.obj` + `.png` pairs (`ak47`, `mp5`, `eagle`, `knife`, `minigun`, `railgun`, `glock`, `m16`) plus icons (`ak47_icon.png`, `glock_icon.png`, `knife_icon.png`, `minigun_icon.png`, `spas_icon.png`, `m16_icon.png`) |

### Option 1 — Companion GUI App (Easiest)
```bash
python3 -m pip install -r tools/requirements.txt
python3 tools/packager.py
```
1. Select your **PG3D-2.7** folder (required — root or `Assets/`).
2. Optionally select **PG3D-2.8** (adds clean `ARENA` and `GLUK DAY`) and/or **extra weapons** (adds 8 classic weapons).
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
    └── level_0.bin ... level_7.bin   (level_0..5 if PG3D-2.7 only)
```

---

## What Is Included

- **Curated, Playable Map Roster (8 maps total):**
  - **PG3D-2.7 (base, 6 maps):** `CEMETERY`, `MAZE`, `CITY`, `HOSPITAL` (fixed interior spawn), `GLUK`, `AREA 51`.
  - **PG3D-2.8 (optional, +2 maps):** `ARENA` and `GLUK DAY`.
  - *(Broken/unplayable upstream scenes are excluded: `Level2.unity` untextured prototype, `level1_prison.unity` garbled textures, and `level_jail_2.unity` sideways 220k-tri export.)*
- **Weapons (6 base or 14 total with optional pack):** Classic PG3D-2.7 weapons + optional `AK-47`, `MP5`, `DESERT EAGLE`, `COMBAT KNIFE`, `MINIGUN`, `RAILGUN`, `GLOCK 18`, `M16 RIFLE`.
- **Game Modes & Multiplayer (`src/pg3d_sim.c`):**
  - **Co-op Campaign**, **Deathmatch**, and **Capture the Flag** (Blue vs Red).
  - **1P / 2P / 3P / 4P local split-screen** with independent controllers, radial deadzones (prevents resting stick drift), cameras, HUDs, weapons, ammo, and health.
  - **Toggleable human-like bots** (`OFF / 4 / 6 / 8`) with dual-height 8-direction obstacle avoidance, anti-stuck detour recovery, crosshair evasion, ranged weapons held directly in the right hand, and balanced CTF offense/defense roles.
- **Languages (`src/pg3d_font.h`, `src/pg3d_loc.h`):**
  - Built-in UTF-8 5×10 bitmap font supporting **English**, **Brazilian Portuguese (`PORTUGUÊS (BR)`)**, and experimental **Russian (`РУССКИЙ (БЕТА)`)**. Switch live in the Main Menu, Lobby, or Pause Menu. *(Original baked image sprites like `ENTER THE FORTRESS`, `PAUSE`, and `GAME OVER` remain English.)*
- **Native Xbox 360 Build (`build/x360/pixelgun360.xex`):**
  - ~614 KB XEX2, Title ID `0x50473336`, `image_size: 2.00 MiB`, 8 compiled Xenos shaders (`world`, `level`, `hud`, `ui_tex`), 0 warnings under `-Wall -Wextra -Werror`.

## Building from Source (Developers)

```bash
# 1. Build host preview & test suite
./scripts/build_host.sh
ctest --test-dir build/host --output-on-failure

# 2. Convert local assets (uses upstream/PG3D-2.7 + optional PG3D-2.8 / extra_weapons)
python3 tools/pg3d_convert_v2.py

# 3. Build native Xbox 360 .xex (requires xsdk-gcc toolchain at $HOME/xsdk-gcc or XSDK_TOOLCHAIN=...)
./scripts/build_x360.sh
python3 tools/verify_xex.py build/x360/pixelgun360.xex

# 4. Deploy via FTP to Aurora
./scripts/deploy_ftp.sh <XBOX_IP> xboxftp xboxftp Hdd1/Games/PixelGun360
```

## License

The clean port runtime, converter, packager, and scripts are released under the [MIT License](LICENSE). Third-party components retain their own licenses — see [docs/THIRD_PARTY.md](docs/THIRD_PARTY.md).
See [docs/BUILD_AND_DEPLOY.md](docs/BUILD_AND_DEPLOY.md) and [docs/CONTROLS.md](docs/CONTROLS.md) for more details.

---

## Like my work? Support me! / Gostou do meu trabalho? Me apoie!

If this project saved you time, helped you out, or just made your day a little better, consider tossing something into my donate box. Supporting also gives you access to my **bench**, where you can interact with me directly, chat, and get firsthand updates on my projects. Every bit helps keep these projects alive and free!

Se este projeto te economizou tempo, te ajudou ou apenas melhorou o seu dia, considere contribuir na minha vaquinha. Apoiar também te dá acesso à minha **bancada**, onde você pode interagir diretamente comigo, conversar e receber informações em primeira mão sobre os meus projetos. Qualquer ajuda mantém esses projetos vivos e gratuitos!

[![Support Me](https://img.shields.io/badge/Support%20Me-Donate%20Box-00b894?style=for-the-badge&logo=heart&logoColor=white)](https://vaquinha.arcadebench.workers.dev/)
[![Apoiar](https://img.shields.io/badge/Apoiar-Vaquinha-00b894?style=for-the-badge&logo=heart&logoColor=white)](https://vaquinha.arcadebench.workers.dev/)

> Directly / Diretamente: [Donate here / Doe aqui](https://vaquinha.arcadebench.workers.dev/)
