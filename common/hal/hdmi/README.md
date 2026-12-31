# HDMI CEC and connection HALs

From BayLibre, commit `77844e6778161d22a310d07ceab1d1f80d0a3b58`, Apache-2.0:
https://gitlab.baylibre.com/baylibre/baydroid/hal/hdmi

They connect Android's HDMI control to `/dev/cec0`. Resolution is handled by the
composer.

Local changes:

- Locking, shutdown and file descriptor fixes; all required adapter features are checked.
- Hotplug is reported only when the physical address changes.
- The adapter stays registered while Android picks an address. Otherwise its polls fail
  with EPERM.
- An address counts as claimed only if the kernel returns the one asked for.
- Only `ro.hdmi.device_type` is read; the vendor ID and version properties are not.

`persist.sys.hdmi.keep_awake` is `false`, so CEC alone doesn't keep the device awake.
