#!/system/bin/sh
#
# First boot only: disable system apps a handheld has no use for, to save RAM. They can
# be enabled again under Settings > Apps, and stay enabled.
# From the Rockchip handheld trees.

FLAG=persist.sys.handheld_unused_disabled

[ "$(getprop $FLAG)" = "1" ] && exit 0

for pkg in \
    com.android.nfc \
    com.android.devicelockcontroller \
    com.android.ondevicepersonalization.services \
    com.android.federatedcompute.services \
    com.android.healthconnect.controller
do
    cmd package disable --user 0 "$pkg" >/dev/null 2>&1 || \
        log -t handheld_disable_unused "could not disable $pkg"
done

setprop $FLAG 1
