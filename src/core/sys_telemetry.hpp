#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace inex {

struct BluetoothBatteryEntry {
    std::string name;
    int percent{0}; // 0..100
};

struct DiskDriveEntry {
    std::string rootPath; // e.g. "C:\\"
    std::string label;    // e.g. "Windows"
    float usedGb{0.0f};
    float totalGb{0.0f};
    float freeGb{0.0f};
    float usedPercent{0.0f};
};

struct SystemTelemetrySnapshot {
    float cpuPercent{0.0f};
    int cpuCores{4};
    std::string cpuName;
    std::array<float, 24> cpuHistory{};

    float ramPercent{0.0f};
    float ramUsedGb{0.0f};
    float ramTotalGb{16.0f};
    std::array<float, 24> ramHistory{};

    bool hasSystemBattery{false};
    bool sysCharging{false};
    int sysBatteryPercent{100};
    int sysBatteryLifeMinutes{-1};
    std::vector<BluetoothBatteryEntry> bluetoothDevices;

    std::vector<DiskDriveEntry> disks;

    [[nodiscard]] const DiskDriveEntry* FindDisk(std::string_view rootPath) const noexcept {
        if (!rootPath.empty()) {
            for (const auto& d : disks) {
                if (d.rootPath == rootPath) return &d;
            }
        }
        return disks.empty() ? nullptr : &disks.front();
    }

    [[nodiscard]] const BluetoothBatteryEntry* FindBluetoothDevice(std::string_view devName) const noexcept {
        if (!devName.empty()) {
            for (const auto& b : bluetoothDevices) {
                if (b.name == devName) return &b;
            }
        }
        return bluetoothDevices.empty() ? nullptr : &bluetoothDevices.front();
    }
};

class SystemTelemetrySampler {
public:
    SystemTelemetrySampler();
    ~SystemTelemetrySampler() = default;

    void SampleCpuAndRam();
    void SampleBatteriesAndBluetooth();
    void SampleDisks();

    [[nodiscard]] const SystemTelemetrySnapshot& snapshot() const noexcept { return snap_; }

private:
    SystemTelemetrySnapshot snap_;
    uint64_t prevIdle_{0};
    uint64_t prevKernel_{0};
    uint64_t prevUser_{0};
    bool hasPrevCpu_{false};
};

} // namespace inex
