/*
 * Copyright (C) 2023 The Android Open Source Project
 * Copyright (C) 2026 The LineageOS Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// Copy of hardware/interfaces/audio/aidl/default/ModulePrimary.cpp with the
// class renamed and StreamOutPrimary replaced by StreamOutMax3Pro.

#include <vector>

#define LOG_TAG "AHAL_ModuleMax3Pro"
#include <Log.h>
#include <android-base/properties.h>
#include <Utils.h>
#include <aidl/android/media/audio/common/AudioDeviceDescription.h>
#include <aidl/android/media/audio/common/AudioDeviceType.h>

#include <error/expected_utils.h>

#include "core-impl/Configuration.h"
#include "core-impl/utils.h"
#include "ModuleMax3Pro.h"
#include "Max3ProRouting.h"
#include "StreamOutHdmiDirect.h"
#include "StreamOutMax3Pro.h"
#include "core-impl/StreamMmapStub.h"
#include "core-impl/StreamOffloadStub.h"
#include "core-impl/StreamPrimary.h"
#include "core-impl/StreamStub.h"
#include "core-impl/Telephony.h"

using aidl::android::hardware::audio::common::areAllBitPositionFlagsSet;
using aidl::android::hardware::audio::common::isBitPositionFlagSet;
using aidl::android::hardware::audio::common::hasMmapFlag;
using aidl::android::hardware::audio::common::SinkMetadata;
using aidl::android::hardware::audio::common::SourceMetadata;
using aidl::android::hardware::audio::core::StreamDescriptor;
using aidl::android::media::audio::common::AudioInputFlags;
using aidl::android::media::audio::common::AudioIoFlags;
using aidl::android::media::audio::common::AudioOffloadInfo;
using aidl::android::media::audio::common::AudioOutputFlags;
using aidl::android::media::audio::common::AudioPort;
using aidl::android::media::audio::common::AudioPortConfig;
using aidl::android::media::audio::common::AudioPortExt;
using aidl::android::media::audio::common::FlushFromFrameSupport;
using aidl::android::media::audio::common::MicrophoneInfo;

namespace aidl::android::hardware::audio::core {

ModuleMax3Pro::ModuleMax3Pro(std::unique_ptr<Configuration>&& config)
    : Module(Type::DEFAULT, std::move(config)) {
    // Load the mixer defaults and start on the speaker.
    max3pro::Routing::getInstance().select(max3pro::Route::SPEAKER);
    // A direct HDMI stream of a previous HAL instance may have left the
    // channel status marked non-audio.
    if (const int hdmiCard = max3pro::Routing::getInstance().cardForRoute(max3pro::Route::HDMI);
        hdmiCard >= 0) {
        max3pro::setHdmiNonAudio(hdmiCard, false);
    }
}

namespace {
bool isHdmiDirectPort(const std::string& name) {
    return name == ModuleMax3Pro::kHdmiMultichannelPort ||
           name == ModuleMax3Pro::kHdmiPassthroughPort;
}
}  // namespace

ndk::ScopedAStatus ModuleMax3Pro::connectExternalDevice(const AudioPort& in_templateIdAndAdditionalData,
                                                        AudioPort* _aidl_return) {
    using ::aidl::android::media::audio::common::AudioDeviceDescription;
    RETURN_STATUS_IF_ERROR(
            Module::connectExternalDevice(in_templateIdAndAdditionalData, _aidl_return));
    if (_aidl_return->ext.getTag() != AudioPortExt::Tag::device ||
        _aidl_return->ext.get<AudioPortExt::Tag::device>().device.type.connection !=
                AudioDeviceDescription::CONNECTION_HDMI) {
        return ndk::ScopedAStatus::ok();
    }
    // The base module gave every dynamic mix port all of the HDMI profiles.
    // The multichannel port only plays PCM; the passthrough port (flagged
    // IEC958_NONAUDIO) only the encoded formats and their IEC 61937 carrier,
    // so the policy never sends PCM there.
    for (auto& port : getConfig().ports) {
        if (port.ext.getTag() != AudioPortExt::Tag::mix) continue;
        if (port.name == kHdmiMultichannelPort) {
            port.profiles = mHdmiCaps.pcm;
        } else if (port.name == kHdmiPassthroughPort) {
            port.profiles = mHdmiCaps.encoded;
            port.profiles.insert(port.profiles.end(), mHdmiCaps.iecCarrier.begin(),
                                 mHdmiCaps.iecCarrier.end());
        } else {
            continue;
        }
        LOG(INFO) << __func__ << ": " << port.name << ": " << port.profiles.size()
                  << " profiles";
    }
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ModuleMax3Pro::populateConnectedDevicePort(AudioPort* audioPort,
                                                           int32_t nextPortId) {
    using ::aidl::android::media::audio::common::AudioDeviceDescription;
    using ::aidl::android::media::audio::common::AudioDeviceType;
    if (audioPort->ext.getTag() != AudioPortExt::Tag::device) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    const auto& type = audioPort->ext.get<AudioPortExt::Tag::device>().device.type;
    // HDMI with dynamic profiles (Max 3 Pro policy): what the sink's ELD
    // advertises, LPCM up to 7.1 and AC-3 / E-AC-3 / DTS passthrough.
    if (type.connection == AudioDeviceDescription::CONNECTION_HDMI &&
        audioPort->profiles.empty()) {
        mHdmiCaps = max3pro::readHdmiCapabilities(
                max3pro::Routing::getInstance().cardForRoute(max3pro::Route::HDMI));
        audioPort->profiles = mHdmiCaps.all();
        return ndk::ScopedAStatus::ok();
    }
    // These external outputs have fixed 48 kHz stereo PCM profiles in the
    // device policy. The base module rejects every nonempty connection type.
    if (type.connection == AudioDeviceDescription::CONNECTION_HDMI ||
        type.type == AudioDeviceType::OUT_HEADPHONE ||
        type.type == AudioDeviceType::OUT_HEADSET) {
        if (audioPort->profiles.empty()) {
            return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
        }
        return ndk::ScopedAStatus::ok();
    }
    return Module::populateConnectedDevicePort(audioPort, nextPortId);
}

ndk::ScopedAStatus ModuleMax3Pro::getTelephony(std::shared_ptr<ITelephony>* _aidl_return) {
    if (!mTelephony) {
        mTelephony = ndk::SharedRefBase::make<Telephony>();
    }
    *_aidl_return = mTelephony.getInstance();
    LOG(DEBUG) << __func__
               << ": returning instance of ITelephony: " << _aidl_return->get()->asBinder().get();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ModuleMax3Pro::calculateBufferSizeFrames(
        const ::aidl::android::media::audio::common::AudioFormatDescription& format,
        const ::aidl::android::media::audio::common::AudioIoFlags& flags, int32_t latencyMs,
        int32_t sampleRateHz, int32_t* bufferSizeFrames) {
    if ((format.type != ::aidl::android::media::audio::common::AudioFormatType::PCM &&
         StreamOffloadStub::getSupportedEncodings().count(format.encoding)) ||
        common::isPcmOffload(format, flags)) {
        *bufferSizeFrames = sampleRateHz / 2;  // 1/2 of a second.
        return ndk::ScopedAStatus::ok();
    }
    return Module::calculateBufferSizeFrames(format, flags, latencyMs, sampleRateHz,
                                             bufferSizeFrames);
}

ndk::ScopedAStatus ModuleMax3Pro::createInputStream(StreamContext&& context,
                                                    const SinkMetadata& sinkMetadata,
                                                    const std::vector<MicrophoneInfo>& microphones,
                                                    std::shared_ptr<StreamIn>* result) {
    if (context.isMmap()) {
        // "Stub" is used because there is no support for MMAP audio I/O on CVD.
        return createStreamInstance<StreamInMmapStub>(result, std::move(context), sinkMetadata,
                                                      microphones);
    }
    return createStreamInstance<StreamInPrimary>(result, std::move(context), sinkMetadata,
                                                 microphones);
}

ndk::ScopedAStatus ModuleMax3Pro::createOutputStream(
        StreamContext&& context, const SourceMetadata& sourceMetadata,
        const std::optional<AudioOffloadInfo>& offloadInfo, std::shared_ptr<StreamOut>* result) {
    if (context.isMmap()) {
        // "Stub" is used because there is no support for MMAP audio I/O on CVD.
        return createStreamInstance<StreamOutMmapStub>(result, std::move(context), sourceMetadata,
                                                       offloadInfo);
    } else if (areAllBitPositionFlagsSet(
                       context.getFlags().get<AudioIoFlags::output>(),
                       {AudioOutputFlags::COMPRESS_OFFLOAD, AudioOutputFlags::NON_BLOCKING})) {
        // "Stub" is used because there is no actual decoder. The stream just
        // extracts the clip duration from the media file header and simulates
        // playback over time.
        if (context.getSampleRate() <= 0) {
            LOG(ERROR) << __func__
                       << ": Invalid sample rate for offload stream: " << context.getSampleRate();
            return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        }

        return createStreamInstance<StreamOutOffloadStub>(result, std::move(context),
                                                          sourceMetadata, offloadInfo);
    }

    const auto& activeConfigs = getConfig().portConfigs;
    int32_t handle = context.getMixPortHandle();
    auto it = std::find_if(activeConfigs.begin(), activeConfigs.end(), [&](const auto& config) {
        return config.ext.getTag() == AudioPortExt::Tag::mix &&
               config.ext.template get<AudioPortExt::Tag::mix>().handle == handle;
    });
    if (it != activeConfigs.end()) {
        int32_t portId = it->portId;
        auto& ports = getConfig().ports;
        auto foundPort = findById(ports, portId);
        if (foundPort != ports.end() && foundPort->name == internal::kPortNameTelephonyTx) {
            return createStreamInstance<StreamOutTelephonyStub>(result, std::move(context),
                                                                sourceMetadata, offloadInfo);
        }
        if (foundPort != ports.end() && isHdmiDirectPort(foundPort->name)) {
            if (context.getFormat().type !=
                ::aidl::android::media::audio::common::AudioFormatType::PCM) {
                // No decoder here: AudioFlinger then reopens the stream as
                // IEC 61937 wrapped in PCM 16 bit stereo (SpdifStreamOut).
                LOG(INFO) << __func__ << ": " << foundPort->name << ": "
                          << context.getFormat().toString() << " only as IEC 61937";
                return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
            }
            return createStreamInstance<StreamOutHdmiDirect>(result, std::move(context),
                                                             sourceMetadata, offloadInfo);
        }
    }

    return createStreamInstance<StreamOutMax3Pro>(result, std::move(context), sourceMetadata,
                                                  offloadInfo);
}

ndk::ScopedAStatus ModuleMax3Pro::createMmapBuffer(const AudioPortConfig& portConfig,
                                                   int32_t bufferSizeFrames, int32_t frameSizeBytes,
                                                   MmapBufferDescriptor* desc) {
    const size_t bufferSizeBytes = static_cast<size_t>(bufferSizeFrames) * frameSizeBytes;
    // The actual mmap buffer for I/O is created after the stream exits standby, via
    // 'IStreamCommon.createMmapBuffer'. But we must return a valid file descriptor here because
    // 'MmapBufferDescriptor' can not contain a "null" fd.
    const std::string regionName =
            std::string("mmap-sim-o-") +
            std::to_string(portConfig.ext.get<AudioPortExt::Tag::mix>().handle);
    int fd = ashmem_create_region(regionName.c_str(), bufferSizeBytes);
    if (fd < 0) {
        PLOG(ERROR) << __func__ << ": failed to create shared memory region of " << bufferSizeBytes
                    << " bytes";
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }
    desc->sharedMemory.fd = ndk::ScopedFileDescriptor(fd);
    desc->sharedMemory.size = bufferSizeBytes;
    desc->burstSizeFrames = bufferSizeFrames / 4;
    desc->flags = 1 << MmapBufferDescriptor::FLAG_INDEX_APPLICATION_SHAREABLE;
    LOG(DEBUG) << __func__ << ": " << desc->toString();
    return ndk::ScopedAStatus::ok();
}

int32_t ModuleMax3Pro::getNominalLatencyMs(const AudioPortConfig& portConfig) {
    // Low-latency audio (Handheld Settings, off by default): a ~5 ms buffer
    // on the FAST primary output makes AudioFlinger run its FastMixer there
    // (it does when the HAL buffer is under 20 ms), and StreamOutMax3Pro
    // writes to ALSA directly. Read when the output opens; Handheld Settings
    // restarts the audio HAL (and with it audioserver) to apply a change.
    static constexpr int32_t kFastMixerLatencyMs = 5;
    if (portConfig.flags.has_value() &&
        portConfig.flags->getTag() == AudioIoFlags::Tag::output &&
        isBitPositionFlagSet(portConfig.flags->get<AudioIoFlags::Tag::output>(),
                             AudioOutputFlags::FAST) &&
        !hasMmapFlag(portConfig.flags.value()) &&
        ::android::base::GetBoolProperty(kLowLatencyProperty, false)) {
        return kFastMixerLatencyMs;
    }
    static constexpr int32_t kLowLatencyMs = 10;
    // 85 ms is chosen considering 4096 frames @ 48 kHz. This is the value which allows
    // the virtual Android device implementation to pass CTS. Hardware implementations
    // should have significantly lower latency.
    static constexpr int32_t kStandardLatencyMs = 85;
    return hasMmapFlag(portConfig.flags.value()) ? kLowLatencyMs : kStandardLatencyMs;
}

ndk::ScopedAStatus ModuleMax3Pro::getFlushFromFrameSupport(const AudioPortConfig& in_config,
                                                           FlushFromFrameSupport* _aidl_return) {
    LOG(DEBUG) << __func__ << ": config=" << in_config.toString();
    if (!in_config.flags.has_value() || !in_config.format.has_value()) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    *_aidl_return = common::isPcmOffload(in_config.format.value(), in_config.flags.value())
                            ? FlushFromFrameSupport::SUPPORTED
                            : FlushFromFrameSupport::UNSUPPORTED;
    return ndk::ScopedAStatus::ok();
}

}  // namespace aidl::android::hardware::audio::core
