#!/bin/bash
#
# mksdcard.sh - make emmc.img, with U-Boot and all Android partitions.
#
#   device/amlogic/common/tools/mksdcard.sh [OUT_DIR] [IMAGE]
#   m emmcimage, then this script            # build.sh -s does both
#
# See bootloader/README.md for writing it to the eMMC. Android formats userdata on
# the first boot.
#
# Layout (MiB; must match patches/uboot/0005):
#   0       MBR: 1 = bootfs (reserved), 2 = misc
#   sector1 U-Boot
#   3       U-Boot environment, 3.5 charger state (cleared here)
#   4       bootfs 16   reserved (empty)
#   20      misc 1      21 dtbo 8      29 boot 32     61 recovery 32
#   93      cache 240   333 metadata 16   349 super 2304
#   2653    userdata (to the end of the eMMC)
#
# Needs python3, and simg2img from the build. bmaptool is optional.

set -euo pipefail

OUT=$(cd "${1:-${ANDROID_PRODUCT_OUT:-.}}" && pwd)
IMG=${2:-$OUT/emmc.img}
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

die() { echo "mksdcard: $*" >&2; exit 1; }
log() { echo "mksdcard: $*"; }

# Images are written with python3, not dd: the build puts toybox's dd first in
# PATH, and newer distributions ship uutils' dd; neither has every GNU option.

MiB=2048    # sectors

#            name      start(MiB) size(MiB)  image
LAYOUT=(
    "bootfs    4    16    -"
    "misc      20   1     -"
    "dtbo      21   8     dtbo.img"
    "boot      29   32    boot.img"
    "recovery  61   32    recovery.img"
    "cache     93   240   -"
    "metadata  333  16    -"
    "super     349  2304  super.img"
    "userdata  2653 8     -"
)
FIP_SECTOR=1
FIP_MAX_SECTORS=$((3 * MiB - 1))      # up to the environment at 3 MiB
ENV_SECTOR=$((3 * MiB))
ENV_SECTORS=$((1 * MiB))              # environment + charger state

need() { [ -s "$OUT/$1" ] || die "missing $OUT/$1 (build it first: m; m superimage)"; }
for f in u-boot.bin boot.img recovery.img dtbo.img super.img; do need "$f"; done

# ---- tools ----
SIMG2IMG=$(command -v simg2img || true)
for d in "${ANDROID_HOST_OUT:-}" "$OUT/../../../host/linux-x86"; do
    [ -z "$SIMG2IMG" ] && [ -x "$d/bin/simg2img" ] && SIMG2IMG=$d/bin/simg2img
done
# Inside the build, PATH holds stubs that refuse other host tools.
case ":$PATH:" in
    */.path:*) die "run this outside the build (m emmcimage, then this script; or build.sh -s)" ;;
esac

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

# ---- super.img: unsparse if needed ----
SUPER=$OUT/super.img
if [ "$(head -c4 "$SUPER" | od -An -tx4 | tr -d ' ')" = "ed26ff3a" ]; then
    [ -n "$SIMG2IMG" ] || die "super.img is sparse and simg2img was not found (lunch, or put out/host/linux-x86/bin on PATH)"
    log "unsparsing super.img"
    "$SIMG2IMG" "$SUPER" "$TMP/super.raw"
    SUPER=$TMP/super.raw
fi

# ---- size checks ----
fip_sectors=$(( ($(stat -c %s "$OUT/u-boot.bin") + 511) / 512 ))
[ $fip_sectors -le $FIP_MAX_SECTORS ] || die "u-boot.bin is too big ($fip_sectors sectors)"
for row in "${LAYOUT[@]}"; do
    read -r name start size file <<<"$row"
    [ "$file" = "-" ] && continue
    src=$OUT/$file; [ "$name" = super ] && src=$SUPER
    bytes=$(stat -c %s "$src")
    [ $bytes -le $((size * 1024 * 1024)) ] || die "$file ($bytes bytes) does not fit $name ($size MiB)"
