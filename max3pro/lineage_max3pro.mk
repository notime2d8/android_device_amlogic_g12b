#
# Copyright (C) 2026 The LineageOS Project
#
# SPDX-License-Identifier: Apache-2.0
#
# LineageOS product for the Powkiddy RGB10 Max 3 Pro gaming handheld.
#
#   SoC     Amlogic A311D (G12B), 2x Cortex-A53 + 4x Cortex-A73, Mali-G52 MP4
#   HDMI    output on a second CRTC (panel and HDMI can run at the same time)
# Everything else is shared with the ODROID-GO Ultra: see
# device/amlogic/common/lineage_g12b_common.mk.

# Audio policy with HDMI multichannel PCM and AC-3 / E-AC-3 / DTS passthrough.
# It must come before the inherit-product lines below: the first
# PRODUCT_COPY_FILES entry for a destination wins, and inherited entries sit
# where inherit-product was called. lineage_g12b_common.mk pulls in
# device-common.mk, which installs the Go Ultra policy at the same path.
PRODUCT_COPY_FILES += \
    device/amlogic/max3pro/audio/audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_configuration.xml

$(call inherit-product, device/amlogic/common/lineage_g12b_common.mk)
$(call inherit-product, device/amlogic/max3pro/device.mk)

PRODUCT_NAME := lineage_max3pro
PRODUCT_DEVICE := max3pro
PRODUCT_BRAND := Android
PRODUCT_MODEL := Powkiddy Max 3 Pro
PRODUCT_MANUFACTURER := Powkiddy
