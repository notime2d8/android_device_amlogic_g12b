/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <string>

#include "alsa/Mixer.h"

#include <aidl/android/media/audio/common/AudioDevice.h>

struct audio_route;

namespace aidl::android::hardware::audio::core::max3pro {

// Outputs on the independently registered RK817 and HDMI cards.
enum class Route { SPEAKER, HEADPHONE, HDMI };

// Finds cards by ALSA name and applies their separate libaudioroute paths.
class Routing {
  public:
    static constexpr int kPlaybackPcm = 0;  // One playback front-end per card

    static Routing& getInstance();

    // Speaker, headphones or HDMI for an AIDL output device. Anything else on
    // the primary module (should not happen) plays on the speaker.
    static Route routeForDevice(const ::aidl::android::media::audio::common::AudioDevice& device);

    // Returns -1 until the named card is available; retries on later calls.
    int cardForRoute(Route route);
    alsa::Mixer* codecMixer();

    // Switches the mixer to a route (no-op if already there).
    bool select(Route route);

    // The HDMI card has one playback PCM (FRDDR_B). While a direct HDMI
    // stream (multichannel PCM or IEC 61937) owns it, the primary stream on
    // HDMI closes its PCM and discards its mix in real time.
    void setHdmiDirectActive(bool active);
    bool hdmiDirectActive() const { return mHdmiDirectActive; }
    // Applies the "hdmi" path on the HDMI card, whatever the primary route is.
    bool enableHdmiPath();

  private:
    Routing();
    ~Routing();
    static const char* pathName(Route route);
    static int cardIndex(Route route);
    bool ensureCardLocked(int index);

    std::mutex mLock;
    int mCards[2] = {-1, -1};                   // guarded by mLock
    struct audio_route* mAudioRoutes[2] = {};    // guarded by mLock
    std::unique_ptr<alsa::Mixer> mCodecMixer;    // guarded by mLock
    bool mHaveRoute = false;                     // guarded by mLock
    Route mCurrent = Route::SPEAKER;            // guarded by mLock
    std::atomic<bool> mHdmiDirectActive{false};
};

}  // namespace aidl::android::hardware::audio::core::max3pro
