/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <mutex>
#include <optional>
#include <vector>

#include "core-impl/Stream.h"

struct pcm;

namespace aidl::android::hardware::audio::core {

// Direct output on the HDMI card (Max 3 Pro), for the "hdmi multichannel"
// and "hdmi passthrough" mix ports:
//  - multichannel: 16-bit LPCM, stereo / 5.1 / 7.1, reordered into the ALSA
//    channel map that hdmi-codec reports for the sink;
//  - passthrough (AUDIO_OUTPUT_FLAG_IEC958_NONAUDIO): IEC 61937 bursts that
//    AudioFlinger's SpdifStreamOut wraps, written bit-exact with the HDMI
//    channel status marked non-audio.
// Writes block on ALSA, which paces the stream. The HDMI card has a single
// playback PCM, so the stream takes it from the primary stream while it is
// open (see Routing::setHdmiDirectActive).
class StreamOutHdmiDirect final : public StreamOut,
                                  public StreamCommonImpl,
                                  public StreamOutHwVolumeHelper {
  public:
    friend class ndk::SharedRefBase;
    StreamOutHdmiDirect(
            StreamContext&& context,
            const ::aidl::android::hardware::audio::common::SourceMetadata& sourceMetadata,
            const std::optional<::aidl::android::media::audio::common::AudioOffloadInfo>&
                    offloadInfo);
    ~StreamOutHdmiDirect();

    // Methods of 'DriverInterface', called on the worker thread.
    ::android::status_t init(DriverCallbackInterface* callback) override;
    ::android::status_t drain(StreamDescriptor::DrainMode mode) override;
    ::android::status_t flush() override;
    ::android::status_t pause() override;
    ::android::status_t standby() override;
    ::android::status_t start() override;
    ::android::status_t transfer(void* buffer, size_t frameCount, size_t* actualFrameCount,
                                 int32_t* latencyMs) override;
    void shutdown() override;

  private:
    void onClose(StreamDescriptor::State) override { defaultOnClose(); }

    ndk::ScopedAStatus getHwVolume(std::vector<float>* _aidl_return) override;
    ndk::ScopedAStatus setHwVolume(const std::vector<float>& in_channelVolumes) override;

    ::android::status_t openPcm();
    void closePcm();

    const bool mNonAudio;
    const int mChannels;
    const int mChannelLayoutMask;
    const int mSampleRate;

    std::mutex mVolumeLock;  // mHwVolumes: Binder thread vs worker thread

    // Worker thread only.
    int mCard = -1;
    struct pcm* mPcm = nullptr;
    std::vector<int> mChannelOrder;  // ALSA slot -> Android channel, empty if identity
    std::vector<int16_t> mScratch;
};

}  // namespace aidl::android::hardware::audio::core
