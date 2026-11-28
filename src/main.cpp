#include "core/countdown_math.hpp"
#include "core/json_store.hpp"
#include "core/memory_trim.hpp"
#include "core/poster_search.hpp"
#include "core/startup.hpp"
#include "core/sys_telemetry.hpp"
#include "core/types.hpp"
#include "core/updater.hpp"
#include "core/win_raii.hpp"
#include "render/coupon_renderer.hpp"
#include "render/d2d_context.hpp"
#include "windows/settings_window.hpp"
#include "windows/tray_icon.hpp"
#include "windows/widget_window.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace inex {

namespace {

constexpr wchar_t kHostClassName[] = L"WidgetHostWindow";
constexpr UINT_PTR kDateCheckTimerId = 42;
constexpr UINT_PTR kTelemetryTimerId = 43;
constexpr UINT_PTR kAutoUpdateTimerId = 44;
constexpr UINT_PTR kTrayRetryTimerId = 45;

class WidgetApplication {
public:
    WidgetApplication() = default;
    ~WidgetApplication() { Shutdown(); }

    WidgetApplication(const WidgetApplication&) = delete;
    WidgetApplication& operator=(const WidgetApplication&) = delete;

    [[nodiscard]] bool Initialize(HINSTANCE hInst, bool startMinimized);
    int RunMessageLoop();
    void Shutdown() noexcept;

private:
    HINSTANCE hInst_{};
    HWND hostHwnd_{};
    UINT taskbarCreatedMsg_{0};

    AppConfig cfg_;
    D2dContext d2dCtx_;
    CouponRenderer couponRenderer_;
    PosterSearchService posterSearch_;
    SystemTelemetrySampler telemetry_;
    UpdateService updater_;
    TrayIcon tray_;
    std::unique_ptr<SettingsWindow> settingsWin_;
    std::vector<std::unique_ptr<WidgetWindow>> widgetWins_;
    std::unique_ptr<WidgetWindow> clockWin_;
    std::string placingWidgetId_;
    std::string lastCheckedDayIso_;
    uint64_t telemetryTickCount_{0};
    int trayRetryCount_{0};
    bool configLoaded_{false};
    bool initialized_{false};

    static LRESULT CALLBACK HostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleHostMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void SyncWidgets(bool snapCorners);
    void SyncClockWindow();
    void CheckDailyRolloverAndFinale();
    void CheckTelemetryTick();
    void TriggerTearOnAllVisible();
    void TriggerFinaleOnAllVisible();
    void SetPlacingWidgetId(const std::string& widgetId);
};

bool WidgetApplication::Initialize(HINSTANCE hInst, bool startMinimized) {
    hInst_ = hInst;
    if (!d2dCtx_.Initialize()) return false;
    if (!couponRenderer_.Initialize(d2dCtx_)) return false;

    RepairStartupIfEnabled();
    cfg_ = LoadConfigFromDisk();
    cfg_.launchAtStartup = IsStartupEnabled();
    configLoaded_ = true;

    // Prime initial telemetry readings so widgets & settings open with real values
    telemetry_.SampleCpuAndRam();
    telemetry_.SampleBatteriesAndBluetooth();
    telemetry_.SampleDisks();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &WidgetApplication::HostWndProc;
    wc.hInstance = hInst_;
    wc.lpszClassName = kHostClassName;
    ::RegisterClassExW(&wc);

    // Top-level hidden message window (not HWND_MESSAGE) so TaskbarCreated and
    // display/power broadcast notifications are delivered after Explorer startup.
    hostHwnd_ = ::CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kHostClassName, L"WidgetHost", WS_POPUP,
        0, 0, 0, 0, nullptr, nullptr, hInst_, this);
    if (!hostHwnd_) return false;

    taskbarCreatedMsg_ = ::RegisterWindowMessageW(L"TaskbarCreated");
    if (!tray_.Create(hostHwnd_, d2dCtx_.CreateAppIcon(32), L"Widget")) {
        ::SetTimer(hostHwnd_, kTrayRetryTimerId, 1500, nullptr);
    }

    HostActions actions{
        .onConfigChanged = [this](const AppConfig&) {
            SaveConfigToDisk(cfg_);
            SyncWidgets(true);
            SyncClockWindow();
        },
        .onTriggerTearPreview = [this]() { TriggerTearOnAllVisible(); },
        .onTriggerFinalePreview = [this]() { TriggerFinaleOnAllVisible(); },
        .onSetPlaceMode = [this](const std::string& id) { SetPlacingWidgetId(id); },
        .onCheckForUpdates = [this]() {
            if (hostHwnd_) updater_.CheckForUpdatesAsync(hostHwnd_, false);
        },
        .onInstallUpdate = [this](const std::string& url) {
            if (hostHwnd_) updater_.DownloadInstallerAsync(hostHwnd_, url);
        },
        .onQuitRequested = [this]() { ::PostQuitMessage(0); },
    };

