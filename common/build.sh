#!/bin/bash
#
# build.sh - build LineageOS for the Powkiddy RGB10 Max 3 Pro (max3pro) or the
# Hardkernel ODROID-GO Ultra (goultra), and make the eMMC image.
#
#   ./build.sh               # max3pro: patches, Android and the image (-P -A -s)
#   ./build.sh -d goultra    # the same for the ODROID-GO Ultra
#   ./build.sh -k -s         # kernel only, new image
#
# Results go to Image/<DEVICE>_<variant>_<date>/.
#
usage() {
    cat <<EOF
USAGE: $0 [options]        (no options, or only -d = -P -A -s)
  -d DEVICE max3pro (default) or goultra
  -F        (U-Boot sources and patches are now checked on every run)
  -M DIR    (re)install Arm's Mali r51p0 set from the downloads in DIR
            (gpu/setup-mali.sh --kernel DIR); done automatically from
            \$MALI_DOWNLOADS when it is missing
  -S        sync the source tree first (repo sync): takes the platform patches
            out, syncs the latest from the manifest, puts the patches back
  -L        update the kernel to the newest ACK android17-6.18 commit and apply
            patches/kernel again on top (kernel/setup-kernel.sh --sync);
            add -k to build it
  -P        apply the platform patches (patches/apply.sh apply)
  -W LIST   optional platform patches to add (apply.sh --with; none at the moment)
  -V KVER   kernel: 6.18 only (kernel/amlogic/amlogic-6.18, made by
            kernel/setup-kernel.sh); kept for old command lines
  -K        clean the kernel source folder (make mrproper) before building
  -c        make installclean before building
  -A        build Android (m: system, vendor, boot, recovery, dtbo, super, U-Boot)
  -k        rebuild only the kernel / boot.img and recovery.img
  -U        rebuild only U-Boot (u-boot.bin)
  -s        make the eMMC image (emmc.img + .bmap)
  -z        also compress it (emmc.img.xz)
  -v VAR    build variant: userdebug (default), user, eng
  -r REL    release config (default: LineageOS's own, via breakfast: cp2a)
  -J N      jobs (default: all CPUs)
  -n        don't copy the results to Image/
  -h        this help
EOF
    exit 1
}

set -o pipefail

DEVICE=max3pro
FETCH=false SYNC=false KSYNC=false MALI_SRC="" KVER="" PATCH=false PATCH_WITH="" KCLEAN=false INSTALLCLEAN=false
BUILD_ANDROID=false BUILD_KERNEL=false BUILD_UBOOT=false SDCARD=false XZ=false
VARIANT=userdebug RELEASE="" JOBS=$(nproc) PACK=true

OPTS=""
while getopts "d:FM:LPSW:V:KcAkUszv:r:J:nh" arg; do
    OPTS+=$arg
    case $arg in
        d) DEVICE=$OPTARG ;;
        F) FETCH=true ;;
        M) MALI_SRC=$OPTARG ;;
        P) PATCH=true ;;
        S) SYNC=true ;;
        L) KSYNC=true ;;
        W) PATCH_WITH=$OPTARG ;;
        V) KVER=$OPTARG ;;
        K) KCLEAN=true ;;
        c) INSTALLCLEAN=true ;;
        A) BUILD_ANDROID=true ;;
        k) BUILD_KERNEL=true ;;
        U) BUILD_UBOOT=true ;;
        s) SDCARD=true ;;
        z) SDCARD=true; XZ=true ;;
        v) VARIANT=$OPTARG ;;
        r) RELEASE=$OPTARG ;;
        J) JOBS=$OPTARG ;;
        n) PACK=false ;;
        *) usage ;;
    esac
done
# No options, or only a device: the default steps
case $OPTS in ""|d) PATCH=true; BUILD_ANDROID=true; SDCARD=true ;; esac
# Options like -V only choose what to build: without a step (-A, -k,
# -U, -s, -P) the run used to do nothing and copy the old results.
if [ $# -gt 0 ] && [ "$BUILD_ANDROID$BUILD_KERNEL$BUILD_UBOOT$SDCARD$PATCH$SYNC$KSYNC$KCLEAN$INSTALLCLEAN" = falsefalsefalsefalsefalsefalsefalsefalsefalse ] &&
   [ -z "$MALI_SRC" ]; then
    echo "build.sh: nothing to build: add -S (repo sync), -L (kernel sync), -k (kernel, boot.img, recovery.img), -A (Android) or -s (eMMC image); no options, or only -d = -P -A -s" >&2
    exit 1
fi

case $DEVICE in
    max3pro|goultra) ;;
    *) echo "build.sh: unknown device \"$DEVICE\" (max3pro or goultra)" >&2; exit 1 ;;
