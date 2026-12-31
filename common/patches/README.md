# Patches

Everything that is patched on top of someone else's source lives here:

| Folder | Applied to | By |
|---|---|---|
| `android/<project>/` | other repos of the Android tree (framework, bionic, ...) | `apply.sh` (below) |
| `kernel/` | ACK android17-6.18 in `kernel/amlogic/amlogic-6.18` | `../kernel/setup-kernel.sh` |
| `uboot/` | U-Boot v2026.10 in `bootloader/u-boot` | `../bootloader/fetch-u-boot.sh` |
| `gpu/gralloc/`, `gpu/kbase/` | Arm gralloc (`vendor/arm/mali/gpu`) and Mali kbase in the kernel | `../gpu/setup-mali.sh` |

## Android tree patches

Most come from the losrock (Miyoo Flip) patches. `./build.sh -S` takes them out, syncs
and puts them back. By hand:

```bash
bash device/amlogic/common/patches/apply.sh status   # what is applied
bash device/amlogic/common/patches/apply.sh apply    # default set
# before a repo sync:
bash device/amlogic/common/patches/apply.sh remove
repo sync -j8
bash device/amlogic/common/patches/apply.sh apply
```

A patch that doesn't fit is reported as FAILED and skipped; the rest still apply.

## Default set

| Patch | What |
|---|---|
| external/libdisplay-info 0001 | **Needed to build**: our composer may link libdisplay_info |
| bionic 0001 | libc/libm -O3, jemalloc purge decay 1 s -> 5 s, faster fmodf/roundf |
| build/soong 0001 | -O3 / --lto-O3 for LTO and AFDO modules, FMA contraction allowed |
| build/soong 0002 | Build tagged release-keys while signed with test keys, for apps that refuse test-keys |
| external/boringssl 0001 | No vendor BoringSSL FIPS self-test at boot |
| frameworks/base 0001 | HashMap service registries, LayoutInflater without reflection, hwui -O3 (+ debug.hwui.* cache props), boot trace logging off |
| frameworks/base 0002 | Cached processes can be killed right after boot (AOSP waits 10 min), stats pulls eng-only |
| frameworks/base 0003 | system_server doesn't wait on SurfaceFlinger for boot display mode support |
| frameworks/base 0004 | An app waiting for a file picker is not killed for memory |
| frameworks/base 0005 | Bluetooth power stats: no exception with USB dongles (no energy info) |
| frameworks/base 0007 | SettingsLib toolbar collapses during D-pad navigation (for Settings 0001) |
| frameworks/native 0001 | RenderEngine skips already-signaled fences; built-in gamepad keys follow the focused display and aren't rotated with the 270-degree panel; mouse right-click = secondary (joyMouse) |
| packages/apps/Settings 0001 | Settings toolbar collapses on D-pad navigation; FallbackHome without timeout |
| packages/apps/Settings 0002 | No "Install unknown apps" switch in App info (every app that asks may install) |
| packages/apps/DocumentsUI 0001 | File picker with a gamepad: D-pad focus, L1 sidebar/files, R1 mark, L2/R2 page, X search, Y new folder, Start confirms; opens on the SD card |
| frameworks/base 0008 | No "isn't responding" dialogs, ANR kills or stack-trace dumps |
| frameworks/base 0009 | Relaxed storage and content provider checks; new apps get the storage permissions they ask for (`setprop persist.sys.max3pro.auto_storage false` turns it off) |
| frameworks/base 0010 | Apps that request REQUEST_INSTALL_PACKAGES may install without the per-app switch |
| packages/providers/MediaProvider 0001 | Relaxed media access (Android/data and obb listable, no metadata redaction, cross-app rename/delete); only takes effect if the MediaProvider module is built from source |
| external/drm_hwcomposer 0001 | Mixed RGB and video composition; AFBC only on planes that decode it; HDMI on the first CRTC while plugged in |
| external/v4l2_codec2 0001 | Single-buffer NV12 preferred with Arm gralloc |
| external/v4l2_codec2 0002 | Recycling graphic pool for ByteBuffer decoder output; device-configurable default for the decoder input buffer size |
| external/v4l2_codec2 0004 | Encoder input converted to NV12 on the GE2D (`ro.vendor.v4l2_codec2.ge2d_convert`); adds libmeson_ge2d, meson_ge2d_test and meson_wb_test |
| external/v4l2_codec2 0005 | Hardware HEVC encoder and MPEG-2 decoder, lost pictures, picture size for every decoder |
| external/v4l2_codec2 0007 | No DMA-buf lookup while the decoder input queue is full |
| frameworks/av 0001 | codec2 maps gralloc BLOB buffers through their allocator |
| frameworks/av 0002 | Effects on a track or player session prefer the insert implementation |
| frameworks/av 0003 | DynamicsProcessing works one hop at a time, so its FIFOs stay bounded with large buffers |
| frameworks/base 0012 | HDMI AIDL reconnect without null proxies |
| frameworks/native 0002 | SurfaceFlinger skips missing present-fence samples |
| frameworks/opt/net/wifi 0001 | libwifi_hal picks the driver for a USB Wi-Fi dongle by its USB id |
| hardware/interfaces 0001 | Audio APEX without its Bluetooth VINTF entry, which would be a duplicate |
| system/core 0001 | ueventd skips modalias and firmware uevents at coldboot; statsd not started |
| packages/modules/Permission 0001 | Permission dialogs focus Allow, so A presses it |
| packages/modules/Bluetooth 0001 | BLUETOOTH_CONNECT for the Bluetooth APEX (USB dongles) |
| packages/apps/SetupWizard 0001 | LineageOS stats opt-in instead of opt-out |
| lineage-sdk 0001 | No trust warnings for permissive SELinux / test keys |
| prebuilts/misc 0001 | Leaves out the 32-bit protobuf 21.12 vendorcompat prebuilts |
| vendor/lineage 0001 | Boot animation keeps playing until boot completes |

Patches of one project must not change each other's lines, or `apply.sh` can't tell
that the earlier one is applied. Put such changes in one patch.

A patch with a `# Group: optional:NAME` header is only applied with
`apply.sh apply --with NAME` (`build.sh -W NAME`). There are none now.
