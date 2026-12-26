#!/bin/bash
# Reproducible user-space setup for xenosworks/xsdk (powerpc-xsdk-elf GCC 15.3, binutils 2.47, newlib 4.6)
# plus glslang-xenon and libxsdk.a + libxsc.so, without requiring root/sudo.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
XSDK_DIR="${XSDK_DIR:-$ROOT/third_party/xsdk}"
PREFIX="${PREFIX:-/media/miguel/Leonida/xsdk-gcc}"
WORK="${WORK:-/media/miguel/Leonida/xsdk-gcc-work}"
JOBS="${JOBS:-$(nproc)}"
TC_DIR="$XSDK_DIR/tools/toolchain"

export MAKEINFO="${MAKEINFO:-true}"
export PATH="$PREFIX/bin:$PATH"

TARGET=powerpc-xsdk-elf
BINUTILS=binutils-2.47
GCC=gcc-15.3.0
NEWLIB=newlib-4.6.0.20260123

SOURCES=(
	"$BINUTILS.tar.xz https://ftp.gnu.org/gnu/binutils/$BINUTILS.tar.xz 154ab23b60070e8f27013c22977f1129425d67d1e8acd6e13010e617811e4cff"
	"$GCC.tar.xz https://ftp.gnu.org/gnu/gcc/$GCC/$GCC.tar.xz fa59c1beef8995f27c4d71c1df227587189315d3e6faff1bb4306e61b0c530eb"
	"$NEWLIB.tar.gz https://sourceware.org/pub/newlib/$NEWLIB.tar.gz 6ff27e3bf022666f43f7802255be680eeff722ac181b1725d21e2e8318604ee3"
)

# Exact compiler specs from third_party/xsdk/tools/toolchain/build.sh
SPECS=(
	-D__XSDK__
	-D__DYNAMIC_REENT__
	-mpowerpc64
	-ffixed-cr2 -ffixed-cr3 -ffixed-cr4 -ffixed-cr5 -ffixed-cr6 -ffixed-cr7
	'%{!ftree-vectorize:-fno-tree-vectorize}'
	-fno-optimize-sibling-calls -fno-reorder-blocks-and-partition
	-fno-gcse
)

COMMON=(--target="$TARGET" --prefix="$PREFIX" --disable-nls --disable-multilib)
GCC_COMMON=("${COMMON[@]}" --with-cpu=cell --with-newlib --disable-shared --disable-tls --with-specs="${SPECS[*]}"
	--enable-initfini-array
	--disable-libssp --disable-libquadmath --disable-libgomp --disable-libitm --disable-libsanitizer --disable-libvtv)

mkdir -p "$WORK/src" "$WORK/build" "$WORK/logs" "$PREFIX"

step() {
	echo "== $1 ($(date +%H:%M:%S))"
}

unpack() {
	local name=$1 patch=${2:-} stamp="$1/.xsdk-patch" want=none
	[ -z "$patch" ] || want=$(sha256sum <"$TC_DIR/$patch" | cut -d' ' -f1)
	if [ -d "$name" ] && [ "$(cat "$stamp" 2>/dev/null)" = "$want" ]; then
		return
	fi
	rm -rf "$name"
	tar xf "$name".tar.*
	[ -z "$patch" ] || patch -d "$name" -p1 <"$TC_DIR/$patch" >/dev/null
	echo "$want" >"$stamp"
}

fetch() {
	cd "$WORK/src"
	for source in "${SOURCES[@]}"; do
		read -r archive url sha256 <<<"$source"
		if [ ! -f "$archive" ]; then
			step "downloading $archive"
			curl -sSfL -o "$archive" "$url"
		fi
		echo "$sha256  $archive" | sha256sum -c --quiet
	done
	unpack "$BINUTILS" binutils-xsdk.patch
	unpack "$NEWLIB" newlib-xsdk.patch
	unpack "$GCC" gcc-xsdk.patch
	# Download GMP/MPFR/MPC/ISL in-tree if system dev headers aren't installed.
	if [ ! -f /usr/include/gmp.h ] || [ ! -f /usr/include/mpfr.h ] || [ ! -f /usr/include/mpc.h ]; then
		if [ ! -d "$GCC/gmp" ]; then
			step "downloading GCC prerequisites (gmp/mpfr/mpc/isl) in-tree"
			(cd "$GCC" && ./contrib/download_prerequisites --no-verify >"$WORK/logs/gcc-prereqs.log" 2>&1 || ./contrib/download_prerequisites >"$WORK/logs/gcc-prereqs.log" 2>&1)
		fi
	fi
}

