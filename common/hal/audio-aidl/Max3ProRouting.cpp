/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "AHAL_Max3ProRouting"

#include "Max3ProRouting.h"

#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <glob.h>
#include <cstring>
#include <tinyalsa/mixer.h>
#include <audio_route/audio_route.h>

#include <aidl/android/media/audio/common/AudioDeviceDescription.h>
#include <aidl/android/media/audio/common/AudioDeviceType.h>

using aidl::android::media::audio::common::AudioDevice;
using aidl::android::media::audio::common::AudioDeviceDescription;
using aidl::android::media::audio::common::AudioDeviceType;

namespace aidl::android::hardware::audio::core::max3pro {

namespace {
constexpr const char* kCardNames[] = {"RGB10-MAX-3-Pro", "HDMI"};
// The same RK817 codec card on the ODROID-GO Ultra (its device tree names it
// "Odroid GO Ultra"). The Go Ultra has no HDMI card.
constexpr const char* kBuiltinCardAltName = "Odroid GO Ultra";
constexpr const char* kMixerPaths[] = {"/vendor/etc/mixer_paths.xml",
                                      "/vendor/etc/mixer_paths.hdmi.xml"};

int findCard(const char* name) {
    glob_t controls{};
    if (glob("/dev/snd/controlC*", 0, nullptr, &controls) != 0) {
        globfree(&controls);
        return -1;
    }
    int result = -1;
    for (size_t i = 0; i < controls.gl_pathc; ++i) {
        const char* file = std::strrchr(controls.gl_pathv[i], '/');
        int card;
        if (file == nullptr || !::android::base::ParseInt(file + 9, &card) || card < 0) continue;
        struct mixer* mixer = mixer_open(card);
        if (mixer == nullptr) continue;
        const char* cardName = mixer_get_name(mixer);
        const bool match = cardName != nullptr && std::strcmp(cardName, name) == 0;
        mixer_close(mixer);
        if (match) {
            result = card;
            break;
        }
    }
    globfree(&controls);
    return result;
}
}  // namespace

// static
Routing& Routing::getInstance() {
    static Routing gInstance;
    return gInstance;
}

Routing::Routing() = default;

Routing::~Routing() {
    std::lock_guard l(mLock);
    for (auto* route : mAudioRoutes) {
        if (route != nullptr) audio_route_free(route);
    }
}

int Routing::cardIndex(Route route) {
    return route == Route::HDMI ? 1 : 0;
}

bool Routing::ensureCardLocked(int index) {
    if (mAudioRoutes[index] != nullptr) return true;
    int card = findCard(kCardNames[index]);
    if (card < 0 && index == 0) card = findCard(kBuiltinCardAltName);
    if (card < 0) {
        LOG(ERROR) << "ALSA card not available: " << kCardNames[index];
        return false;
    }
    auto* route = audio_route_init(card, kMixerPaths[index]);
    if (route == nullptr) {
        LOG(ERROR) << "cannot load " << kMixerPaths[index] << " for card " << card;
        return false;
    }
    mCards[index] = card;
    mAudioRoutes[index] = route;
    LOG(INFO) << "mixer paths loaded: " << kCardNames[index] << " card " << card << ", PCM 0";
    return true;
}

int Routing::cardForRoute(Route route) {
    std::lock_guard l(mLock);
    const int index = cardIndex(route);
    return ensureCardLocked(index) ? mCards[index] : -1;
}

alsa::Mixer* Routing::codecMixer() {
    std::lock_guard l(mLock);
    if (!ensureCardLocked(0)) return nullptr;
    if (!mCodecMixer) mCodecMixer = std::make_unique<alsa::Mixer>(mCards[0]);
    return mCodecMixer.get();
}

// static
const char* Routing::pathName(Route route) {
    switch (route) {
        case Route::HEADPHONE:
            return "headphone";
        case Route::HDMI:
            return "hdmi";
        case Route::SPEAKER:
        default:
            return "speaker";
    }
}

// static
Route Routing::routeForDevice(const AudioDevice& device) {
    const auto& type = device.type;
    if (type.connection == AudioDeviceDescription::CONNECTION_HDMI) {
        return Route::HDMI;
    }
    if (type.type == AudioDeviceType::OUT_HEADPHONE || type.type == AudioDeviceType::OUT_HEADSET) {
        return Route::HEADPHONE;
    }
    return Route::SPEAKER;
}

bool Routing::select(Route route) {
    std::lock_guard l(mLock);
    const int index = cardIndex(route);
    if (!ensureCardLocked(index)) return false;
    if (mHaveRoute && route == mCurrent) return true;
    // Leaving HDMI while a direct HDMI stream plays: keep its path enabled.
    if (mHaveRoute && !(mCurrent == Route::HDMI && mHdmiDirectActive)) {
        audio_route_reset_and_update_path(mAudioRoutes[cardIndex(mCurrent)], pathName(mCurrent));
    }
    audio_route_apply_and_update_path(mAudioRoutes[index], pathName(route));
    mCurrent = route;
    mHaveRoute = true;
    LOG(INFO) << "route: " << pathName(route) << ", card " << mCards[index] << ", PCM 0";
    return true;
}

void Routing::setHdmiDirectActive(bool active) {
    mHdmiDirectActive = active;
    LOG(INFO) << "direct HDMI stream " << (active ? "owns" : "released") << " the HDMI PCM";
}

bool Routing::enableHdmiPath() {
    std::lock_guard l(mLock);
    const int index = cardIndex(Route::HDMI);
    if (!ensureCardLocked(index)) return false;
    // Already applied when the primary stream is on HDMI.
    if (mHaveRoute && mCurrent == Route::HDMI) return true;
    audio_route_apply_and_update_path(mAudioRoutes[index], pathName(Route::HDMI));
    return true;
}

}  // namespace aidl::android::hardware::audio::core::max3pro
