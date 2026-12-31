/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/android/hardware/power/BnPowerHintSession.h>
#include <aidl/android/hardware/power/SessionHint.h>
#include <aidl/android/hardware/power/SessionMode.h>
#include <aidl/android/hardware/power/SessionTag.h>
#include <aidl/android/hardware/power/WorkDuration.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

namespace aidl::android::hardware::power::impl::g12b {

using Clock = std::chrono::steady_clock;

class SessionManager;

// One ADPF session (APerformanceHintManager / HWUI / a game engine): a set
// of threads and a target duration for their work per frame. Each report
// moves the threads' uclamp.min up when the work ran over the target and
// back down when it was comfortably under, so the CPU runs only as fast as
// the frame needs.
class PowerHintSession : public BnPowerHintSession {
  public:
    PowerHintSession(int64_t id, int32_t tgid, int32_t uid, const std::vector<int32_t>& tids,
                     int64_t targetNs, SessionTag tag);
    ~PowerHintSession() override;

    ndk::ScopedAStatus updateTargetWorkDuration(int64_t targetDurationNanos) override;
    ndk::ScopedAStatus reportActualWorkDuration(
            const std::vector<WorkDuration>& durations) override;
    ndk::ScopedAStatus pause() override;
    ndk::ScopedAStatus resume() override;
    ndk::ScopedAStatus close() override;
    ndk::ScopedAStatus sendHint(SessionHint hint) override;
    ndk::ScopedAStatus setThreads(const std::vector<int32_t>& threadIds) override;
    ndk::ScopedAStatus setMode(SessionMode mode, bool enabled) override;
    ndk::ScopedAStatus getSessionConfig(SessionConfig* _aidl_return) override;

    // Called by SessionManager: drops the boost of a session that stopped
    // reporting. Returns true if the session is still open.
    bool checkStale(Clock::time_point now);
    std::string dumpLine();

  private:
    void applyLocked();         // writes the current clamp to every thread
    void setUclampLocked(int value);
    int maxUclampLocked() const;
    Clock::duration staleTimeoutLocked() const;

    const int64_t mId;
    const int32_t mTgid;
    const int32_t mUid;
    const SessionTag mTag;

    std::mutex mLock;
    std::vector<int32_t> mTids;
    int64_t mTargetNs;
    int mUclamp;             // controller output, 0..1024
    int mApplied = -1;       // what the threads have now
    int mSavedUclamp = -1;   // for CPU_LOAD_RESUME
    bool mPaused = false;
    bool mClosed = false;
    bool mStale = false;
    bool mPowerEfficient = false;
    Clock::time_point mLastReport;
};

// Tracks open sessions and drops stale boosts from a timer thread.
class SessionManager {
  public:
    static SessionManager& get();
    void add(const std::shared_ptr<PowerHintSession>& s);
    // Wakes the stale checker (a session became active)
    void kick();
    std::string dump();
    int64_t nextId() { return ++mNextId; }

  private:
    SessionManager() = default;
    void loop();

    std::mutex mLock;
    std::condition_variable mCv;
    std::vector<std::weak_ptr<PowerHintSession>> mSessions;
    std::thread mThread;
    std::atomic<int64_t> mNextId{0};
};

}  // namespace aidl::android::hardware::power::impl::g12b
