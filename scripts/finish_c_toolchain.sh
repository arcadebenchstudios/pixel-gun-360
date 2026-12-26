#!/bin/bash
# Fast C-only xsdk setup: reuses binutils + gcc-stage1 + newlib, skips the ~35 min C++ stage2 build.
# All of libxsdk.a and pixelgun360 are pure C, so this produces a valid native .xex cleanly.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
XSDK_DIR="${XSDK_DIR:-$ROOT/third_party/xsdk}"
PREFIX="${PREFIX:-/media/miguel/Leonida/xsdk-gcc}"
WORK="${WORK:-/media/miguel/Leonida/xsdk-gcc-work}"
JOBS="${JOBS:-$(nproc)}"
export MAKEINFO="${MAKEINFO:-true}"
export PATH="$PREFIX/bin:$PATH"

TARGET=powerpc-xsdk-elf
NEWLIB=newlib-4.6.0.20260123

step() { echo "== $1 ($(date +%H:%M:%S))"; }

# Ensure newlib is built using gcc-stage1
if [ ! -f "$WORK/build/newlib.done" ]; then
	step "building newlib"
	mkdir -p "$WORK/build/newlib" "$WORK/logs"
	cd "$WORK/build/newlib"
	"$WORK/src/$NEWLIB/configure" --target="$TARGET" --prefix="$PREFIX" --disable-nls --disable-multilib \
		--enable-newlib-io-long-long --enable-newlib-io-long-double --enable-newlib-io-c99-formats \
		--enable-newlib-retargetable-locking --disable-newlib-supplied-syscalls >"$WORK/logs/newlib-configure.log" 2>&1
	make -j"$JOBS" all-target-newlib MAKEINFO=true >"$WORK/logs/newlib-make.log" 2>&1
	make install-target-newlib MAKEINFO=true >"$WORK/logs/newlib-install.log" 2>&1
	touch "$WORK/build/newlib.done"
fi

# Verify calling convention enforcement and FPR alignment check (exact checks from xsdk build.sh)
step "verifying calling convention enforcement"
check="$WORK/build/check"
rm -rf "$check" && mkdir -p "$check" && cd "$check"
echo 'int other(int x) { return x + 1; }' >other.c
echo 'int other(int x); int main(void) { return other(1); }' >main.c
"$TARGET-gcc" -c main.c -o main.o
"$TARGET-gcc" -c other.c -o other.o
"$TARGET-gcc" -mcall-sysv -c other.c -o other_sysv.o
"$TARGET-gcc" -nostdlib -Wl,-e,main -o same.elf main.o other.o
if "$TARGET-gcc" -nostdlib -Wl,-e,main -o mixed.elf main.o other_sysv.o 2>mixed.log; then
	echo "ERROR: linked -mcall-sysv object with -mcall-xsdk objects" >&2
	exit 1
fi
grep -q "calling convention" mixed.log

step "verifying FPR alignment check"
printf '#include <string.h>\nfloat read_float(const unsigned char *p) { float f; memcpy(&f, p, 4); return f; }\n' >float.c
"$TARGET-gcc" -O2 -mcheck-fpr-alignment -c float.c -o float.o

# Build glslang-xenon
GLSLANG_SRC="$WORK/glslang-xenon"
if [ ! -x "$PREFIX/bin/glslang" ]; then
	step "building glslang-xenon"
	if [ ! -d "$GLSLANG_SRC" ]; then
		git clone --depth 1 --branch xenon https://github.com/xenosworks/glslang-xenon.git "$GLSLANG_SRC" >"$WORK/logs/glslang.log" 2>&1
	fi
	cd "$GLSLANG_SRC"
	python3 update_glslang_sources.py >>"$WORK/logs/glslang.log" 2>&1
	cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_OPT=ON \
		-DSPIRV_SKIP_EXECUTABLES=ON -DGLSLANG_TESTS=OFF >>"$WORK/logs/glslang.log" 2>&1
	cmake --build build -j"$JOBS" >>"$WORK/logs/glslang.log" 2>&1
	cp build/StandAlone/glslang "$PREFIX/bin/glslang"
fi

# Build only libxsdk.a and host/libxsc.so (zero C++ needed!)
step "building libxsdk.a and host/libxsc.so"
cd "$XSDK_DIR"
make -j"$JOBS" TOOLCHAIN="$PREFIX/bin/$TARGET-" build/libxsdk.a build/host/libxsc.so >"$WORK/logs/xsdk-make.log" 2>&1
step "done: C-only xsdk toolchain ready!"
