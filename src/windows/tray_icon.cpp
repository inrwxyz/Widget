#include "tray_icon.hpp"

#include <cwchar>

namespace inex {

TrayIcon::~TrayIcon() {
    Destroy();
}

bool TrayIcon::Create(HWND ownerHwnd, UniqueIcon icon, const wchar_t* tooltip) {
    ownerHwnd_ = ownerHwnd;
    icon_ = std::move(icon);

    nid_ = {};
    nid_.cbSize = sizeof(NOTIFYICONDATAW);
    nid_.hWnd = ownerHwnd_;
    nid_.uID = 1;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid_.uCallbackMessage = WM_APP_TRAY;
    nid_.hIcon = icon_.get();
    if (tooltip) {
        wcsncpy_s(nid_.szTip, tooltip, _TRUNCATE);
    }

    added_ = (::Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE);
    if (added_) {
        nid_.uVersion = NOTIFYICON_VERSION_4;
        ::Shell_NotifyIconW(NIM_SETVERSION, &nid_);
    }
    return added_;
}

void TrayIcon::Destroy() noexcept {
    if (added_) {
        ::Shell_NotifyIconW(NIM_DELETE, &nid_);
        added_ = false;
    }
}

void TrayIcon::RecreateIfTaskbarRestarted() {
    if (!ownerHwnd_ || !icon_) return;
    added_ = (::Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE);
    if (added_) {
        nid_.uVersion = NOTIFYICON_VERSION_4;
        ::Shell_NotifyIconW(NIM_SETVERSION, &nid_);
    }
}

void TrayIcon::ShowContextMenu(bool placeModeActive, bool anyWidgetVisible) const {
    if (!ownerHwnd_) return;
    UniqueMenu menu{::CreatePopupMenu()};
    if (!menu) return;

    ::AppendMenuW(menu.get(), MF_STRING, static_cast<UINT_PTR>(TrayCommand::OpenSettings), L"Open Settings");
    ::AppendMenuW(menu.get(), MF_STRING, static_cast<UINT_PTR>(TrayCommand::QuickAdd), L"+ Quick Add Countdown");
    ::AppendMenuW(menu.get(), MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(menu.get(), MF_STRING | (placeModeActive ? MF_CHECKED : 0),
                  static_cast<UINT_PTR>(TrayCommand::TogglePlaceMode), L"Place & Pin Widgets");
    ::AppendMenuW(menu.get(), MF_STRING, static_cast<UINT_PTR>(TrayCommand::ReplayTearOff), L"Replay Tear-Off Animation");
    ::AppendMenuW(menu.get(), MF_STRING | (anyWidgetVisible ? MF_CHECKED : 0),
                  static_cast<UINT_PTR>(TrayCommand::ToggleAllVisible), L"Show Desktop Widgets");
    ::AppendMenuW(menu.get(), MF_SEPARATOR, 0, nullptr);
    ::AppendMenuW(menu.get(), MF_STRING, static_cast<UINT_PTR>(TrayCommand::ExitApp), L"Exit");

    ::SetMenuDefaultItem(menu.get(), static_cast<UINT>(TrayCommand::OpenSettings), FALSE);

    POINT pt{};
    ::GetCursorPos(&pt);
    ::SetForegroundWindow(ownerHwnd_);
    ::TrackPopupMenuEx(menu.get(), TPM_RIGHTALIGN | TPM_BOTTOMALIGN | TPM_RIGHTBUTTON,
                       pt.x, pt.y, ownerHwnd_, nullptr);
    ::PostMessageW(ownerHwnd_, WM_NULL, 0, 0);
}

} // namespace inex
