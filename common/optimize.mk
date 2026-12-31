#
# Build and runtime tuning for 2 GB of RAM, from the Rockchip handheld trees.
#

# ---- Compile the always-running UI at full speed ----
# SystemUI, Settings and the launcher are AOT-compiled with "speed" instead of
# a profile, so they don't JIT (or run interpreted) while games use the CPU.
PRODUCT_DEXPREOPT_SPEED_APPS += \
    SystemUI \
    Settings \
    DocumentsUI \
    TrebuchetQuickStep \
    Launcher3QuickStep

# Boot image and system_server compiled from profiles (smaller, faster
# startup than "everything").
PRODUCT_USE_PROFILE_FOR_BOOT_IMAGE := true
PRODUCT_DEX_PREOPT_BOOT_IMAGE_PROFILE_LOCATION := frameworks/base/boot/boot-image-profile.txt
PRODUCT_SYSTEM_SERVER_COMPILER_FILTER := speed-profile

# Ship .dm files and always preopt extracted APKs (GMS modules), so first
# boot has less to compile.
PRODUCT_DEX_PREOPT_GENERATE_DM_FILES := true
PRODUCT_ALWAYS_PREOPT_EXTRACTED_APK := true

# ---- First boot / OTA: don't compile everything at once ----
# On 2 GB, dexopting all apps during boot can run out of memory. Verify only;
# background dexopt compiles them (speed-profile) when the device is idle and
# charging. App installs keep the normal compiler filter.
PRODUCT_SYSTEM_PROPERTIES += \
    pm.dexopt.boot=verify \
    pm.dexopt.boot-after-mainline-update=verify \
    pm.dexopt.first-boot=verify

# Skip odsign's check of the on-device ART artifacts at boot (no AVB/TEE
# on this board anyway), as on the Rockchip handhelds.
PRODUCT_SYSTEM_PROPERTIES += \
    ro.odsign.skip_verification=1

# ---- Fewer background services and less tracing ----
# The system text classifier (smart text selection) loads ML models into
# every app that shows text.
PRODUCT_SYSTEM_PROPERTIES += \
    config.disable_systemtextclassifier=true

PRODUCT_PROPERTY_OVERRIDES += \
    debug.atrace.tags.enableflags=0 \
    persist.vendor.verbose_logging_enabled=false

# ---- Smaller system image ----
# No debug ART runtime, less Java debug info. Stack traces are unaffected;
# only JDWP (debugger) sees less.
PRODUCT_ART_TARGET_INCLUDE_DEBUG_BUILD := false
PRODUCT_MINIMIZE_JAVA_DEBUG_INFO := true
PRODUCT_SYSTEM_SERVER_DEBUG_INFO := false

