#pragma once

#include "../core/countdown_math.hpp"
#include "../core/sys_telemetry.hpp"
#include "../core/types.hpp"
#include "../core/win_raii.hpp"
#include "../render/coupon_renderer.hpp"
#include "../render/d2d_context.hpp"

#include <d2d1_1.h>
#include <windows.h>

#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace inex {

class WidgetWindow {
public:
    using PositionChangedCallback = std::function<void(const std::string& id, int x, int y)>;
    using SnapRectsProvider = std::function<std::vector<RECT>(const std::string& excludeId)>;

    WidgetWindow(D2dContext& d2dCtx,
                 CouponRenderer& renderer,
                 const SystemTelemetrySampler& telemetry,
                 PositionChangedCallback onPosChanged,
                 SnapRectsProvider getSnapRects);
    ~WidgetWindow();

    WidgetWindow(const WidgetWindow&) = delete;
    WidgetWindow& operator=(const WidgetWindow&) = delete;

    [[nodiscard]] bool Create(HINSTANCE hInst, const WidgetConfig& cfg,
                              bool pinBehindApps, bool placeMode, bool snapToGrid);
    [[nodiscard]] bool CreateClock(HINSTANCE hInst, const DesktopClockConfig& clk,
                                   bool pinBehindApps, bool placeMode = false);
    void Destroy() noexcept;

    void UpdateConfig(const WidgetConfig& cfg, bool pinBehindApps, bool placeMode, bool snapToGrid);
    void UpdateClockConfig(const DesktopClockConfig& clk, bool pinBehindApps, bool placeMode = false);
    void TriggerTearOff();
    void TriggerDayZeroFinale();
    void RefreshFrame();

    [[nodiscard]] const std::string& widgetId() const noexcept { return cfg_.id; }
    [[nodiscard]] WidgetKind widgetKind() const noexcept { return cfg_.kind; }
    [[nodiscard]] bool isVisible() const noexcept { return isClockMode_ ? clockCfg_.enabled : cfg_.visible; }
    [[nodiscard]] HWND hwnd() const noexcept { return hwnd_; }

private:
    static constexpr UINT_PTR kAnimTimerId = 1;
    static constexpr UINT_PTR kClockTimerId = 2;

    D2dContext& d2dCtx_;
    CouponRenderer& renderer_;
    const SystemTelemetrySampler& telemetry_;
    PositionChangedCallback onPosChanged_;
    SnapRectsProvider getSnapRects_;

    HWND hwnd_{};
    bool isClockMode_{false};
    WidgetConfig cfg_{};
    DesktopClockConfig clockCfg_{};
    bool pinBehindApps_{true};
    bool placeMode_{false};
    bool snapToGrid_{true};

    UniqueDc memDc_;
    UniqueBitmap dib_;
    void* dibBits_{nullptr};
    int bufW_{0};
    int bufH_{0};
    ComPtr<ID2D1DCRenderTarget> dcTarget_;

    WidgetRenderState renderState_{};
    std::chrono::steady_clock::time_point tearStart_{};
    bool tearActive_{false};
    std::chrono::steady_clock::time_point finaleStart_{};
    bool finaleActive_{false};
    std::chrono::steady_clock::time_point flipStart_{};
    bool flipActive_{false};
    float flipProgress_{0.0f};
    bool dragging_{false};
    POINT dragOffset_{};
    bool animTimerRunning_{false};
    bool clockTimerRunning_{false};
    int lastClockHour_{-1};
    int lastClockMin_{-1};
    int lastClockSec_{-1};
    int prevFlipH_{-1};
    int prevFlipM_{-1};
    int prevFlipS_{-1};

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void EnsureSurface(int widthPx, int heightPx);
    void EnsureAnimTimer();
    void StopAnimTimerIfIdle();
    void StepAnimations();
    void SyncClockTimer();
    void OnClockTick();
    void ApplyZOrder();
    [[nodiscard]] bool NeedsWaveAnim() const noexcept;
    [[nodiscard]] POINT SnapPositionIfNear(int rawX, int rawY) const;
};

} // namespace inex
