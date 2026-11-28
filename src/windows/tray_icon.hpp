#pragma once

#include "../core/win_raii.hpp"

#include <shellapi.h>
#include <windows.h>

namespace inex {

inline constexpr UINT WM_APP_TRAY = WM_APP + 100;

enum class TrayCommand : UINT {
    OpenSettings = 1001,
    QuickAdd = 1002,
    TogglePlaceMode = 1003,
    ReplayTearOff = 1004,
    ToggleAllVisible = 1005,
    ExitApp = 1006,
};

class TrayIcon {
public:
    TrayIcon() = default;
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    bool Create(HWND ownerHwnd, UniqueIcon icon, const wchar_t* tooltip);
    void Destroy() noexcept;
    void RecreateIfTaskbarRestarted();
    [[nodiscard]] bool isAdded() const noexcept { return added_; }

    void ShowContextMenu(bool placeModeActive, bool anyWidgetVisible) const;

private:
    HWND ownerHwnd_{};
    UniqueIcon icon_;
    NOTIFYICONDATAW nid_{};
    bool added_{false};
};

} // namespace inex
