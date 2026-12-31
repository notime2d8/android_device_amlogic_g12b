#
# Copyright (C) 2026 The LineageOS Project
#
# SPDX-License-Identifier: Apache-2.0
#
# LineageOS product for the Hardkernel ODROID-GO Ultra gaming handheld.
#
#   SoC     Amlogic S922X (G12B), 2x Cortex-A53 + 4x Cortex-A73, Mali-G52 MP4
#   HDMI    none
# Everything else is shared with the Max 3 Pro: see
# device/amlogic/common/lineage_g12b_common.mk.

$(call inherit-product, device/amlogic/common/lineage_g12b_common.mk)
$(call inherit-product, device/amlogic/goultra/device.mk)

PRODUCT_NAME := lineage_goultra
PRODUCT_DEVICE := goultra
PRODUCT_BRAND := Hardkernel
PRODUCT_MODEL := ODROID-GO Ultra
PRODUCT_MANUFACTURER := Hardkernel
