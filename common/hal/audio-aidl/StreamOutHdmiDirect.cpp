/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "AHAL_StreamOutHdmiDirect"

#include "StreamOutHdmiDirect.h"

#include <algorithm>
#include <cmath>

#include <Log.h>
#include <Utils.h>
#include <error/Result.h>
#include <error/expected_utils.h>
#include <tinyalsa/pcm.h>

#include <aidl/android/media/audio/common/AudioFormatType.h>
#include <aidl/android/media/audio/common/PcmType.h>

#include "HdmiAudio.h"
#include "Max3ProRouting.h"

using aidl::android::hardware::audio::common::getChannelCount;
using aidl::android::hardware::audio::common::isBitPositionFlagSet;
using aidl::android::hardware::audio::common::SourceMetadata;
using aidl::android::media::audio::common::AudioChannelLayout;
using aidl::android::media::audio::common::AudioFormatType;
using aidl::android::media::audio::common::AudioIoFlags;
using aidl::android::media::audio::common::AudioOffloadInfo;
using aidl::android::media::audio::common::AudioOutputFlags;
using aidl::android::media::audio::common::PcmType;

namespace aidl::android::hardware::audio::core {

using max3pro::Route;
using max3pro::Routing;

namespace {

bool isNonAudio(const StreamContext& context) {
    const auto& flags = context.getFlags();
    return flags.getTag() == AudioIoFlags::Tag::output &&
           isBitPositionFlagSet(flags.get<AudioIoFlags::Tag::output>(),
                                AudioOutputFlags::IEC958_NONAUDIO);
}

int layoutMask(const AudioChannelLayout& layout) {
    return layout.getTag() == AudioChannelLayout::Tag::layoutMask
                   ? layout.get<AudioChannelLayout::Tag::layoutMask>()
                   : 0;
}

// How long open() waits for the primary stream to close the HDMI PCM. The
// primary stream notices on its next write, one mixer buffer (~20 ms) away.
constexpr int kOpenAttempts = 40;
constexpr useconds_t kOpenRetryUs = 25000;

}  // namespace

StreamOutHdmiDirect::StreamOutHdmiDirect(StreamContext&& context,
                                         const SourceMetadata& sourceMetadata,
                                         const std::optional<AudioOffloadInfo>& offloadInfo)
    : StreamOut(std::move(context), offloadInfo),
      StreamCommonImpl(&mContextInstance, sourceMetadata),
      StreamOutHwVolumeHelper(&mContextInstance),
      mNonAudio(isNonAudio(mContextInstance)),
      mChannels(static_cast<int>(getChannelCount(mContextInstance.getChannelLayout()))),
      mChannelLayoutMask(layoutMask(mContextInstance.getChannelLayout())),
      mSampleRate(mContextInstance.getSampleRate()) {
    LOG(INFO) << __func__ << ": " << (mNonAudio ? "IEC 61937" : "PCM") << ", " << mChannels
              << " ch, " << mSampleRate << " Hz";
}

StreamOutHdmiDirect::~StreamOutHdmiDirect() {
    cleanupWorker();
}

::android::status_t StreamOutHdmiDirect::init(DriverCallbackInterface* /*callback*/) {
    const auto format = mContext.getFormat();
    if (format.type != AudioFormatType::PCM || format.pcm != PcmType::INT_16_BIT) {
        LOG(ERROR) << __func__ << ": unsupported format " << format.toString();
        return ::android::NO_INIT;
    }
    if (mChannels < 1 || mChannels > 8 || (mNonAudio && mChannels != 2)) {
        LOG(ERROR) << __func__ << ": unsupported channel count " << mChannels;
        return ::android::NO_INIT;
    }
    return ::android::OK;
}

::android::status_t StreamOutHdmiDirect::openPcm() {
    if (mPcm != nullptr) return ::android::OK;
    mCard = Routing::getInstance().cardForRoute(Route::HDMI);
    if (mCard < 0) return ::android::NO_INIT;

    // Take the PCM from the primary stream, set the channel status before
    // hw_params (hdmi-codec copies it to dw-hdmi there), turn TOHDMITX on.
    Routing::getInstance().setHdmiDirectActive(true);
    if (!max3pro::setHdmiNonAudio(mCard, mNonAudio) && mNonAudio) {
        // A sink that is not told the samples are a bitstream plays noise.
        Routing::getInstance().setHdmiDirectActive(false);
        return ::android::NO_INIT;
    }
    Routing::getInstance().enableHdmiPath();

    // ~21 ms periods at 48 kHz, scaled with the rate (IEC 61937 E-AC-3 runs
    // at 192 kHz).
    const unsigned periodSize = 1024 * std::max(1, (mSampleRate + 47999) / 48000);
    struct pcm_config config = {
            .channels = static_cast<unsigned>(mChannels),
            .rate = static_cast<unsigned>(mSampleRate),
            .period_size = periodSize,
            .period_count = 4,
            .format = PCM_FORMAT_S16_LE,
    };
    for (int attempt = 0; attempt < kOpenAttempts; ++attempt) {
        struct pcm* pcm = pcm_open(mCard, Routing::kPlaybackPcm, PCM_OUT | PCM_MONOTONIC, &config);
        if (pcm != nullptr && pcm_is_ready(pcm)) {
            mPcm = pcm;
            break;
        }
        if (attempt == kOpenAttempts - 1) {
            LOG(ERROR) << __func__ << ": cannot open HDMI card " << mCard << " PCM "
                       << Routing::kPlaybackPcm << ": " << (pcm ? pcm_get_error(pcm) : "no pcm");
        }
        if (pcm != nullptr) pcm_close(pcm);
        usleep(kOpenRetryUs);
    }
    if (mPcm == nullptr) {
        if (mNonAudio) max3pro::setHdmiNonAudio(mCard, false);
        Routing::getInstance().setHdmiDirectActive(false);
        return ::android::NO_INIT;
    }
    mChannelOrder = mNonAudio ? std::vector<int>{}
                              : max3pro::hdmiChannelOrder(mCard, mChannelLayoutMask, mChannels);
    LOG(INFO) << __func__ << ": HDMI card " << mCard << " open, " << mChannels << " ch "
              << mSampleRate << " Hz" << (mNonAudio ? ", IEC 61937" : "");
    return ::android::OK;
}

void StreamOutHdmiDirect::closePcm() {
    if (mPcm == nullptr) return;
    pcm_close(mPcm);
    mPcm = nullptr;
    // Clear the non-audio bit before the primary stream reopens the PCM.
    if (mNonAudio) max3pro::setHdmiNonAudio(mCard, false);
    Routing::getInstance().setHdmiDirectActive(false);
}

::android::status_t StreamOutHdmiDirect::drain(StreamDescriptor::DrainMode /*mode*/) {
    // Writes block, so everything but the ALSA buffer has been played.
    return ::android::OK;
}

::android::status_t StreamOutHdmiDirect::flush() {
    // Drop what ALSA still holds; the next start() reopens.
    closePcm();
    return ::android::OK;
}

::android::status_t StreamOutHdmiDirect::pause() {
    return ::android::OK;
}

::android::status_t StreamOutHdmiDirect::standby() {
    closePcm();
    return ::android::OK;
}

::android::status_t StreamOutHdmiDirect::start() {
    return openPcm();
}

::android::status_t StreamOutHdmiDirect::transfer(void* buffer, size_t frameCount,
                                                  size_t* actualFrameCount, int32_t* latencyMs) {
    if (mPcm == nullptr) RETURN_STATUS_IF_ERROR(openPcm());

    const void* data = buffer;
    if (!mNonAudio) {
        std::vector<float> volumes;
        {
            std::lock_guard l(mVolumeLock);
            volumes = mHwVolumes;
        }
        const bool unity = std::all_of(volumes.begin(), volumes.end(),
                                       [](float v) { return v >= 1.0f; });
        if (!unity || !mChannelOrder.empty()) {
            const auto* in = static_cast<const int16_t*>(buffer);
            mScratch.resize(frameCount * mChannels);
            for (size_t frame = 0; frame < frameCount; ++frame) {
                const int16_t* src = in + frame * mChannels;
                int16_t* dst = mScratch.data() + frame * mChannels;
                for (int slot = 0; slot < mChannels; ++slot) {
                    const int channel = mChannelOrder.empty() ? slot : mChannelOrder[slot];
                    if (channel < 0) {
                        dst[slot] = 0;
                    } else if (unity || channel >= static_cast<int>(volumes.size())) {
                        dst[slot] = src[channel];
                    } else {
                        dst[slot] = static_cast<int16_t>(std::lrintf(src[channel] *
                                                                     volumes[channel]));
                    }
                }
            }
            data = mScratch.data();
        }
    }

    if (int ret = pcm_writei(mPcm, data, frameCount); ret < 0) {
        LOG(WARNING) << __func__ << ": write failed: " << pcm_get_error(mPcm);
    }
    *actualFrameCount = frameCount;
    const long delayFrames = pcm_get_delay(mPcm);
    *latencyMs = delayFrames >= 0 ? static_cast<int32_t>(delayFrames * 1000 / mSampleRate)
                                  : StreamDescriptor::LATENCY_UNKNOWN;
    return ::android::OK;
}

void StreamOutHdmiDirect::shutdown() {
    closePcm();
}

ndk::ScopedAStatus StreamOutHdmiDirect::getHwVolume(std::vector<float>* _aidl_return) {
    std::lock_guard l(mVolumeLock);
    return getHwVolumeImpl(_aidl_return);
}

ndk::ScopedAStatus StreamOutHdmiDirect::setHwVolume(const std::vector<float>& in_channelVolumes) {
    // Applied in software to PCM; a bitstream is always passed bit-exact
    // (the sink's own volume applies).
    std::lock_guard l(mVolumeLock);
    return setHwVolumeImpl(in_channelVolumes);
}

}  // namespace aidl::android::hardware::audio::core
