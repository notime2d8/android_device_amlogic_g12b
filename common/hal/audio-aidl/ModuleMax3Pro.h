/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "core-impl/Module.h"
#include "HdmiAudio.h"

namespace aidl::android::hardware::audio::core {

// The "default" (primary) module: AOSP's ModulePrimary, except that PCM
// output streams are StreamOutMax3Pro (speaker / headphone / HDMI routing).
// ModulePrimary is final, so this also supplies the external-device hook for
// the fixed HDMI and wired-headphone profiles in the device audio policy.
class ModuleMax3Pro final : public Module {
  public:
    explicit ModuleMax3Pro(std::unique_ptr<Configuration>&& config);

    ndk::ScopedAStatus getFlushFromFrameSupport(
            const ::aidl::android::media::audio::common::AudioPortConfig& in_config,
            ::aidl::android::media::audio::common::FlushFromFrameSupport* _aidl_return) override;

    // Mix ports of the Max 3 Pro policy that play directly on HDMI.
    static constexpr const char* kHdmiMultichannelPort = "hdmi multichannel";
    static constexpr const char* kHdmiPassthroughPort = "hdmi passthrough";
    // Handheld Settings switch for the low-latency (FastMixer) primary output.
    static constexpr const char* kLowLatencyProperty = "persist.sys.max3pro.audio.low_latency";

  protected:
    ndk::ScopedAStatus connectExternalDevice(
            const ::aidl::android::media::audio::common::AudioPort& in_templateIdAndAdditionalData,
            ::aidl::android::media::audio::common::AudioPort* _aidl_return) override;
    ndk::ScopedAStatus populateConnectedDevicePort(
            ::aidl::android::media::audio::common::AudioPort* audioPort,
            int32_t nextPortId) override;

    ndk::ScopedAStatus getTelephony(std::shared_ptr<ITelephony>* _aidl_return) override;

    ndk::ScopedAStatus calculateBufferSizeFrames(
            const ::aidl::android::media::audio::common::AudioFormatDescription& format,
            const ::aidl::android::media::audio::common::AudioIoFlags& flags, int32_t latencyMs,
            int32_t sampleRateHz, int32_t* bufferSizeFrames) override;
    ndk::ScopedAStatus createInputStream(
            StreamContext&& context,
            const ::aidl::android::hardware::audio::common::SinkMetadata& sinkMetadata,
            const std::vector<::aidl::android::media::audio::common::MicrophoneInfo>& microphones,
            std::shared_ptr<StreamIn>* result) override;
    ndk::ScopedAStatus createOutputStream(
            StreamContext&& context,
            const ::aidl::android::hardware::audio::common::SourceMetadata& sourceMetadata,
            const std::optional<::aidl::android::media::audio::common::AudioOffloadInfo>&
                    offloadInfo,
            std::shared_ptr<StreamOut>* result) override;
    ndk::ScopedAStatus createMmapBuffer(
            const ::aidl::android::media::audio::common::AudioPortConfig& portConfig,
            int32_t bufferSizeFrames, int32_t frameSizeBytes, MmapBufferDescriptor* desc) override;
    int32_t getNominalLatencyMs(
            const ::aidl::android::media::audio::common::AudioPortConfig& portConfig) override;

  private:
    ChildInterface<ITelephony> mTelephony;
    // Read from the ELD when HDMI connects (Binder thread).
    max3pro::HdmiCapabilities mHdmiCaps;
};

}  // namespace aidl::android::hardware::audio::core
