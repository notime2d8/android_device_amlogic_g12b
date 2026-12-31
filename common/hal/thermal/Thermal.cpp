/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Thermal HAL for the Amlogic G12B handhelds (Powkiddy RGB10 Max 3 Pro,
 * ODROID-GO Ultra).
 *
 * The kernel does the throttling itself (cpu-thermal: CPU clusters and the
 * Mali devfreq at 85 C, vdec and GE2D at 95 C, power-off at 110 C). This HAL
 * reports to Android what the kernel sees, so that:
 *   - PowerManager.getCurrentThermalStatus() / OnThermalStatusChangedListener
 *     and getThermalHeadroom() work for games and emulators (they scale
 *     their load before the kernel has to clock the SoC down);
 *   - Settings / dumpsys thermalservice show the temperatures;
 *   - Android shuts down cleanly just before the kernel's critical trip.
 *
 * Sensors (in this order, always):
 *   CPU      cpu-thermal zone (A53 + A73 clusters share one sensor)
 *   GPU      cpu-thermal too: the G12B has no GPU sensor and the kernel
 *            cools the Mali from cpu-thermal
 *   SOC      ddr-thermal zone
 *   SKIN     virtual, from cpu-thermal (there is no skin sensor); this is
 *            the type the framework's thermal status and headroom use
 *   BATTERY  RK818 fuel gauge NTC (power_supply/battery/temp, 0.1 C)
 *
 * Thresholds for the SoC sensors come from the zone's trip points, so a
 * device tree change moves them too: passive trip = SEVERE, hot trip =
 * CRITICAL, critical trip - 2 C = SHUTDOWN.
 */

#define LOG_TAG "android.hardware.thermal-service.g12b"

#include "Thermal.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parsedouble.h>
#include <android-base/parseint.h>
#include <android-base/stringprintf.h>
#include <android-base/strings.h>
#include <android/binder_status.h>

#include <dirent.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>

namespace aidl::android::hardware::thermal::impl::g12b {

using ::android::base::ReadFileToString;
using ::android::base::StringPrintf;
using ::android::base::Trim;
using ::ndk::ScopedAStatus;

namespace {

constexpr const char* kThermalClass = "/sys/class/thermal";
constexpr const char* kBatteryTemp = "/sys/class/power_supply/battery/temp";

constexpr float kNaN = NAN;

// Defaults if a zone has no readable trip points (meson-g12-common.dtsi)
constexpr float kDefaultPassive = 85.0f;
constexpr float kDefaultCritical = 110.0f;

constexpr auto kPollNormal = std::chrono::milliseconds(1000);
constexpr auto kPollHot = std::chrono::milliseconds(500);  // MODERATE and above
constexpr size_t kSkinHistorySize = 30;
constexpr double kForecastWindowSec = 10.0;

// Readings outside this range are sensor errors, not temperatures
constexpr float kMinSane = -40.0f;
constexpr float kMaxSane = 150.0f;

bool readFile(const std::string& path, std::string* out) {
    if (!ReadFileToString(path, out)) return false;
    *out = Trim(*out);
    return !out->empty();
}

bool readFloat(const std::string& path, float* out) {
    std::string s;
    double d;
    if (!readFile(path, &s) || !::android::base::ParseDouble(s, &d)) return false;
    *out = static_cast<float>(d);
    return true;
}

double nowSec() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch())
            .count();
}

std::vector<std::string> listDir(const char* dir, const char* prefix) {
    std::vector<std::string> out;
    DIR* d = opendir(dir);
    if (d == nullptr) return out;
    while (struct dirent* de = readdir(d)) {
        if (::android::base::StartsWith(de->d_name, prefix)) out.push_back(de->d_name);
    }
    closedir(d);
    // thermal_zone2 before thermal_zone10
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) {
        return a.size() != b.size() ? a.size() < b.size() : a < b;
    });
    return out;
}

struct Trips {
    float passive = kNaN;
    float hot = kNaN;
    float critical = kNaN;
};

Trips readTrips(const std::string& zoneDir) {
    Trips t;
    for (int i = 0; i < 16; i++) {
        std::string type;
        float temp;
        if (!readFile(StringPrintf("%s/trip_point_%d_type", zoneDir.c_str(), i), &type)) break;
        if (!readFloat(StringPrintf("%s/trip_point_%d_temp", zoneDir.c_str(), i), &temp)) continue;
        temp /= 1000.0f;
        // Lowest trip of each type wins
        if (type == "passive" && !(temp >= t.passive)) t.passive = temp;
        if (type == "hot" && !(temp >= t.hot)) t.hot = temp;
        if (type == "critical" && !(temp >= t.critical)) t.critical = temp;
    }
    return t;
}

