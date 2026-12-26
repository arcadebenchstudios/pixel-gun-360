# Architecture

## Overview

Pixel Gun 360 separates **platform-independent C17 engine & game code** from thin hardware backends:

- `engine/core/` — fixed limits, column-major math (D3D/Xenos depth `0..1`, Y-up), deterministic PRNG.
- `engine/filesystem/` — endian-safe helpers (`le/be`) and `pg_log()` wrapper (`xsdk_log_write` on Xbox 360, `stdout` on host).
- `engine/physics/` — swept-axis AABB vs voxel collision (sub-stepped to prevent tunneling), water & jump pad queries, DDA voxel raycaster, and ray-vs-AABB body/head hitbox testing.
- `engine/input/` — 4-controller abstraction (`XamInputGetState(0..3)` with deadzone, response curve, edge detection, and timed rumble).
- `engine/audio/` — 48 kHz procedural SFX synthesizer with lock-free SPSC event queue (`xsdk_audio` 6-ch feeder thread on Xbox 360; SDL2 callback on host).
- `engine/rendering/`
  - `pg_atlas.c` — deterministic 256×256 procedural pixel-art tile sheet (16×16 tiles of 16×16 pixels).
  - `pg_mesher.c` — culled voxel mesher with overhang shadows, 4-neighbor vertex AO, chunk splitting (`<= 7,500` quads / `45,000` uint16 indices per draw), plus dynamic builders for voxel fighters, pickups, tracers, particles, clouds, and first-person weapon viewmodels.
  - `pg_renderer_xsdk.c` — native Xenos GPU backend: 1 static world block + 3 triple-buffered dynamic ring slots (aligned volatile 32-bit stores + `xsdk_gpu_invalidate` + fences), `depth_range(0..0.12)` viewmodel pass, per-viewport scissor clipping, 30 FPS vblank pacing.
  - `pg_renderer_host.c` — SDL2 + OpenGL visual preview backend.
  - `pg_renderer_null.c` — headless backend for automated simulation tests.
- `engine/ui/` — resolution-independent HUD/menu list builder (`1280×720` and `640×480` SD safe).
- `game/` — `maps/`, `weapons/`, `players/`, `multiplayer/`, `gamemodes/`, and `main.c`.

## Split-Screen & Shared Simulation

The simulation runs **once per frame** for all `PG_MAX_FIGHTERS` (up to 8: `1..4` local players + `0..6` bots). `pg_mp_viewport(i, local_count, w, h)` computes non-overlapping rectangles covering 100% of the framebuffer for any player count from 1 to 4. Each viewport executes one static world chunk draw, one shared dynamic entity draw, one per-viewport other-players + viewmodel draw, and scissor-clipped HUD elements + text.

## Xbox 360 Hardware Constraints Handled

- **Big-endian PowerPC:** zero packed little-endian assumptions; indices and textures are emitted in native big-endian CPU order.
- **Write-combined GPU memory:** all writes go through `volatile uint32_t *` stores (`write_gpu_words`) followed by `xsdk_gpu_invalidate`.
- **Single-block GPU allocations:** 1 static world block + 3 per-frame ring blocks (~6.5 MiB total GPU memory out of 512 MiB unified RAM).
- **No stack overflows:** large staging arrays and `PgGame` are `static` (off the 1 MiB thread stack).
- **Xenos draw limits:** world mesh chunks cap at 45,000 16-bit indices (well under 65,535).
- **Zero per-frame heap allocation:** all fighters, particles, tracers, HUD quads, and texts live in fixed-capacity pools.
