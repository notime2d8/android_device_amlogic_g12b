#
# Copyright (C) 2026 The LineageOS Project
#
# SPDX-License-Identifier: Apache-2.0
#
# Hardware shared by the Amlogic G12B handhelds.
#

COMMON_PATH := device/amlogic/common

PRODUCT_SOONG_NAMESPACES += $(COMMON_PATH)

# Build and run only ART
PRODUCT_RUNTIMES := runtime_libart_default

$(call inherit-product, $(SRC_TARGET_DIR)/product/updatable_apex.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/emulated_storage.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base.mk)

# Build/runtime tuning for 2 GB (from the Rockchip handheld trees)
$(call inherit-product, $(COMMON_PATH)/optimize.mk)

# ---- Partitions ----
PRODUCT_BUILD_SUPER_PARTITION := true
PRODUCT_USE_DYNAMIC_PARTITIONS := true
PRODUCT_USE_DYNAMIC_PARTITION_SIZE := true

PRODUCT_PACKAGES += \
    android.hardware.fastboot-service.example_recovery \
    fastbootd

# dtc compiles kernel/g12b-android.dts.in into dtbo.img (build/tasks/dtimages.mk)
PRODUCT_HOST_PACKAGES += dtc

# Include namespaces for the non-A/B updater
PRODUCT_SOONG_NAMESPACES += bootable/deprecated-ota

# ---- fstab / init ----
PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/fstab/fstab.ramdisk.common:$(TARGET_COPY_OUT_RAMDISK)/fstab.g12b \
    $(COMMON_PATH)/configs/fstab/fstab.g12b:$(TARGET_COPY_OUT_VENDOR)/etc/fstab.g12b \
    $(COMMON_PATH)/configs/init/init.g12b.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/hw/init.g12b.rc \
    $(COMMON_PATH)/configs/init/init.g12b.usb.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/hw/init.g12b.usb.rc \
    $(COMMON_PATH)/configs/init/init.g12b.handheld.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/init.g12b.handheld.rc \
    $(COMMON_PATH)/configs/handheld/init.handheld.firstboot.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/init.handheld.firstboot.rc \
    $(COMMON_PATH)/configs/init/init.recovery.g12b.rc:recovery/root/init.recovery.g12b.rc \
    $(COMMON_PATH)/configs/init/ueventd.g12b.rc:$(TARGET_COPY_OUT_VENDOR)/etc/ueventd.rc

# zram swap, one fstab per RAM extension size (Handheld Settings); see
# init.g12b.handheld.rc
PRODUCT_COPY_FILES += \
    $(foreach z,none 256 512 1024 2048,$(COMMON_PATH)/configs/zram/fstab.zram.$(z):$(TARGET_COPY_OUT_VENDOR)/etc/fstab.zram.$(z))

# First boot: disable system apps a handheld doesn't use. They can be enabled again
# under Settings > Apps.
PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/handheld/handheld_disable_unused.sh:$(TARGET_COPY_OUT_SYSTEM)/bin/handheld_disable_unused.sh

# Apps left out of the image (defined in Android.mk). LeanbackIME replaces LatinIME,
# because it works with a D-pad.
PRODUCT_PACKAGES += \
    LeanbackIME \
    remove-LatinIME \
    remove-AvatarPicker \
    remove-BackupRestoreConfirmation \
    remove-BasicDreams \
    remove-BlockedNumberProvider \
    remove-BookmarkProvider \
    remove-Calendar \
    remove-CalendarProvider \
    remove-Camera2 \
    remove-DeskClock \
    remove-DeviceAsWebcam \
    remove-DynamicSystemInstallationService \
    remove-EasterEgg \
    remove-Email \
    remove-EmergencyInfo \
    remove-Etar \
    remove-ExactCalculator \
    remove-HTMLViewer \
    remove-ManagedProvisioning \
    remove-MmsService \
    remove-PrintRecommendationService \
    remove-PrintSpooler \
    remove-QuickAccessWallet \
    remove-QuickSearchBox \
    remove-SecureElement \
    remove-SimAppDialog \
    remove-StatementService \
    remove-Telecom \
    remove-TelephonyProvider \
    remove-TeleService \
    remove-Traceur \
    remove-UserDictionaryProvider \
    remove-vr

# ---- Handheld Settings ----
PRODUCT_PACKAGES += DeviceSettings
# Default RAM extension: 512 MB zram writeback file
PRODUCT_SYSTEM_EXT_PROPERTIES += \
    persist.sys.max3pro.ext_ram=512

