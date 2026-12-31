#!/bin/bash
#
# Download U-Boot and the Amlogic boot firmware (versions in VERSIONS) and apply
# patches/uboot. build.sh runs this every time; it only redoes what changed.

set -euo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
TOP=${ANDROID_BUILD_TOP:-$(cd "$HERE/../../../.." && pwd)}
# shellcheck source=VERSIONS
. "$HERE/VERSIONS"

UBOOT_DIR=${UBOOT_DIR:-$TOP/bootloader/u-boot}
FIP_DIR=${FIP_DIR:-$TOP/bootloader/amlogic-boot-fip}

log() { echo "fetch-u-boot: $*"; }

# ---- U-Boot ----
if [ ! -e "$UBOOT_DIR/Makefile" ]; then
    log "cloning U-Boot $UBOOT_VERSION into $UBOOT_DIR"
    mkdir -p "$(dirname "$UBOOT_DIR")"
    git -c advice.detachedHead=false clone --depth 1 --branch "$UBOOT_VERSION" "$UBOOT_URL" "$UBOOT_DIR"
else
    log "U-Boot already in $UBOOT_DIR"
fi

have=$(git -C "$UBOOT_DIR" describe --tags --exact-match HEAD 2>/dev/null || true)
if [ -n "$have" ] && [ "$have" != "$UBOOT_VERSION" ]; then
    log "warning: $UBOOT_DIR is at $have, expected $UBOOT_VERSION"
fi

apply_patches() {
    for p in "$HERE"/../patches/uboot/*.patch; do
        name=$(basename "$p")
        git -C "$UBOOT_DIR" apply --whitespace=nowarn "$p" ||
            { log "error: $name does not apply to $UBOOT_DIR"; exit 1; }
        log "applied: $name"
    done
}

# The tree is upstream U-Boot plus patches/uboot. Which patches (and which
# version of each) went in is kept in .max3pro-patches; when that list
# changes (a patch added, changed, squashed or dropped), start over from the
# release and apply them all again.
want=$(for p in "$HERE"/../patches/uboot/*.patch; do
    echo "$(basename "$p") $(git hash-object "$p")"
done)
stamp=$UBOOT_DIR/.max3pro-patches
if [ "$(cat "$stamp" 2>/dev/null)" = "$want" ]; then
    log "patches up to date ($(echo "$want" | wc -l))"
else
    log "patches changed: resetting $UBOOT_DIR to $UBOOT_VERSION and applying all of them"
    git -C "$UBOOT_DIR" reset -q --hard
    git -C "$UBOOT_DIR" clean -fdq
    apply_patches
    echo "$want" > "$stamp"
fi

# ---- FIP (signing tools and Amlogic firmware) ----
if [ ! -e "$FIP_DIR/$FIP_BOARD/Makefile" ]; then
    log "fetching amlogic-boot-fip $FIP_COMMIT into $FIP_DIR"
    rm -rf "$FIP_DIR"
    mkdir -p "$FIP_DIR"
    git -C "$FIP_DIR" init -q
    git -C "$FIP_DIR" remote add origin "$FIP_URL"
    # Only the board folder and the files it includes
    git -C "$FIP_DIR" sparse-checkout set --no-cone \
        /LICENSE /README.md /build-fip.sh /g12a.inc "/$FIP_BOARD/"
    git -C "$FIP_DIR" fetch -q --depth 1 origin "$FIP_COMMIT"
    git -C "$FIP_DIR" checkout -q FETCH_HEAD
else
    log "amlogic-boot-fip already in $FIP_DIR"
fi
chmod +x "$FIP_DIR/$FIP_BOARD/aml_encrypt_g12b" "$FIP_DIR/$FIP_BOARD/blx_fix.sh"

log "done"
