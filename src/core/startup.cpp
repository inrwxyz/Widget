#include "startup.hpp"
#include "win_raii.hpp"

#include <windows.h>

#include <cwctype>
#include <string>
#include <string_view>

namespace inex {

namespace {

constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kApprovedKeyPath[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
constexpr wchar_t kRunValueName[] = L"Widget";

[[nodiscard]] std::wstring GetCurrentExePath() {
    std::wstring exePath(MAX_PATH, L'\0');
    const DWORD len = ::GetModuleFileNameW(nullptr, exePath.data(), MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return {};
    }
    exePath.resize(len);
    return exePath;
}

[[nodiscard]] bool FileExistsOnDisk(const std::wstring& path) noexcept {
    if (path.empty()) return false;
    const DWORD attrs = ::GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

[[nodiscard]] std::wstring ExtractExecutablePath(std::wstring_view raw) {
    while (!raw.empty() && std::iswspace(raw.front())) {
        raw.remove_prefix(1);
    }
    if (raw.empty()) return {};

    if (raw.front() == L'"') {
        raw.remove_prefix(1);
        const size_t endQuote = raw.find(L'"');
        if (endQuote == std::wstring_view::npos) return {};
        return std::wstring(raw.substr(0, endQuote));
    }

    const size_t spacePos = raw.find_first_of(L" \t");
    if (spacePos == std::wstring_view::npos) {
        return std::wstring(raw);
    }
    return std::wstring(raw.substr(0, spacePos));
}

[[nodiscard]] bool ReadRunCommand(std::wstring& outCmd) {
    outCmd.clear();
    HKEY rawKey = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_READ, &rawKey) != ERROR_SUCCESS) {
        return false;
    }
    UniqueRegKey key{rawKey};
    DWORD type = 0;
    DWORD cbData = 0;
    if (::RegQueryValueExW(key.get(), kRunValueName, nullptr, &type, nullptr, &cbData) != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ) || cbData <= sizeof(wchar_t)) {
        return false;
    }
    std::wstring buf(cbData / sizeof(wchar_t), L'\0');
    if (::RegQueryValueExW(key.get(), kRunValueName, nullptr, &type,
                           reinterpret_cast<BYTE*>(buf.data()), &cbData) != ERROR_SUCCESS) {
        return false;
    }
    while (!buf.empty() && buf.back() == L'\0') {
        buf.pop_back();
    }
    outCmd = std::move(buf);
    return !outCmd.empty();
}

[[nodiscard]] bool IsStartupApprovedEnabled() {
    HKEY rawKey = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, kApprovedKeyPath, 0, KEY_READ, &rawKey) != ERROR_SUCCESS) {
        return true;
    }
    UniqueRegKey key{rawKey};
    DWORD type = 0;
    BYTE data[32]{};
    DWORD cbData = sizeof(data);
    if (::RegQueryValueExW(key.get(), kRunValueName, nullptr, &type, data, &cbData) != ERROR_SUCCESS ||
        cbData == 0) {
        return true;
    }
    // Windows marks disabled StartupApproved entries with odd low bit (e.g., 0x03)
    return (data[0] & 0x01u) == 0u;
}

void MarkStartupApprovedEnabled() {
    HKEY rawKey = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, kApprovedKeyPath, 0, KEY_SET_VALUE, &rawKey) != ERROR_SUCCESS) {
        return;
    }
    UniqueRegKey key{rawKey};
    BYTE enabled[12]{0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    ::RegSetValueExW(key.get(), kRunValueName, 0, REG_BINARY, enabled, sizeof(enabled));
}

} // namespace

void RepairStartupIfEnabled() {
    std::wstring cmd;
    if (!ReadRunCommand(cmd)) return;

    const std::wstring registeredExe = ExtractExecutablePath(cmd);
    const std::wstring currentExe = GetCurrentExePath();
    if (currentExe.empty()) return;

    const bool hasMinimized = (cmd.find(L"--minimized") != std::wstring::npos);
    const bool registeredExists = FileExistsOnDisk(registeredExe);
    const bool sameExe = !registeredExe.empty() && (::_wcsicmp(registeredExe.c_str(), currentExe.c_str()) == 0);

    // Repair dead/moved paths (e.g., Downloads\Widget.exe -> Programs\Widget\Widget.exe)
    // or ensure "--minimized" is present when running from the installed location.
    const bool currentLooksInstalled =
        (currentExe.find(L"\\Programs\\Widget\\") != std::wstring::npos) ||
        (currentExe.find(L"\\Program Files\\Widget\\") != std::wstring::npos);
    if (!registeredExists || !hasMinimized || (currentLooksInstalled && !sameExe)) {
        SetStartupEnabled(true);
    }
}

bool IsStartupEnabled() {
    std::wstring cmd;
    if (!ReadRunCommand(cmd)) return false;

    const std::wstring exe = ExtractExecutablePath(cmd);
    if (!FileExistsOnDisk(exe)) return false;
    return IsStartupApprovedEnabled();
}

bool SetStartupEnabled(bool enable) {
    HKEY rawKey = nullptr;
    if (::RegCreateKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, nullptr, 0, KEY_WRITE,
                          nullptr, &rawKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    UniqueRegKey key{rawKey};

    if (!enable) {
        const LSTATUS del = ::RegDeleteValueW(key.get(), kRunValueName);
        return del == ERROR_SUCCESS || del == ERROR_FILE_NOT_FOUND;
    }

    const std::wstring exePath = GetCurrentExePath();
    if (exePath.empty()) {
        return false;
    }
    const std::wstring quoted = L"\"" + exePath + L"\" --minimized";
    const DWORD bytes = static_cast<DWORD>((quoted.size() + 1) * sizeof(wchar_t));
    const bool ok = ::RegSetValueExW(key.get(), kRunValueName, 0, REG_SZ,
                                     reinterpret_cast<const BYTE*>(quoted.c_str()), bytes) == ERROR_SUCCESS;
    if (ok) {
        MarkStartupApprovedEnabled();
    }
    return ok;
}

} // namespace inex
