/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/android/hardware/thermal/BnThermal.h>

#include <array>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace aidl::android::hardware::thermal::impl::g12b {

constexpr size_t kNumSeverities = 7;  // ThrottlingSeverity NONE..SHUTDOWN

// One temperature Android sees. Several can read the same sysfs file (the
// G12B has one SoC sensor for the CPUs, the GPU and the virtual skin).
struct Sensor {
    std::string name;
    TemperatureType type;
    std::string path;   // sysfs file holding the reading
    float divisor;      // reading / divisor = Celsius
    std::array<float, kNumSeverities> hot;  // NaN = level not used
    float hysteresis;   // Celsius below a threshold before stepping down
    ThrottlingSeverity severity = ThrottlingSeverity::NONE;
    float value = 0.0f;
    int shutdownCount = 0;  // consecutive polls at SHUTDOWN (debounce)
};

struct CoolingDev {
    std::string name;
    CoolingType type;
    std::string curStatePath;
    int64_t value = 0;
};

class Thermal : public BnThermal {
  public:
    Thermal();
    ~Thermal() override;

    ndk::ScopedAStatus getCoolingDevices(std::vector<CoolingDevice>* out) override;
    ndk::ScopedAStatus getCoolingDevicesWithType(CoolingType type,
                                                 std::vector<CoolingDevice>* out) override;
    ndk::ScopedAStatus getTemperatures(std::vector<Temperature>* out) override;
    ndk::ScopedAStatus getTemperaturesWithType(TemperatureType type,
                                               std::vector<Temperature>* out) override;
    ndk::ScopedAStatus getTemperatureThresholds(std::vector<TemperatureThreshold>* out) override;
    ndk::ScopedAStatus getTemperatureThresholdsWithType(
            TemperatureType type, std::vector<TemperatureThreshold>* out) override;
    ndk::ScopedAStatus registerThermalChangedCallback(
            const std::shared_ptr<IThermalChangedCallback>& cb) override;
    ndk::ScopedAStatus registerThermalChangedCallbackWithType(
            const std::shared_ptr<IThermalChangedCallback>& cb, TemperatureType type) override;
    ndk::ScopedAStatus unregisterThermalChangedCallback(
            const std::shared_ptr<IThermalChangedCallback>& cb) override;
    ndk::ScopedAStatus registerCoolingDeviceChangedCallbackWithType(
            const std::shared_ptr<ICoolingDeviceChangedCallback>& cb, CoolingType type) override;
    ndk::ScopedAStatus unregisterCoolingDeviceChangedCallback(
            const std::shared_ptr<ICoolingDeviceChangedCallback>& cb) override;
    ndk::ScopedAStatus forecastSkinTemperature(int32_t forecastSeconds, float* out) override;

    binder_status_t dump(int fd, const char** args, uint32_t numArgs) override;

  private:
    struct ThermalCb {
        std::shared_ptr<IThermalChangedCallback> cb;
        std::optional<TemperatureType> type;
    };
    struct CoolingCb {
        std::shared_ptr<ICoolingDeviceChangedCallback> cb;
        CoolingType type;
    };

    void discover();
    void pollLoop();
    // Reads every sensor and cooling device; fills the change lists.
    void pollOnce(std::vector<Temperature>* tempChanges, std::vector<CoolingDevice>* cdevChanges);
    void notify(const std::vector<Temperature>& temps, const std::vector<CoolingDevice>& cdevs);

    static Temperature toAidl(const Sensor& s);
    static TemperatureThreshold thresholdOf(const Sensor& s);
    static CoolingDevice toAidl(const CoolingDev& c);

    std::mutex mLock;  // guards everything below
    std::vector<Sensor> mSensors;
    std::vector<CoolingDev> mCoolingDevs;
    std::vector<ThermalCb> mThermalCbs;
    std::vector<CoolingCb> mCoolingCbs;
    // Skin history for forecastSkinTemperature: (seconds since boot, Celsius)
    std::deque<std::pair<double, float>> mSkinHistory;

    std::mutex mThreadLock;
    std::condition_variable mThreadCv;
    bool mStop = false;
    std::thread mThread;
};

}  // namespace aidl::android::hardware::thermal::impl::g12b