    settingsWin_ = std::make_unique<SettingsWindow>(
        d2dCtx_, couponRenderer_, posterSearch_, telemetry_, cfg_, std::move(actions));
    if (!settingsWin_->Create(hInst_, d2dCtx_.CreateAppIcon(32))) {
        return false;
    }

    SyncWidgets(true);
    SyncClockWindow();
    CheckDailyRolloverAndFinale();
    ::SetTimer(hostHwnd_, kDateCheckTimerId, 60000, nullptr);
    ::SetTimer(hostHwnd_, kTelemetryTimerId, 1200, nullptr);
    if (cfg_.autoUpdate) {
        ::SetTimer(hostHwnd_, kAutoUpdateTimerId, 4500, nullptr);
    }

    initialized_ = true;

    if (!startMinimized) {
        settingsWin_->ShowAndFocus();
    } else {
        TrimProcessMemory();
    }
    return true;
}

int WidgetApplication::RunMessageLoop() {
    MSG msg{};
    while (::GetMessageW(&msg, nullptr, 0, 0) > 0) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

void WidgetApplication::Shutdown() noexcept {
    if (hostHwnd_) {
        ::KillTimer(hostHwnd_, kDateCheckTimerId);
        ::KillTimer(hostHwnd_, kTelemetryTimerId);
        ::KillTimer(hostHwnd_, kAutoUpdateTimerId);
        ::KillTimer(hostHwnd_, kTrayRetryTimerId);
    }
    tray_.Destroy();
    clockWin_.reset();
    widgetWins_.clear();
    if (settingsWin_) {
        settingsWin_->Destroy();
        settingsWin_.reset();
    }
    if (hostHwnd_) {
        ::DestroyWindow(hostHwnd_);
        hostHwnd_ = nullptr;
    }
    // Critical guard: NEVER overwrite config.json if Initialize() failed before loading config!
    if (configLoaded_ && initialized_) {
        SaveConfigToDisk(cfg_);
    }
    initialized_ = false;
    configLoaded_ = false;
}

void WidgetApplication::SyncClockWindow() {
    if (!cfg_.clock.enabled) {
        clockWin_.reset();
        return;
    }
    const bool dragClock = (placingWidgetId_ == "__clock__");
    if (!clockWin_) {
        auto cw = std::make_unique<WidgetWindow>(
            d2dCtx_, couponRenderer_, telemetry_,
            [this](const std::string& id, int x, int y) {
                if (id == "__clock__") {
                    cfg_.clock.freePosition = true;
                    cfg_.clock.x = x;
                    cfg_.clock.y = y;
                    SaveConfigToDisk(cfg_);
                    if (settingsWin_) settingsWin_->Repaint();
                }
            },
            nullptr);
        if (cw->CreateClock(hInst_, cfg_.clock, cfg_.pinBehindApps, dragClock)) {
            clockWin_ = std::move(cw);
        }
    } else {
        clockWin_->UpdateClockConfig(cfg_.clock, cfg_.pinBehindApps, dragClock);
    }
}

void WidgetApplication::SyncWidgets(bool snapCorners) {
    widgetWins_.erase(
        std::remove_if(widgetWins_.begin(), widgetWins_.end(), [&](const auto& win) {
            return std::none_of(cfg_.widgets.begin(), cfg_.widgets.end(), [&](const auto& c) {
                return c.id == win->widgetId();
            });
        }),
        widgetWins_.end());

    for (size_t i = 0; i < cfg_.widgets.size(); ++i) {
        auto& wCfg = cfg_.widgets[i];
        if (wCfg.corner != CornerPreset::Custom) {
            RECT work{};
            ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
            const auto m = GetWidgetMetrics(wCfg);
            const int tw = static_cast<int>(m.totalWidth);
            const int th = static_cast<int>(m.totalHeight);
            const int margin = 20;
            wCfg.customX = (wCfg.corner == CornerPreset::TopLeft || wCfg.corner == CornerPreset::BottomLeft)
                ? (work.left + margin)
                : (work.right - tw - margin);
            wCfg.customY = (wCfg.corner == CornerPreset::BottomLeft || wCfg.corner == CornerPreset::BottomRight)
                ? (work.bottom - th - margin)
                : (work.top + margin);
            wCfg.corner = CornerPreset::Custom;
        }
        const bool dragThis = (!placingWidgetId_.empty() && wCfg.id == placingWidgetId_);
        auto it = std::find_if(widgetWins_.begin(), widgetWins_.end(), [&](const auto& win) {
            return win->widgetId() == wCfg.id;
        });

        if (it == widgetWins_.end()) {
            auto win = std::make_unique<WidgetWindow>(
                d2dCtx_, couponRenderer_, telemetry_,
                [this](const std::string& id, int x, int y) {
                    for (auto& c : cfg_.widgets) {
                        if (c.id == id) {
                            c.corner = CornerPreset::Custom;
                            c.customX = x;
                            c.customY = y;
                            break;
                        }
                    }
                    SaveConfigToDisk(cfg_);
                },
                [this](const std::string& excludeId) -> std::vector<RECT> {
                    std::vector<RECT> out;
                    out.reserve(cfg_.widgets.size());
                    for (const auto& c : cfg_.widgets) {
                        if (!c.visible || c.id == excludeId) continue;
                        const auto om = GetWidgetMetrics(c);
                        const int marg = static_cast<int>(om.margin);
                        const int ox = c.customX + marg;
                        const int oy = c.customY + marg;
                        out.push_back(RECT{
                            ox, oy,
                            ox + static_cast<int>(std::round(om.cardWidth)),
                            oy + static_cast<int>(std::round(om.cardHeight))
                        });
                    }
                    return out;
                });
            if (win->Create(hInst_, wCfg, cfg_.pinBehindApps, dragThis, cfg_.snapToGrid)) {
                widgetWins_.push_back(std::move(win));
            }
        } else {
            (*it)->UpdateConfig(wCfg, cfg_.pinBehindApps, dragThis, cfg_.snapToGrid);
        }
    }
    (void)snapCorners;
}

void WidgetApplication::CheckDailyRolloverAndFinale() {
    const auto today = GetLocalToday();
    const std::string todayIso = FormatIsoDate(today);
    if (lastCheckedDayIso_ == todayIso) return;
    lastCheckedDayIso_ = todayIso;

    bool changed = false;
    for (size_t i = 0; i < cfg_.widgets.size(); ++i) {
        auto& w = cfg_.widgets[i];
        if (w.kind != WidgetKind::Countdown) continue;

        const auto status = CalculateCountdown(w.targetDate, today, w.cycle);
        const bool shouldTear = ShouldTriggerMorningTearOff(w, today, cfg_.dailyTearAnimation);
        w.lastSeenDate = todayIso;
        changed = true;

        for (auto& win : widgetWins_) {
            if (win->widgetId() == w.id) {
                if (shouldTear) {
                    win->TriggerTearOff();
                } else if (status.isToday) {
                    win->TriggerDayZeroFinale();
                } else {
                    win->RefreshFrame();
                }
            }
        }
    }
    if (changed) {
        SaveConfigToDisk(cfg_);
    }
}

void WidgetApplication::CheckTelemetryTick() {
    ++telemetryTickCount_;
    const bool settingsOpen = (settingsWin_ && settingsWin_->isVisible());

    const bool anyCpuRam = std::any_of(cfg_.widgets.begin(), cfg_.widgets.end(), [](const auto& w) {
        return w.visible && (w.kind == WidgetKind::CpuMonitor || w.kind == WidgetKind::RamMonitor);
    });
    const bool anyPowerBt = std::any_of(cfg_.widgets.begin(), cfg_.widgets.end(), [](const auto& w) {
        return w.visible && (w.kind == WidgetKind::BatteryMonitor || w.kind == WidgetKind::BluetoothMonitor);
    });
    const bool anyDisk = std::any_of(cfg_.widgets.begin(), cfg_.widgets.end(), [](const auto& w) {
        return w.visible && w.kind == WidgetKind::DiskMonitor;
    });

    bool updated = false;
    if (anyCpuRam || settingsOpen) {
        telemetry_.SampleCpuAndRam();
        updated = true;
        for (auto& win : widgetWins_) {
            const auto k = win->widgetKind();
            if (k == WidgetKind::CpuMonitor || k == WidgetKind::RamMonitor) {
                win->RefreshFrame();
            }
        }
    }

    if ((anyPowerBt || settingsOpen) && (telemetryTickCount_ % 4 == 0)) {
        telemetry_.SampleBatteriesAndBluetooth();
        updated = true;
        for (auto& win : widgetWins_) {
            const auto k = win->widgetKind();
            if (k == WidgetKind::BatteryMonitor || k == WidgetKind::BluetoothMonitor) {
                win->RefreshFrame();
            }
        }
    }

    if ((anyDisk || settingsOpen) && (telemetryTickCount_ % 8 == 0)) {
        telemetry_.SampleDisks();
        updated = true;
        for (auto& win : widgetWins_) {
            if (win->widgetKind() == WidgetKind::DiskMonitor) {
                win->RefreshFrame();
            }
        }
    }

    if (updated && settingsWin_ && settingsWin_->canAutoRefresh()) {
        settingsWin_->Repaint();
    }
}

void WidgetApplication::TriggerTearOnAllVisible() {
    for (auto& win : widgetWins_) {
        if (win->widgetKind() == WidgetKind::Countdown) {
            win->TriggerTearOff();
        }
    }
}

void WidgetApplication::TriggerFinaleOnAllVisible() {
    for (auto& win : widgetWins_) {
        if (win->widgetKind() == WidgetKind::Countdown) {
            win->TriggerDayZeroFinale();
        }
    }
}

void WidgetApplication::SetPlacingWidgetId(const std::string& widgetId) {
    placingWidgetId_ = widgetId;
    SyncWidgets(false);
    SyncClockWindow();
    if (settingsWin_) settingsWin_->SetPlacingWidgetId(placingWidgetId_);
}

LRESULT CALLBACK WidgetApplication::HostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WidgetApplication* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<WidgetApplication*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hostHwnd_ = hwnd;
    } else {
        self = reinterpret_cast<WidgetApplication*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleHostMessage(msg, wParam, lParam);
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT WidgetApplication::HandleHostMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (taskbarCreatedMsg_ != 0 && msg == taskbarCreatedMsg_) {
        tray_.RecreateIfTaskbarRestarted();
        return 0;
    }

    switch (msg) {
    case WM_APP_TRAY: {
        const UINT evt = LOWORD(lParam);
        if (evt == WM_LBUTTONUP || evt == WM_LBUTTONDBLCLK ||
            evt == NIN_SELECT || evt == NIN_KEYSELECT) {
            if (settingsWin_) settingsWin_->ShowAndFocus();
        } else if (evt == WM_RBUTTONUP || evt == WM_CONTEXTMENU) {
            const bool anyVis = std::any_of(cfg_.widgets.begin(), cfg_.widgets.end(),
                                            [](const auto& w) { return w.visible; });
            tray_.ShowContextMenu(!placingWidgetId_.empty(), anyVis);
        }
        return 0;
    }

    case WM_COMMAND: {
        switch (static_cast<TrayCommand>(LOWORD(wParam))) {
        case TrayCommand::OpenSettings:
            if (settingsWin_) settingsWin_->ShowAndFocus();
            break;
        case TrayCommand::QuickAdd: {
            WidgetConfig nw{};
            nw.id = GenerateWidgetId();
            nw.kind = WidgetKind::Countdown;
            nw.title = "New Countdown";
            nw.targetDate = FormatIsoDate(AddDateOffset(GetLocalToday(), 0, 0, 7));
            nw.lastSeenDate = FormatIsoDate(GetLocalToday());
            nw.corner = CornerPreset::Custom;
            cfg_.selectedWidgetId = nw.id;
            cfg_.widgets.push_back(std::move(nw));
            SaveConfigToDisk(cfg_);
            SyncWidgets(false);
            if (settingsWin_) settingsWin_->ShowAndFocus(&cfg_.selectedWidgetId, true);
            break;
        }
        case TrayCommand::TogglePlaceMode:
            if (!placingWidgetId_.empty()) {
                SetPlacingWidgetId("");
            } else if (!cfg_.widgets.empty()) {
                const std::string targetId = cfg_.selectedWidgetId.empty()
                    ? cfg_.widgets.front().id
                    : cfg_.selectedWidgetId;
                SetPlacingWidgetId(targetId);
            }
            break;
        case TrayCommand::ReplayTearOff:
            TriggerTearOnAllVisible();
            break;
        case TrayCommand::ToggleAllVisible: {
            const bool anyVis = std::any_of(cfg_.widgets.begin(), cfg_.widgets.end(),
                                            [](const auto& w) { return w.visible; });
            for (auto& w : cfg_.widgets) w.visible = !anyVis;
            SaveConfigToDisk(cfg_);
            SyncWidgets(false);
            if (settingsWin_) settingsWin_->Repaint();
            break;
        }
        case TrayCommand::ExitApp:
            ::PostQuitMessage(0);
            break;
        }
        return 0;
    }

    case WM_TIMER:
        if (wParam == kDateCheckTimerId) {
            CheckDailyRolloverAndFinale();
        } else if (wParam == kTelemetryTimerId) {
            CheckTelemetryTick();
        } else if (wParam == kAutoUpdateTimerId) {
            ::KillTimer(hostHwnd_, kAutoUpdateTimerId);
            if (cfg_.autoUpdate) {
                updater_.CheckForUpdatesAsync(hostHwnd_, true);
            }
        } else if (wParam == kTrayRetryTimerId) {
            if (tray_.isAdded() || trayRetryCount_ >= 20) {
                ::KillTimer(hostHwnd_, kTrayRetryTimerId);
            } else {
                ++trayRetryCount_;
                tray_.RecreateIfTaskbarRestarted();
                if (tray_.isAdded()) {
                    ::KillTimer(hostHwnd_, kTrayRetryTimerId);
                }
            }
        }
        return 0;

    case WM_APP_UPDATE_CHECK_DONE: {
        UpdateCheckOutcome out{};
        while (updater_.PopCheckOutcome(out)) {
            if (!out.ok) {
                if (!out.autoInstallRequested && settingsWin_) {
                    settingsWin_->SetUpdateState(false, false, false, "", "", out.error);
                }
                continue;
            }
            if (out.updateAvailable) {
                if (out.autoInstallRequested && !out.downloadUrl.empty()) {
                    if (settingsWin_) {
                        settingsWin_->SetUpdateState(false, true, true, out.latestTag, out.downloadUrl,
                                                     "Auto-updating to " + out.latestTag + "...");
                    }
                    updater_.DownloadInstallerAsync(hostHwnd_, out.downloadUrl);
                } else if (settingsWin_) {
                    settingsWin_->SetUpdateState(false, false, true, out.latestTag, out.downloadUrl,
                                                 "Update " + out.latestTag + " available");
                }
            } else if (!out.autoInstallRequested && settingsWin_) {
                settingsWin_->SetUpdateState(false, false, false, out.latestTag, "",
                                             "Up to date (v" + out.currentVersion + ")");
            }
        }
        return 0;
    }

    case WM_APP_UPDATE_DOWNLOAD_DONE: {
        UpdateDownloadOutcome out{};
        while (updater_.PopDownloadOutcome(out)) {
            if (out.ok && !out.installerPath.empty()) {
                if (settingsWin_) {
                    settingsWin_->SetUpdateState(false, false, false, "", "", "Installing update...");
                }
                const std::wstring wExe = Utf8ToUtf16(out.installerPath);
                ::ShellExecuteW(nullptr, L"open", wExe.c_str(),
                                L"/VERYSILENT /SUPPRESSMSGBOXES /NORESTART", nullptr, SW_SHOWNORMAL);
            } else if (settingsWin_) {
                settingsWin_->SetUpdateState(false, false, false, "", "", out.error);
            }
        }
        return 0;
    }

    case WM_DISPLAYCHANGE:
        SyncWidgets(true);
        SyncClockWindow();
        return 0;

    case WM_POWERBROADCAST:
        if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
            CheckDailyRolloverAndFinale();
        }
        return TRUE;

    case WM_QUERYENDSESSION:
        if (configLoaded_ && initialized_) {
            SaveConfigToDisk(cfg_);
        }
        return TRUE;

    default:
        break;
    }
    return ::DefWindowProcW(hostHwnd_, msg, wParam, lParam);
}

} // namespace
} // namespace inex

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR lpCmdLine, int) {
    ::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    const bool startMinimized = (lpCmdLine && wcsstr(lpCmdLine, L"--minimized") != nullptr);
    inex::UniqueHandle instanceMutex{::CreateMutexW(nullptr, TRUE, L"Local\\WidgetSingleInstanceMutex")};
    if (!instanceMutex || ::GetLastError() == ERROR_ALREADY_EXISTS) {
        if (!startMinimized) {
            if (HWND existing = ::FindWindowW(L"WidgetSettingsWindow", L"Widget")) {
                ::ShowWindow(existing, SW_RESTORE);
                ::ShowWindow(existing, SW_SHOW);
                ::InvalidateRect(existing, nullptr, FALSE);
                ::SetForegroundWindow(existing);
            }
        }
        return 0;
    }

    inex::ComInitGuard comGuard;
    if (!comGuard.ok()) {
        return 1;
    }

    inex::WidgetApplication app;
    bool ok = app.Initialize(hInstance, startMinimized);
    // At early Windows boot, D2D/WDDM/Explorer may take a moment to warm up
    if (!ok && startMinimized) {
        for (int attempt = 0; attempt < 6 && !ok; ++attempt) {
            app.Shutdown();
            ::Sleep(500);
            ok = app.Initialize(hInstance, startMinimized);
        }
    }
    if (!ok) {
        return 1;
    }
    return app.RunMessageLoop();
}
