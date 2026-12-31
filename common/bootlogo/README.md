# Boot logo

The kernel console shows this logo until the Android boot animation starts.
`make_logo.py` turns a PNG into `../patches/kernel/0059-*.patch`.

```bash
cd device/amlogic/common/bootlogo
./make_logo.py my_logo.png --scale 1.2 --preview /tmp/screen.png
```

Then build with `./build.sh -A -s`.

- Draw the logo upright, as you hold the device. It is shown on black.
- It can use 224 colours, without transparency.
- White backgrounds become black and black text becomes white. Use `--no-recolor` if
  the artwork is already made for black.
- If it appears upside down, change `fbcon=rotate:3` to `rotate:1` in
  `BoardConfig-common.mk`.
- Keep `quiet` off the command line: it hides the logo. Use `loglevel=5`.
- The command line can be at most 512 bytes and is nearly full.

To see the kernel log on screen, build with `MAX3PRO_BOOT_CONSOLE_ON_SCREEN=true`.
