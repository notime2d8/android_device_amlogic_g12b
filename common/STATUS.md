# Status

Tested on an RGB10 Max 3 Pro only. The ODROID-GO Ultra builds but is untested.

## Works

- Boot from eMMC, fastboot, USB mass storage mode, charger mode
- Panel, and HDMI at 1080p60 with hotplug
- Mali GPU: OpenGL ES 3.2, Vulkan 1.3, frequency scaling
- H.264, HEVC and VP9 hardware decoding up to 1080p
- H.264 and HEVC hardware encoding, screen recording
- GE2D conversion, scaling, blending and writeback
- Speaker, gamepad, right stick as mouse
- s2idle suspend with power-key and alarm wake
- Thermal and Power HALs, RAM extension

## Known problems

- Long HEVC videos can stall; the driver restarts the decoder.
- If the HEVC encoder runs before the H.264 encoder after a boot, H.264 encoding
  fails until the next boot.
- MPEG-2 hardware decoding stalls. The software decoder works.
- 4K HDMI showed stripes on one TV, and 4K video needs more CMA than there is.
- HDMI mirroring lowers the frame rate by about a third.
- Deep suspend does not resume and can need a battery disconnect. Use s2idle.
- On USB power, the battery can still drain after charging ends.
- Large `adb push` transfers can fail. Set `ADB_LIBUSB=0` on the PC.
- SELinux is permissive. VTS cannot pass: the Mali driver needs a HIDL mapper.

## Not tested

- Headphones, audible HDMI sound, multichannel and passthrough audio
- Most of the HDMI settings page, CEC remote and TV power control
- USB Wi-Fi and Bluetooth dongles
- Charge limit and battery calibration
- 4K H.264, and video playback after suspend
