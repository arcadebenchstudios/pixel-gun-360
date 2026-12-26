#!/usr/bin/env bash
# Build an Aurora-ready pixelgun360/ folder from your own local PG3D-2.7 (+ optional PG3D-2.8 / extra_weapons) assets.
# Usage: ./scripts/build_data.sh /path/to/PG3D-2.7 [/path/to/PG3D-2.8] [/path/to/extra_weapons] [out_dir]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

if [ $# -lt 1 ]; then
    echo "Usage: $0 <PG3D-2.7_dir> [PG3D-2.8_dir] [extra_weapons_dir] [out_dir]" >&2
    exit 1
fi

PG27="$1"
PG28="${2:-}"
EWPN="${3:-}"
OUT="${4:-$ROOT/dist/pixelgun360}"

if ! python3 -c "import PIL" >/dev/null 2>&1; then
    echo "ERROR: Pillow is required. Install with: python3 -m pip install -r \"$ROOT/tools/requirements.txt\"" >&2
    exit 1
fi

ARGS=(--cli --pg27 "$PG27" --out "$OUT")
[ -n "$PG28" ] && ARGS+=(--pg28 "$PG28")
[ -n "$EWPN" ] && ARGS+=(--extra-weapons "$EWPN")

python3 "$ROOT/tools/packager.py" "${ARGS[@]}"