std::array<float, kNumSeverities> socThresholds(Trips t) {
    if (std::isnan(t.passive)) t.passive = kDefaultPassive;
    if (std::isnan(t.critical)) t.critical = kDefaultCritical;
    if (std::isnan(t.hot)) t.hot = std::min(t.passive + 10.0f, t.critical - 10.0f);
    return {
            kNaN,                             // NONE
            t.passive - 15.0f,                // LIGHT      (70)
            t.passive - 7.0f,                 // MODERATE   (78)
            t.passive,                        // SEVERE     (85, kernel starts throttling)
            t.hot,                            // CRITICAL   (95, vdec/GE2D throttled too)
            (t.hot + t.critical) / 2.0f,      // EMERGENCY  (102.5)
            t.critical - 2.0f,                // SHUTDOWN   (108, before the kernel's 110)
    };
}

// Li-ion cell: keep well clear of BatteryService's 68 C forced shutdown
constexpr std::array<float, kNumSeverities> kBatteryThresholds = {
        kNaN, 43.0f, 46.0f, 50.0f, 55.0f, 60.0f, 65.0f,
};

ThrottlingSeverity severityFor(const Sensor& s, float t) {
    int level = 0;
    for (size_t i = 1; i < kNumSeverities; i++) {
        if (!std::isnan(s.hot[i]) && t >= s.hot[i]) level = static_cast<int>(i);
    }
    int cur = static_cast<int>(s.severity);
    if (level < cur) {
        // Step down only once the reading is below threshold - hysteresis
        int held = 0;
        for (size_t i = 1; i < kNumSeverities; i++) {
            if (!std::isnan(s.hot[i]) && t >= s.hot[i] - s.hysteresis) held = static_cast<int>(i);
        }
        level = std::max(level, std::min(held, cur));
    }
    return static_cast<ThrottlingSeverity>(level);
}

CoolingType coolingTypeFor(const std::string& name) {
    std::string n = name;
    std::transform(n.begin(), n.end(), n.begin(), ::tolower);
    if (::android::base::StartsWith(n, "cpufreq") ||
        ::android::base::StartsWith(n, "thermal-cpufreq") ||
        n.find("cpu") != std::string::npos) {
        return CoolingType::CPU;
    }
    if (n.find("gpu") != std::string::npos || n.find("mali") != std::string::npos) {
        return CoolingType::GPU;
    }
    if (n.find("npu") != std::string::npos) return CoolingType::NPU;
    if (n.find("fan") != std::string::npos) return CoolingType::FAN;
    return CoolingType::COMPONENT;
}

template <class T>
bool sameBinder(const std::shared_ptr<T>& a, const std::shared_ptr<T>& b) {
    return a != nullptr && b != nullptr && a->asBinder().get() == b->asBinder().get();
}

ScopedAStatus illegalArg(const char* msg) {
    return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT, msg);
}

}  // namespace

Thermal::Thermal() {
    discover();
    // First reading, so the first getTemperatures() already has values
    std::vector<Temperature> t;
    std::vector<CoolingDevice> c;
    pollOnce(&t, &c);
    mThread = std::thread(&Thermal::pollLoop, this);
}

Thermal::~Thermal() {
    {
        std::lock_guard<std::mutex> l(mThreadLock);
        mStop = true;
    }
    mThreadCv.notify_all();
    if (mThread.joinable()) mThread.join();
}

