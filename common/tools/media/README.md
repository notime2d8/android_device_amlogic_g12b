# Video codecs and GE2D

`external/v4l2_codec2` provides the Codec2 service for the Meson decoder, the HCODEC
H.264 encoder and the Wave420L HEVC encoder. Each component allows one instance.
To turn one off, set `ro.vendor.v4l2_codec2.decoder.supported.<codec>` to `false` and
remove it from the codec XML.

## Requirements

- Codec buffers must come from CMA; the engines have no IOMMU.
- Kernel, gralloc, Codec2 and the media APEX must come from the same build.
- `prefer_single_buffer_nv12` must stay on: Arm's buffers have one pixel plane plus
  metadata, which would be taken for a second plane.
- `input_buffer_size` is 2 MiB, so decoder inputs don't use up CMA.
- `debug.stagefright.c2-poolmask=0xfc0000` is needed because the kernel has no ION.

## Check

```bash
bash device/amlogic/common/tools/media/check-media-adb.sh > media-report.txt
```

The report only lists what is present. To test real decoding and encoding, use the
programs in `tools/`.

## GE2D

The 2D engine is the V4L2 device named `meson-ge2d`; its number can change.
`libmeson_ge2d` (Codec2 patch 0004) does copies with format conversion, scaling, crop,
rotation, blending and fills.

The encoder uses it to turn RGBA and NV21 into NV12. Screen recording depends on it,
because the CPU can't read those buffers. Other input falls back to libyuv.

```bash
adb root
adb shell /vendor/bin/meson_ge2d_test                 # compares with software
adb shell /vendor/bin/meson_ge2d_test probe           # finds library/kernel mismatches
adb shell 'stop; stop vendor.hwcomposer-3; /vendor/bin/meson_wb_test; start vendor.hwcomposer-3; start'
```

Limits:

- Kernel patch 0076 and the Codec2 libraries must be updated together, or colours
  are wrong.
- Rotation and flip can't be combined, and scaling down is limited to 4x per axis.
- Blending needs an RGBA destination.
- An unscaled copy narrower than the destination format hangs the engine; the
  library avoids it.
- Writeback captures the primary plane only.
