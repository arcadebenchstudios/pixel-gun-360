# Third-Party Dependencies & Origins

## Core Xbox 360 SDK

- **`third_party/xsdk`** — [`xenosworks/xsdk`](https://github.com/xenosworks/xsdk)
  - License: MIT (with select files carrying 3-clause BSD notices from libxenon and Xenia; see `third_party/xsdk/THIRD_PARTY_NOTICES.md`).
  - Purpose: Clean-room retail-kernel Xbox 360 SDK, XEX2 packer (`tools/elf2xex.py`), direct Xenos GPU driver, audio render driver wrapper, controller input (`XamInputGetState`), bitmap font (`xsdk_text_draw`), and embedded `xost` SPIR-V → Xenos shader compiler.

## Build Toolchain (downloaded by `scripts/setup_toolchain.sh`)

- GNU `binutils-2.47`, `gcc-15.3.0`, `newlib-4.6.0.20260123` (patched via `xsdk/tools/toolchain/*.patch`, verified by SHA-256).
- [`xenosworks/glslang-xenon`](https://github.com/xenosworks/glslang-xenon) (GLSL/HLSL → SPIR-V compiler).

## Gameplay Research References (No Assets Copied)

- [`PixelArchives/PG3D-Docs`](https://github.com/PixelArchives/PG3D-Docs) and [`PixelArchives/PG3D-2.7`](https://github.com/PixelArchives/PG3D-2.7) were consulted strictly to study classic 2013–2016 weapon archetypes, pacing, and stat structure.
- All code, voxel geometry (*Pixel Pool*), procedural textures, and procedural 48 kHz audio SFX in this repository are original clean-room implementations.
