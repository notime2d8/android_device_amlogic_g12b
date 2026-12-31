/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Utilization clamping helpers. The kernel has CONFIG_UCLAMP_TASK and
 * CONFIG_UCLAMP_TASK_GROUP: schedutil picks a frequency from a task's
 * utilization clamped to [uclamp.min, uclamp.max], so raising uclamp.min
 * makes the CPU clock up for that task (or cgroup) without touching the
 * cpufreq limits that Handheld Settings owns.
 */

#pragma once

#include <sys/types.h>

#include <string>

namespace aidl::android::hardware::power::impl::g12b {

constexpr int kUclampScale = 1024;  // SCHED_CAPACITY_SCALE

// Per-thread uclamp.min (0..1024). Returns false on error (thread gone,
// no permission).
bool setThreadUclampMin(pid_t tid, int value);

// cpu cgroup (cgroup v1 at /dev/cpuctl) clamps, in percent 0..100
class CgroupClamp {
  public:
    explicit CgroupClamp(const std::string& group);  // e.g. "top-app"
    void setMin(int percent);
    void setMax(int percent);
    bool available() const { return mAvailable; }

  private:
    bool write(const std::string& file, int percent, int* cache);

    std::string mDir;
    bool mAvailable;
    int mMin = -1;  // last written, -1 = unknown
    int mMax = -1;
};

}  // namespace aidl::android::hardware::power::impl::g12b