void Thermal::discover() {
    std::string cpuTemp, ddrTemp;
    Trips cpuTrips, ddrTrips;
    std::string firstZoneTemp;
    Trips firstZoneTrips;

    for (const auto& zone : listDir(kThermalClass, "thermal_zone")) {
        std::string dir = std::string(kThermalClass) + "/" + zone;
        std::string type;
        float probe;
        if (!readFile(dir + "/type", &type)) continue;
        if (!readFloat(dir + "/temp", &probe)) continue;
        LOG(INFO) << "zone " << zone << " (" << type << "): " << probe / 1000.0f << " C";
        if (firstZoneTemp.empty()) {
            firstZoneTemp = dir + "/temp";
            firstZoneTrips = readTrips(dir);
        }
        if (cpuTemp.empty() &&
            (type == "cpu-thermal" || type == "cpu_thermal" || type == "soc-thermal")) {
            cpuTemp = dir + "/temp";
            cpuTrips = readTrips(dir);
        } else if (ddrTemp.empty() && (type == "ddr-thermal" || type == "ddr_thermal")) {
            ddrTemp = dir + "/temp";
            ddrTrips = readTrips(dir);
        }
    }
    // Unknown board: use the first zone as the SoC sensor
    if (cpuTemp.empty() && !firstZoneTemp.empty()) {
        cpuTemp = firstZoneTemp;
        cpuTrips = firstZoneTrips;
    }

    if (!cpuTemp.empty()) {
        auto th = socThresholds(cpuTrips);
        mSensors.push_back({"CPU", TemperatureType::CPU, cpuTemp, 1000.0f, th, 2.0f});
        mSensors.push_back({"GPU", TemperatureType::GPU, cpuTemp, 1000.0f, th, 2.0f});
    }
    if (!ddrTemp.empty()) {
        mSensors.push_back({"SOC", TemperatureType::SOC, ddrTemp, 1000.0f,
                            socThresholds(ddrTrips), 2.0f});
    }
    if (!cpuTemp.empty()) {
        mSensors.push_back({"SKIN", TemperatureType::SKIN, cpuTemp, 1000.0f,
                            socThresholds(cpuTrips), 2.0f});
    }
    float probe;
    if (readFloat(kBatteryTemp, &probe)) {
        mSensors.push_back({"BATTERY", TemperatureType::BATTERY, kBatteryTemp, 10.0f,
                            kBatteryThresholds, 1.0f});
    }

    for (const auto& cdev : listDir(kThermalClass, "cooling_device")) {
        std::string dir = std::string(kThermalClass) + "/" + cdev;
        std::string type, state;
        if (!readFile(dir + "/type", &type)) continue;
        if (!readFile(dir + "/cur_state", &state)) continue;
        CoolingType ct = coolingTypeFor(type);
        LOG(INFO) << "cooling device " << cdev << " (" << type << ") type "
                  << toString(ct) << " state " << state;
        mCoolingDevs.push_back({type, ct, dir + "/cur_state", 0});
    }

    for (const auto& s : mSensors) {
        std::string th;
        for (size_t i = 1; i < kNumSeverities; i++) {
            th += StringPrintf(" %s=%.1f", toString(static_cast<ThrottlingSeverity>(i)).c_str(),
                               s.hot[i]);
        }
        LOG(INFO) << "sensor " << s.name << " <- " << s.path << ":" << th;
    }
    if (mSensors.empty()) LOG(ERROR) << "no thermal sensors found";
}

void Thermal::pollOnce(std::vector<Temperature>* tempChanges,
                       std::vector<CoolingDevice>* cdevChanges) {
    std::lock_guard<std::mutex> l(mLock);
    std::map<std::string, float> cache;  // read each sysfs file once per poll

    for (auto& s : mSensors) {
        float t;
        auto it = cache.find(s.path);
        if (it != cache.end()) {
            t = it->second;
        } else {
            float raw;
            t = readFloat(s.path, &raw) ? raw / s.divisor : kNaN;
            if (!(t >= kMinSane && t <= kMaxSane)) t = kNaN;
            cache[s.path] = t;
        }
        if (std::isnan(t)) continue;  // keep the last good value and status
        s.value = t;

        ThrottlingSeverity sev = severityFor(s, t);
        // A single reading at SHUTDOWN is not enough: the framework powers
        // the device off on it
        if (sev == ThrottlingSeverity::SHUTDOWN) {
            if (++s.shutdownCount < 2) sev = std::max(s.severity, ThrottlingSeverity::EMERGENCY);
        } else {
            s.shutdownCount = 0;
        }
        if (sev != s.severity) {
            LOG(INFO) << s.name << " " << t << " C: " << toString(s.severity) << " -> "
                      << toString(sev);
            s.severity = sev;
            tempChanges->push_back(toAidl(s));
        }
        if (s.type == TemperatureType::SKIN) {
            mSkinHistory.emplace_back(nowSec(), t);
            while (mSkinHistory.size() > kSkinHistorySize) mSkinHistory.pop_front();
        }
    }

    for (auto& c : mCoolingDevs) {
        std::string state;
        int64_t v;
        if (!readFile(c.curStatePath, &state) || !::android::base::ParseInt(state, &v)) continue;
        if (v != c.value) {
            c.value = v;
            cdevChanges->push_back(toAidl(c));
        }
    }
}

