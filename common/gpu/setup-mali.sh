#!/bin/bash
#
# setup-mali.sh - put Arm's Mali-G52 r51p0 driver set into the source tree.
#
#   bash device/amlogic/common/gpu/setup-mali.sh [options] [FOLDER]
#
# FOLDER holds Arm's downloads, as .tar files or unpacked folders (default:
# gpu/mali-backup, next to this script); it is searched
# recursively for:
#
#   BXODROIDN2PA-r51p0-00eac0         user-space driver (libGLES_mali, Vulkan,
#                                     OpenCL) from the ODROID-N2+ package
#   BX304L01B-SW-99005-r51p0-00eac0   gralloc (allocator + mappers), source
#   BX304L01B-SW-99002-r51p0-00eac0   kernel driver (only with --kernel)
#
# It installs gralloc and the driver in vendor/arm/mali/gpu, patched for Android 17
# (patches/gpu/gralloc). --kernel also installs the kernel driver with
# patches/gpu/kbase, and saves the old one to gpu/mali-backup/ first.
# Running it again replaces what it made.
#
# Options:
#   --kernel      also replace the kernel driver (needs the r51p0 kernel tar)
#   --no-android  skip steps 1 and 2 (kernel only, with --kernel)
#   --remove      delete vendor/arm/mali/gpu (the build needs it again after)
#   -h            this help

set -euo pipefail

die()  { echo "setup-mali: $*" >&2; exit 1; }
log()  { echo "setup-mali: $*"; }
usage() { sed -n '2,/^set -euo/p' "$0" | sed '$d; s/^# \{0,1\}//'; exit "${1:-1}"; }

DO_ANDROID=true DO_KERNEL=false REMOVE=false SRC=""
while [ $# -gt 0 ]; do
    case "$1" in
        --kernel) DO_KERNEL=true ;;
        --no-android) DO_ANDROID=false ;;
        --remove) REMOVE=true ;;
        -h|--help) usage 0 ;;
        -*) usage ;;
        *) SRC=$1 ;;
    esac
    shift
done

HERE=$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd)
SRC=${SRC:-"$HERE/mali-backup"}
TOP=$HERE
while [ ! -d "$TOP/.repo" ] && [ "$TOP" != / ]; do TOP=$(dirname "$TOP"); done
[ -d "$TOP/.repo" ] || die "no .repo above $HERE"
MALI=$TOP/vendor/arm/mali/gpu
# Kernel folder: kernel/amlogic/amlogic-6.18, or MAX3PRO_KDIR (build.sh
# and kernel/setup-kernel.sh set it)
KDIR=${MAX3PRO_KDIR:-$TOP/kernel/amlogic/amlogic-6.18}
case $KDIR in /*) ;; *) KDIR=$TOP/$KDIR ;; esac

if [ "$REMOVE" = true ]; then
    rm -rf "$MALI"
    log "removed vendor/arm/mali/gpu; run this script again before the next build"
    exit 0
fi

[ -d "$SRC" ] || die "folder not found: $SRC"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

# find NAME: NAME.tar (preferred, as Arm ships it) or an unpacked folder
# NAME under $SRC; prints a folder
find_pkg() {
    local name=$1 d t
    t=$(find "$SRC" -type f \( -name "$name.tar" -o -name "$name.tar.gz" -o -name "$name.tgz" \) -print -quit)
    if [ -n "$t" ]; then
        mkdir -p "$TMP/$name"
        tar -xf "$t" -C "$TMP/$name"
        echo "$TMP/$name"
        return 0
    fi
    d=$(find "$SRC" -type d -name "$name" -print -quit)
    [ -n "$d" ] || return 1
    echo "$d"
}

# first folder under $1 that contains $2
find_dir() { find "$1" -type d -path "*/$2" -print -quit; }

# patch(1), not git apply: git apply takes paths from the top of whatever
# repository the folder is in, which need not be the folder itself.
apply_patches() {   # apply_patches DIR PATCH...
    local dir=$1 p; shift
    for p in "$@"; do
        if patch -d "$dir" -p1 -N -s --dry-run < "$p" >/dev/null 2>&1; then
            patch -d "$dir" -p1 -N -s --no-backup-if-mismatch < "$p"
            log "  applied $(basename "$p")"
        elif patch -d "$dir" -p1 -R -s -f --dry-run < "$p" >/dev/null 2>&1; then
            log "  already in: $(basename "$p")"
        else
            die "$(basename "$p") does not apply in $dir"
        fi
    done
}

