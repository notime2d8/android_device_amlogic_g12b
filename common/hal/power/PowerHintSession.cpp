/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.power-service.g12b"

#include "PowerHintSession.h"

#include "Uclamp.h"

#include <android-base/logging.h>
#include <android-base/properties.h>
#include <android-base/stringprintf.h>

#include <algorithm>
#include <cstdlib>

namespace aidl::android::hardware::power::impl::g12b {

using ndk::ScopedAStatus;
using namespace std::chrono_literals;

namespace {

// Controller tuning (uclamp units, 0..1024). Overridable for testing with
// vendor.power.adpf.* properties (read when a session is created).
int prop(const char* name, int def) {
    return ::android::base::GetIntProperty(std::string("vendor.power.adpf.") + name, def);
}

struct Tuning {
    int initial = prop("initial", 256);       // a fresh session starts here
    int max = prop("max", kUclampScale);      // ceiling
    int maxEfficient = prop("max_efficient", 512);  // POWER_EFFICIENCY mode ceiling
    int stepUp = prop("step_up", 48);         // minimum raise on an overrun
    int stepDown = prop("step_down", 16);     // decay when well under target
    int hintStep = prop("hint_step", 128);    // CPU_LOAD_UP / DOWN
    int reset = prop("reset", 512);           // CPU_LOAD_RESET floor
    int applyDelta = 8;                       // skip syscalls for tiny changes
};

const Tuning& tuning() {
    static Tuning t;
    return t;
}

}  // namespace

PowerHintSession::PowerHintSession(int64_t id, int32_t tgid, int32_t uid,
                                   const std::vector<int32_t>& tids, int64_t targetNs,
                                   SessionTag tag)
    : mId(id),
      mTgid(tgid),
      mUid(uid),
      mTag(tag),
      mTids(tids),
      mTargetNs(targetNs > 0 ? targetNs : 16'666'666),
      mUclamp(tuning().initial),
      mLastReport(Clock::now()) {
    std::lock_guard<std::mutex> l(mLock);
    applyLocked();
}

PowerHintSession::~PowerHintSession() {
    close();
}

int PowerHintSession::maxUclampLocked() const {
    return mPowerEfficient ? std::min(tuning().max, tuning().maxEfficient) : tuning().max;
}

// No reports for 10 frames (at least 100 ms): the app is idle or paused
Clock::duration PowerHintSession::staleTimeoutLocked() const {
    return std::max<Clock::duration>(100ms, std::chrono::nanoseconds(mTargetNs) * 10);
}

void PowerHintSession::setUclampLocked(int value) {
    mUclamp = std::clamp(value, 0, maxUclampLocked());
}

void PowerHintSession::applyLocked() {
    int want = (mPaused || mClosed || mStale) ? 0 : mUclamp;
    if (mApplied >= 0 && std::abs(want - mApplied) < tuning().applyDelta && want != 0) return;
    if (want == mApplied) return;
    for (int32_t tid : mTids) setThreadUclampMin(tid, want);
    mApplied = want;
}

ScopedAStatus PowerHintSession::updateTargetWorkDuration(int64_t targetDurationNanos) {
    if (targetDurationNanos <= 0) {
        return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    std::lock_guard<std::mutex> l(mLock);
    mTargetNs = targetDurationNanos;
    return ScopedAStatus::ok();
}

ScopedAStatus PowerHintSession::reportActualWorkDuration(
        const std::vector<WorkDuration>& durations) {
    if (durations.empty()) return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    bool wasStale;
    {
        std::lock_guard<std::mutex> l(mLock);
        if (mClosed) return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
        if (mPaused) return ScopedAStatus::ok();
        const Tuning& t = tuning();
        // Worst frame of the batch decides the raise; the latest one the decay
        int64_t worst = 0;
        for (const auto& d : durations) worst = std::max(worst, d.durationNanos);
        const int64_t last = durations.back().durationNanos;
        const double target = static_cast<double>(mTargetNs);

        int value = mUclamp;
        if (worst > mTargetNs) {
            // Proportional raise: a frame 20% over adds ~100 + stepUp
            double over = (worst - target) / target;
            value += t.stepUp + static_cast<int>(std::min(over, 1.0) * kUclampScale * 0.5);
        } else if (last < target * 0.75) {
            double under = (target * 0.75 - last) / target;
            value -= t.stepDown + static_cast<int>(under * kUclampScale * 0.1);
        }
        setUclampLocked(value);
        wasStale = mStale;
        mStale = false;
        mLastReport = Clock::now();
        applyLocked();
    }
    if (wasStale) SessionManager::get().kick();
    return ScopedAStatus::ok();
}

ScopedAStatus PowerHintSession::pause() {
    std::lock_guard<std::mutex> l(mLock);
    if (mClosed) return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    mPaused = true;
    applyLocked();
    return ScopedAStatus::ok();
}

ScopedAStatus PowerHintSession::resume() {
    {
        std::lock_guard<std::mutex> l(mLock);
        if (mClosed) return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
        mPaused = false;
        mStale = false;
        mLastReport = Clock::now();
        applyLocked();
    }
    SessionManager::get().kick();
    return ScopedAStatus::ok();
}

ScopedAStatus PowerHintSession::close() {
    std::lock_guard<std::mutex> l(mLock);
    if (mClosed) return ScopedAStatus::ok();
    mClosed = true;
    applyLocked();
    return ScopedAStatus::ok();
}

ScopedAStatus PowerHintSession::sendHint(SessionHint hint) {
    {
        std::lock_guard<std::mutex> l(mLock);
        if (mClosed) return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
        const Tuning& t = tuning();
        switch (hint) {
            case SessionHint::CPU_LOAD_UP:
                setUclampLocked(mUclamp + t.hintStep);
                break;
            case SessionHint::CPU_LOAD_DOWN:
                setUclampLocked(mUclamp - t.hintStep);
                break;
            case SessionHint::CPU_LOAD_RESET:
                mSavedUclamp = mUclamp;
                setUclampLocked(std::max(mUclamp, t.reset));
                break;
            case SessionHint::CPU_LOAD_RESUME:
                if (mSavedUclamp >= 0) setUclampLocked(mSavedUclamp);
                break;
            case SessionHint::CPU_LOAD_SPIKE:
                setUclampLocked(mUclamp + 2 * t.hintStep);
                break;
            case SessionHint::POWER_EFFICIENCY:
                mPowerEfficient = true;
                setUclampLocked(mUclamp);
                break;
            default:
                // GPU hints: the Mali devfreq governor follows the GPU load
                return ScopedAStatus::ok();
        }
        // A hint means work is coming: treat it like a report
        mStale = false;
        mLastReport = Clock::now();
        applyLocked();
    }
    SessionManager::get().kick();
    return ScopedAStatus::ok();
}

ScopedAStatus PowerHintSession::setThreads(const std::vector<int32_t>& threadIds) {
    if (threadIds.empty()) return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    std::lock_guard<std::mutex> l(mLock);
    if (mClosed) return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    // Threads leaving the session lose the boost
    for (int32_t tid : mTids) {
        if (std::find(threadIds.begin(), threadIds.end(), tid) == threadIds.end()) {
            setThreadUclampMin(tid, 0);
        }
    }
    mTids = threadIds;
    mApplied = -1;  // apply to the new threads
    applyLocked();
    return ScopedAStatus::ok();
}

ScopedAStatus PowerHintSession::setMode(SessionMode mode, bool enabled) {
    std::lock_guard<std::mutex> l(mLock);
    if (mClosed) return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    if (mode == SessionMode::POWER_EFFICIENCY) {
        mPowerEfficient = enabled;
        setUclampLocked(mUclamp);
        applyLocked();
    }
    // GRAPHICS_PIPELINE, AUTO_*: accepted, nothing different to do
    return ScopedAStatus::ok();
}

ScopedAStatus PowerHintSession::getSessionConfig(SessionConfig* _aidl_return) {
    _aidl_return->id = mId;
    return ScopedAStatus::ok();
}

bool PowerHintSession::checkStale(Clock::time_point now) {
    std::lock_guard<std::mutex> l(mLock);
    if (mClosed) return false;
    if (!mPaused && !mStale && now - mLastReport > staleTimeoutLocked()) {
        mStale = true;
        applyLocked();
    }
    return true;
}

std::string PowerHintSession::dumpLine() {
    std::lock_guard<std::mutex> l(mLock);
    std::string tids;
    for (int32_t t : mTids) tids += " " + std::to_string(t);
    return ::android::base::StringPrintf(
            "  #%lld %-14s tgid %d uid %d target %.2f ms uclamp %d applied %d%s%s%s tids%s\n",
            static_cast<long long>(mId), toString(mTag).c_str(), mTgid, mUid, mTargetNs / 1e6,
            mUclamp, mApplied, mPaused ? " paused" : "", mStale ? " stale" : "",
            mPowerEfficient ? " efficient" : "", tids.c_str());
}

SessionManager& SessionManager::get() {
    static SessionManager* m = [] {
        auto* sm = new SessionManager();
        sm->mThread = std::thread(&SessionManager::loop, sm);
        return sm;
    }();
    return *m;
}

void SessionManager::add(const std::shared_ptr<PowerHintSession>& s) {
    {
        std::lock_guard<std::mutex> l(mLock);
        mSessions.push_back(s);
    }
    mCv.notify_all();
}

void SessionManager::kick() {
    mCv.notify_all();
}

void SessionManager::loop() {
    std::unique_lock<std::mutex> l(mLock);
    while (true) {
        // Sleep until there is a session; then check every 50 ms
        if (mSessions.empty()) {
            mCv.wait(l);
            continue;
        }
        mCv.wait_for(l, 50ms);
        std::vector<std::shared_ptr<PowerHintSession>> live;
        for (auto& w : mSessions) {
            if (auto s = w.lock()) live.push_back(std::move(s));
        }
        l.unlock();
        auto now = Clock::now();
        std::vector<PowerHintSession*> closed;
        for (auto& s : live) {
            if (!s->checkStale(now)) closed.push_back(s.get());
        }
        l.lock();
        // Sessions added meanwhile are kept: only gone or closed ones go
        std::erase_if(mSessions, [&](const std::weak_ptr<PowerHintSession>& w) {
            auto s = w.lock();
            return s == nullptr || std::find(closed.begin(), closed.end(), s.get()) != closed.end();
        });
        // Drop the strong refs outside the lock: a destructor may run here
        l.unlock();
        live.clear();
        l.lock();
    }
}

std::string SessionManager::dump() {
    std::vector<std::shared_ptr<PowerHintSession>> live;
    {
        std::lock_guard<std::mutex> l(mLock);
        for (auto& w : mSessions) {
            if (auto s = w.lock()) live.push_back(std::move(s));
        }
    }
    std::string out = ::android::base::StringPrintf("Hint sessions: %zu\n", live.size());
    for (auto& s : live) out += s->dumpLine();
    return out;
}

}  // namespace aidl::android::hardware::power::impl::g12b
