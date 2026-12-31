#
# Copyright (C) 2026 The LineageOS Project
#
# SPDX-License-Identifier: Apache-2.0
#
# Board configuration for the Powkiddy RGB10 Max 3 Pro. Shared settings
# are in common/BoardConfig-common.mk.

DEVICE_SPECIFIC_PATH := device/amlogic/max3pro

# Kernel DTB (device tree in kernel/amlogic/amlogic-6.18), without ".dtb"
G12B_DTB_WILDCARD := amlogic/meson-g12b-powkiddy-rgb10-max-3-pro
# HDMI services and their SELinux policy
G12B_HAS_HDMI := true

include device/amlogic/common/BoardConfig-common.mk
