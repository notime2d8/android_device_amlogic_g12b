/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Lights HAL for the Powkiddy RGB10 Max 3 Pro. Android sets the screen
 * brightness through the BACKLIGHT light; this writes it to the
 * pwm-backlight device, scaled to its max_brightness.
 */

#include <aidl/android/hardware/light/BnLights.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/strings.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include <dirent.h>

#include <cstdlib>

#include <mutex>
#include <string>
#include <vector>

using ::aidl::android::hardware::light::BnLights;
using ::aidl::android::hardware::light::HwLight;
using ::aidl::android::hardware::light::HwLightState;
using ::aidl::android::hardware::light::LightType;
using ::ndk::ScopedAStatus;
using ::ndk::SharedRefBase;

namespace {

constexpr const char* kBacklightClass = "/sys/class/backlight";

// First (normally only) backlight device, e.g. /sys/class/backlight/backlight
std::string findBacklight() {
    DIR* dir = opendir(kBacklightClass);
    if (dir == nullptr) return "";
    std::string found;
    while (struct dirent* de = readdir(dir)) {
        if (de->d_name[0] == '.') continue;
        found = std::string(kBacklightClass) + "/" + de->d_name;
        break;
    }
    closedir(dir);
    return found;
}

int readInt(const std::string& path, int def) {
    std::string value;
    if (!android::base::ReadFileToString(path, &value)) return def;
    return std::atoi(android::base::Trim(value).c_str());
}

// ARGB colour -> perceived brightness 0-255
int colorToBrightness(int color) {
    int r = (color >> 16) & 0xFF;
    int g = (color >> 8) & 0xFF;
    int b = color & 0xFF;
    return (77 * r + 150 * g + 29 * b) >> 8;
}

class Lights : public BnLights {
  public:
    Lights() {
        mBacklight = findBacklight();
        if (mBacklight.empty()) {
            LOG(ERROR) << "No backlight device in " << kBacklightClass;
        } else {
            mMaxBrightness = readInt(mBacklight + "/max_brightness", 255);
            LOG(INFO) << "Backlight " << mBacklight << ", max " << mMaxBrightness;
        }
        HwLight light{};
        light.id = 0;
        light.type = LightType::BACKLIGHT;
        light.ordinal = 0;
        mLights.push_back(light);
    }

    ScopedAStatus setLightState(int id, const HwLightState& state) override {
        if (id != 0) return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        if (mBacklight.empty()) return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);

        int level = colorToBrightness(state.color);
        int value = level * mMaxBrightness / 255;
        // Keep the panel lit at the lowest slider position
        if (level > 0 && value == 0) value = 1;

        std::lock_guard<std::mutex> lock(mLock);
        if (!android::base::WriteStringToFile(std::to_string(value),
                                              mBacklight + "/brightness")) {
            PLOG(ERROR) << "Failed to write " << mBacklight << "/brightness";
            return ScopedAStatus::fromServiceSpecificError(-1);
        }
        return ScopedAStatus::ok();
    }

    ScopedAStatus getLights(std::vector<HwLight>* lights) override {
        *lights = mLights;
        return ScopedAStatus::ok();
    }

  private:
    std::mutex mLock;
    std::string mBacklight;
    int mMaxBrightness = 255;
    std::vector<HwLight> mLights;
};

}  // namespace

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    std::shared_ptr<Lights> lights = SharedRefBase::make<Lights>();
    const std::string instance = std::string() + Lights::descriptor + "/default";
    binder_status_t status =
            AServiceManager_addService(lights->asBinder().get(), instance.c_str());
    CHECK_EQ(status, STATUS_OK);
    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;  // should not be reached
}
