#
# Copyright (C) 2026 The LineageOS Project
#
# SPDX-License-Identifier: Apache-2.0
#

# Hardkernel ODROID-GO Ultra: the common G12B handheld hardware. No HDMI
# (device-hdmi.mk is not inherited).
$(call inherit-product, device/amlogic/common/device-common.mk)

# Gamepad key layout / config (stock Go Ultra key codes)
PRODUCT_COPY_FILES += \
    device/amlogic/goultra/input/goultra_gamepad.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/Vendor_0000_Product_1000.kl \
    device/amlogic/goultra/input/goultra_gamepad.kcm:$(TARGET_COPY_OUT_VENDOR)/usr/keychars/Vendor_0000_Product_1000.kcm \
    device/amlogic/goultra/input/goultra_gamepad.idc:$(TARGET_COPY_OUT_VENDOR)/usr/idc/Vendor_0000_Product_1000.idc \
    device/amlogic/goultra/input/goultra_gamepad.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/GO-Ultra_Gamepad.kl \
    device/amlogic/goultra/input/goultra_gamepad.kcm:$(TARGET_COPY_OUT_VENDOR)/usr/keychars/GO-Ultra_Gamepad.kcm \
    device/amlogic/goultra/input/goultra_gamepad.idc:$(TARGET_COPY_OUT_VENDOR)/usr/idc/GO-Ultra_Gamepad.idc
# Volume (gpio-keys) and power (RK818 pwrkey) use AOSP's Generic.kl
