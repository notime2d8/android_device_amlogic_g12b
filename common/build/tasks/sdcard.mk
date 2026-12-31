#
# "m emmcimage" builds everything tools/mksdcard.sh needs. The script runs outside
# the build, which limits the host tools it can use. build.sh -s does both.
# "m sdcardimage" is the old name.
#
ifneq ($(filter max3pro goultra,$(TARGET_DEVICE)),)

# boot.img (header v2) holds at most 511 characters of command line, and our
# U-Boot ignores extra_cmdline: fail early instead of booting a cut-off line.
MAX3PRO_CMDLINE_LEN := $(shell printf '%s' '$(strip $(BOARD_KERNEL_CMDLINE))' | wc -c)
ifneq ($(shell test $(MAX3PRO_CMDLINE_LEN) -gt 511 && echo long),)
$(error max3pro: BOARD_KERNEL_CMDLINE is $(MAX3PRO_CMDLINE_LEN) characters, the boot image takes 511; move options to U-Boot's bootargs or extra_bootargs)
endif

.PHONY: emmcimage sdcardimage
sdcardimage: emmcimage
emmcimage: \
        $(INSTALLED_BOOTIMAGE_TARGET) \
        $(INSTALLED_RECOVERYIMAGE_TARGET) \
        $(INSTALLED_DTBOIMAGE_TARGET) \
        $(INSTALLED_SUPERIMAGE_TARGET) \
        $(PRODUCT_OUT)/u-boot.bin \
        $(HOST_OUT_EXECUTABLES)/simg2img
	@echo "max3pro: eMMC image inputs are ready; now run: device/amlogic/common/tools/mksdcard.sh"

endif
