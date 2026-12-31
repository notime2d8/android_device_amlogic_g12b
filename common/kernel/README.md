# Kernel: Android Common Kernel `android17-6.18`

| Source | Patches |
|---|---|
| Libre Computer `linux-6.18.y-lc-20261023` (G12 display, video, MMC, clocks, thermal) | 0001 |
| ROCKNIX S922X (panel, device trees, RK817/RK818, fixes) | 0002 - 0040 |
| This project (Android support, dual display, video, suspend, HDMI, clocks) | 0041 - 0078 |
| Arm Mali r51p0 | `../patches/gpu/kbase`, installed by `../gpu/setup-mali.sh` |

## Build

```bash
./build.sh -k -s
```

`build.sh` runs `setup-kernel.sh`, which downloads the pinned kernel commit into
`kernel/amlogic/amlogic-6.18` and applies `../patches/kernel` as commits on the
`max3pro` branch. When a patch file changes, the branch is rewound to the last
unchanged patch and the rest are applied again.

```bash
bash device/amlogic/common/kernel/setup-kernel.sh --status   # which patches are in
./build.sh -L -k                                             # move to the newest ACK commit
```

After `-L`, patches may stop applying. Once a build is tested, update
`ACK_COMMIT` in `setup-kernel.sh`.

## Config

`g12b_defconfig` is a complete config. To change it, edit the file. Notes:

- The image must be `Image.gz`; U-Boot cannot read `Image.lz4`.
- `EROFS_FS_ZIP` is needed to mount system and vendor. `AUDIT` is needed for SELinux.
- `CPUSETS_V1` and `MEMCG_V1` are needed: Android mounts cpuset as cgroup v1.
- `CMDLINE_PARTITION` is needed: U-Boot passes the partition table on the command line.
- `ANDROID_USB_CONFIGFS_UEVENT` is the 6.18 name of `USB_CONFIGFS_UEVENT`. Without
  it the USB settings page crashes. A renamed option is ignored silently.
- USB Wi-Fi and Bluetooth drivers are modules. Everything on the board is built in.

`g12b-android.dts.in` becomes `dtbo.img`: memory pools, ramoops and codec nodes.

## HDMI mode problems

If a monitor flickers in its preferred mode, choose another one (2 is the
display ID from `cmd display get-displays`):

```bash
adb shell cmd display set-user-preferred-display-mode 1920 1080 60 2
adb shell cmd display clear-user-preferred-display-mode 2    # back to automatic
```

## Suspend

- `init.g12b.rc` selects s2idle. Deep suspend does not resume, and may need a
  battery disconnect.
- RTCs: RK818 is `rtc0` and wakes the device, the Meson RTC is `rtc1`, RK817 is `rtc2`.
- The power key needs patch 0060 to wake the device.