void Thermal::notify(const std::vector<Temperature>& temps,
                     const std::vector<CoolingDevice>& cdevs) {
    if (temps.empty() && cdevs.empty()) return;
    std::vector<ThermalCb> tcbs;
    std::vector<CoolingCb> ccbs;
    {
        std::lock_guard<std::mutex> l(mLock);
        tcbs = mThermalCbs;
        ccbs = mCoolingCbs;
    }
    std::vector<AIBinder*> dead;
    for (const auto& t : temps) {
        for (const auto& c : tcbs) {
            if (c.type.has_value() && *c.type != t.type) continue;
            if (c.cb->notifyThrottling(t).getStatus() == STATUS_DEAD_OBJECT) {
                dead.push_back(c.cb->asBinder().get());
            }
        }
    }
    for (const auto& d : cdevs) {
        for (const auto& c : ccbs) {
            if (c.type != d.type) continue;
            if (c.cb->notifyCoolingDeviceChanged(d).getStatus() == STATUS_DEAD_OBJECT) {
                dead.push_back(c.cb->asBinder().get());
            }
        }
    }
    if (dead.empty()) return;
    std::lock_guard<std::mutex> l(mLock);
    auto isDead = [&](AIBinder* b) { return std::find(dead.begin(), dead.end(), b) != dead.end(); };
    std::erase_if(mThermalCbs, [&](const ThermalCb& c) { return isDead(c.cb->asBinder().get()); });
    std::erase_if(mCoolingCbs, [&](const CoolingCb& c) { return isDead(c.cb->asBinder().get()); });
}

void Thermal::pollLoop() {
    while (true) {
        bool hot = false;
        {
            std::lock_guard<std::mutex> l(mLock);
            for (const auto& s : mSensors) {
                if (s.severity >= ThrottlingSeverity::MODERATE) hot = true;
            }
        }
        {
            std::unique_lock<std::mutex> l(mThreadLock);
            if (mThreadCv.wait_for(l, hot ? kPollHot : kPollNormal, [this] { return mStop; })) {
                return;
            }
        }
        std::vector<Temperature> temps;
        std::vector<CoolingDevice> cdevs;
        pollOnce(&temps, &cdevs);
        notify(temps, cdevs);
    }
}

Temperature Thermal::toAidl(const Sensor& s) {
    Temperature t;
    t.type = s.type;
    t.name = s.name;
    t.value = s.value;
    t.throttlingStatus = s.severity;
    return t;
}

TemperatureThreshold Thermal::thresholdOf(const Sensor& s) {
    TemperatureThreshold t;
    t.type = s.type;
    t.name = s.name;
    t.hotThrottlingThresholds.assign(s.hot.begin(), s.hot.end());
    t.coldThrottlingThresholds.assign(kNumSeverities, kNaN);
    return t;
}

CoolingDevice Thermal::toAidl(const CoolingDev& c) {
    CoolingDevice d;
    d.type = c.type;
    d.name = c.name;
    d.value = c.value;
    return d;
}

#define CHECK_INIT()                                                                   \
    if (mSensors.empty()) {                                                            \
        return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_STATE,           \
                                                           "no thermal sensors found"); \
    }

