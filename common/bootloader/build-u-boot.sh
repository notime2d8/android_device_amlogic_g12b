#!/bin/bash
#
# Build and sign U-Boot for the RGB10 Max 3 Pro.
#
# Called by build/tasks/uboot.mk during the Android build, or by hand:
#
#   device/amlogic/common/bootloader/build-u-boot.sh [--dist DIR]
#
# Output (in --dist, default $OUT or ./out-u-boot):
#   u-boot.bin           signed FIP: "fastboot flash bootloader"
#   u-boot.bin.sd.bin    same with a 512-byte head, for an SD card (sector 0/1)
#   u-boot.bin.usb.bl2   } for USB recovery with pyamlboot
#   u-boot.bin.usb.tpl   }
#
# Toolchain: an aarch64 GCC (sudo apt install gcc-aarch64-linux-gnu), as
# ROCKNIX uses; MAX3PRO_UBOOT_CROSS=/path/prefix- picks another one. Not clang:
# a clang-built U-Boot does not start on this board.

set -euo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
TOP=${ANDROID_BUILD_TOP:-$(cd "$HERE/../../../.." && pwd)}
# shellcheck source=VERSIONS
. "$HERE/VERSIONS"

SRC=$TOP/bootloader/u-boot
FIP=$TOP/bootloader/amlogic-boot-fip
OUTDIR=""
DIST=${OUT:-}
CLANG_DIR=""
MAKE_BIN=""
JOBS=""

while [ $# -gt 0 ]; do
    case "$1" in
        --top)   TOP=$2; SRC=$TOP/bootloader/u-boot; FIP=$TOP/bootloader/amlogic-boot-fip; shift 2 ;;
        --src)   SRC=$2; shift 2 ;;
        --fip)   FIP=$2; shift 2 ;;
        --out)   OUTDIR=$2; shift 2 ;;
        --dist)  DIST=$2; shift 2 ;;
        --clang) CLANG_DIR=$2; shift 2 ;;
        --make)  MAKE_BIN=$2; shift 2 ;;
        -j*)     JOBS=${1#-j}; [ -n "$JOBS" ] || { JOBS=$2; shift; }; shift ;;
        *) echo "usage: $0 [--top DIR] [--src DIR] [--fip DIR] [--out DIR] [--dist DIR] [--clang DIR] [--make PATH] [-jN]" >&2; exit 2 ;;
    esac
done

log() { echo "max3pro u-boot: $*"; }
die() { echo "max3pro u-boot: error: $*" >&2; exit 1; }

[ -e "$SRC/Makefile" ] || die "no U-Boot source in $SRC (run $HERE/fetch-u-boot.sh)"
[ -e "$FIP/$FIP_BOARD/Makefile" ] || die "no FIP files in $FIP/$FIP_BOARD (run $HERE/fetch-u-boot.sh)"
[ -e "$SRC/configs/$UBOOT_DEFCONFIG" ] || die "$UBOOT_DEFCONFIG missing: patches not applied (run $HERE/fetch-u-boot.sh)"

DIST=${DIST:-$PWD/out-u-boot}
OUTDIR=${OUTDIR:-$DIST/obj/UBOOT_OBJ}
mkdir -p "$OUTDIR" "$DIST"
OUTDIR=$(cd "$OUTDIR" && pwd)
DIST=$(cd "$DIST" && pwd)
[ -n "$JOBS" ] || JOBS=$(nproc 2>/dev/null || echo 4)

PREBUILT_TOOLS=$TOP/prebuilts/build-tools/linux-x86/bin

# ---- make, flex, bison (Android prebuilts when present) ----
if [ -z "$MAKE_BIN" ]; then
    if [ -x "$PREBUILT_TOOLS/make" ]; then MAKE_BIN=$PREBUILT_TOOLS/make; else MAKE_BIN=make; fi
fi
TOOL_ARGS=()
if [ -x "$PREBUILT_TOOLS/flex" ] && [ -x "$PREBUILT_TOOLS/bison" ]; then
    TOOL_ARGS+=(LEX="$PREBUILT_TOOLS/flex" YACC="$PREBUILT_TOOLS/bison")
    [ -d "$TOP/prebuilts/build-tools/common/bison" ] && \
        export BISON_PKGDATADIR=$TOP/prebuilts/build-tools/common/bison
    [ -x "$PREBUILT_TOOLS/m4" ] && export M4=$PREBUILT_TOOLS/m4
fi