configure_and_make() {
	local name=$1 source=$2 targets=$3 installs=$4
	shift 5
	local build="$WORK/build/$name"
	if [ -f "$build.done" ]; then
		step "$name: already built"
		return
	fi
	step "$name"
	mkdir -p "$build"
	cd "$build"
	"$source/configure" "$@" >"$WORK/logs/$name-configure.log" 2>&1
	make -j"$JOBS" $targets MAKEINFO=true >"$WORK/logs/$name-make.log" 2>&1
	make $installs MAKEINFO=true >"$WORK/logs/$name-install.log" 2>&1
	touch "$build.done"
}

if [ ! -x "$PREFIX/bin/$TARGET-g++" ] || [ ! -f "$WORK/build/gcc.done" ]; then
	fetch
	configure_and_make binutils "$WORK/src/$BINUTILS" all install -- "${COMMON[@]}" --disable-werror
	configure_and_make gcc-stage1 "$WORK/src/$GCC" "all-gcc all-target-libgcc" "install-gcc install-target-libgcc" -- \
		"${GCC_COMMON[@]}" --enable-languages=c --without-headers --disable-threads --disable-libatomic
	configure_and_make newlib "$WORK/src/$NEWLIB" all-target-newlib install-target-newlib -- "${COMMON[@]}" \
		--enable-newlib-io-long-long --enable-newlib-io-long-double --enable-newlib-io-c99-formats \
		--enable-newlib-retargetable-locking --disable-newlib-supplied-syscalls
	configure_and_make gcc "$WORK/src/$GCC" all install -- "${GCC_COMMON[@]}" --enable-languages=c,c++ --enable-threads=posix

	step "verifying calling convention enforcement"
	check="$WORK/build/check"
	rm -rf "$check"
	mkdir -p "$check"
	cd "$check"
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
else
	step "toolchain already built: $PREFIX/bin/$TARGET-gcc"
fi

# Build glslang-xenon for GLSL/HLSL -> SPIR-V compilation
GLSLANG_SRC="$WORK/glslang-xenon"
if [ ! -x "$PREFIX/bin/glslang" ]; then
	step "building glslang-xenon"
	if [ ! -d "$GLSLANG_SRC" ]; then
		git clone --depth 1 --branch xenon https://github.com/xenosworks/glslang-xenon.git "$GLSLANG_SRC" >"$WORK/logs/glslang.log" 2>&1
	fi
	(
		cd "$GLSLANG_SRC"
		python3 update_glslang_sources.py >>"$WORK/logs/glslang.log" 2>&1
		cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_OPT=ON \
			-DSPIRV_SKIP_EXECUTABLES=ON -DGLSLANG_TESTS=OFF >>"$WORK/logs/glslang.log" 2>&1
		cmake --build build -j"$JOBS" >>"$WORK/logs/glslang.log" 2>&1
		cp build/StandAlone/glslang "$PREFIX/bin/glslang"
	)
else
	step "glslang already installed: $PREFIX/bin/glslang"
fi

# Build libxsdk.a, libxsc.so, xsdk_test.xex
step "building xsdk"
cd "$XSDK_DIR"
make -j"$JOBS" TOOLCHAIN="$PREFIX/bin/$TARGET-" >"$WORK/logs/xsdk-make.log" 2>&1
step "done: $PREFIX/bin/$TARGET-gcc and $XSDK_DIR/build/libxsdk.a"