# ---- Display ----
# The panel is mounted sideways. If the picture is upside down, change 270 to 90.
SF_PRIMARY_DISPLAY_ORIENTATION := 270
PRODUCT_VENDOR_PROPERTIES += \
    ro.surface_flinger.primary_display_orientation=ORIENTATION_$(SF_PRIMARY_DISPLAY_ORIENTATION)

# Density and physical size (mm)
PRODUCT_VENDOR_PROPERTIES += \
    ro.sf.lcd_density=178 \
    ro.sf.lcd_width=68 \
    ro.sf.lcd_height=121

# ---- Graphics ----
# Arm Mali r51p0 driver and gralloc (gpu/arm_r51.mk), installed by gpu/setup-mali.sh.
# The composer is drm_hwcomposer (hal/hwc3).

# hwservicemanager for the blob's HIDL mapper 4.0
PRODUCT_PACKAGES += hwservicemanager

PRODUCT_PACKAGES += \
    android.hardware.composer.hwc3-service.drm_meson

$(call inherit-product, $(COMMON_PATH)/gpu/arm_r51.mk)

# ANGLE (GLES on Vulkan), selectable per app in Developer options
PRODUCT_PACKAGES += ANGLE

# ---- Backlight ----
PRODUCT_PACKAGES += \
    android.hardware.light-service.g12b

# ---- Input ----
# The key layout and config are in the device folder (input/)

# Right stick as a mouse (hold L3+R3). There is no touchscreen, so declare
# faketouch for touch-only apps.
PRODUCT_PACKAGES += joyMouse
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.faketouch.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.faketouch.xml

# ---- Audio ----
# AIDL HAL (hal/audio-aidl). Effects, Bluetooth and r_submix come from AOSP's audio
# APEX. Our service replaces its "vendor.audio-hal-aidl" init service.
PRODUCT_PACKAGES += \
    com.android.hardware.audio \
    android.hardware.audio.service-aidl.g12b \
    tinyplay \
    tinycap \
    tinymix \
    tinypcminfo

# Plug events come from the kernel (config_useDevInputEventForAudioJack)
PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/audio/mixer_paths.g12b.xml:$(TARGET_COPY_OUT_VENDOR)/etc/mixer_paths.xml \
    $(COMMON_PATH)/configs/audio/audio_policy_configuration.g12b.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/bluetooth_audio_policy_configuration_7_0.xml:$(TARGET_COPY_OUT_VENDOR)/etc/bluetooth_audio_policy_configuration_7_0.xml \
    frameworks/av/services/audiopolicy/config/r_submix_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/r_submix_audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/usb_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/usb_audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/default_volume_tables.xml:$(TARGET_COPY_OUT_VENDOR)/etc/default_volume_tables.xml \
    frameworks/av/services/audiopolicy/config/audio_policy_volumes.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_volumes.xml

# Effects configuration for the AIDL effects service in the audio APEX.
# Must be the _bool form: Android.bp selects on it with true/false.
$(call soong_config_set_bool,hardware_interfaces_audio,use_default_audio_effects_config,true)
PRODUCT_PACKAGES += audio_effects_config.xml

# ---- Media ----
# Hardware codecs through V4L2; the software codecs stay
PRODUCT_SOONG_NAMESPACES += external/v4l2_codec2

PRODUCT_PACKAGES += \
    android.hardware.media.c2-service-v4l2 \
    libc2plugin_store \
    meson_ge2d_test \
    meson_wb_test \
    v4l2-ctl
    
PRODUCT_VENDOR_PROPERTIES += \
    ro.vendor.v4l2_codec2.decoder.supported.h264=true \
    ro.vendor.v4l2_codec2.decoder.supported.hevc=true \
    ro.vendor.v4l2_codec2.decoder.supported.vp9=true \
    ro.vendor.v4l2_codec2.decoder.supported.mpeg2=true \
    ro.vendor.v4l2_codec2.encoder.supported.h264=true \
    ro.vendor.v4l2_codec2.prefer_single_buffer_nv12=true \
    ro.vendor.v4l2_codec2.input_buffer_size=2097152 \
    ro.vendor.v4l2_codec2.decode_concurrent_instances=1 \
    ro.vendor.v4l2_codec2.encode_concurrent_instances=1

# Convert RGBA encoder input on the GE2D, see tools/media/README.md
PRODUCT_VENDOR_PROPERTIES += \
    ro.vendor.v4l2_codec2.ge2d_convert=true
    
