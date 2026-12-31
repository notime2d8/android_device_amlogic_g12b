# Technical overview

Shared tree for the RGB10 Max 3 Pro and the ODROID-GO Ultra. The platform and
`ro.hardware` name is `g12b` for both, so init, fstab, ueventd and HAL names are
shared. Both boards also share one kernel device tree source.

| | Max 3 Pro | Go Ultra |
|---|---|---|
| Display | DSI panel (480x854, rotated) and HDMI | DSI panel |
| CMA | 384 MiB | 256 MiB |

Both have 2 GB of RAM, eMMC, microSD and USB-C, and no built-in Wi-Fi or
Bluetooth.

## Files

| Path | Contents |
|---|---|
| `lineage_g12b_common.mk`, `device-common.mk`, `optimize.mk` | Product, packages, tuning for 2 GB |
| `BoardConfig-common.mk` | Kernel build, partitions, command line, sepolicy |
| `build.sh` | The whole build |
| `patches/` | Patches for Android, the kernel, U-Boot and Mali |
| `kernel/`, `bootloader/`, `gpu/` | Setup scripts and configs |
| `configs/` | init, fstab, audio, media, gralloc, Wi-Fi, zram |
| `hal/` | Audio, composer, HDMI/CEC, lights, power, thermal, Wi-Fi |
| `DeviceSettings/` | Handheld Settings app |
| `joyMouse/` | Right stick as a mouse (L3+R3) |
| `overlay_packages/`, `StubSetupPartner/` | Resource overlays, setup wizard stub |
| `preinstall/` | Your own APKs to include |
| `bootlogo/` | Boot logo generator |
| `binaries/` | Video and USB dongle firmware |
| `tools/` | eMMC image script, codec tests |

## Properties

Set by Handheld Settings, or with `adb shell setprop`. All start with
`persist.sys.max3pro.`:

| Property | Meaning |
|---|---|
| `cpufreq.governor` | CPU governor, all clusters |
| `cpufreq.max_freq.policy0`, `.policy2` | A53 and A73 limit in kHz |
| `gpufreq.governor`, `.max_freq`, `.min_freq` | GPU governor and limits in Hz |
| `ext_ram` | zram writeback in MB: `none`, 256, 512 (default), 1024, 2048 |
| `joymouse.enabled`, `.speed`, `.deadzone`, `.invert_ry`, `.device` | Right-stick mouse |
| `hdmi.color_format` | Preferred HDMI colour format |
| `audio.low_latency` | Low-latency audio |

## HALs

All HALs are AIDL except the graphics mapper: the Mali driver needs HIDL mapper
4.0, so the device manifest stays at `target-level="7"`.

| HAL | Implementation |
|---|---|
| Audio | `hal/audio-aidl` |
| Composer | `hal/hwc3` (drm_hwcomposer) |
| Allocator, mapper | Arm gralloc r51p0 |
| HDMI, CEC | `hal/hdmi` (BayLibre) |
| Thermal, Power, Lights, Wi-Fi | `hal/` |
| KeyMint, Gatekeeper | Software |
| Others | AOSP defaults |

## Display

- The panel uses VIU1 and HDMI uses VIU2. While HDMI is connected they swap, so
  HDMI gets the video planes. `meson_drm.flexible_viu=0` turns this off, and
  `meson_drm.viu2=0` goes back to one display pipeline.
- HDMI is limited to 8 bits per channel on VIU2.
- Buffers shown on a plane must be contiguous (CMA); the display has no IOMMU.
- Display AFBC is off: it gave no benefit and used more CMA.

## Audio

| Output | ALSA card, PCM | Mixer path |
|---|---|---|
| Speaker | `RGB10-MAX-3-Pro`, 0 | `speaker` |
| Headphones | `RGB10-MAX-3-Pro`, 0 | `headphone` |
| HDMI | `HDMI`, 0 | `hdmi` |

The RK817 speaker and headphone outputs are swapped on this board. If they are
the wrong way round on yours, swap them in `configs/audio/mixer_paths.g12b.xml`.

## Things to know

- Install matching boot, system and vendor images together.
- `fastboot boot` does not apply `dtbo.img`, so the video decoder's memory pool
  is missing and decoder tests are not valid.
- Keep `quiet` off the kernel command line, or the boot logo is hidden.
- CPU voltages are above the lowest that passed on one Max 3 Pro. If a device is
  unstable, first build without kernel patch 0046.
