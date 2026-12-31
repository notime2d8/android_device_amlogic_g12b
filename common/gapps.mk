#
# Optional Google apps, off by default and not included. With WITH_GAPPS=true and
# MindTheGapps in vendor/gapps, this adds Play Store and Play Services only.
# MAX3PRO_GAPPS_SETUPWIZARD=true also adds Google's setup wizard.
#
# Inherit this before device-common.mk, which reads both variables.
#

WITH_GAPPS ?= false
MAX3PRO_GAPPS_SETUPWIZARD ?= false

ifeq ($(WITH_GAPPS),true)
ifneq ($(wildcard vendor/gapps/arm64/Android.bp),)

PRODUCT_SOONG_NAMESPACES += \
    vendor/gapps/arm64 \
    vendor/gapps/common \
    vendor/gapps/overlay

# Core: Play Services (APEX), Play Store, Services Framework
PRODUCT_PACKAGES += \
    com.google.android.gmssystem.prodvic \
    allowed_apex_com.google.android.gmssystem.xml \
    GoogleServicesFramework \
    Phonesky

# Google setup wizard (see MAX3PRO_GAPPS_SETUPWIZARD above)
ifeq ($(MAX3PRO_GAPPS_SETUPWIZARD),true)
PRODUCT_PACKAGES += \
    SetupWizard \
    GooglePartnerSetup \
    GmsSetupWizardOverlay
endif

# Swipe typing library for the AOSP keyboard
PRODUCT_PACKAGES += \
    libjni_latinimegoogle

# Permissions, sysconfig and certificates the apps above need
PRODUCT_PACKAGES += \
    default-permissions-google.xml \
    default-permissions-mtg.xml \
    gapps.rc \
    gms_fsverity_cert.der \
    google-hiddenapi-package-allowlist.xml \
    google.xml \
    privapp-permissions-google-product.xml \
    privapp-permissions-google-system_ext.xml \
    privapp-permissions-mtg.xml \
    sysconfig-mtg.xml

# Framework, Settings and SettingsProvider overlays for GMS
PRODUCT_PACKAGES += \
    GmsOverlay \
    GmsSettingsOverlay \
    GmsSettingsProviderOverlay

endif
endif
