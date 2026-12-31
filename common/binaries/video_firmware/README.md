# Video firmware

| File | Origin | Licence |
|---|---|---|
| `g12a_h264.bin`, `g12a_hevc_mmu.bin`, `gxl_mjpeg.bin`, `gxl_mpeg12.bin`, `gxl_mpeg4_5.bin`, `sm1_vp9_mmu.bin` | Amlogic decoder firmware; these names are in linux-firmware `meson/vdec/` | `LICENSE.amlogic_vdec` |
| `monet.bin` | HEVC encoder, Chips&Media, from StarFive `soft_3rdpart` (`JH7110_VisionFive2_devel`) | `LICENSE.monet.txt` |
| `ga_h264_enc_cabac.bin` | H.264 encoder, Amlogic: 24576 bytes at offset 1024 of `firmware/video/h264_enc.bin` in `linux-odroidgoU-4.9.y` | None found; it is not in linux-firmware |

The driver only loads firmware whose SHA256 it knows, so other versions are refused.
Rockchip's `monet.bin` does not work.
