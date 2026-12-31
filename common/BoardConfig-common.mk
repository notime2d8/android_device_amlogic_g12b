#
# Copyright (C) 2026 The LineageOS Project
#
# SPDX-License-Identifier: Apache-2.0
#
# Common board configuration for the Amlogic G12B handhelds (Powkiddy RGB10
# Max 3 Pro, A311D; Hardkernel ODROID-GO Ultra, S922X). Included from each
# device's BoardConfig.mk, which sets G12B_DTB_WILDCARD and G12B_HAS_HDMI.
#

COMMON_PATH := device/amlogic/common

# ---- Architecture ----
# Code is tuned for the in-order Cortex-A53 cores
TARGET_ARCH := arm64
TARGET_ARCH_VARIANT := armv8-a
TARGET_CPU_ABI := arm64-v8a
TARGET_CPU_VARIANT := cortex-a53
TARGET_CPU_VARIANT_RUNTIME := cortex-a53

TARGET_2ND_ARCH := arm
TARGET_2ND_ARCH_VARIANT := armv8-a
TARGET_2ND_CPU_ABI := armeabi-v7a
TARGET_2ND_CPU_ABI2 := armeabi
TARGET_2ND_CPU_VARIANT := cortex-a53

TARGET_SUPPORTS_64_BIT_APPS := true

# ---- Platform ----
# libhardware finds HAL modules through ro.board.platform
TARGET_BOARD_PLATFORM := g12b
TARGET_BOOTLOADER_BOARD_NAME := g12b
TARGET_BOARD_INFO_FILE := $(COMMON_PATH)/configs/board-info.txt

MALLOC_LOW_MEMORY := true

# Vulkan / OpenCL from the Arm Mali r51p0 blob (gpu/arm_r51.mk)
BOARD_INSTALL_VULKAN := true
BOARD_INSTALL_OPENCL := true

# ---- Radios ----
# None on the board; the stacks are for USB dongles
BOARD_HAVE_BLUETOOTH := true
BOARD_BLUETOOTH_BDROID_BUILDCFG_INCLUDE_DIR := $(COMMON_PATH)/configs/bluetooth
WPA_SUPPLICANT_VERSION := VER_0_8_X
BOARD_WPA_SUPPLICANT_DRIVER := NL80211
# Generic nl80211 HAL (hal/wifi). Without a vendor HAL the Wi-Fi service doesn't
# start. libwifi-hal loads the dongle's driver by USB id (frameworks/opt/net/wifi
# patch 0001).
BOARD_WLAN_DEVICE := amlogic
WIFI_DRIVER_FW_PATH_PARAM := "/dev/null"
WIFI_DRIVER_FW_PATH_STA := "/dev/null"
WIFI_DRIVER_FW_PATH_AP := "/dev/null"
WIFI_DRIVER_FW_PATH_P2P := "/dev/null"
BOARD_HOSTAPD_DRIVER := NL80211

# ---- Bootloader ----
# Built by build/tasks/uboot.mk, see bootloader/README.md. It is flashed
# separately, so TARGET_NO_BOOTLOADER stays true.
TARGET_NO_BOOTLOADER := true
MAX3PRO_BUILD_UBOOT ?= true

# ---- Kernel ----
TARGET_NO_KERNEL := false
TARGET_KERNEL_ARCH := arm64
# Made by kernel/setup-kernel.sh, see kernel/README.md
MAX3PRO_KERNEL := 6.18
TARGET_KERNEL_SOURCE := kernel/amlogic/amlogic-6.18
TARGET_KERNEL_CONFIG_EXT := $(COMMON_PATH)/kernel/g12b_defconfig
# Test builds: another defconfig or prebuilt clang, from the environment
ifneq ($(MAX3PRO_KERNEL_DEFCONFIG),)
TARGET_KERNEL_CONFIG_EXT := $(MAX3PRO_KERNEL_DEFCONFIG)
endif
ifneq ($(MAX3PRO_KERNEL_CLANG),)
TARGET_KERNEL_CLANG_VERSION := $(MAX3PRO_KERNEL_CLANG)
endif
BOARD_KERNEL_IMAGE_NAME := Image.gz

