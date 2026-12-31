# Preinstalled apps (port of device/rockchip/*/preinstall)

Drop signed APKs in a folder, then build (build.sh runs `gen_preinstall.py`):

| Folder          | Result                                                        |
|-----------------|---------------------------------------------------------------|
| `system_apps/`  | /system/app (system app)                                      |
| `priv_apps/`    | /system/priv-app (add privapp-permissions xml if needed)      |
| `first_boot/`   | /system/etc/preinstall, `pm install`ed on first boot (user app) |

After adding/removing APKs without build.sh: `python3 device/amlogic/common/preinstall/gen_preinstall.py`.
First-boot install is done by `preinstall.sh` via the `max3pro_preinstall` service
in configs/init/init.g12b.rc once `sys.boot_completed=1`.

## Default home app

When Daijishou (`com.magneticchen.daijishou`) is installed, `preinstall.sh` makes it the
home app, once. Change `HOME_PKG` in the script for another launcher. A later choice in
Settings is kept, and Launcher3 stays as the fallback.
