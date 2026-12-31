#!/bin/bash
# Read-only diagnostics; no service restarts, property writes or video streaming.
set -euo pipefail
ADB="${ADB:-adb}"
"$ADB" get-state >/dev/null
"$ADB" shell 'echo "=== Codec2 properties ==="
getprop | grep -E "v4l2_codec2|c2-poolmask|media.c2.hal.selection|init.svc.*c2"
echo "=== Services ==="
service list | grep -E "media\.c2|media\.codec"
echo "=== Device nodes and heaps ==="
ls -lZ /dev/video* /dev/dma_heap/* 2>/dev/null
echo "=== V4L2 nodes ==="
if command -v v4l2-ctl >/dev/null 2>&1; then
    v4l2-ctl --list-devices
    for node in /dev/video*; do
        [ -c "$node" ] || continue
        echo "--- $node ---"
        v4l2-ctl -d "$node" --all --list-formats-out --list-formats
    done
fi
echo "=== Codec service dump ==="
dumpsys android.hardware.media.c2.IComponentStore/default
echo "=== CMA ==="
grep -E "Cma|MemAvailable" /proc/meminfo
echo "=== CMA allocator counters (CmaFree alone is not bitmap capacity) ==="
for area in /sys/kernel/mm/cma/*; do
    [ -d "$area" ] || continue
    echo "$area"
    for counter in total_pages available_pages alloc_pages_success alloc_pages_fail release_pages_success; do
        [ ! -r "$area/$counter" ] || { printf "%s=" "$counter"; cat "$area/$counter"; }
    done
done
echo "=== Recent media logs ==="
logcat -d -b all -t 3000 | grep -iE "v4l2|codec2|hcodec|ge2d|amvdec|seccomp|avc: denied|firmware" || true
echo "=== Kernel media logs (if permitted) ==="
dmesg 2>/dev/null | grep -iE "vdec|hcodec|ge2d|cma|firmware|wave420|video[0-9]" || true'
