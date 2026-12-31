#
# Copyright (C) 2026 The LineageOS Project
#
# SPDX-License-Identifier: Apache-2.0
#
# Product settings shared by the Amlogic G12B handhelds (Powkiddy RGB10 Max 3
# Pro, Hardkernel ODROID-GO Ultra). Not a product itself: each device's
# lineage_<device>.mk sets PRODUCT_NAME/DEVICE/MODEL and inherits this.
#
# Common hardware: 2 GB LPDDR4X, eMMC (boot) + microSD (games), 5" 480x854
# MIPI-DSI panel (ST7701) mounted rotated (854x480 landscape), RK817 + RK818
# PMIC, GPIO/SARADC gamepad ("GO-Ultra Gamepad"), USB Wi-Fi/Bluetooth dongles
# only (no radios on board).
#

COMMON_PATH := device/amlogic/common

# Google apps (Play Store + Play Services), off by default; WITH_GAPPS=true
# turns them on when vendor/gapps is present. Inherited before device-common.mk,
# which reads WITH_GAPPS and MAX3PRO_GAPPS_SETUPWIZARD to decide whether to
# install StubSetupPartner. See gapps.mk.
$(call inherit-product, $(COMMON_PATH)/gapps.mk)

# 64-bit primary, 32-bit secondary (core_64_bit.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/core_64_bit.mk)

# Hardware: everything that is specific to this board
$(call inherit-product, $(COMMON_PATH)/device-common.mk)

# 2 GB RAM Java heap. Kept on the normal (not low_ram/Go) profile: 2 GB is
# enough for the regular framework, and low_ram mode turns off features
# emulators and launchers use. lmkd, zram and dex2oat are tuned for 2 GB in
# vendor.prop and fstab.g12b.
$(call inherit-product, frameworks/native/build/phone-xhdpi-2048-dalvik-heap.mk)

# Device overlays are runtime resource overlay packages in overlay_packages/
# (see PRODUCT_PACKAGES in device-common.mk); RROs win over the Lineage
# build-time overlays regardless of ordering.

# Inherit some common Lineage stuff (tablet UI, no telephony)
$(call inherit-product, vendor/lineage/config/common_mini_tablet_wifionly.mk)

PRODUCT_CHARACTERISTICS := tablet

# Boot animation (854x480 landscape)
TARGET_BOOTANIMATION_PRELOAD := true
TARGET_BOOTANIMATION_TEXTURE_CACHE := true
TARGET_BOOTANIMATION_HALF_RES := true
TARGET_SCREEN_HEIGHT := 480
TARGET_SCREEN_WIDTH := 854

PRODUCT_AAPT_CONFIG := normal mdpi
PRODUCT_AAPT_PREF_CONFIG := mdpi
PRODUCT_DEFAULT_APEX_PAYLOAD_TYPE := erofs

# Highest level in this tree (Android 17, FCM 202604). The device manifest
# stays at target-level 7 because the Arm Mali r51p0 blob needs the HIDL
# mapper 4.0; every other HAL is AIDL. This builds and boots, but is
# not VTS-compliant: a fully compliant 37 needs an AIDL allocator and mapper
# (e.g. Mesa panfrost + minigbm), which the Mali blob cannot use.
PRODUCT_SHIPPING_API_LEVEL := 37

# Level >= 36 turns on the 16 KB page-alignment check for prebuilt ELF files.
# The Mali r51p0 blob is 4 KB aligned (and the kernel uses 4 KB pages).
PRODUCT_CHECK_PREBUILT_MAX_PAGE_SIZE := false
# The prebuilt/mainline kernel is newer than any FCM kernel entry the vendor
# matrix knows about; skip the VINTF kernel-version check.
PRODUCT_OTA_ENFORCE_VINTF_KERNEL_REQUIREMENTS := false

# Local defaults
PRODUCT_SYSTEM_PROPERTIES += \
    persist.sys.timezone=America/Chicago \
    ro.system_settings.service.odp_enabled=false

# adb over Wi-Fi (USB dongle) on port 5555
PRODUCT_VENDOR_PROPERTIES += service.adb.tcp.port=5555