esac
DEVICE_DIR=device/amlogic/common
# Only the 6.18 kernel is left (the 6.8 one was removed 2026-11-07)
export MAX3PRO_KERNEL=${KVER:-6.18}
[ "$MAX3PRO_KERNEL" = 6.18 ] || { echo "build.sh: the only kernel is 6.18 (-V 6.18); the 6.8 kernel was removed" >&2; exit 1; }
KERNEL_DIR=kernel/amlogic/amlogic-6.18
# gpu/setup-mali.sh --kernel installs into this kernel
export MAX3PRO_KDIR=$KERNEL_DIR
PRODUCT=lineage_$DEVICE

step() { echo; echo "==== $* ===="; }
die()  { echo "build.sh: $*" >&2; exit 1; }
run()  { echo "+ $*"; "$@" || die "failed: $*"; }

# ---- top of the source tree ----
# From the current folder, else from where the script really is (symlinks
# resolved), so it also works when started from outside the tree.
find_top() {
    local d=$1
    while [ ! -d "$d/.repo" ] && [ "$d" != / ]; do d=$(dirname "$d"); done
    [ -d "$d/.repo" ] && echo "$d"
}
TOP=$(find_top "$(pwd)") || TOP=$(find_top "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")") || \
    die "run this inside the LineageOS source tree"
cd "$TOP" || exit 1
[ -d "$DEVICE_DIR" ] || die "$DEVICE_DIR not found"
START=$(date +%s)

# ---- memory: Soong's analysis step alone needs ~30 GB on Android 17 ----
mem_gb=$(awk '/^MemTotal:/{m=$2} /^SwapTotal:/{s=$2} END{printf "%d", (m+s)/1048576}' /proc/meminfo)
if [ "${mem_gb:-0}" -lt 48 ]; then
    echo "build.sh: warning: RAM + swap is only ${mem_gb} GB; Soong may be killed (\"Killed\", exit 137)."
    echo "          Add swap, e.g. 32 GB:  sudo fallocate -l 32G /swapfile && sudo chmod 600 /swapfile &&"
    echo "                                 sudo mkswap /swapfile && sudo swapon /swapfile"
fi

# ---- U-Boot needs an aarch64 GCC (a clang-built U-Boot doesn't start) ----
if [ -z "${MAX3PRO_UBOOT_CROSS:-}" ]; then
    for p in /usr/bin/aarch64-linux-gnu- /usr/local/bin/aarch64-linux-gnu- \
             /usr/bin/aarch64-none-elf- /usr/local/bin/aarch64-none-elf-; do
        [ -x "${p}gcc" ] && { export MAX3PRO_UBOOT_CROSS=$p; break; }
    done
    [ -n "${MAX3PRO_UBOOT_CROSS:-}" ] || die "U-Boot needs an aarch64 GCC: sudo apt install gcc-aarch64-linux-gnu (or set MAX3PRO_UBOOT_CROSS=/path/to/aarch64-linux-gnu-)"
fi
echo "U-Boot compiler: ${MAX3PRO_UBOOT_CROSS}gcc"

# ---- sync (-S) ----
# repo sync would trip over (or overwrite) the patched files, so the platform
# patches come out first and go back in afterwards, also when the sync fails.
if [ "$SYNC" = true ]; then
    step "repo sync"
    command -v repo >/dev/null || die "repo not found in PATH"
    WITH=(); [ -n "$PATCH_WITH" ] && WITH=(--with "$PATCH_WITH")
    bash "$DEVICE_DIR/patches/apply.sh" remove "${WITH[@]}" || \
        die "could not take the platform patches out (see above); nothing synced"
    SYNC_RC=0
    repo sync -j"$JOBS" -c --no-tags --no-clone-bundle || SYNC_RC=$?
    step "platform patches (after sync)"
    bash "$DEVICE_DIR/patches/apply.sh" apply "${WITH[@]}" || \
        echo "build.sh: warning: some platform patches did not apply to the synced tree (see above)" >&2
    [ $SYNC_RC -eq 0 ] || die "repo sync failed (exit $SYNC_RC); the patches were put back"
fi

# ---- sources ----
# Every time: it is quick when the tree is there, and applies new or changed
# patches/uboot files (an unpatched U-Boot would be built otherwise)
step "U-Boot sources"
run bash "$DEVICE_DIR/bootloader/fetch-u-boot.sh"

