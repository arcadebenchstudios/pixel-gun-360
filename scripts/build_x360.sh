#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TOOLCHAIN="${XSDK_TOOLCHAIN:-/media/miguel/Leonida/xsdk-gcc}"
BUILD="$ROOT/build/x360"

if [ ! -x "$TOOLCHAIN/bin/powerpc-xsdk-elf-gcc" ]; then
	echo "ERROR: xsdk toolchain not found at $TOOLCHAIN. Run ./scripts/setup_toolchain.sh first." >&2
	exit 1
fi
if [ ! -f "$ROOT/third_party/xsdk/build/libxsdk.a" ]; then
	echo "ERROR: libxsdk.a not built. Run ./scripts/setup_toolchain.sh first." >&2
	exit 1
fi

rm -rf "$BUILD"
cmake -S "$ROOT" -B "$BUILD" -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/xsdk_c_only.cmake" \
	-DXSDK_TOOLCHAIN="$TOOLCHAIN" \
	-DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build "$BUILD"

python3 "$ROOT/tools/verify_xex.py" "$BUILD/pixelgun360.xex"
ls -lh "$BUILD/pixelgun360.xex"