ScopedAStatus Thermal::getCoolingDevices(std::vector<CoolingDevice>* out) {
    std::lock_guard<std::mutex> l(mLock);
    out->clear();
    for (const auto& c : mCoolingDevs) out->push_back(toAidl(c));
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::getCoolingDevicesWithType(CoolingType type,
                                                 std::vector<CoolingDevice>* out) {
    std::lock_guard<std::mutex> l(mLock);
    out->clear();
    for (const auto& c : mCoolingDevs) {
        if (c.type == type) out->push_back(toAidl(c));
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::getTemperatures(std::vector<Temperature>* out) {
    std::lock_guard<std::mutex> l(mLock);
    CHECK_INIT();
    out->clear();
    for (const auto& s : mSensors) out->push_back(toAidl(s));
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::getTemperaturesWithType(TemperatureType type,
                                               std::vector<Temperature>* out) {
    std::lock_guard<std::mutex> l(mLock);
    CHECK_INIT();
    out->clear();
    for (const auto& s : mSensors) {
        if (s.type == type) out->push_back(toAidl(s));
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::getTemperatureThresholds(std::vector<TemperatureThreshold>* out) {
    std::lock_guard<std::mutex> l(mLock);
    CHECK_INIT();
    out->clear();
    for (const auto& s : mSensors) out->push_back(thresholdOf(s));
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::getTemperatureThresholdsWithType(TemperatureType type,
                                                        std::vector<TemperatureThreshold>* out) {
    std::lock_guard<std::mutex> l(mLock);
    CHECK_INIT();
    out->clear();
    for (const auto& s : mSensors) {
        if (s.type == type) out->push_back(thresholdOf(s));
    }
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::registerThermalChangedCallback(
        const std::shared_ptr<IThermalChangedCallback>& cb) {
    if (cb == nullptr) return illegalArg("null callback");
    std::lock_guard<std::mutex> l(mLock);
    for (const auto& c : mThermalCbs) {
        if (sameBinder(c.cb, cb)) return illegalArg("callback already registered");
    }
    mThermalCbs.push_back({cb, std::nullopt});
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::registerThermalChangedCallbackWithType(
        const std::shared_ptr<IThermalChangedCallback>& cb, TemperatureType type) {
    if (cb == nullptr) return illegalArg("null callback");
    std::lock_guard<std::mutex> l(mLock);
    for (const auto& c : mThermalCbs) {
        if (sameBinder(c.cb, cb)) return illegalArg("callback already registered");
    }
    mThermalCbs.push_back({cb, type});
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::unregisterThermalChangedCallback(
        const std::shared_ptr<IThermalChangedCallback>& cb) {
    if (cb == nullptr) return illegalArg("null callback");
    std::lock_guard<std::mutex> l(mLock);
    const size_t before = mThermalCbs.size();
    std::erase_if(mThermalCbs, [&](const ThermalCb& c) { return sameBinder(c.cb, cb); });
    return mThermalCbs.size() != before ? ScopedAStatus::ok() : illegalArg("callback not registered");
}

ScopedAStatus Thermal::registerCoolingDeviceChangedCallbackWithType(
        const std::shared_ptr<ICoolingDeviceChangedCallback>& cb, CoolingType type) {
    if (cb == nullptr) return illegalArg("null callback");
    std::lock_guard<std::mutex> l(mLock);
    for (const auto& c : mCoolingCbs) {
        if (sameBinder(c.cb, cb)) return illegalArg("callback already registered");
    }
    mCoolingCbs.push_back({cb, type});
    return ScopedAStatus::ok();
}

ScopedAStatus Thermal::unregisterCoolingDeviceChangedCallback(
        const std::shared_ptr<ICoolingDeviceChangedCallback>& cb) {
    if (cb == nullptr) return illegalArg("null callback");
    std::lock_guard<std::mutex> l(mLock);
    const size_t before = mCoolingCbs.size();
    std::erase_if(mCoolingCbs, [&](const CoolingCb& c) { return sameBinder(c.cb, cb); });
    return mCoolingCbs.size() != before ? ScopedAStatus::ok() : illegalArg("callback not registered");
}

// Least-squares line through the last kForecastWindowSec of skin readings
ScopedAStatus Thermal::forecastSkinTemperature(int32_t forecastSeconds, float* out) {
    if (forecastSeconds < 0) return illegalArg("negative forecastSeconds");
    if (forecastSeconds > 60) {
        return ScopedAStatus::fromExceptionCodeWithMessage(EX_UNSUPPORTED_OPERATION,
                                                           "forecast limited to 60 s");
    }
    std::lock_guard<std::mutex> l(mLock);
    if (mSkinHistory.empty()) {
        return ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_STATE, "no skin sensor");
    }
    const double tLast = mSkinHistory.back().first;
    double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (const auto& [t, v] : mSkinHistory) {
        if (tLast - t > kForecastWindowSec) continue;
        double x = t - tLast;
        n++;
        sx += x;
        sy += v;
        sxx += x * x;
        sxy += x * v;
    }
    double slope = 0;
    double denom = n * sxx - sx * sx;
    if (n >= 3 && denom > 1e-6) slope = (n * sxy - sx * sy) / denom;
    // The SoC sensor jumps with load; a forecast beyond +-1 C/s is noise
    slope = std::clamp(slope, -1.0, 1.0);
    double intercept = (sy - slope * sx) / n;  // value at tLast
    *out = static_cast<float>(intercept + slope * forecastSeconds);
    return ScopedAStatus::ok();
}

binder_status_t Thermal::dump(int fd, const char**, uint32_t) {
    std::lock_guard<std::mutex> l(mLock);
    std::string s = "Temperatures:\n";
    for (const auto& t : mSensors) {
        s += StringPrintf("  %-8s %6.1f C  %-9s  (%s)\n", t.name.c_str(), t.value,
                          toString(t.severity).c_str(), t.path.c_str());
    }
    s += "Cooling devices:\n";
    for (const auto& c : mCoolingDevs) {
        s += StringPrintf("  %-40s %-9s state %lld\n", c.name.c_str(), toString(c.type).c_str(),
                          static_cast<long long>(c.value));
    }
    s += StringPrintf("Callbacks: %zu thermal, %zu cooling\n", mThermalCbs.size(),
                      mCoolingCbs.size());
    ::android::base::WriteStringToFd(s, fd);
    return STATUS_OK;
}

}  // namespace aidl::android::hardware::thermal::impl::g12b
