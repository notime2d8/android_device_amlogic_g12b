# U-Boot

Mainline U-Boot v2026.10 with `../patches/uboot`. 0001 - 0004 come from ROCKNIX, 0005 and
0006 from this project (partly based on Hardkernel's U-Boot), and 0007 from Lakka. The Amlogic boot
firmware is LibreELEC's `amlogic-boot-fip`. Versions are pinned in `VERSIONS`.

`build.sh` runs `fetch-u-boot.sh`, which downloads both and applies the patches.

| Command | Result |
|---|---|
| `./build.sh -U` | U-Boot only |
| `bootloader/build-u-boot.sh --dist DIR` | U-Boot without the Android build |

Use `aarch64-linux-gnu-gcc`: a clang-built U-Boot doesn't start.

| File | Use |
|---|---|
| `u-boot.bin` | `fastboot flash bootloader u-boot.bin` |
| `u-boot.bin.sd.bin` | SD card |
| `u-boot.bin.usb.bl2`, `.tpl` | USB recovery with pyamlboot |

## Buttons at power-on

| Hold | Starts |
|---|---|
| VOLUME-DOWN | USB mass storage: eMMC and microSD appear on the PC. VOLUME-UP leaves. |
| VOLUME-UP | Recovery |
| Both | Fastboot |

Plugging in the charger while off starts the charging screen. If booting fails,
U-Boot goes to fastboot. There is no exposed serial port; read the log with
`fastboot oem console`.

## First install

**This replaces everything on the eMMC.**

1. Hold VOLUME-DOWN at power-on and connect USB-C to the PC. ROCKNIX and the stock
   U-Boot have this mode too. If neither is on the eMMC, boot ROCKNIX from a microSD
   card and use its VOLUME-DOWN mode.
2. Back up the eMMC disk. Check the disk name carefully:
   `sudo dd if=/dev/sdX of=emmc-backup.img bs=4M status=progress`
3. Write the image with balenaEtcher, or:
   `sudo bmaptool copy emmc.img /dev/sdX`
4. Eject the disk, press VOLUME-UP, and power on.

If the old bootloader still starts, it may be in the eMMC boot partitions. Back them
up, then clear both from a Linux shell on the device:

```bash
echo 0 > /sys/block/mmcblkNboot0/force_ro
dd if=/dev/zero of=/dev/mmcblkNboot0 bs=1M count=4      # the same for boot1
```

## Update

From fastboot (hold both volume keys, or `adb reboot bootloader`):

```bash
fastboot flash boot boot.img             # also recovery, dtbo, super, misc
fastboot flash bootloader u-boot.bin
```

`fastboot -w` is not supported. Wipe data from recovery.

## eMMC layout

| MiB | Contents |
|---|---|
| 0 | MBR; U-Boot from sector 1 |
| 3 | U-Boot environment, charger state |
| 4 | bootfs (16, empty) |
| 20 | misc (1) |
| 21 | dtbo (8) |
| 29 | boot (32) |
| 61 | recovery (32) |
| 93 | cache (240) |
| 333 | metadata (16) |
| 349 | super (2304) |
| 2653 | userdata, to the end |

There is no GPT, because U-Boot sits where its header would go. Linux gets the
partitions from `blkdevparts=`, which U-Boot adds to the command line.

If the eMMC's U-Boot is broken, write `emmc.img` to a microSD card and hold the button
that grounds the eMMC: the card's U-Boot then boots Android from the eMMC.
