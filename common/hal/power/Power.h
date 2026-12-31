/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/android/hardware/power/BnPower.h>

#include "PowerHintSession.h"
#include "Uclamp.h"

#include <condition_variable>
#include <mutex>
#include <thread>

namespace aidl::android::hardware::power::impl::g12b {

class Power : public BnPower {
  public:
    Power();

    ndk::ScopedAStatus setMode(Mode type, bool enabled) override;
    ndk::ScopedAStatus isModeSupported(Mode type, bool* _aidl_return) override;
    ndk::ScopedAStatus setBoost(Boost type, int32_t durationMs) override;
    ndk::ScopedAStatus isBoostSupported(Boost type, bool* _aidl_return) override;
    ndk::ScopedAStatus createHintSession(int32_t tgid, int32_t uid,
                                         const std::vector<int32_t>& threadIds,
                                         int64_t durationNanos,
                                         std::shared_ptr<IPowerHintSession>* _aidl_return) override;
    ndk::ScopedAStatus createHintSessionWithConfig(
            int32_t tgid, int32_t uid, const std::vector<int32_t>& threadIds, int64_t durationNanos,
            SessionTag tag, SessionConfig* config,
            std::shared_ptr<IPowerHintSession>* _aidl_return) override;
    ndk::ScopedAStatus getHintSessionPreferredRate(int64_t* outNanoseconds) override;
    ndk::ScopedAStatus getSessionChannel(int32_t tgid, int32_t uid,
                                         ChannelConfig* _aidl_return) override;
    ndk::ScopedAStatus closeSessionChannel(int32_t tgid, int32_t uid) override;
    ndk::ScopedAStatus getSupportInfo(SupportInfo* _aidl_return) override;
    ndk::ScopedAStatus getCpuHeadroom(const CpuHeadroomParams& params,
                                      CpuHeadroomResult* _aidl_return) override;
    ndk::ScopedAStatus getGpuHeadroom(const GpuHeadroomParams& params,
                                      GpuHeadroomResult* _aidl_return) override;
    ndk::ScopedAStatus sendCompositionData(const std::vector<CompositionData>& in_data) override;
    ndk::ScopedAStatus sendCompositionUpdate(const CompositionUpdate& in_update) override;

    binder_status_t dump(int fd, const char** args, uint32_t numArgs) override;

  private:
    // Recomputes the cgroup clamps from the modes and boosts; mLock held.
    // Returns the next time a boost expires (or max()).
    Clock::time_point updateLocked();
    void timerLoop();

    std::mutex mLock;
    std::condition_variable mCv;
    std::thread mTimer;

    CgroupClamp mTopApp{"top-app"};
    CgroupClamp mForeground{"foreground"};
    CgroupClamp mBackground{"background"};

    bool mInteractive = true;
    bool mLowPower = false;
    bool mGame = false;
    bool mGameLoading = false;
    bool mLaunch = false;
    Clock::time_point mLaunchEnd;
    Clock::time_point mBoostEnd;
    int mBoostPercent = 0;
    int mTopMin = -1;  // for dump
};

}  // namespace aidl::android::hardware::power::impl::g12b