if [ "$DO_ANDROID" = true ]; then
    # ---- 1. gralloc ----
    G=$(find_pkg BX304L01B-SW-99005-r51p0-00eac0) || die "gralloc r51p0 (BX304L01B-SW-99005-r51p0-00eac0) not found in $SRC"
    GP=$(find_dir "$G" "driver/product")
    [ -n "$GP" ] && [ -d "$GP/wsialloc/android" ] || die "no driver/product/wsialloc in $G"
    log "gralloc: $G"
    mkdir -p "$MALI"
    rm -rf "$MALI/product"
    cp -r "$GP" "$MALI/product"
    apply_patches "$MALI" "$HERE"/../patches/gpu/gralloc/*.patch
    log "  configure: Android 17, AIDL allocator 2, stable-C mapper + HIDL mapper 4.0"
    (cd "$MALI/product/wsialloc" && env -u ANDROID_BUILD_TOP \
        bash ./configure ANDROID_17=y VINTF=y HIDL_MAPPER=y) | sed 's/^/    /'
    [ -f "$MALI/product/wsialloc/android/src/stablec/mapper/Android.bp" ] &&
        [ -f "$MALI/product/wsialloc/android/src/4.x/mapper/Android.bp" ] &&
        [ -f "$MALI/product/wsialloc/android/build_compatibility/Android.bp" ] ||
        die "configure did not enable the expected build files"

    # ---- 2. user-space driver ----
    B=$(find_pkg BXODROIDN2PA-r51p0-00eac0) || die "user-space driver r51p0 (BXODROIDN2PA-r51p0-00eac0) not found in $SRC"
    BP=$(find_dir "$B" "mali_gpu_prebuilt")
    [ -n "$BP" ] && [ -f "$BP/lib64/egl/libGLES_mali.so" ] || die "no mali_gpu_prebuilt/lib64/egl/libGLES_mali.so in $B"
    grep -qa 'r51p0-00eac0' "$BP/lib64/egl/libGLES_mali.so" || die "$BP/lib64/egl/libGLES_mali.so is not r51p0-00eac0"
    log "user-space driver: $B"
    rm -rf "$MALI/prebuilt"
    mkdir -p "$MALI/prebuilt"
    cp -r "$BP/lib" "$BP/lib64" "$MALI/prebuilt/"
    cp "$HERE/prebuilt/Android.bp.template" "$MALI/prebuilt/Android.bp"
    E=$(find "$B" -name END_USER_LICENCE_AGREEMENT.txt -print -quit)
    [ -n "$E" ] && cp "$E" "$MALI/prebuilt/"

    {
        echo "Set up by device/amlogic/common/gpu/setup-mali.sh on $(date)"
        echo "gralloc:           BX304L01B-SW-99005-r51p0-00eac0 + patches/gpu/gralloc"
        echo "user-space driver: BXODROIDN2PA-r51p0-00eac0"
    } > "$MALI/MAX3PRO_VERSION"
    log "vendor/arm/mali/gpu is ready: the next build uses the r51p0 driver"
fi

if [ "$DO_KERNEL" = true ]; then
    # ---- 3. kernel driver ----
    [ -d "$KDIR/drivers/gpu" ] || die "kernel tree not found: $KDIR"
    K=$(find_pkg BX304L01B-SW-99002-r51p0-00eac0) || die "kernel driver r51p0 (BX304L01B-SW-99002-r51p0-00eac0) not found in $SRC"
    KP=$(find_dir "$K" "driver/product/kernel")
    [ -n "$KP" ] && [ -d "$KP/drivers/gpu/arm/midgard" ] || die "no driver/product/kernel/drivers/gpu/arm/midgard in $K"
    log "kernel driver: $K"

    HEADERS=$(cd "$KP/include/linux" && ls *.h)
    OLD=$(sed -n "s/^MALI_RELEASE_NAME ?= '\"\(.*\)\"'/\1/p" "$KDIR/drivers/gpu/arm/midgard/Kbuild" 2>/dev/null || true)
    # Save the current driver, if the kernel has one (a fresh 6.18 tree doesn't)
    OLDFILES=$(cd "$KDIR" && for f in drivers/gpu/arm include/uapi/gpu/arm \
        $(for h in $HEADERS; do echo "include/linux/$h"; done); do if [ -e "$f" ]; then echo "$f"; fi; done)
    if [ -n "$OLDFILES" ]; then
        mkdir -p "$HERE/mali-backup"
        BK="$HERE/mali-backup/kernel-mali-${OLD:-unknown}-$(date +%Y%m%d-%H%M%S).tar.gz"
        # shellcheck disable=SC2086
        (cd "$KDIR" && tar -czf "$BK" $OLDFILES) || die "could not save the old driver to $BK"
        log "  old driver (${OLD:-unknown}) saved to ${BK#$TOP/}"
    else
        log "  no Mali driver in $KDIR yet"
    fi

    rm -rf "$KDIR/drivers/gpu/arm" "$KDIR/include/uapi/gpu/arm"
    mkdir -p "$KDIR/drivers/gpu" "$KDIR/include/uapi/gpu"
    cp -r "$KP/drivers/gpu/arm" "$KDIR/drivers/gpu/"
    cp -r "$KP/include/uapi/gpu/arm" "$KDIR/include/uapi/gpu/"
    for h in $HEADERS; do cp "$KP/include/linux/$h" "$KDIR/include/linux/"; done
    apply_patches "$KDIR" "$HERE"/../patches/gpu/kbase/*.patch
    log "kernel driver is now r51p0-00eac0 + patches/gpu/kbase"
    log "  rebuild the kernel: build.sh -K (make mrproper) the first time"
fi
