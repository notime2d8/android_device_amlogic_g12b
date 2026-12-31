#
# Copyright (C) 2026 The LineageOS Project
#
# SPDX-License-Identifier: Apache-2.0
#
# HDMI output support, for the devices that have one (Max 3 Pro). Inherit it
# from the device's device.mk next to device-common.mk. The Go Ultra has no
# HDMI and leaves it out: no CEC services, no HDMI audio mixer file, and no
# "HDMI" section in Handheld Settings (DeviceSettings shows it only when the
# android.hardware.hdmi.cec feature file below is installed).
#

COMMON_PATH := device/amlogic/common

PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/audio/mixer_paths.hdmi.xml:$(TARGET_COPY_OUT_VENDOR)/etc/mixer_paths.hdmi.xml

# CEC playback devices default to keeping the CPU awake while active source.
# Let the handheld sleep; HandheldSettings provides the explicit HDMI option.
PRODUCT_SYSTEM_PROPERTIES += persist.sys.hdmi.keep_awake=false

# Linux CEC adapter -> Android HDMI control (BayLibre AIDL HAL).
PRODUCT_PACKAGES += \
    android.hardware.tv.hdmi.cec-service.generic \
    android.hardware.tv.hdmi.connection-service.generic
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.hdmi.cec.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.hdmi.cec.xml
PRODUCT_SYSTEM_PROPERTIES += ro.hdmi.device_type=4
