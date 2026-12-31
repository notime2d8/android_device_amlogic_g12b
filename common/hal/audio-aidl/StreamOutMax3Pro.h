/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <atomic>
#include <optional>
#include <vector>

#include "core-impl/StreamPrimary.h"
#include "Max3ProRouting.h"

struct pcm;

namespace aidl::android::hardware::audio::core {

// Primary output stream for the RGB10 Max 3 Pro: AOSP's StreamOutPrimary
// (ALSA through a MonoPipe) plus routing by device type.
//
// The stock stream needs an ALSA device address, which headphones and HDMI don't have.
// This one picks the card from the device type, and reopens ALSA when it changes.
//
// Low-latency mode (persist.sys.max3pro.audio.low_latency) writes straight to ALSA with
// small periods, without the MonoPipe.
class StreamOutMax3Pro final : public StreamOut,
                               public StreamPrimary,
                               public StreamOutHwVolumeHelper {
  public:
    friend class ndk::SharedRefBase;
    StreamOutMax3Pro(StreamContext&& context,
                     const ::aidl::android::hardware::audio::common::SourceMetadata& sourceMetadata,
                     const std::optional<::aidl::android::media::audio::common::AudioOffloadInfo>&
                             offloadInfo);

    ~StreamOutMax3Pro();

    // Methods of 'DriverInterface', called on the worker thread.
    ::android::status_t drain(StreamDescriptor::DrainMode mode) override;
    ::android::status_t flush() override;
    ::android::status_t pause() override;
    ::android::status_t standby() override;
    ::android::status_t start() override;
    ::android::status_t transfer(void* buffer, size_t frameCount, size_t* actualFrameCount,
                                 int32_t* latencyMs) override;
    void shutdown() override;

    // A buffer shorter than this (in ms) on a FAST primary output selects
    // the low-latency ALSA path.
    static constexpr int kLowLatencyMaxBufferMs = 10;

    // Called on a Binder thread when the stream is routed.
    ndk::ScopedAStatus setConnectedDevices(const ConnectedDevices& devices) override;

  protected:
    std::vector<alsa::DeviceProfile> getDeviceProfiles() override;

  private:
    void onClose(StreamDescriptor::State) override { defaultOnClose(); }

    ndk::ScopedAStatus getHwVolume(std::vector<float>* _aidl_return) override;
    ndk::ScopedAStatus setHwVolume(const std::vector<float>& in_channelVolumes) override;

    // Opens / closes ALSA on mOpenRoute's card, by the path of this mode.
    ::android::status_t startAlsa();
    void stopAlsa();
    ::android::status_t openLowLatency();
    void closeLowLatency();

    // Reopens ALSA on the target route's card when requested.
    ::android::status_t reopenIfNeeded(bool restart);
    // True while a direct HDMI stream owns the HDMI PCM and this stream is
    // routed to HDMI: the mix is dropped in real time instead of written.
    bool mustYieldHdmi() const;
    ::android::status_t transferYielded(size_t frameCount, size_t* actualFrameCount,
                                        int32_t* latencyMs);

    const bool mLowLatency;
    std::atomic<max3pro::Route> mTargetRoute{max3pro::Route::SPEAKER};
    std::atomic<bool> mReopen{false};
    std::atomic<bool> mOnHdmi{false};
    // Worker thread only: the card route the ALSA proxies are opened on.
    max3pro::Route mOpenRoute = max3pro::Route::SPEAKER;
    // Worker thread only: ALSA is closed for a direct HDMI stream.
    bool mYielded = false;
    int64_t mYieldStartNs = 0;
    int64_t mYieldedFrames = 0;
    // Worker thread only: the low-latency PCM.
    struct pcm* mLowLatencyPcm = nullptr;
};

}  // namespace aidl::android::hardware::audio::core
