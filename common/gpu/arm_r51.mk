#
# Mali-G52 with Arm's r51p0 driver set, inherited by device.mk.
#
# gpu/setup-mali.sh puts the set into vendor/arm/mali/gpu (blob, gralloc)
# and the r51p0 driver into the kernel; build.sh runs it when they are
# missing. Without them the build stops here.
ifeq ($(and $(wildcard vendor/arm/mali/gpu/prebuilt/Android.bp),$(wildcard vendor/arm/mali/gpu/product/wsialloc/android/src/stablec/mapper/Android.bp)),)
$(error max3pro: the Arm r51p0 Mali set is not in vendor/arm/mali/gpu: run "bash device/amlogic/common/gpu/setup-mali.sh --kernel <folder with Arm's downloads>" (build.sh does it))
endif

# User-space driver (vendor/arm/mali/gpu/prebuilt): GLES 3.2, Vulkan 1.3,
# OpenCL 3.0. Installed as egl/libGLES_mali.so, hw/vulkan.mali.so, libOpenCL.so.
PRODUCT_PACKAGES += \
    libGLES_mali_arm \
    vulkan.mali_arm \
    libOpenCL_arm \
    libmax3pro_mali_r51_common_v3

# Arm gralloc (vendor/arm/mali/gpu/product): AIDL allocator 2 service, the
# stable-C mapper the framework uses, and the HIDL mapper 4.0 the r51p0 blob
# itself gets ("Failed to acquire IMapper service" without it). Each brings
# its own VINTF fragment.
PRODUCT_PACKAGES += \
    android.hardware.graphics.allocator-service \
    mapper.arm \
    android.hardware.graphics.mapper@4.0-impl-arm

# Scanout buffers from CMA: the Meson display has no IOMMU (also HW_COMPOSER
# buffers, see patches/gpu/gralloc/0003).
$(call soong_config_set_bool,arm_gralloc,gralloc_use_contiguous_display_memory,true)
# Framebuffer targets (client composition) always linear: every plane of both
# CRTCs can show them, only OSD1 of VIU1 decodes AFBC.
$(call soong_config_set_bool,arm_gralloc,gralloc_hwc_fb_disable_afbc,true)

# GPU AFBC and display AFBC for app buffers; see the header of g12b.xml for
# how the linear-only planes (OSD2, VIU2 / HDMI) are handled.
PRODUCT_COPY_FILES += \
    $(COMMON_PATH)/configs/gralloc/g12b.xml:$(TARGET_COPY_OUT_VENDOR)/etc/gralloc/g12b.xml

PRODUCT_VENDOR_PROPERTIES += \
    ro.hardware.vulkan=mali

# Vulkan 1.3 (Arm's mali_gpu.mk for the r51p0 package)
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.vulkan.version-1_3.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.version.xml \
    frameworks/native/data/etc/android.hardware.vulkan.compute-0.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.compute.xml \
    frameworks/native/data/etc/android.hardware.vulkan.level-1.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.level.xml \
    frameworks/native/data/etc/android.software.vulkan.deqp.level-2022-03-01.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.vulkan.deqp.level.xml \
    frameworks/native/data/etc/android.software.opengles.deqp.level-2022-03-01.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.opengles.deqp.level.xml \
    frameworks/native/data/etc/android.hardware.opengles.aep.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.opengles.aep.xml