# ---- kernel 6.18: ACK android17-6.18 + patches/kernel ----
# Every time: it skips the patches that are already in
step "kernel 6.18 (ACK android17-6.18 + patches/kernel)"
KSYNC_ARGS=(); [ "$KSYNC" = true ] && KSYNC_ARGS=(--sync)
run bash "$DEVICE_DIR/kernel/setup-kernel.sh" --no-mali "${KSYNC_ARGS[@]}" --dir "$KERNEL_DIR"

# ---- GPU: Arm's Mali r51p0 set (gpu/arm_r51.mk) ----
MALI_DOWNLOADS=${MALI_DOWNLOADS:-"$DEVICE_DIR/gpu/mali-backup"}
if [ -n "$MALI_SRC" ]; then
    step "Mali r51p0 driver set"
    run bash "$DEVICE_DIR/gpu/setup-mali.sh" --kernel "$MALI_SRC"
else
    MALI_ARGS=()
    [ -f vendor/arm/mali/gpu/MAX3PRO_VERSION ] &&
        [ -f vendor/arm/mali/gpu/prebuilt/Android.bp ] || MALI_ARGS+=(android)
    if ! grep -q "r51p0-00eac0" "$KERNEL_DIR/drivers/gpu/arm/midgard/Kbuild" 2>/dev/null ||
       ! grep -q "hrtimer_setup" "$KERNEL_DIR/drivers/gpu/arm/midgard/mali_kbase_js.c" 2>/dev/null; then
        MALI_ARGS+=(kernel)
    fi
    if [ ${#MALI_ARGS[@]} -gt 0 ]; then
        step "Mali r51p0 driver set (${MALI_ARGS[*]})"
        [ -d "$MALI_DOWNLOADS" ] || die "Arm's Mali downloads not found in \"$MALI_DOWNLOADS\": pass -M DIR (or MALI_DOWNLOADS=DIR)"
        SETUP=()
        [[ " ${MALI_ARGS[*]} " == *" kernel "* ]] && SETUP+=(--kernel)
        [[ " ${MALI_ARGS[*]} " == *" android "* ]] || SETUP+=(--no-android)
        run bash "$DEVICE_DIR/gpu/setup-mali.sh" "${SETUP[@]}" "$MALI_DOWNLOADS"
    fi
fi
# The prebuilt Android.bp is a copy of gpu/prebuilt/Android.bp.template:
# keep it in step when the template changes
if [ -f vendor/arm/mali/gpu/prebuilt/Android.bp ] &&
   ! cmp -s "$DEVICE_DIR/gpu/prebuilt/Android.bp.template" vendor/arm/mali/gpu/prebuilt/Android.bp; then
    echo "updating vendor/arm/mali/gpu/prebuilt/Android.bp from gpu/prebuilt/Android.bp.template"
    cp "$DEVICE_DIR/gpu/prebuilt/Android.bp.template" vendor/arm/mali/gpu/prebuilt/Android.bp
fi

step "preinstalled apps"
python3 "$DEVICE_DIR/preinstall/gen_preinstall.py" || die "gen_preinstall.py failed"

if [ "$PATCH" = true ]; then
    step "platform patches"
    WITH=()
    [ -n "$PATCH_WITH" ] && WITH=(--with "$PATCH_WITH")
    bash "$DEVICE_DIR/patches/apply.sh" apply "${WITH[@]}" || \
        die "some platform patches did not apply (see above); fix or remove them, then run again"
fi

if [ "$KCLEAN" = true ]; then
    step "kernel: make mrproper"
    run make -C "$KERNEL_DIR" mrproper
fi

# ---- lunch ----
# shellcheck disable=SC1091
source build/envsetup.sh >/dev/null
if [ -n "$RELEASE" ]; then
    step "lunch $PRODUCT-$RELEASE-$VARIANT"
    lunch "$PRODUCT-$RELEASE-$VARIANT" || die "lunch failed"
else
    # LineageOS's default release config (cp2a on LineageOS 24). Not
    # trunk_staging: its flags break the build (e.g. libjxl's vendor variant).
    step "breakfast $DEVICE $VARIANT"
    breakfast $DEVICE "$VARIANT" || die "breakfast failed"
fi
[ -n "$OUT" ] || die "lunch did not set \$OUT"
RELEASE=${TARGET_RELEASE:-$RELEASE}

# Lineage's kernel rule doesn't notice changes in the kernel source. Remember the
# tree's state and drop the built image when it changed.
KSTAMP="$OUT/.max3pro-kernel-stamp"
KSTATE="$MAX3PRO_KERNEL $(git -C "$KERNEL_DIR" rev-parse HEAD 2>/dev/null) $(git -C "$KERNEL_DIR" diff HEAD 2>/dev/null | md5sum | cut -c1-12)"
if [ "$(cat "$KSTAMP" 2>/dev/null)" != "$KSTATE" ]; then
    step "kernel source changed since the last build: the kernel gets rebuilt"
    rm -f "$OUT/obj/KERNEL_OBJ/arch/arm64/boot/Image" "$OUT/obj/KERNEL_OBJ/arch/arm64/boot/Image.gz" \
          "$OUT/kernel" "$KSTAMP"
fi

if [ "$INSTALLCLEAN" = true ]; then
    step "installclean"
    run m installclean
fi

# ---- build ----
if [ "$BUILD_ANDROID" = true ]; then
    step "Android (m -j$JOBS)"
    run m -j"$JOBS"
    # super.img is part of the default build (BOARD_BUILD_SUPER_IMAGE_BY_DEFAULT);
    # make sure it is there for the eMMC image
    [ -s "$OUT/super.img" ] || run m -j"$JOBS" superimage
else
    if [ "$BUILD_KERNEL" = true ]; then
        step "kernel, boot.img, recovery.img"
        run m -j"$JOBS" bootimage recoveryimage
    fi
    if [ "$BUILD_UBOOT" = true ]; then
        step "U-Boot"
        run m -j"$JOBS" max3pro-u-boot
    fi
fi

# The kernel in $OUT now matches the kernel tree
if [ -s "$OUT/kernel" ]; then
    echo "$KSTATE" > "$KSTAMP"
fi

if [ "$SDCARD" = true ]; then
    step "eMMC image"
    run m -j"$JOBS" emmcimage
    # outside the build: it may use host tools (bmaptool) that the build's
    # PATH filter blocks
    run bash "$DEVICE_DIR/tools/mksdcard.sh" "$OUT" "$OUT/emmc.img"
    if [ "$XZ" = true ]; then
        step "compressing emmc.img"
        rm -f "$OUT/emmc.img.xz"
        run xz -T0 -k -6 "$OUT/emmc.img"
    fi
fi

# ---- results ----
if [ "$PACK" = true ]; then
    step "copying the results"
    DEST=$TOP/Image/$(echo "${DEVICE}_${VARIANT}_$(date +%Y%m%d.%H%M)" | tr '[:lower:]' '[:upper:]')
    mkdir -p "$DEST"
    for f in emmc.img emmc.img.bmap emmc.img.xz boot.img recovery.img dtbo.img \
             super.img u-boot.bin u-boot.bin.sd.bin u-boot-unsigned.bin; do
        [ -f "$OUT/$f" ] || continue
        # emmc.img is sparse: keep the holes
        cp --sparse=always "$OUT/$f" "$DEST/"
    done
    {
        echo "product:     $PRODUCT-$RELEASE-$VARIANT"
        echo "built:       $(date)"
        echo "fingerprint: $(grep -m1 '^ro.build.fingerprint=' "$OUT/system/build.prop" 2>/dev/null | cut -d= -f2)"
        echo "device tree: $(git -C "$DEVICE_DIR" log -1 --format='%h %s' 2>/dev/null || echo '-')"
        echo "kernel:      $MAX3PRO_KERNEL ($KERNEL_DIR): $(git -C "$KERNEL_DIR" log -1 --format='%h %s' 2>/dev/null || echo '-')"
        echo "u-boot:      $(git -C bootloader/u-boot log -1 --format='%h %s' 2>/dev/null || echo '-')"
        echo "gpu:         $(sed -n "s/^MALI_RELEASE_NAME ?= '\"\(.*\)\"'/kernel \1/p" "$KERNEL_DIR/drivers/gpu/arm/midgard/Kbuild" 2>/dev/null), user space: Arm r51p0 (vendor/arm/mali/gpu)"
        echo
        echo "platform patches:"
        bash "$DEVICE_DIR/patches/apply.sh" status ${PATCH_WITH:+--with "$PATCH_WITH"} 2>&1 | sed 's/\x1b\[[0-9;]*m//g; s/^/  /'
        echo
        echo "Install: hold VOLUME-DOWN at power-on (USB mass storage mode, also in the"
        echo "stock bootloader), connect USB-C: the eMMC shows up as a USB disk. Write"
        echo "emmc.img to it with Etcher, or: sudo bmaptool copy emmc.img /dev/sdX"
        echo "                            or: sudo dd if=emmc.img of=/dev/sdX bs=4M conv=fsync status=progress"
        echo "Update later from U-Boot fastboot (hold VOLUME-UP + VOLUME-DOWN at power-on):"
        echo "  fastboot flash boot boot.img; fastboot flash super super.img; ..."
    } > "$DEST/build_info.txt"
    echo "results in $DEST"
    ls -lhs "$DEST"
fi

echo
echo "done in $(( ($(date +%s) - START) / 60 )) min"
