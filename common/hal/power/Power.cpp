/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Power HAL for the Amlogic G12B handhelds.
 *
 * Everything here works through utilization clamping (see Uclamp.h), so it
 * stacks with the Handheld Settings performance profiles instead of fighting
 * them: the profiles own the governors and the min/max frequencies; this HAL
 * only tells schedutil how much to boost. With a non-schedutil governor
 * (performance, powersave, ...) the clamps simply have no effect.
 *
 *   INTERACTION / DISPLAY_UPDATE_IMMINENT boost  top-app uclamp.min 25 %
 *                                                for the boost duration
 *   LAUNCH mode                                  top-app uclamp.min 60 % (<= 5 s)
 *   GAME_LOADING mode                            top-app uclamp.min 50 %
 *   GAME mode                                    no touch boosts: the game's
 *                                                hint session does the work
 *   LOW_POWER (Battery Saver)                    no boosts, top-app/foreground
 *                                                uclamp.max 60/50 %,
 *                                                background 30 %
 *   INTERACTIVE off / DISPLAY_INACTIVE           no boosts
 *   ADPF hint sessions                           per-thread uclamp.min that
 *                                                follows the reported frame
 *                                                times (PowerHintSession.cpp)
 */

#define LOG_TAG "android.hardware.power-service.g12b"

#include "Power.h"

#include <aidl/android/hardware/common/fmq/SynchronizedReadWrite.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/stringprintf.h>
#include <fmq/AidlMessageQueue.h>

#include <bitset>

