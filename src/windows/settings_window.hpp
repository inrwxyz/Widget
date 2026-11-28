#pragma once

#include "../core/poster_search.hpp"
#include "../core/sys_telemetry.hpp"
#include "../core/types.hpp"
#include "../core/win_raii.hpp"
#include "../render/coupon_renderer.hpp"
#include "../render/d2d_context.hpp"
#include "../render/settings_renderer.hpp"

#include <d2d1_1.h>
#include <shellapi.h>
#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace inex {

struct HostActions {
    std::function<void(const AppConfig&)> onConfigChanged;
    std::function<void()> onTriggerTearPreview;
    std::function<void()> onTriggerFinalePreview;
    std::function<void(const std::string&)> onSetPlaceMode;
    std::function<void()> onCheckForUpdates;
    std::function<void(const std::string&)> onInstallUpdate;
    std::function<void()> onQuitRequested;
};

class SettingsWindow {
public:
    SettingsWindow(D2dContext& d2dCtx,
                   CouponRenderer& couponRenderer,
                   PosterSearchService& searchService,
                   const SystemTelemetrySampler& telemetry,
                   AppConfig& appCfg,
                   HostActions actions);
    ~SettingsWindow();

    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    [[nodiscard]] bool Create(HINSTANCE hInst, UniqueIcon appIcon);
    void Destroy() noexcept;

    void ShowAndFocus(const std::string* focusWidgetId = nullptr, bool openEditor = false);
    void HideWindow();
    void SetPlacingWidgetId(const std::string& widgetId);
    void SetUpdateState(bool checking, bool downloading, bool available,
                        const std::string& latestTag, const std::string& downloadUrl,
                        const std::string& statusText);
    void Repaint();

    [[nodiscard]] HWND hwnd() const noexcept { return hwnd_; }
    [[nodiscard]] bool isVisible() const noexcept { return hwnd_ && ::IsWindowVisible(hwnd_); }
    [[nodiscard]] bool canAutoRefresh() const noexcept {
        return isVisible() &&
               activeDrag_ == ActiveDragKind::None &&
               uiState_.focusedField == ActiveTextField::None &&
               !uiState_.styleDropdownOpen &&
               !uiState_.placementDropdownOpen;
    }

private:
    static constexpr UINT_PTR kCaretTimerId = 10;

    enum class ActiveDragKind {
        None = 0,
        Opacity,
        WidgetScale,
        ClockOpacity,
        ClockScale,
        HsvSatVal,
        HsvHue,
    };

    D2dContext& d2dCtx_;
    CouponRenderer& couponRenderer_;
    PosterSearchService& searchService_;
    const SystemTelemetrySampler& telemetry_;
    AppConfig& appCfg_;
    HostActions actions_;

    SettingsRenderer renderer_;
    SettingsUiState uiState_;
    std::vector<HitTarget> hits_;

    HWND hwnd_{};
    UniqueIcon appIcon_;
    UniqueDc memDc_;
    UniqueBitmap dib_;
    void* dibBits_{nullptr};
    int bufW_{0};
    int bufH_{0};
    ComPtr<ID2D1DCRenderTarget> dcTarget_;
    ActiveDragKind activeDrag_{ActiveDragKind::None};
    float dpiScale_{1.0f};

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void EnsureBackbuffer(int wPx, int hPx);
    void ReleaseBackbuffer() noexcept;
    void RenderFrame(HDC targetDc = nullptr);

    [[nodiscard]] WidgetConfig* FindWidgetMutable(const std::string& id) noexcept;
    [[nodiscard]] WidgetConfig* SelectedWidget() noexcept;
    [[nodiscard]] const WidgetConfig* SelectedWidget() const noexcept;
    [[nodiscard]] WidgetConfig* StyleTargetWidget() noexcept;
    [[nodiscard]] WidgetConfig* ActiveContextWidget() noexcept;
    [[nodiscard]] std::string* ActiveFieldString();

    [[nodiscard]] D2D1_POINT_2F ClientPtToDip(LPARAM lParam) const noexcept;
    [[nodiscard]] int HitTestAt(D2D1_POINT_2F pt) const noexcept;
    void HandleHitClick(const HitTarget& hit, D2D1_POINT_2F pt);
    void HandleDropFiles(HDROP hDrop);
    void BrowseLocalImage(bool forClockWallpaper = false);
    void ApplyDateInputSanitized(WidgetConfig& w);
    void HandleSearchDone();
    void HandlePosterDone();

    void SyncHsvFromClock();
    void SyncHsvFromWidget(const WidgetConfig& w);
    void ApplyHsvToTarget(WidgetConfig* w);
    void UpdateDragFromPt(D2D1_POINT_2F pt);
    [[nodiscard]] POINT FindFreeSpotForNewWidget(const WidgetConfig& cfg) const;
};

} // namespace inex
