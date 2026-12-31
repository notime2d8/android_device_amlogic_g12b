# Android 17 (LineageOS 24) for Amlogic G12B handhelds

| Device | SoC | Folder | State |
|---|---|---|---|
| Powkiddy RGB10 Max 3 Pro | A311D | `max3pro/` | Main target |
| Hardkernel ODROID-GO Ultra | S922X | `goultra/` | Builds, not tested on hardware |

Linux 6.18 (Android Common Kernel), U-Boot v2026.10 and Arm's Mali r51p0 driver
with Vulkan 1.3. Shared files are in `common/`.

## Build

Start from the `android_manifest_g12b` repository, which downloads this one and
everything else. Then, at the top of the tree:

```bash
./build.sh                 # RGB10 Max 3 Pro
./build.sh -d goultra      # ODROID-GO Ultra
./build.sh -h              # options
```

The results are in `Image/`.

## Install

**This erases the eMMC. Back it up first.** Hold VOLUME-DOWN at power-on, connect
USB-C, and write `emmc.img` to the USB disk that appears. Steps:
[bootloader/README.md](common/bootloader/README.md).

If the first boot after a fresh install keeps restarting, reboot once.

## More

- [What works and what doesn't](common/STATUS.md)
- [Technical overview](common/README.md)
- [Patches](common/patches/README.md)

## Credits

Libre Computer (Amlogic G12 kernel tree), ROCKNIX (S922X kernel and U-Boot
patches, device trees), Hardkernel (ODROID-GO Ultra boards, U-Boot and logo), Arm
(Mali r51p0), BayLibre (CEC HAL), LibreELEC (amlogic-boot-fip), ShigeakiAsai's
Lakka-LibreELEC fork (RK818 LDO9 and RK817 power-off fixes), StarFive and
Chips&Media (Wave420L firmware and reference code), losrock (Android patches),
linux-firmware, LineageOS and AOSP.