namespace aidl::android::hardware::power::impl::g12b {

using ::aidl::android::hardware::common::fmq::SynchronizedReadWrite;
using ::android::AidlMessageQueue;
using ndk::ScopedAStatus;
using namespace std::chrono_literals;

namespace {

constexpr int kInteractionBoostPercent = 25;
constexpr int kDisplayUpdateBoostPercent = 20;
constexpr int kAudioLaunchBoostPercent = 40;
constexpr int kLaunchPercent = 60;
constexpr int kGameLoadingPercent = 50;
constexpr auto kDefaultInteraction = 100ms;
constexpr auto kDefaultDisplayUpdate = 50ms;
constexpr auto kDefaultAudioLaunch = 500ms;
constexpr auto kMaxBoost = 2000ms;
constexpr auto kMaxLaunch = 5000ms;

// Battery Saver caps (percent of capacity)
constexpr int kLowPowerTopMax = 60;
constexpr int kLowPowerForegroundMax = 50;
constexpr int kLowPowerBackgroundMax = 30;

constexpr Mode kSupportedModes[] = {
        Mode::LOW_POWER, Mode::LAUNCH,           Mode::INTERACTIVE,
        Mode::GAME,      Mode::GAME_LOADING,     Mode::DISPLAY_INACTIVE,
};
constexpr Boost kSupportedBoosts[] = {
        Boost::INTERACTION,
        Boost::DISPLAY_UPDATE_IMMINENT,
        Boost::AUDIO_LAUNCH,
};
constexpr SessionHint kSupportedHints[] = {
        SessionHint::CPU_LOAD_UP,    SessionHint::CPU_LOAD_DOWN,  SessionHint::CPU_LOAD_RESET,
        SessionHint::CPU_LOAD_RESUME, SessionHint::POWER_EFFICIENCY, SessionHint::CPU_LOAD_SPIKE,
};

template <class E, size_t N>
bool contains(const E (&arr)[N], E v) {
    for (E e : arr) {
        if (e == v) return true;
    }
    return false;
}

template <class E, size_t N>
int64_t bits(const E (&arr)[N]) {
    int64_t b = 0;
    for (E e : arr) b |= int64_t{1} << static_cast<int>(e);
    return b;
}

template <class E>
int64_t allBits() {
    int64_t b = 0;
    for (E e : ndk::enum_range<E>()) b |= int64_t{1} << static_cast<int>(e);
    return b;
}

}  // namespace

Power::Power() {
    {
        std::lock_guard<std::mutex> l(mLock);
        updateLocked();
    }
    mTimer = std::thread(&Power::timerLoop, this);
}

Clock::time_point Power::updateLocked() {
    const auto now = Clock::now();
    auto next = Clock::time_point::max();

    if (mLaunch && now >= mLaunchEnd) mLaunch = false;
    if (mBoostPercent && now >= mBoostEnd) mBoostPercent = 0;

    int topMin = 0;
    if (mInteractive && !mLowPower) {
        if (mLaunch) {
            topMin = std::max(topMin, kLaunchPercent);
            next = std::min(next, mLaunchEnd);
        }
        if (mGameLoading) topMin = std::max(topMin, kGameLoadingPercent);
        if (mBoostPercent) {
            topMin = std::max(topMin, mBoostPercent);
            next = std::min(next, mBoostEnd);
        }
    }
    mTopApp.setMin(topMin);
    mTopMin = topMin;

    mTopApp.setMax(mLowPower ? kLowPowerTopMax : 100);
    mForeground.setMax(mLowPower ? kLowPowerForegroundMax : 100);
    mBackground.setMax(mLowPower ? kLowPowerBackgroundMax : 100);
    return next;
}

void Power::timerLoop() {
    std::unique_lock<std::mutex> l(mLock);
    while (true) {
        auto next = updateLocked();
        if (next == Clock::time_point::max()) {
            mCv.wait(l);
        } else {
            mCv.wait_until(l, next);
        }
    }
}

ScopedAStatus Power::setMode(Mode type, bool enabled) {
    LOG(VERBOSE) << "setMode " << toString(type) << " " << enabled;
    {
        std::lock_guard<std::mutex> l(mLock);
        switch (type) {
            case Mode::LOW_POWER:
                mLowPower = enabled;
                break;
            case Mode::LAUNCH:
                mLaunch = enabled;
                if (enabled) mLaunchEnd = Clock::now() + kMaxLaunch;
                break;
            case Mode::INTERACTIVE:
                mInteractive = enabled;
                break;
            case Mode::DISPLAY_INACTIVE:
                mInteractive = !enabled;
                break;
            case Mode::GAME:
                mGame = enabled;
                break;
            case Mode::GAME_LOADING:
                mGameLoading = enabled;
                break;
            default:
                return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        }
        if (!mInteractive) {
            mLaunch = false;
            mBoostPercent = 0;
        }
    }
    mCv.notify_all();
    return ScopedAStatus::ok();
}

ScopedAStatus Power::isModeSupported(Mode type, bool* _aidl_return) {
    *_aidl_return = contains(kSupportedModes, type);
    return ScopedAStatus::ok();
}

ScopedAStatus Power::setBoost(Boost type, int32_t durationMs) {
    LOG(VERBOSE) << "setBoost " << toString(type) << " " << durationMs;
    int percent;
    Clock::duration duration;
    switch (type) {
        case Boost::INTERACTION:
            percent = kInteractionBoostPercent;
            duration = kDefaultInteraction;
            break;
        case Boost::DISPLAY_UPDATE_IMMINENT:
            percent = kDisplayUpdateBoostPercent;
            duration = kDefaultDisplayUpdate;
            break;
        case Boost::AUDIO_LAUNCH:
            percent = kAudioLaunchBoostPercent;
            duration = kDefaultAudioLaunch;
            break;
        default:
            return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    if (durationMs > 0) duration = std::chrono::milliseconds(durationMs);
    duration = std::min<Clock::duration>(duration, kMaxBoost);
    {
        std::lock_guard<std::mutex> l(mLock);
        // Gamepad input arrives as user activity too; during a game the
        // touch boost would pin the clamp up for the whole session
        if (!mInteractive || mLowPower || (mGame && type != Boost::AUDIO_LAUNCH)) {
            return ScopedAStatus::ok();
        }
        auto end = Clock::now() + duration;
        if (mBoostPercent == 0 || end > mBoostEnd) mBoostEnd = end;
        mBoostPercent = std::max(mBoostPercent, percent);
    }
    mCv.notify_all();
    return ScopedAStatus::ok();
}

ScopedAStatus Power::isBoostSupported(Boost type, bool* _aidl_return) {
    *_aidl_return = contains(kSupportedBoosts, type);
    return ScopedAStatus::ok();
}

ScopedAStatus Power::createHintSession(int32_t tgid, int32_t uid,
                                       const std::vector<int32_t>& threadIds,
                                       int64_t durationNanos,
                                       std::shared_ptr<IPowerHintSession>* _aidl_return) {
    SessionConfig config;
    return createHintSessionWithConfig(tgid, uid, threadIds, durationNanos, SessionTag::OTHER,
                                       &config, _aidl_return);
}

ScopedAStatus Power::createHintSessionWithConfig(
        int32_t tgid, int32_t uid, const std::vector<int32_t>& threadIds, int64_t durationNanos,
        SessionTag tag, SessionConfig* config, std::shared_ptr<IPowerHintSession>* _aidl_return) {
    if (threadIds.empty()) {
        *_aidl_return = nullptr;
        return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    auto& sm = SessionManager::get();
    int64_t id = sm.nextId();
    auto session = ndk::SharedRefBase::make<PowerHintSession>(id, tgid, uid, threadIds,
                                                              durationNanos, tag);
    sm.add(session);
    config->id = id;
    *_aidl_return = session;
    LOG(VERBOSE) << "session " << id << " " << toString(tag) << " tgid " << tgid << " target "
                 << durationNanos;
    return ScopedAStatus::ok();
}

ScopedAStatus Power::getHintSessionPreferredRate(int64_t* outNanoseconds) {
    // One report per frame at 60 Hz
    *outNanoseconds = 16'666'666;
    return ScopedAStatus::ok();
}

// No FMQ: a channel without an event flag makes the framework fall back to
// binder calls for the sessions (HintManagerService.getSessionChannel).
ScopedAStatus Power::getSessionChannel(int32_t, int32_t, ChannelConfig* _aidl_return) {
    static AidlMessageQueue<ChannelMessage, SynchronizedReadWrite> unused{1, true};
    _aidl_return->channelDescriptor = unused.dupeDesc();
    _aidl_return->readFlagBitmask = 0x01;
    _aidl_return->writeFlagBitmask = 0x02;
    _aidl_return->eventFlagDescriptor = std::nullopt;
    return ScopedAStatus::ok();
}

ScopedAStatus Power::closeSessionChannel(int32_t, int32_t) {
    return ScopedAStatus::ok();
}

ScopedAStatus Power::getSupportInfo(SupportInfo* _aidl_return) {
    SupportInfo info;
    info.usesSessions = true;
    info.modes = bits(kSupportedModes);
    info.boosts = bits(kSupportedBoosts);
    info.sessionHints = bits(kSupportedHints);
    info.sessionModes = int64_t{1} << static_cast<int>(SessionMode::POWER_EFFICIENCY);
    info.sessionTags = allBits<SessionTag>();
    info.compositionData.isSupported = false;
    info.compositionData.disableGpuFences = false;
    info.compositionData.maxBatchSize = 1;
    info.compositionData.alwaysBatch = false;
    info.headroom.isCpuSupported = false;
    info.headroom.isGpuSupported = false;
    info.headroom.cpuMinIntervalMillis = 0;
    info.headroom.gpuMinIntervalMillis = 0;
    *_aidl_return = info;
    return ScopedAStatus::ok();
}

ScopedAStatus Power::getCpuHeadroom(const CpuHeadroomParams&, CpuHeadroomResult*) {
    return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ScopedAStatus Power::getGpuHeadroom(const GpuHeadroomParams&, GpuHeadroomResult*) {
    return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ScopedAStatus Power::sendCompositionData(const std::vector<CompositionData>&) {
    return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ScopedAStatus Power::sendCompositionUpdate(const CompositionUpdate&) {
    return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

binder_status_t Power::dump(int fd, const char**, uint32_t) {
    std::string s;
    {
        std::lock_guard<std::mutex> l(mLock);
        s = ::android::base::StringPrintf(
                "interactive %d lowPower %d game %d gameLoading %d launch %d boost %d%%\n"
                "top-app uclamp.min %d%% (cgroup clamps %s)\n",
                mInteractive, mLowPower, mGame, mGameLoading, mLaunch, mBoostPercent, mTopMin,
                mTopApp.available() ? "available" : "NOT writable");
    }
    s += SessionManager::get().dump();
    ::android::base::WriteStringToFd(s, fd);
    return STATUS_OK;
}

}  // namespace aidl::android::hardware::power::impl::g12b
