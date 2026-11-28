#include "sys_telemetry.hpp"
#include "countdown_math.hpp"
#include "win_raii.hpp"

#include <windows.h>
#include <initguid.h>
#include <setupapi.h>
#include <devpkey.h>

#include <algorithm>
#include <array>

namespace inex {

namespace {

struct DevInfoCloser {
    void operator()(HDEVINFO h) const noexcept {
        if (h && h != INVALID_HANDLE_VALUE) {
            ::SetupDiDestroyDeviceInfoList(h);
        }
    }
};
using UniqueDevInfo = std::unique_ptr<void, DevInfoCloser>;

[[nodiscard]] uint64_t FileTimeToU64(const FILETIME& ft) noexcept {
    return (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}

void PushHistory(std::array<float, 24>& hist, float val) noexcept {
    for (size_t i = 0; i + 1 < hist.size(); ++i) {
        hist[i] = hist[i + 1];
    }
    hist.back() = std::clamp(val, 0.0f, 100.0f);
}

[[nodiscard]] std::string ReadCpuBrandShort() {
    HKEY raw = nullptr;
    if (::RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                        L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                        0, KEY_READ, &raw) != ERROR_SUCCESS) {
        return "CPU";
    }
    UniqueRegKey key{raw};
    wchar_t buf[128]{};
    DWORD bytes = sizeof(buf);
    DWORD type = 0;
    if (::RegQueryValueExW(key.get(), L"ProcessorNameString", nullptr, &type,
                           reinterpret_cast<BYTE*>(buf), &bytes) != ERROR_SUCCESS) {
        return "CPU";
    }
    std::string full = Utf16ToUtf8(buf);
    while (!full.empty() && (full.front() == ' ' || full.front() == '\t')) full.erase(full.begin());
    if (full.size() > 24) full.resize(24);
    return full.empty() ? "CPU" : full;
}

} // namespace

SystemTelemetrySampler::SystemTelemetrySampler() {
    SYSTEM_INFO si{};
    ::GetSystemInfo(&si);
    snap_.cpuCores = std::max(1, static_cast<int>(si.dwNumberOfProcessors));
    snap_.cpuName = ReadCpuBrandShort();

    FILETIME idleFt{}, kernelFt{}, userFt{};
    if (::GetSystemTimes(&idleFt, &kernelFt, &userFt)) {
        prevIdle_ = FileTimeToU64(idleFt);
        prevKernel_ = FileTimeToU64(kernelFt);
        prevUser_ = FileTimeToU64(userFt);
        hasPrevCpu_ = true;
    }

    SampleCpuAndRam();
    SampleBatteriesAndBluetooth();
    SampleDisks();
}

void SystemTelemetrySampler::SampleCpuAndRam() {
    // 1. CPU percent from GetSystemTimes kernel/user/idle delta
    FILETIME idleFt{}, kernelFt{}, userFt{};
    if (::GetSystemTimes(&idleFt, &kernelFt, &userFt)) {
        const uint64_t idle = FileTimeToU64(idleFt);
        const uint64_t kernel = FileTimeToU64(kernelFt);
        const uint64_t user = FileTimeToU64(userFt);
        if (hasPrevCpu_) {
            const uint64_t dIdle = idle - prevIdle_;
            const uint64_t dKernel = kernel - prevKernel_;
            const uint64_t dUser = user - prevUser_;
            const uint64_t total = dKernel + dUser;
            if (total > 0) {
                const double busy = static_cast<double>(total > dIdle ? (total - dIdle) : 0);
                snap_.cpuPercent = std::clamp(static_cast<float>((busy * 100.0) / static_cast<double>(total)), 0.0f, 100.0f);
            }
        }
        prevIdle_ = idle;
        prevKernel_ = kernel;
        prevUser_ = user;
        hasPrevCpu_ = true;
    }
    PushHistory(snap_.cpuHistory, snap_.cpuPercent);

    // 2. RAM usage from GlobalMemoryStatusEx
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (::GlobalMemoryStatusEx(&ms)) {
        constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
        const double totalGb = static_cast<double>(ms.ullTotalPhys) / kGiB;
        const double availGb = static_cast<double>(ms.ullAvailPhys) / kGiB;
        snap_.ramTotalGb = static_cast<float>(totalGb);
        snap_.ramUsedGb = static_cast<float>(std::max(0.0, totalGb - availGb));
        snap_.ramPercent = static_cast<float>(ms.dwMemoryLoad);
    }
    PushHistory(snap_.ramHistory, snap_.ramPercent);
}

void SystemTelemetrySampler::SampleBatteriesAndBluetooth() {
    // 1. Laptop / UPS battery via GetSystemPowerStatus
    SYSTEM_POWER_STATUS sps{};
    if (::GetSystemPowerStatus(&sps)) {
        const bool noSysBatt = (sps.BatteryFlag & 128) != 0 || sps.BatteryLifePercent == 255;
        snap_.hasSystemBattery = !noSysBatt;
        snap_.sysCharging = (sps.ACLineStatus == 1) || ((sps.BatteryFlag & 8) != 0);
        snap_.sysBatteryPercent = noSysBatt ? 100 : std::clamp(static_cast<int>(sps.BatteryLifePercent), 0, 100);
        snap_.sysBatteryLifeMinutes = (!noSysBatt && !snap_.sysCharging && sps.BatteryLifeTime != 0xFFFFFFFFu)
            ? static_cast<int>(sps.BatteryLifeTime / 60u)
            : -1;
    }

    // 2. Connected Bluetooth batteries via SetupAPI PnP DEVPKEY ({104EA319-6EE2-4701-BD47-8DDBF425BBE5}, pid=2)
    static constexpr DEVPROPKEY kBtBatteryProp{
        {0x104EA319, 0x6EE2, 0x4701, {0xBD, 0x47, 0x8D, 0xDB, 0xF4, 0x25, 0xBB, 0xE5}},
        2
    };

    snap_.bluetoothDevices.clear();
    for (const wchar_t* enumerator : {L"BTHENUM", L"BTHLE"}) {
        UniqueDevInfo set{::SetupDiGetClassDevsW(nullptr, enumerator, nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES)};
        if (!set || set.get() == INVALID_HANDLE_VALUE) continue;

        SP_DEVINFO_DATA data{};
        data.cbSize = sizeof(data);
        for (DWORD idx = 0; ::SetupDiEnumDeviceInfo(set.get(), idx, &data); ++idx) {
            DEVPROPTYPE propType = 0;
            BYTE battBuf[8]{};
            if (!::SetupDiGetDevicePropertyW(set.get(), &data, &kBtBatteryProp,
                                             &propType, battBuf, sizeof(battBuf), nullptr, 0)) {
                continue;
            }
            const int pct = static_cast<int>(battBuf[0]);
            if (pct < 0 || pct > 100) continue;

            wchar_t nameBuf[256]{};
            DEVPROPTYPE nameType = 0;
            if (!::SetupDiGetDevicePropertyW(set.get(), &data, &DEVPKEY_Device_FriendlyName,
                                             &nameType, reinterpret_cast<BYTE*>(nameBuf),
                                             sizeof(nameBuf), nullptr, 0)) {
                continue;
            }
            const std::string devName = Utf16ToUtf8(nameBuf);
            if (devName.empty()) continue;

            const bool dup = std::any_of(snap_.bluetoothDevices.begin(), snap_.bluetoothDevices.end(),
                                         [&](const auto& b) { return b.name == devName; });
            if (!dup) {
                snap_.bluetoothDevices.push_back(BluetoothBatteryEntry{devName, pct});
            }
            if (snap_.bluetoothDevices.size() >= 6) break;
        }
    }
}

void SystemTelemetrySampler::SampleDisks() {
    snap_.disks.clear();
    wchar_t driveBuf[512]{};
    const DWORD len = ::GetLogicalDriveStringsW(static_cast<DWORD>(std::size(driveBuf) - 1), driveBuf);
    if (len == 0) return;

    constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
    for (const wchar_t* p = driveBuf; *p != L'\0'; p += wcslen(p) + 1) {
        const UINT dtype = ::GetDriveTypeW(p);
        if (dtype != DRIVE_FIXED && dtype != DRIVE_REMOVABLE) continue;

        ULARGE_INTEGER availBytes{}, totalBytes{}, freeBytes{};
        if (!::GetDiskFreeSpaceExW(p, &availBytes, &totalBytes, &freeBytes) || totalBytes.QuadPart == 0) {
            continue;
        }

        wchar_t volBuf[128]{};
        ::GetVolumeInformationW(p, volBuf, static_cast<DWORD>(std::size(volBuf)), nullptr, nullptr, nullptr, nullptr, 0);

        DiskDriveEntry d{};
        d.rootPath = Utf16ToUtf8(p);
        d.label = Utf16ToUtf8(volBuf);
        if (d.label.empty()) d.label = (dtype == DRIVE_REMOVABLE) ? "USB Drive" : "Local Disk";

        const double totalGb = static_cast<double>(totalBytes.QuadPart) / kGiB;
        const double freeGb = static_cast<double>(freeBytes.QuadPart) / kGiB;
        const double usedGb = std::max(0.0, totalGb - freeGb);
        d.totalGb = static_cast<float>(totalGb);
        d.freeGb = static_cast<float>(freeGb);
        d.usedGb = static_cast<float>(usedGb);
        d.usedPercent = static_cast<float>(std::clamp((usedGb * 100.0) / totalGb, 0.0, 100.0));
        snap_.disks.push_back(std::move(d));
        if (snap_.disks.size() >= 8) break;
    }
}

} // namespace inex