done

# ---- empty sparse image ----
read -r _ ustart usize _ <<<"${LAYOUT[-1]}"
total=$(( (ustart + usize) * MiB ))
log "creating $(basename "$IMG"): $((total / MiB)) MiB (+ userdata grows to the end of the eMMC)"
rm -f "$IMG" "$IMG.bmap"
truncate -s $((total * 512)) "$IMG"

zero() {   # zero <sector> <count>: real zeros, so they are written to the eMMC
    python3 - "$IMG" "$1" "$2" <<'PY'
import sys
img, sector, count = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
left = count * 512
chunk = bytes(1 << 20)
with open(img, "r+b") as f:
    f.seek(sector * 512)
    while left:
        n = min(left, len(chunk)); f.write(chunk[:n]); left -= n
PY
}
put() {    # put <file> <sector>: zero blocks stay holes (bmap skips them)
    python3 - "$1" "$IMG" "$2" <<'PY'
import sys
src, img, sector = sys.argv[1], sys.argv[2], int(sys.argv[3])
bs = 1 << 20
zero = bytes(bs)
with open(src, "rb") as i, open(img, "r+b") as o:
    pos = sector * 512
    while True:
        b = i.read(bs)
        if not b:
            break
        if b != zero[:len(b)]:
            o.seek(pos); o.write(b)
        pos += len(b)
PY
}

# ---- MBR, U-Boot, environment ----
zero 0 $((4 * MiB))                   # sector 0 .. 4 MiB: MBR, FIP, old env
put "$OUT/u-boot.bin" $FIP_SECTOR
python3 - "$IMG" $((4 * MiB)) $((16 * MiB)) $((20 * MiB)) $((1 * MiB)) <<'PY'
import struct, sys
img, b_start, b_size, m_start, m_size = sys.argv[1], *map(int, sys.argv[2:])
def entry(boot, ptype, start, count):
    return struct.pack('<B3sB3sII', boot, b'\xfe\xff\xff', ptype, b'\xfe\xff\xff', start, count)
mbr = bytearray(512)
struct.pack_into('<I', mbr, 440, 0x4d335850)          # disk signature "PX3M"
mbr[446:462] = entry(0x00, 0xda, b_start, b_size)     # 1: bootfs, reserved (non-FS: PCs offer no format)
mbr[462:478] = entry(0x00, 0xda, m_start, m_size)     # 2: misc, non-FS data
mbr[510:512] = b'\x55\xaa'
with open(img, 'r+b') as f:
    f.write(mbr)
PY

# ---- bootfs: reserved, empty ----
zero $((4 * MiB)) $((16 * MiB))

# ---- partitions ----
printf "%-10s %10s %10s  %s\n" partition "start MiB" "size MiB" image
for row in "${LAYOUT[@]}"; do
    read -r name start size file <<<"$row"
    s=$((start * MiB)); n=$((size * MiB))
    printf "%-10s %10s %10s  %s\n" "$name" "$start" "$size" "$file"
    [ "$name" = bootfs ] && continue
    case "$name" in
        misc|metadata|userdata) zero $s $n ;;                      # whole partition
        *) zero $s $(( n < 8 * MiB ? n : 8 * MiB ))       # head: old filesystems
           zero $(( s + n - MiB )) $MiB ;;               # tail: old AVB footers
    esac
    if [ "$file" != "-" ]; then
        src=$OUT/$file; [ "$name" = super ] && src=$SUPER
        put "$src" $s
    fi
done

if command -v bmaptool >/dev/null; then
    bmaptool create -o "$IMG.bmap" "$IMG"
    log "wrote $IMG and $IMG.bmap"
else
    log "wrote $IMG (install bmaptool for a .bmap and faster writing)"
fi
log "write it to the eMMC: hold VOLUME-DOWN at power-on (USB mass storage), then"
log "  Etcher, or: sudo dd if=$IMG of=/dev/sdX bs=4M conv=fsync status=progress"
