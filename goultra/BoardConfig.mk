#
# Copyright (C) 2026 The LineageOS Project
#
# SPDX-License-Identifier: Apache-2.0
#
# Board configuration for the Hardkernel ODROID-GO Ultra. Shared settings
# are in common/BoardConfig-common.mk.

DEVICE_SPECIFIC_PATH := device/amlogic/goultra

# Kernel DTB (device tree in kernel/amlogic/amlogic-6.18), without ".dtb"
G12B_DTB_WILDCARD := amlogic/meson-g12b-odroid-go-ultra
# HDMI services and their SELinux policy
G12B_HAS_HDMI := false

include device/amlogic/common/BoardConfig-common.mk
