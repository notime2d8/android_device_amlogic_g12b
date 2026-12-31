#
# Copyright (C) 2018 Texas Instruments Incorporated - http://www.ti.com/
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#

ifneq ($(filter max3pro goultra,$(TARGET_DEVICE)),)

LOCAL_PATH := $(call my-dir)

$(eval $(call declare-1p-copy-files,device/amlogic/common/binaries/video_firmware,))
$(eval $(call declare-1p-copy-files,device/amlogic/common/binaries/dongle_firmware,))
$(eval $(call declare-1p-copy-files,device/amlogic/common/configs/audio,))
$(eval $(call declare-1p-copy-files,device/amlogic/$(TARGET_DEVICE)/input,))
$(eval $(call declare-1p-copy-files,device/amlogic/common/configs/media,))
$(eval $(call declare-1p-copy-files,device/amlogic/common/configs/permissions,))
$(eval $(call declare-1p-copy-files,device/amlogic/common/configs/wifi,))
$(eval $(call declare-1p-copy-files,device/amlogic/common/configs/init,))
$(eval $(call declare-1p-copy-files,device/amlogic/common/configs/fstab,))

# ---- remove-<module> phony packages (from device/rockchip/common/Android.mk) ----
# Each remove-X overrides module X, so X isn't installed when remove-X is in
# PRODUCT_PACKAGES. All of the Rockchip list is defined; device.mk picks which
# ones this device uses.
MAX3PRO_REMOVABLE_MODULES := \
    BlockedNumberProvider TeleService TelephonyProvider MmsService Telecom \
    Bluetooth Traceur HTMLViewer UserDictionaryProvider \
    android.hardware.configstore@1.1-service SimAppDialog ExactCalculator \
    SoundPicker SecureElement EasterEgg CalendarProvider BookmarkProvider \
    BasicDreams LatinIME DeskClock Contacts Calendar Etar Email \
    QuickSearchBox Camera2 vr PrintRecommendationService PrintSpooler \
    BackupRestoreConfirmation DynamicSystemInstallationService \
    ManagedProvisioning DeviceAsWebcam StatementService AvatarPicker \
    EmergencyInfo QuickAccessWallet

define max3pro-remove-package
include $$(CLEAR_VARS)
LOCAL_MODULE := remove-$(1)
EXECUTABLES.remove-$(1).OVERRIDES := $(1)
include $$(BUILD_PHONY_PACKAGE)
endef
$(foreach m,$(MAX3PRO_REMOVABLE_MODULES),$(eval $(call max3pro-remove-package,$(m))))

include $(call all-makefiles-under,$(LOCAL_PATH))
endif
