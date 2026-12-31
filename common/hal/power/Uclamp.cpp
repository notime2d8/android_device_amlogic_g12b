/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.power-service.g12b"

#include "Uclamp.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/stringprintf.h>

#include <linux/sched.h>
#include <linux/sched/types.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>

namespace aidl::android::hardware::power::impl::g12b {

bool setThreadUclampMin(pid_t tid, int value) {
    struct sched_attr attr = {};
    attr.size = sizeof(attr);
    // Change only uclamp.min: keep the policy, priority and uclamp.max
    attr.sched_flags = SCHED_FLAG_KEEP_ALL | SCHED_FLAG_UTIL_CLAMP_MIN;
    attr.sched_util_min = static_cast<__u32>(std::clamp(value, 0, kUclampScale));
    if (syscall(__NR_sched_setattr, tid, &attr, 0) == 0) return true;
    if (errno != ESRCH) {
        PLOG(VERBOSE) << "sched_setattr(" << tid << ", uclamp.min=" << value << ")";
    }
    return false;
}

CgroupClamp::CgroupClamp(const std::string& group) : mDir("/dev/cpuctl/" + group) {
    mAvailable = access((mDir + "/cpu.uclamp.min").c_str(), W_OK) == 0;
    if (!mAvailable) PLOG(WARNING) << mDir << "/cpu.uclamp.min not writable";
}

bool CgroupClamp::write(const std::string& file, int percent, int* cache) {
    percent = std::clamp(percent, 0, 100);
    if (!mAvailable || *cache == percent) return true;
    // "max" rather than 100.00: the kernel treats it as "no clamp"
    std::string value = percent == 100 ? "max" : ::android::base::StringPrintf("%d.00", percent);
    if (!::android::base::WriteStringToFile(value, mDir + "/" + file)) {
        PLOG(ERROR) << "write " << value << " to " << mDir << "/" << file;
        return false;
    }
    *cache = percent;
    return true;
}

void CgroupClamp::setMin(int percent) {
    write("cpu.uclamp.min", percent, &mMin);
}

void CgroupClamp::setMax(int percent) {
    write("cpu.uclamp.max", percent, &mMax);
}

}  // namespace aidl::android::hardware::power::impl::g12b