# ---- target toolchain: GCC ----
# A clang-built U-Boot dies before its console starts, so use GCC. The Android build
# limits PATH, so look the compiler up by absolute path.
# Ubuntu/Debian: sudo apt install gcc-aarch64-linux-gnu
CROSS=${MAX3PRO_UBOOT_CROSS:-}
if [ -z "$CROSS" ]; then
    for p in /usr/bin/aarch64-linux-gnu- /usr/local/bin/aarch64-linux-gnu- \
             /usr/bin/aarch64-none-elf- /usr/local/bin/aarch64-none-elf- \
             "$HOME"/.local/bin/aarch64-none-elf- \
             $(ls -d "$TOP"/prebuilts/gcc/linux-x86/aarch64/*/bin 2>/dev/null | sed 's|$|/aarch64-none-elf-|') \
             $(command -v aarch64-linux-gnu-gcc 2>/dev/null | sed 's|gcc$||'); do
        if [ -x "${p}gcc" ] && [ -x "${p}ld" ] && [ -x "${p}objcopy" ]; then CROSS=$p; break; fi
    done
fi
[ -n "$CROSS" ] && [ -x "${CROSS}gcc" ] || die "no aarch64 GCC for U-Boot: sudo apt install gcc-aarch64-linux-gnu (or set MAX3PRO_UBOOT_CROSS=/path/to/aarch64-linux-gnu-). U-Boot built with clang does not start on this board."
TOOLCHAIN="gcc ($("${CROSS}gcc" -dumpfullversion 2>/dev/null || echo ?), ${CROSS})"
CC_ARGS=()
# CLANG_DIR (--clang) is only used for the host compiler below
[ -n "$CLANG_DIR" ] && CLANG_BIN=$CLANG_DIR/bin

# ---- host compiler (for U-Boot's host tools) ----
# The Android build runs this with a restricted PATH (out/.path): the host
# gcc then can't run its assembler ("Disallowed PATH tool
# x86_64-linux-gnu-as"). U-Boot's host tools and the cross GCC need the
# normal system tools, so they come first.
export PATH=/usr/bin:/bin:$PATH
hostcc_works() {
    local t=$OUTDIR/hostcc-test
    printf '#include <stdio.h>\nint main(void){puts("ok");return 0;}\n' > "$t.c"
    # shellcheck disable=SC2086
    $1 $t.c -o "$t" >"$t.log" 2>&1 && "$t" >/dev/null 2>&1
}
HOSTCC=${MAX3PRO_UBOOT_HOSTCC:-}
if [ -z "$HOSTCC" ]; then
    GLIBC=$TOP/prebuilts/gcc/linux-x86/host/x86_64-linux-glibc2.17-4.8
    candidates=()
    [ -n "${CLANG_BIN:-}" ] && [ -d "$GLIBC/sysroot" ] && \
        candidates+=("$CLANG_BIN/clang --gcc-toolchain=$GLIBC --sysroot=$GLIBC/sysroot -B$GLIBC/x86_64-linux/bin -fuse-ld=lld")
    for c in /usr/bin/gcc /usr/bin/cc gcc cc clang; do candidates+=("$c"); done
    for c in "${candidates[@]}"; do
        if hostcc_works "$c"; then HOSTCC=$c; break; fi
    done
    if [ -z "$HOSTCC" ]; then
        echo "max3pro u-boot: last host compiler error:" >&2
        tail -n 5 "$OUTDIR/hostcc-test.log" >&2 2>/dev/null
        die "no working host C compiler (sudo apt install build-essential, or set MAX3PRO_UBOOT_HOSTCC)"
    fi
fi
rm -f "$OUTDIR"/hostcc-test*
log "toolchain: $TOOLCHAIN, host cc: ${HOSTCC%% *}"

# ---- U-Boot ----
BUILD=$OUTDIR/build
mkdir -p "$BUILD"
MK=("$MAKE_BIN" -C "$SRC" O="$BUILD" ARCH=arm CROSS_COMPILE="$CROSS" HOSTCC="$HOSTCC" "${CC_ARGS[@]}" "${TOOL_ARGS[@]}")

# Reconfigure when the defconfig changed (or on the first build)
DEFCONFIG=$SRC/configs/$UBOOT_DEFCONFIG
if [ ! -e "$BUILD/.config" ] || [ "$DEFCONFIG" -nt "$BUILD/.config" ] || \
   ! cmp -s "$DEFCONFIG" "$BUILD/.defconfig.used"; then
    log "configuring $UBOOT_DEFCONFIG"
    "${MK[@]}" -s "$UBOOT_DEFCONFIG"
    cp "$DEFCONFIG" "$BUILD/.defconfig.used"
fi

log "building u-boot.bin"
"${MK[@]}" -s -j"$JOBS" u-boot.bin

# ---- sign with the Amlogic FIP ----
FIPOUT=$OUTDIR/fip
FIPTMP=$OUTDIR/fip-tmp
rm -rf "$FIPOUT" "$FIPTMP"
mkdir -p "$FIPOUT" "$FIPTMP"
log "signing with the $FIP_BOARD FIP"
"$MAKE_BIN" -s -C "$FIP/$FIP_BOARD" BL33="$BUILD/u-boot.bin" O="$FIPOUT" TMP="$FIPTMP" \
    >"$OUTDIR/fip.log" 2>&1 || { cat "$OUTDIR/fip.log" >&2; die "FIP signing failed"; }
rm -rf "$FIPTMP"

for f in u-boot.bin u-boot.bin.sd.bin u-boot.bin.usb.bl2 u-boot.bin.usb.tpl; do
    [ -s "$FIPOUT/$f" ] || die "FIP did not produce $f"
    cp "$FIPOUT/$f" "$DIST/$f"
done
cp "$BUILD/u-boot.bin" "$DIST/u-boot-unsigned.bin"
log "done: $DIST/u-boot.bin ($(stat -c %s "$DIST/u-boot.bin") bytes)"
