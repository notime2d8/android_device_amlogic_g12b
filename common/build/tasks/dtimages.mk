#
# Compiles kernel/g12b-android.dts.in into dtbo-unsigned.img. The build signs it into
# dtbo.img. dtb.img comes from the kernel build.
# Keep the overlay order fixed: the bootloader may select entries by index.
#

ifneq ($(filter max3pro goultra,$(TARGET_DEVICE)),)

# One Android overlay for both G12B handhelds (kernel/g12b-android.dts.in, mmc
# aliases, decoder CMA pool, ramoops); only the "android-boot" string differs
# and is filled in from TARGET_DEVICE.
MAX3PRO_DTS_SRC := device/amlogic/common/kernel/g12b-android.dts.in
MAX3PRO_DTBO_OUT := $(call intermediates-dir-for,FAKE,max3pro_dtbo)
MAX3PRO_DTC := $(HOST_OUT_EXECUTABLES)/dtc
MAX3PRO_MKDTIMG := system/libufdt/utils/src/mkdtboimg.py

MAX3PRO_DTBO_DTS := $(MAX3PRO_DTBO_OUT)/$(TARGET_DEVICE)-android.dts
MAX3PRO_DTBO_FILES := $(MAX3PRO_DTBO_OUT)/$(TARGET_DEVICE)-android.dtbo

$(MAX3PRO_DTBO_DTS): $(MAX3PRO_DTS_SRC)
	@mkdir -p $(dir $@)
	sed 's/@ANDROID_BOOT@/$(TARGET_DEVICE)/' $< > $@

$(MAX3PRO_DTBO_FILES): $(MAX3PRO_DTBO_DTS) $(MAX3PRO_DTC)
	@mkdir -p $(dir $@)
	$(MAX3PRO_DTC) -@ -I dts -O dtb -o $@ $<

MAX3PRO_DTBOIMAGE := $(PRODUCT_OUT)/$(DTBO_UNSIGNED)

$(MAX3PRO_DTBOIMAGE): PRIVATE_MKDTIMG := $(MAX3PRO_MKDTIMG)
$(MAX3PRO_DTBOIMAGE): PRIVATE_DTBO_FILES := $(MAX3PRO_DTBO_FILES)
$(MAX3PRO_DTBOIMAGE): $(MAX3PRO_DTBO_FILES) $(MAX3PRO_MKDTIMG)
	$(PRIVATE_MKDTIMG) create $@ $(PRIVATE_DTBO_FILES)

include $(CLEAR_VARS)
LOCAL_MODULE := dtboimage_g12b
LOCAL_LICENSE_KINDS := legacy_restricted
LOCAL_LICENSE_CONDITIONS := restricted
LOCAL_ADDITIONAL_DEPENDENCIES := $(MAX3PRO_DTBOIMAGE)
include $(BUILD_PHONY_PACKAGE)

droidcore: dtboimage_g12b

$(call dist-for-goals, dist_files, $(MAX3PRO_DTBOIMAGE))

endif
