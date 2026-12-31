#!/system/bin/sh
# Runs after every boot (service max3pro_preinstall, started at boot_completed).
#
# 1. First boot: install the APKs in /system/etc/preinstall.
# 2. When HOME_PKG is installed, make it the home app, once. A later choice in Settings
#    is kept.
# 3. First boot: make USB file transfer (MTP) the default, and turn the cached-app
#    freezer off. It froze the MTP server and hung the USB connection.
# The marks live in /data, so a factory reset runs all of it again.

MARK=/data/local/tmp/max3pro_preinstall_done
PKGS=/system/etc/preinstall
HOME_PKG=com.magneticchen.daijishou          # Daijishou (first_boot/daji_*.apk)
HOME_MARK=/data/local/tmp/max3pro_home_set_$HOME_PKG

if [ ! -e $MARK ]; then
    echo "booting the first time, installing preinstalled APKs"
    for apk in $PKGS/*.apk; do
        [ -e "$apk" ] || continue
        /system/bin/pm install -r "$apk"
    done
    touch $MARK
    echo "preinstall done"
fi

if [ ! -e $HOME_MARK ] && /system/bin/pm path $HOME_PKG >/dev/null 2>&1; then
    if /system/bin/cmd package query-activities --brief -a android.intent.action.MAIN \
            -c android.intent.category.HOME | grep -q "$HOME_PKG/"; then
        if /system/bin/cmd role add-role-holder --user 0 android.app.role.HOME $HOME_PKG; then
            echo "$HOME_PKG is now the home app"
            touch $HOME_MARK
        else
            echo "could not make $HOME_PKG the home app (will retry next boot)"
        fi
    fi
fi

FREEZER_MARK=/data/local/tmp/max3pro_freezer_off
if [ ! -e $FREEZER_MARK ]; then
    if /system/bin/settings put global cached_apps_freezer disabled; then
        echo "cached app freezer disabled (keeps the MTP server running)"
        touch $FREEZER_MARK
    fi
fi

USB_MARK=/data/local/tmp/max3pro_usb_default_set
if [ ! -e $USB_MARK ]; then
    if /system/bin/svc usb setScreenUnlockedFunctions mtp; then
        echo "USB default function is MTP (file transfer)"
        touch $USB_MARK
    else
        echo "could not set the USB default (will retry next boot)"
    fi
fi
