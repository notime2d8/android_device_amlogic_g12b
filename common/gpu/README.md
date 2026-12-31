# Mali-G52 driver

Arm's r51p0-00eac0 set, the newest Arm publishes for the G52 on Android. All three
parts must be the same release.

| Part | Archive |
|---|---|
| User-space driver | `BXODROIDN2PA-r51p0-00eac0` |
| Gralloc | `BX304L01B-SW-99005-r51p0-00eac0` |
| Kernel driver | `BX304L01B-SW-99002-r51p0-00eac0` |

The manifest downloads the archives into `mali-backup/`, and `build.sh` installs
and patches them. To reinstall by hand:

```bash
bash device/amlogic/common/gpu/setup-mali.sh --kernel "device/amlogic/common/gpu/mali-backup"
```

This writes `vendor/arm/mali/gpu` and the driver in the kernel tree, and saves the
old kernel driver to `mali-backup/`. `--remove` deletes `vendor/arm/mali/gpu`.

## Patches

Gralloc (`../patches/gpu/gralloc/`):

| Patch | What |
|---|---|
| 0001 | Build rules for Android 15, 16 and 17 |
| 0002 | Android 15+ chroma siting, from r54p2 |
| 0003 | Display and codec buffers from CMA |
| 0004 | Clearer metadata error messages |
| 0005 | NV12 row alignment and padding for the codecs |
| 0006 | Linear composer buffers while `vendor.gralloc.linear_scanout` is 1 |

Kernel driver (`../patches/gpu/kbase/`):

| Patch | What |
|---|---|
| 0001 | Build without the arbitration folder |
| 0002 | G52 erratum KRAKEHW_2348, from r56p0 |
| 0003 | dma-buf and cache fixes, from r56p0 |
| 0004 | Build on Linux 6.12 - 6.18 |
| 0005 | Keep frequency scaling when the thermal zone is late |
| 0006 | Frequency scaling thresholds |

Newer releases can't be used: the r56p0 kernel driver has an older interface than
the r51p0 driver needs, and gralloc r54p2 and later drop HIDL mapper 4.0.

## Check on the device

```bash
adb shell dmesg | grep -i mali        # r51p0-00eac0
adb shell cmd gpu vkjson | head       # Vulkan 1.3, Mali-G52
```

| Message | Meaning |
|---|---|
| `Failed to acquire IMapper service` | The HIDL mapper is missing from vendor |
| DDK or kernel version error | The kernel driver isn't r51p0: rerun `setup-mali.sh --kernel` |
| `linux,cma heap allocation failed` | CMA is full; the GPU composes those buffers |
| Mapper error 7 | Unsupported metadata, usually harmless |