# Set by the device's BoardConfig.mk. DTBs are built with symbols (-@), so the
# bootloader can apply dtbo.img.
ifeq ($(G12B_DTB_WILDCARD),)
$(error G12B_DTB_WILDCARD is not set: include this file from a device's BoardConfig.mk)
endif
TARGET_DTB_LIST_WILDCARD := $(G12B_DTB_WILDCARD)
TARGET_KERNEL_ADDITIONAL_FLAGS := DTC_FLAGS=-@

# Boot image v2: kernel + ramdisk + dtb, loaded by U-Boot at fixed offsets
BOARD_KERNEL_OFFSET      := 0x1080000
BOARD_KERNEL_TAGS_OFFSET := 0x1000000
BOARD_RAMDISK_OFFSET     := 0x4000000
BOARD_INCLUDE_DTB_IN_BOOTIMG := true
BOARD_BOOT_HEADER_VERSION := 2
BOARD_MKBOOTIMG_ARGS := \
    --kernel_offset $(BOARD_KERNEL_OFFSET) \
    --ramdisk_offset $(BOARD_RAMDISK_OFFSET) \
    --header_version $(BOARD_BOOT_HEADER_VERSION)

# Made by build/tasks/dtimages.mk from kernel/g12b-android.dts.in
DTBO_UNSIGNED := dtbo-unsigned.img
BOARD_PREBUILT_DTBOIMAGE = $(PRODUCT_OUT)/$(DTBO_UNSIGNED)
BOARD_INCLUDE_RECOVERY_DTBO := true

# ---- Kernel command line ----
# U-Boot adds the eMMC partitions (blkdevparts=) and androidboot.boot_devices
# (patches/uboot/0005). Keep that layout the same as in tools/mksdcard.sh.
#
# boot.img's command line field is 512 bytes and nearly full. U-Boot ignores
# extra_cmdline.

# Boot screen: the kernel shows bootlogo/ until the Android boot animation.
#   fbcon=rotate:3  matches the panel; try 1 if the logo is upside down
#   loglevel=5      less serial output, which slows booting. Not "quiet": that
#                   hides the logo.
# MAX3PRO_BOOT_CONSOLE_ON_SCREEN=true shows the kernel log on the screen instead.
# console=tty0 must come first, so ttyAML0 stays /dev/console.
MAX3PRO_BOOT_CONSOLE_ON_SCREEN ?= false
ifeq ($(MAX3PRO_BOOT_CONSOLE_ON_SCREEN),true)
MAX3PRO_BOOT_SCREEN_ARGS := console=tty0 fbcon=rotate:3
else
MAX3PRO_BOOT_SCREEN_ARGS := fbcon=rotate:3,logo-pos:center vt.global_cursor_default=0 loglevel=5
endif
BOARD_KERNEL_CMDLINE := \
    $(filter console=tty0,$(MAX3PRO_BOOT_SCREEN_ARGS)) \
    console=ttyAML0,115200n8 \
    $(filter-out console=tty0,$(MAX3PRO_BOOT_SCREEN_ARGS)) \
    printk.devkmsg=on \
    androidboot.hardware=g12b \
    firmware_class.path=/vendor/firmware

BOARD_KERNEL_CMDLINE += \
    androidboot.console=ttyAML0 \
    androidboot.wificountrycode=US \
    loop.max_part=7 noirqdebug \
    usbcore.autosuspend=-1 \
    usbcore.quirks=325d:6410:k,21c4:0cd1:k,0951:1666:k,058f:6387:e \
    usb-storage.quirks=174c:x55aa:f,152d:0583:f,0bc2:2321:u,05e3:0749:mr,346d:5678:mr

# CPU side-channel mitigations are off for speed. This lowers security; set
# TARGET_KERNEL_MITIGATIONS := on to keep them.
TARGET_KERNEL_MITIGATIONS ?= off
ifeq ($(TARGET_KERNEL_MITIGATIONS),off)
BOARD_KERNEL_CMDLINE += mitigations=off
endif
ifneq ($(TARGET_SELINUX_ENFORCE),true)
BOARD_KERNEL_CMDLINE += androidboot.selinux=permissive
endif

# Extra kernel options, for example:
#   MAX3PRO_KERNEL_CMDLINE_EXTRA="meson_drm.hdmi_game_mode=0" m bootimage
# or set extra_bootargs in U-Boot, without rebuilding.
MAX3PRO_KERNEL_CMDLINE_EXTRA ?=
ifneq ($(strip $(MAX3PRO_KERNEL_CMDLINE_EXTRA)),)
BOARD_KERNEL_CMDLINE += $(MAX3PRO_KERNEL_CMDLINE_EXTRA)
endif

# ---- Partitions ----
# Non-A/B, without a GPT
BOARD_AVB_ENABLE := false
AB_OTA_UPDATER := false

BOARD_BOOTIMAGE_PARTITION_SIZE := 33554432
BOARD_RECOVERYIMAGE_PARTITION_SIZE := 33554432
BOARD_DTBOIMG_PARTITION_SIZE := 8388608
BOARD_CACHEIMAGE_PARTITION_SIZE := 251658240
BOARD_CACHEIMAGE_FILE_SYSTEM_TYPE := ext4
# Android 15+ keeps aconfig flags and encryption keys in /metadata. Without it
# system_server crashes.
BOARD_USES_METADATA_PARTITION := true
BOARD_USERDATAIMAGE_PARTITION_SIZE := 12870221824
BOARD_USERDATAIMAGE_FILE_SYSTEM_TYPE := f2fs
TARGET_USERIMAGES_USE_EXT4 := true
TARGET_USERIMAGES_USE_F2FS := true
TARGET_USERIMAGES_SPARSE_EROFS_DISABLED ?= true
TARGET_COPY_OUT_VENDOR := vendor

TARGET_RO_FILE_SYSTEM_TYPE ?= erofs
BOARD_SYSTEMIMAGE_FILE_SYSTEM_TYPE := $(TARGET_RO_FILE_SYSTEM_TYPE)
BOARD_VENDORIMAGE_FILE_SYSTEM_TYPE := $(TARGET_RO_FILE_SYSTEM_TYPE)

# Dynamic partitions (super = system + vendor)
TARGET_USE_DYNAMIC_PARTITIONS := true
BOARD_BUILD_SUPER_IMAGE_BY_DEFAULT := true
BOARD_SUPER_PARTITION_GROUPS := db_dynamic_partitions
BOARD_DB_DYNAMIC_PARTITIONS_PARTITION_LIST := system vendor
BOARD_SUPER_PARTITION_SIZE := 2415919104
BOARD_DB_DYNAMIC_PARTITIONS_SIZE := 2411724800  # 4 MiB reserved for metadata
BOARD_SUPER_PARTITION_METADATA_DEVICE := super

# ---- Recovery ----
TARGET_RECOVERY_PIXEL_FORMAT := RGBX_8888
TARGET_RECOVERY_FSTAB := $(COMMON_PATH)/configs/fstab/fstab.recovery.g12b
# The panel is 480x854 portrait, mounted sideways
TARGET_RECOVERY_DEFAULT_ROTATION := ROTATION_LEFT

# ---- Misc ----
USE_E2FSPROGS := true
TARGET_USES_MKE2FS := true
TARGET_USES_HWC2 := true
# Audio: AIDL HAL in hal/audio-aidl (named RK817 and HDMI cards, PCM 0 each)

# ---- VINTF ----
DEVICE_MANIFEST_FILE := $(COMMON_PATH)/manifest.g12b.xml
DEVICE_MATRIX_FILE := $(COMMON_PATH)/compatibility_matrix.xml

# ---- GPU ----
# Arm gralloc and EGL properties (gpu/arm_r51.mk)
TARGET_VENDOR_PROP += \
    vendor/arm/mali/gpu/product/wsialloc/android/arm.gralloc.usage.prop \
    vendor/arm/mali/gpu/product/wsialloc/android/arm.egl.config.prop

# ---- SELinux ----
BOARD_VENDOR_SEPOLICY_DIRS += \
    $(COMMON_PATH)/sepolicy/vendor

# HDMI services (Max 3 Pro only; the Go Ultra has no HDMI)
ifeq ($(G12B_HAS_HDMI),true)
BOARD_VENDOR_SEPOLICY_DIRS += \
    $(COMMON_PATH)/hal/hdmi/cec/sepolicy \
    $(COMMON_PATH)/hal/hdmi/connection/sepolicy
endif
# persist.sys.max3pro.* properties (public, so vendor policy can read them) and
# the first-boot script on /system
SYSTEM_EXT_PUBLIC_SEPOLICY_DIRS += $(COMMON_PATH)/sepolicy/public
SYSTEM_EXT_PRIVATE_SEPOLICY_DIRS += $(COMMON_PATH)/sepolicy/private

# Vendor properties (graphics, audio and handheld tuning)
TARGET_VENDOR_PROP += $(COMMON_PATH)/vendor.prop

# Generate an APEX image for experiment b/119800099.
DEXPREOPT_GENERATE_APEX_IMAGE := true
