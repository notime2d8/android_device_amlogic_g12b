/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "AHAL_StreamOutMax3Pro"

#include "StreamOutMax3Pro.h"

#include <Log.h>
#include <error/Result.h>
#include <error/expected_utils.h>
#include <Utils.h>
#include <tinyalsa/pcm.h>
#include <utils/Timers.h>

using aidl::android::hardware::audio::common::isBitPositionFlagSet;
using aidl::android::hardware::audio::common::SourceMetadata;
using aidl::android::media::audio::common::AudioIoFlags;
using aidl::android::media::audio::common::AudioOffloadInfo;
using aidl::android::media::audio::common::AudioOutputFlags;

namespace aidl::android::hardware::audio::core {

using max3pro::Route;
using max3pro::Routing;

namespace {

// ALSA periods of the low-latency path, each one HAL buffer (~5 ms) long.
// Blocking writes keep the ring about full, so this is the ALSA latency.
constexpr unsigned kLowLatencyPeriods = 3;

bool isLowLatency(const StreamContext& context) {
    const auto& flags = context.getFlags();
    if (flags.getTag() != AudioIoFlags::Tag::output ||
        !isBitPositionFlagSet(flags.get<AudioIoFlags::Tag::output>(), AudioOutputFlags::FAST)) {
        return false;
    }
    return context.getBufferSizeInFrames() * 1000 <
           static_cast<size_t>(StreamOutMax3Pro::kLowLatencyMaxBufferMs) *
                   context.getSampleRate();
}

}  // namespace

StreamOutMax3Pro::StreamOutMax3Pro(StreamContext&& context, const SourceMetadata& sourceMetadata,
                                   const std::optional<AudioOffloadInfo>& offloadInfo)
    : StreamOut(std::move(context), offloadInfo),
      StreamPrimary(&mContextInstance, sourceMetadata),
      StreamOutHwVolumeHelper(&mContextInstance),
      mLowLatency(isLowLatency(mContextInstance)) {
    LOG(INFO) << __func__ << ": " << mContextInstance.getBufferSizeInFrames() << " frames at "
              << mContextInstance.getSampleRate() << " Hz"
              << (mLowLatency ? ", low latency (direct ALSA)" : "");
}

StreamOutMax3Pro::~StreamOutMax3Pro() {
    cleanupWorker();
}

::android::status_t StreamOutMax3Pro::openLowLatency() {
    if (mLowLatencyPcm != nullptr) return ::android::OK;  // resume after pause
    const int card = Routing::getInstance().cardForRoute(mOpenRoute);
    if (card < 0) return ::android::NO_INIT;
    const auto format = alsa::aidl2c_AudioFormatDescription_pcm_format(mContext.getFormat());
    struct pcm_config config = {
            .channels = static_cast<unsigned>(
                    common::getChannelCount(mContext.getChannelLayout())),
            .rate = static_cast<unsigned>(mContext.getSampleRate()),
            .period_size = static_cast<unsigned>(mContext.getBufferSizeInFrames()),
            .period_count = kLowLatencyPeriods,
            .format = format,
    };
    struct pcm* pcm = pcm_open(card, Routing::kPlaybackPcm, PCM_OUT | PCM_MONOTONIC, &config);
    if (pcm == nullptr || !pcm_is_ready(pcm)) {
        LOG(ERROR) << __func__ << ": card " << card << ": "
                   << (pcm != nullptr ? pcm_get_error(pcm) : "no pcm");
        if (pcm != nullptr) pcm_close(pcm);
        return ::android::NO_INIT;
    }
    mLowLatencyPcm = pcm;
    LOG(INFO) << __func__ << ": card " << card << ", " << kLowLatencyPeriods << " x "
              << config.period_size << " frames";
    return ::android::OK;
}

void StreamOutMax3Pro::closeLowLatency() {
    if (mLowLatencyPcm == nullptr) return;
    pcm_close(mLowLatencyPcm);
    mLowLatencyPcm = nullptr;
}

::android::status_t StreamOutMax3Pro::startAlsa() {
    return mLowLatency ? openLowLatency() : StreamPrimary::start();
}

void StreamOutMax3Pro::stopAlsa() {
    if (mLowLatency) {
        closeLowLatency();
    } else {
        StreamAlsaMonoPipe::shutdown();
    }
}

::android::status_t StreamOutMax3Pro::drain(StreamDescriptor::DrainMode mode) {
    // Low latency: writes block, only the few ms in ALSA are left to play.
    return mLowLatency ? ::android::OK : StreamPrimary::drain(mode);
}

::android::status_t StreamOutMax3Pro::flush() {
    if (!mLowLatency) return StreamPrimary::flush();
    closeLowLatency();  // drop what ALSA holds; start() reopens
    return ::android::OK;
}

::android::status_t StreamOutMax3Pro::pause() {
    return mLowLatency ? ::android::OK : StreamPrimary::pause();
}

void StreamOutMax3Pro::shutdown() {
    closeLowLatency();
    StreamPrimary::shutdown();
}

ndk::ScopedAStatus StreamOutMax3Pro::setConnectedDevices(const ConnectedDevices& devices) {
    if (!devices.empty()) {
        const Route route = Routing::routeForDevice(devices[0]);
        if (!Routing::getInstance().select(route)) {
            return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
        }
        mOnHdmi = route == Route::HDMI;
        const Route previousRoute = mTargetRoute.exchange(route);
        if ((previousRoute == Route::HDMI) != (route == Route::HDMI)) {
            LOG(DEBUG) << __func__ << ": route " << static_cast<int>(route);
            mReopen = true;
        }
    }
    return StreamPrimary::setConnectedDevices(devices);
}

std::vector<alsa::DeviceProfile> StreamOutMax3Pro::getDeviceProfiles() {
    const int card = Routing::getInstance().cardForRoute(mOpenRoute);
    if (card < 0) return {};
    return {alsa::DeviceProfile{.card = card,
                                .device = Routing::kPlaybackPcm,
                                .direction = PCM_OUT,
                                .isExternal = false}};
}

bool StreamOutMax3Pro::mustYieldHdmi() const {
    return mOpenRoute == Route::HDMI && Routing::getInstance().hdmiDirectActive();
}

::android::status_t StreamOutMax3Pro::transferYielded(size_t frameCount, size_t* actualFrameCount,
                                                      int32_t* latencyMs) {
    if (!mYielded) {
        LOG(INFO) << __func__ << ": direct HDMI stream active, closing the primary HDMI PCM";
        stopAlsa();
        mYielded = true;
        mYieldStartNs = ::android::uptimeNanos();
        mYieldedFrames = 0;
    }
    // Consume the mix at the stream's rate.
    mYieldedFrames += frameCount;
    const int64_t dueNs = mYieldStartNs + mYieldedFrames * 1000000000LL / mContext.getSampleRate();
    if (const int64_t aheadNs = dueNs - ::android::uptimeNanos(); aheadNs > 0) {
        usleep(aheadNs / 1000);
    }
    *actualFrameCount = frameCount;
    *latencyMs = StreamDescriptor::LATENCY_UNKNOWN;
    return ::android::OK;
}

::android::status_t StreamOutMax3Pro::reopenIfNeeded(bool restart) {
    if (mYielded && !mustYieldHdmi()) {
        // The direct stream released the HDMI PCM (or this stream left HDMI).
        LOG(INFO) << __func__ << ": reopening after a direct HDMI stream";
        mYielded = false;
        mReopen = false;
        mOpenRoute = mTargetRoute;
        if (!restart) return ::android::OK;
        return startAlsa();
    }
    if (!mReopen.exchange(false)) return ::android::OK;
    // Close whatever is open; start() opens the new PCM via getDeviceProfiles().
    if (!mYielded) stopAlsa();
    mOpenRoute = mTargetRoute;
    mYielded = false;
    if (!restart) return ::android::OK;
    if (mustYieldHdmi()) return ::android::OK;  // transfer() drops the mix
    // StreamPrimary::start() reopens the closed pipe on the new card and
    // resets its pacing.
    return startAlsa();
}

::android::status_t StreamOutMax3Pro::start() {
    RETURN_STATUS_IF_ERROR(reopenIfNeeded(false /*restart*/));
    mOpenRoute = mTargetRoute;
    if (Routing::getInstance().cardForRoute(mOpenRoute) < 0) return ::android::NO_INIT;
    if (mustYieldHdmi()) {
        // Leave the PCM to the direct stream; transfer() drops the mix.
        if (!mYielded) stopAlsa();
        mYielded = true;
        mYieldStartNs = ::android::uptimeNanos();
        mYieldedFrames = 0;
        return ::android::OK;
    }
    mYielded = false;
    return startAlsa();
}

::android::status_t StreamOutMax3Pro::standby() {
    if (mYielded) {
        // Nothing is open. The next start() opens or yields again.
        mYielded = false;
        return ::android::OK;
    }
    if (mLowLatency) {
        closeLowLatency();
        return ::android::OK;
    }
    return StreamPrimary::standby();
}

::android::status_t StreamOutMax3Pro::transfer(void* buffer, size_t frameCount,
                                               size_t* actualFrameCount, int32_t* latencyMs) {
    // Routed to another card while playing: switch without waiting for standby.
    RETURN_STATUS_IF_ERROR(reopenIfNeeded(true /*restart*/));
    if (mustYieldHdmi()) return transferYielded(frameCount, actualFrameCount, latencyMs);
    if (!mLowLatency) {
        return StreamPrimary::transfer(buffer, frameCount, actualFrameCount, latencyMs);
    }
    if (mLowLatencyPcm == nullptr) RETURN_STATUS_IF_ERROR(openLowLatency());
    if (int ret = pcm_writei(mLowLatencyPcm, buffer, frameCount); ret < 0) {
        // tinyalsa recovers from an underrun by itself; anything else is
        // retried on the next write after reopening.
        LOG(WARNING) << __func__ << ": write failed: " << pcm_get_error(mLowLatencyPcm);
        closeLowLatency();
    }
    *actualFrameCount = frameCount;
    const long delayFrames =
            mLowLatencyPcm != nullptr ? pcm_get_delay(mLowLatencyPcm) : -1;
    *latencyMs = delayFrames >= 0
                         ? static_cast<int32_t>(delayFrames * 1000 / mContext.getSampleRate())
                         : StreamDescriptor::LATENCY_UNKNOWN;
    return ::android::OK;
}

ndk::ScopedAStatus StreamOutMax3Pro::getHwVolume(std::vector<float>* _aidl_return) {
    // Hardware volume belongs to the RK817 card; HDMI uses software volume.
    if (isStubStream() || mOnHdmi) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    auto* mixer = Routing::getInstance().codecMixer();
    if (mixer == nullptr) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    if (mHwVolumes.empty()) {
        RETURN_STATUS_IF_ERROR(mixer->getVolumes(_aidl_return));
        _aidl_return->resize(mChannelCount);
        RETURN_STATUS_IF_ERROR(setHwVolumeImpl(*_aidl_return));
    }
    return getHwVolumeImpl(_aidl_return);
}

ndk::ScopedAStatus StreamOutMax3Pro::setHwVolume(const std::vector<float>& in_channelVolumes) {
    if (isStubStream() || mOnHdmi) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    auto* mixer = Routing::getInstance().codecMixer();
    if (mixer == nullptr) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    auto currentVolumes = mHwVolumes;
    RETURN_STATUS_IF_ERROR(setHwVolumeImpl(in_channelVolumes));
    if (auto status = mixer->setVolumes(in_channelVolumes);
        !status.isOk()) {
        mHwVolumes = currentVolumes;
        return status;
    }
    return ndk::ScopedAStatus::ok();
}

}  // namespace aidl::android::hardware::audio::core