# BLOB uses gralloc/dma-buf heaps on this ION-less kernel; retain graphic pools.
PRODUCT_SYSTEM_PROPERTIES += \
    debug.stagefright.c2-poolmask=0xfc0000 \
    media.c2.hal.selection=aidl

# Without this the framework finds no encoder input surface, and
# createInputSurface() crashes the app (screen recording too).
PRODUCT_SYSTEM_PROPERTIES += \
    debug.stagefright.c2inputsurface=-1

    
PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/media/media_codecs_c2.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs_c2.xml \
    $(COMMON_PATH)/configs/seccomp/codec2-arm64.policy:$(TARGET_COPY_OUT_VENDOR)/etc/seccomp_policy/android.hardware.media.c2-extended-seccomp_policy

PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/media/media_codecs.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs.xml \
    $(COMMON_PATH)/configs/media/media_profiles.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_profiles_V1_0.xml \
    frameworks/av/media/libstagefright/data/media_codecs_google_audio.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs_google_audio.xml

# Amlogic video codec firmware (G12A firmware is used by G12B too)
PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/binaries/video_firmware/ga_h264_enc_cabac.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/meson/vdec/ga_h264_enc_cabac.bin \
    $(COMMON_PATH)/binaries/video_firmware/g12a_h264.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/meson/vdec/g12a_h264.bin \
    $(COMMON_PATH)/binaries/video_firmware/g12a_hevc_mmu.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/meson/vdec/g12a_hevc_mmu.bin \
    $(COMMON_PATH)/binaries/video_firmware/sm1_vp9_mmu.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/meson/vdec/sm1_vp9_mmu.bin \
    $(COMMON_PATH)/binaries/video_firmware/gxl_mpeg4_5.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/meson/vdec/gxl_mpeg4_5.bin \
    $(COMMON_PATH)/binaries/video_firmware/gxl_mpeg12.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/meson/vdec/gxl_mpeg12.bin \
    $(COMMON_PATH)/binaries/video_firmware/gxl_mjpeg.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/meson/vdec/gxl_mjpeg.bin \
    $(COMMON_PATH)/binaries/video_firmware/LICENSE.amlogic_vdec:$(TARGET_COPY_OUT_VENDOR)/firmware/meson/vdec/LICENSE.amlogic_vdec

# Wi-Fi regulatory database. cfg80211 asks for it before /vendor is mounted, so
# init.g12b.rc reloads it. Without it only 2.4 GHz channels work.
PRODUCT_COPY_FILES += \
    external/wireless-regdb/regulatory.db:$(TARGET_COPY_OUT_VENDOR)/firmware/regulatory.db \
    external/wireless-regdb/regulatory.db.p7s:$(TARGET_COPY_OUT_VENDOR)/firmware/regulatory.db.p7s

# Wave420L HEVC encoder firmware
PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/binaries/video_firmware/monet.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/meson/wave420l/monet.bin \
    $(COMMON_PATH)/binaries/video_firmware/LICENSE.monet.txt:$(TARGET_COPY_OUT_VENDOR)/firmware/meson/wave420l/LICENSE.txt
PRODUCT_VENDOR_PROPERTIES += ro.vendor.v4l2_codec2.encoder.supported.hevc=true

PRODUCT_PACKAGES += \
    android.hardware.drm-service.clearkey

# ---- Power / thermal / battery ----
# Power HAL: boosts, Battery Saver and game hints. Thermal HAL: kernel thermal zones.
PRODUCT_PACKAGES += \
    android.hardware.power-service.g12b \
    android.hardware.thermal-service.g12b \
    android.hardware.power.stats-service.example \
    android.hardware.health-service.example \
    android.hardware.health-service.example_recovery

# Battery charge limit (LineageOS charging control)
PRODUCT_PACKAGES += vendor.lineage.health-service.default
$(call soong_config_set,lineage_health,charging_control_charging_path,/sys/class/power_supply/battery/charge_behaviour)
$(call soong_config_set,lineage_health,charging_control_charging_enabled,auto)
$(call soong_config_set,lineage_health,charging_control_charging_disabled,inhibit-charge)

# ---- Security ----
# Software KeyMint (AIDL, v4) and Gatekeeper; no TEE on this board.
PRODUCT_PACKAGES += \
    android.hardware.security.keymint-service \
    android.hardware.gatekeeper@1.0-service.software

# ---- USB ----
# No gadget HAL: AOSP's example is a stub that never answers. init sets up the
# gadget (init.g12b.usb.rc).
PRODUCT_PACKAGES += \
    android.hardware.usb-service.example

