#
# Copyright (C) 2026 The LineageOS Project
#
# SPDX-License-Identifier: Apache-2.0
#

# Powkiddy RGB10 Max 3 Pro: the common G12B handheld hardware plus HDMI.
$(call inherit-product, device/amlogic/common/device-common.mk)
$(call inherit-product, device/amlogic/common/hal/hdmi/device-hdmi.mk)

# CPU boost is opt-in on this board.
PRODUCT_COPY_FILES += \
    device/amlogic/max3pro/init.max3pro.overclock.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/init.max3pro.overclock.rc

# Gamepad key layout / config
PRODUCT_COPY_FILES += \
    device/amlogic/max3pro/input/max3pro_gamepad.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/Vendor_0000_Product_1000.kl \
    device/amlogic/max3pro/input/max3pro_gamepad.kcm:$(TARGET_COPY_OUT_VENDOR)/usr/keychars/Vendor_0000_Product_1000.kcm \
    device/amlogic/max3pro/input/max3pro_gamepad.idc:$(TARGET_COPY_OUT_VENDOR)/usr/idc/Vendor_0000_Product_1000.idc \
    device/amlogic/max3pro/input/max3pro_gamepad.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/GO-Ultra_Gamepad.kl \
    device/amlogic/max3pro/input/max3pro_gamepad.kcm:$(TARGET_COPY_OUT_VENDOR)/usr/keychars/GO-Ultra_Gamepad.kcm \
    device/amlogic/max3pro/input/max3pro_gamepad.idc:$(TARGET_COPY_OUT_VENDOR)/usr/idc/GO-Ultra_Gamepad.idc
# Volume (gpio-keys) and power (RK818 pwrkey) use AOSP's Generic.kl

# Max 3 Pro-only RRO (HDMI desktop taskbar bottom padding).
PRODUCT_PACKAGES += Max3ProTaskbarOverlay
