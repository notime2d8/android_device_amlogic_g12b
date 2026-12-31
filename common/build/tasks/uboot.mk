#
# Builds U-Boot with bootloader/build-u-boot.sh. Without the source (fetched by
# bootloader/fetch-u-boot.sh) it is skipped with a warning.
#
# "m max3pro-u-boot" builds only U-Boot. MAX3PRO_BUILD_UBOOT := false leaves it out.
# It reruns when the script, the patches or the files they touch change. After editing
# other U-Boot sources, run "m max3pro-u-boot-rebuild".
#

ifneq ($(filter max3pro goultra,$(TARGET_DEVICE)),)
ifneq ($(MAX3PRO_BUILD_UBOOT),false)

MAX3PRO_UBOOT_SRC := bootloader/u-boot
MAX3PRO_UBOOT_FIP := bootloader/amlogic-boot-fip
MAX3PRO_UBOOT_SCRIPT := device/amlogic/common/bootloader/build-u-boot.sh

ifeq ($(wildcard $(MAX3PRO_UBOOT_SRC)/configs/max3pro_android_defconfig),)
$(warning *** max3pro: no patched U-Boot in $(MAX3PRO_UBOOT_SRC); skipping U-Boot.)
$(warning *** Run device/amlogic/common/bootloader/fetch-u-boot.sh to add it.)
else ifeq ($(wildcard $(MAX3PRO_UBOOT_FIP)/odroid-go-ultra/Makefile),)
$(warning *** max3pro: no FIP files in $(MAX3PRO_UBOOT_FIP); skipping U-Boot.)
$(warning *** Run device/amlogic/common/bootloader/fetch-u-boot.sh to add them.)
else

MAX3PRO_UBOOT_OUT := $(TARGET_OUT_INTERMEDIATES)/UBOOT_OBJ
MAX3PRO_UBOOT_BIN := $(PRODUCT_OUT)/u-boot.bin
MAX3PRO_UBOOT_EXTRA := \
    $(PRODUCT_OUT)/u-boot-unsigned.bin \
    $(PRODUCT_OUT)/u-boot.bin.sd.bin \
    $(PRODUCT_OUT)/u-boot.bin.usb.bl2 \
    $(PRODUCT_OUT)/u-boot.bin.usb.tpl

MAX3PRO_UBOOT_ARGS := \
    --top $(abspath .) \
    --src $(abspath $(MAX3PRO_UBOOT_SRC)) \
    --fip $(abspath $(MAX3PRO_UBOOT_FIP)) \
    --out $(abspath $(MAX3PRO_UBOOT_OUT)) \
    --dist $(abspath $(PRODUCT_OUT))

# The kernel's clang, only for U-Boot's host tools
ifneq ($(wildcard $(TARGET_KERNEL_CLANG_PATH)/bin/clang),)
MAX3PRO_UBOOT_ARGS += --clang $(abspath $(TARGET_KERNEL_CLANG_PATH))
endif
ifneq ($(KERNEL_MAKE_CMD),)
MAX3PRO_UBOOT_ARGS += --make $(abspath $(KERNEL_MAKE_CMD))
endif

# U-Boot is built with an aarch64 GCC, never clang: a clang-built U-Boot
# doesn't start on this board. build-u-boot.sh finds
# /usr/bin/aarch64-linux-gnu-gcc (sudo apt install gcc-aarch64-linux-gnu);
# MAX3PRO_UBOOT_CROSS=/path/to/prefix- (make or environment) picks another.
MAX3PRO_UBOOT_CROSS ?=

# Inputs that decide what U-Boot contains
MAX3PRO_UBOOT_DEPS := \
    $(MAX3PRO_UBOOT_SCRIPT) \
    device/amlogic/common/bootloader/VERSIONS \
    $(wildcard device/amlogic/common/patches/uboot/*.patch) \
    $(wildcard \
        $(MAX3PRO_UBOOT_SRC)/configs/max3pro_android_defconfig \
        $(MAX3PRO_UBOOT_SRC)/include/configs/max3pro_android.h \
        $(MAX3PRO_UBOOT_SRC)/include/configs/meson64.h \
        $(MAX3PRO_UBOOT_SRC)/board/amlogic/odroid-go-ultra/*.c \
        $(MAX3PRO_UBOOT_SRC)/arch/arm/dts/meson-g12b-odroid-go-ultra*.dts* \
        $(MAX3PRO_UBOOT_SRC)/arch/arm/mach-meson/*.c \
        $(MAX3PRO_UBOOT_SRC)/arch/arm/include/asm/arch-meson/*.h \
        $(MAX3PRO_UBOOT_SRC)/drivers/mmc/meson_gx_mmc.c \
        $(MAX3PRO_UBOOT_SRC)/Makefile \
        $(MAX3PRO_UBOOT_FIP)/odroid-go-ultra/Makefile)

$(MAX3PRO_UBOOT_BIN): PRIVATE_ARGS := $(MAX3PRO_UBOOT_ARGS)
$(MAX3PRO_UBOOT_BIN): $(MAX3PRO_UBOOT_DEPS)
	$(hide) MAX3PRO_UBOOT_CROSS=$(MAX3PRO_UBOOT_CROSS) bash $(MAX3PRO_UBOOT_SCRIPT) $(PRIVATE_ARGS)

# Rebuild U-Boot unconditionally (after editing other U-Boot sources)
.PHONY: max3pro-u-boot-rebuild
max3pro-u-boot-rebuild: PRIVATE_ARGS := $(MAX3PRO_UBOOT_ARGS)
max3pro-u-boot-rebuild:
	$(hide) MAX3PRO_UBOOT_CROSS=$(MAX3PRO_UBOOT_CROSS) bash $(MAX3PRO_UBOOT_SCRIPT) $(PRIVATE_ARGS)

$(MAX3PRO_UBOOT_EXTRA): $(MAX3PRO_UBOOT_BIN)

.PHONY: max3pro-u-boot
max3pro-u-boot: $(MAX3PRO_UBOOT_BIN) $(MAX3PRO_UBOOT_EXTRA)

droidcore: max3pro-u-boot

$(call dist-for-goals, dist_files, $(MAX3PRO_UBOOT_BIN) $(MAX3PRO_UBOOT_EXTRA))

endif
endif
endif