# ---- Wi-Fi / Bluetooth (USB dongles only) ----
PRODUCT_PACKAGES += \
    libwpa_client \
    wpa_supplicant \
    hostapd \
    wificond \
    wpa_cli \
    android.hardware.wifi-service \
    libwifi-hal \
    android.hardware.bluetooth-service.default

# USB dongle firmware (rtw88, rtl_bt, mediatek, ath9k_htc, rtlwifi) -> /vendor/firmware
MAX3PRO_DONGLE_FW_DIR := $(COMMON_PATH)/binaries/dongle_firmware
MAX3PRO_DONGLE_FW := $(filter-out README.md COPYRIGHT.%,$(shell cd $(MAX3PRO_DONGLE_FW_DIR) && find . -type f | sed 's|^\./||' | sort))
PRODUCT_COPY_FILES += $(foreach f,$(MAX3PRO_DONGLE_FW),$(MAX3PRO_DONGLE_FW_DIR)/$(f):$(TARGET_COPY_OUT_VENDOR)/firmware/$(f))

PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/wifi/wpa_supplicant.conf:$(TARGET_COPY_OUT_VENDOR)/etc/wifi/wpa_supplicant.conf \
    $(COMMON_PATH)/configs/wifi/wpa_supplicant_overlay.conf:$(TARGET_COPY_OUT_VENDOR)/etc/wifi/wpa_supplicant_overlay.conf \
    $(COMMON_PATH)/configs/wifi/p2p_supplicant_overlay.conf:$(TARGET_COPY_OUT_VENDOR)/etc/wifi/p2p_supplicant_overlay.conf

# ---- Feature permissions ----
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.software.app_widgets.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.app_widgets.xml \
    frameworks/native/data/etc/android.software.device_admin.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.device_admin.xml \
    frameworks/native/data/etc/android.software.backup.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.backup.xml \
    frameworks/native/data/etc/android.software.freeform_window_management.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.freeform_window_management.xml \
    frameworks/native/data/etc/android.hardware.usb.accessory.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.usb.accessory.xml \
    frameworks/native/data/etc/android.hardware.usb.host.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.usb.host.xml \
    frameworks/native/data/etc/android.hardware.wifi.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.xml \
    frameworks/native/data/etc/android.hardware.bluetooth.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth.xml \
    frameworks/native/data/etc/android.hardware.bluetooth_le.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth_le.xml \
    frameworks/native/data/etc/android.hardware.screen.landscape.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.screen.landscape.xml \
    $(COMMON_PATH)/configs/permissions/g12b_unavailable_features.xml:$(TARGET_COPY_OUT_VENDOR)/etc/configs/permissions/g12b_unavailable_features.xml

# ---- Handheld RROs (all device overlays live in overlay_packages/) ----
# Max3ProFrameworkOverlay: framework config + power_profile.
# Max3ProSettingsProviderOverlay: first-boot Settings defaults.
PRODUCT_PACKAGES += \
    Max3ProBluetoothOverlay \
    Max3ProFrameworkOverlay \
    Max3ProLineagePartsOverlay \
    Max3ProLineageSettingsOverlay \
    Max3ProSettingsOverlay \
    Max3ProSettingsProviderOverlay \
    Max3ProSetupWizard \
    Max3ProSystemUIOverlay \
    Max3ProTetheringOverlay

# ---- Apps ----
PRODUCT_PACKAGES += \
    Twelve \
    LineageParts \
    AudioFX

# Virtualization APEX
$(call inherit-product, packages/modules/Virtualization/apex/product_packages.mk)

# ---- Debugging ----
# adb without the authorization dialog on userdebug/eng, so it works while Android is
# still starting. This lowers security.
ifneq ($(TARGET_BUILD_VARIANT),user)
PRODUCT_VENDOR_PROPERTIES += ro.adb.secure=0
endif

# Answers setupcompat's lookups, which otherwise fail and repeat thousands of times.
# Left out when Google's setup wizard is built in, because it owns the provider.
ifneq ($(WITH_GAPPS)$(if $(wildcard vendor/gapps/arm64/Android.bp),present)$(MAX3PRO_GAPPS_SETUPWIZARD),truepresenttrue)
PRODUCT_PACKAGES += StubSetupPartner
endif

# Preinstalled apps: system apps and first-boot-installed apps
# (see preinstall/README.md; preinstall.mk is generated by gen_preinstall.py)
-include $(COMMON_PATH)/preinstall/preinstall.mk
PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/preinstall/preinstall.sh:$(TARGET_COPY_OUT_SYSTEM)/bin/max3pro_preinstall.sh
