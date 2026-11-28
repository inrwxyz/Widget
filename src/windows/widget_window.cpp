#include "widget_window.hpp"
#include "../core/memory_trim.hpp"
#include "../render/clock_renderer.hpp"

#include <windowsx.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace inex {

namespace {
constexpr wchar_t kWidgetWndClass[] = L"WidgetCardWindow";
constexpr UINT kTearDurationMs = 760;
constexpr UINT kFinaleDurationMs = 1500;
constexpr UINT kFlipDurationMs = 300;
} // namespace

WidgetWindow::WidgetWindow(D2dContext& d2dCtx,
                           CouponRenderer& renderer,
                           const SystemTelemetrySampler& telemetry,
                           PositionChangedCallback onPosChanged,
                           SnapRectsProvider getSnapRects)
    : d2dCtx_(d2dCtx),
      renderer_(renderer),
      telemetry_(telemetry),
      onPosChanged_(std::move(onPosChanged)),
      getSnapRects_(std::move(getSnapRects)) {}

WidgetWindow::~WidgetWindow() {
    Destroy();
}

bool WidgetWindow::NeedsWaveAnim() const noexcept {
    if (isClockMode_) return false;
    if (!cfg_.visible || cfg_.style != CardStyle::CinemaSlate) return false;
    return cfg_.kind != WidgetKind::Countdown;
}

bool WidgetWindow::Create(HINSTANCE hInst, const WidgetConfig& cfg,
                          bool pinBehindApps, bool placeMode, bool snapToGrid) {
    static bool classRegistered = false;
    if (!classRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = 0;
        wc.lpfnWndProc = &WidgetWindow::WndProc;
        wc.hInstance = hInst;
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kWidgetWndClass;
        ::RegisterClassExW(&wc);
        classRegistered = true;
    }

    isClockMode_ = false;
    cfg_ = cfg;
    pinBehindApps_ = pinBehindApps;
    placeMode_ = placeMode;
    snapToGrid_ = snapToGrid;

    const auto m = GetWidgetMetrics(cfg_);
    const int pxW = static_cast<int>(std::ceil(m.totalWidth));
    const int pxH = static_cast<int>(std::ceil(m.totalHeight));

    const DWORD exStyle = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    hwnd_ = ::CreateWindowExW(
        exStyle,
        kWidgetWndClass,
        L"Widget",
        WS_POPUP,
        cfg_.customX,
        cfg_.customY,
        pxW,
        pxH,
        nullptr,
        nullptr,
        hInst,
        this);

    if (!hwnd_) return false;

    ApplyZOrder();
    RefreshFrame();
    ::ShowWindow(hwnd_, cfg_.visible ? SW_SHOWNOACTIVATE : SW_HIDE);
    if (NeedsWaveAnim()) EnsureAnimTimer();
    return true;
}

bool WidgetWindow::CreateClock(HINSTANCE hInst, const DesktopClockConfig& clk,
                               bool pinBehindApps, bool placeMode) {
    static bool classRegistered = false;
    if (!classRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = 0;
        wc.lpfnWndProc = &WidgetWindow::WndProc;
        wc.hInstance = hInst;
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kWidgetWndClass;
        ::RegisterClassExW(&wc);
        classRegistered = true;
    }

    isClockMode_ = true;
    clockCfg_ = clk;
    pinBehindApps_ = pinBehindApps;
    placeMode_ = placeMode;
    snapToGrid_ = false;

    RECT work{};
    ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const auto m = GetClockMetrics(clockCfg_);
    const int pxW = static_cast<int>(std::ceil(m.totalWidth));
    const int pxH = static_cast<int>(std::ceil(m.totalHeight));
    const int cx = clockCfg_.freePosition ? clockCfg_.x : (work.left + ((work.right - work.left) - pxW) / 2);
    const int cy = clockCfg_.freePosition ? clockCfg_.y : (work.top + ((work.bottom - work.top) - pxH) / 2);

    const DWORD exStyle = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    hwnd_ = ::CreateWindowExW(
        exStyle,
        kWidgetWndClass,
        L"Widget",
        WS_POPUP,
        cx,
        cy,
        pxW,
        pxH,
        nullptr,
        nullptr,
        hInst,
        this);

    if (!hwnd_) return false;

    ApplyZOrder();
    RefreshFrame();
    ::ShowWindow(hwnd_, clockCfg_.enabled ? SW_SHOWNOACTIVATE : SW_HIDE);
    SyncClockTimer();
    return true;
}

void WidgetWindow::Destroy() noexcept {
    if (hwnd_) {
        if (animTimerRunning_) {
            ::KillTimer(hwnd_, kAnimTimerId);
            animTimerRunning_ = false;
        }
        if (clockTimerRunning_) {
            ::KillTimer(hwnd_, kClockTimerId);
            clockTimerRunning_ = false;
        }
        ::DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    dcTarget_.Reset();
    dib_.reset();
    memDc_.reset();
    dibBits_ = nullptr;
}

void WidgetWindow::UpdateConfig(const WidgetConfig& cfg, bool pinBehindApps, bool placeMode, bool snapToGrid) {
    isClockMode_ = false;
    const bool sizeChanged = (cfg_.kind != cfg.kind || cfg_.style != cfg.style ||
                              std::abs(cfg_.scale - cfg.scale) > 0.005f);
    const bool visChanged = (cfg_.visible != cfg.visible);
    const bool posChanged = (cfg_.customX != cfg.customX || cfg_.customY != cfg.customY);
    const bool zChanged = (pinBehindApps_ != pinBehindApps || placeMode_ != placeMode);

    cfg_ = cfg;
    pinBehindApps_ = pinBehindApps;
    placeMode_ = placeMode;
    snapToGrid_ = snapToGrid;
    renderState_.isPlacingMode = placeMode_;

    if (hwnd_) {
        if (sizeChanged || posChanged) {
            const auto m = GetWidgetMetrics(cfg_);
            const int pxW = static_cast<int>(std::ceil(m.totalWidth));
            const int pxH = static_cast<int>(std::ceil(m.totalHeight));
            ::SetWindowPos(hwnd_, nullptr, cfg_.customX, cfg_.customY, pxW, pxH,
                           SWP_NOACTIVATE | SWP_NOZORDER);
        }
        if (zChanged) {
            ApplyZOrder();
        }
        if (visChanged) {
            ::ShowWindow(hwnd_, cfg_.visible ? SW_SHOWNOACTIVATE : SW_HIDE);
        }
        RefreshFrame();
        if (NeedsWaveAnim()) {
            EnsureAnimTimer();
        } else {
            StopAnimTimerIfIdle();
        }
    }
}

void WidgetWindow::UpdateClockConfig(const DesktopClockConfig& clk, bool pinBehindApps, bool placeMode) {
    isClockMode_ = true;
    const bool visChanged = (clockCfg_.enabled != clk.enabled);
    const bool zChanged = (pinBehindApps_ != pinBehindApps || placeMode_ != placeMode);

    clockCfg_ = clk;
    pinBehindApps_ = pinBehindApps;
    placeMode_ = placeMode;

    if (hwnd_) {
        if (!dragging_) {
            RECT work{};
            ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
            const auto m = GetClockMetrics(clockCfg_);
            const int pxW = static_cast<int>(std::ceil(m.totalWidth));
            const int pxH = static_cast<int>(std::ceil(m.totalHeight));
            const int cx = clockCfg_.freePosition ? clockCfg_.x : (work.left + ((work.right - work.left) - pxW) / 2);
            const int cy = clockCfg_.freePosition ? clockCfg_.y : (work.top + ((work.bottom - work.top) - pxH) / 2);
            ::SetWindowPos(hwnd_, nullptr, cx, cy, pxW, pxH, SWP_NOACTIVATE | SWP_NOZORDER);
        }

        if (zChanged) {
            ApplyZOrder();
        }
        if (visChanged) {
            ::ShowWindow(hwnd_, clockCfg_.enabled ? SW_SHOWNOACTIVATE : SW_HIDE);
        }
        RefreshFrame();
        SyncClockTimer();
    }
}

void WidgetWindow::TriggerTearOff() {
    tearStart_ = std::chrono::steady_clock::now();
    tearActive_ = true;
    renderState_.tearProgress = 0.002f;
    EnsureAnimTimer();
    RefreshFrame();
}

void WidgetWindow::TriggerDayZeroFinale() {
    finaleStart_ = std::chrono::steady_clock::now();
    finaleActive_ = true;
    renderState_.finaleProgress = 0.002f;
    EnsureAnimTimer();
    RefreshFrame();
}

void WidgetWindow::ApplyZOrder() {
    if (!hwnd_) return;
    const HWND insertAfter = placeMode_ ? HWND_TOPMOST : (pinBehindApps_ ? HWND_BOTTOM : HWND_NOTOPMOST);
    ::SetWindowPos(hwnd_, insertAfter, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void WidgetWindow::EnsureSurface(int widthPx, int heightPx) {
    if (widthPx <= 0 || heightPx <= 0) return;
    if (bufW_ == widthPx && bufH_ == heightPx && memDc_ && dib_ && dcTarget_) {
        return;
    }

    dcTarget_.Reset();
    dib_.reset();
    memDc_.reset();
    dibBits_ = nullptr;

    ScreenDcGuard screenDc;
    memDc_.reset(::CreateCompatibleDC(screenDc.get()));
    if (!memDc_) return;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = widthPx;
    bmi.bmiHeader.biHeight = -heightPx;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    dib_.reset(::CreateDIBSection(memDc_.get(), &bmi, DIB_RGB_COLORS, &dibBits_, nullptr, 0));
    if (!dib_ || !dibBits_) return;

    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);

    if (SUCCEEDED(d2dCtx_.d2dFactory()->CreateDCRenderTarget(&props, &dcTarget_))) {
        bufW_ = widthPx;
        bufH_ = heightPx;
    }
}

void WidgetWindow::RefreshFrame() {
    if (!hwnd_) return;

    const auto m = isClockMode_ ? GetClockMetrics(clockCfg_) : GetWidgetMetrics(cfg_);
    const int pxW = static_cast<int>(std::ceil(m.totalWidth));
    const int pxH = static_cast<int>(std::ceil(m.totalHeight));
    EnsureSurface(pxW, pxH);
    if (!memDc_ || !dib_ || !dcTarget_) return;

    GdiObjectSelector sel(memDc_.get(), dib_.get());
    const RECT rc{0, 0, pxW, pxH};
    if (FAILED(dcTarget_->BindDC(memDc_.get(), &rc))) return;

    renderState_.isPlacingMode = isClockMode_ ? false : placeMode_;

    dcTarget_->BeginDraw();
    dcTarget_->Clear(D2D1::ColorF(0, 0, 0, 0));
    if (isClockMode_) {
        ComPtr<ID2D1Factory> baseFactory;
        dcTarget_->GetFactory(&baseFactory);
        ComPtr<ID2D1SolidColorBrush> brush;
        if (SUCCEEDED(dcTarget_->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), &brush))) {
            ClockRenderInfo ci{};
            ci.prevHour = prevFlipH_;
            ci.prevMin = prevFlipM_;
            ci.prevSec = prevFlipS_;
            ci.flipProgress = flipProgress_;
            RenderClockWidget(dcTarget_.Get(), baseFactory.Get(), d2dCtx_.dwriteFactory(), d2dCtx_,
                              brush.Get(), clockCfg_, ci, m.margin, m.margin, m.cardWidth, m.cardHeight,
                              std::clamp(clockCfg_.opacity, 0.15f, 1.0f));
            if (placeMode_) {
                brush->SetColor(D2D1::ColorF(0.18f, 0.76f, 0.68f, 0.92f));
                dcTarget_->DrawRoundedRectangle(
                    D2D1::RoundedRect(
                        D2D1::RectF(m.margin - 3.0f, m.margin - 3.0f,
                                    m.margin + m.cardWidth + 3.0f, m.margin + m.cardHeight + 3.0f),
                        16.0f, 16.0f),
                    brush.Get(), 2.0f);
            }
        }
    } else {
        const auto today = GetLocalToday();
        const auto status = CalculateCountdown(cfg_.targetDate, today, cfg_.cycle);
        renderer_.RenderWidget(dcTarget_.Get(), d2dCtx_, cfg_, status, telemetry_.snapshot(), renderState_, m.margin, m.margin);
    }
    const HRESULT hr = dcTarget_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        dcTarget_.Reset();
        return;
    }

    RECT winRect{};
    ::GetWindowRect(hwnd_, &winRect);
    POINT dstPt{winRect.left, winRect.top};
    SIZE dstSz{pxW, pxH};
    POINT srcPt{0, 0};
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;

    ScreenDcGuard screenDc;
    ::UpdateLayeredWindow(hwnd_, screenDc.get(), &dstPt, &dstSz, memDc_.get(), &srcPt, 0, &bf, ULW_ALPHA);
}

void WidgetWindow::EnsureAnimTimer() {
    if (hwnd_ && !animTimerRunning_) {
        const UINT interval = (tearActive_ || finaleActive_ || flipActive_) ? 16u : 33u;
        ::SetTimer(hwnd_, kAnimTimerId, interval, nullptr);
        animTimerRunning_ = true;
    }
}

void WidgetWindow::StopAnimTimerIfIdle() {
    if (!tearActive_ && !finaleActive_ && !flipActive_ && !NeedsWaveAnim()) {
        if (hwnd_ && animTimerRunning_) {
            ::KillTimer(hwnd_, kAnimTimerId);
            animTimerRunning_ = false;
        }
        TrimProcessMemory();
    }
}

void WidgetWindow::SyncClockTimer() {
    const bool wantClock = (isClockMode_ && clockCfg_.enabled);
    if (wantClock && hwnd_) {
        SYSTEMTIME st{};
        ::GetLocalTime(&st);
        lastClockHour_ = static_cast<int>(st.wHour);
        lastClockMin_ = static_cast<int>(st.wMinute);
        lastClockSec_ = static_cast<int>(st.wSecond);
        if (!clockTimerRunning_) {
            ::SetTimer(hwnd_, kClockTimerId, 1000u, nullptr);
            clockTimerRunning_ = true;
        }
    } else if (clockTimerRunning_ && hwnd_) {
        ::KillTimer(hwnd_, kClockTimerId);
        clockTimerRunning_ = false;
    }
}

void WidgetWindow::OnClockTick() {
    if (!isClockMode_ || !clockCfg_.enabled) return;
    SYSTEMTIME st{};
    ::GetLocalTime(&st);
    const int curH = static_cast<int>(st.wHour);
    const int curM = static_cast<int>(st.wMinute);
    const int curS = static_cast<int>(st.wSecond);

    const bool hmChanged = (curH != lastClockHour_ || curM != lastClockMin_);
    const bool secChanged = (clockCfg_.showSeconds && curS != lastClockSec_);
    if (!hmChanged && !secChanged) {
        return; // Zero rendering work during idle 59s when seconds are hidden!
    }

    prevFlipH_ = lastClockHour_;
    prevFlipM_ = lastClockMin_;
    prevFlipS_ = lastClockSec_;
    lastClockHour_ = curH;
    lastClockMin_ = curM;
    lastClockSec_ = curS;

    if (clockCfg_.style == ClockStyle::FlipClock && hmChanged) {
        flipStart_ = std::chrono::steady_clock::now();
        flipActive_ = true;
        flipProgress_ = 0.02f;
        EnsureAnimTimer();
    }
    RefreshFrame();
}

void WidgetWindow::StepAnimations() {
    const auto now = std::chrono::steady_clock::now();

    if (tearActive_) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - tearStart_).count();
        const float p = static_cast<float>(elapsed) / static_cast<float>(kTearDurationMs);
        if (p >= 1.0f) {
            tearActive_ = false;
            renderState_.tearProgress = 0.0f;
        } else {
            renderState_.tearProgress = p;
        }
    }

    if (finaleActive_) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - finaleStart_).count();
        const float p = static_cast<float>(elapsed) / static_cast<float>(kFinaleDurationMs);
        if (p >= 1.0f) {
            finaleActive_ = false;
            renderState_.finaleProgress = 0.0f;
        } else {
            renderState_.finaleProgress = p;
        }
    }

    if (flipActive_) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - flipStart_).count();
        const float p = static_cast<float>(elapsed) / static_cast<float>(kFlipDurationMs);
        if (p >= 1.0f) {
            flipActive_ = false;
            flipProgress_ = 0.0f;
        } else {
            flipProgress_ = p;
        }
    }

    if (NeedsWaveAnim()) {
        renderState_.wavePhase += 0.11f;
        if (renderState_.wavePhase > 6.2831853f) {
            renderState_.wavePhase -= 6.2831853f;
        }
    }

    RefreshFrame();
    StopAnimTimerIfIdle();
}

POINT WidgetWindow::SnapPositionIfNear(int rawX, int rawY) const {
    if (!snapToGrid_ || (::GetKeyState(VK_SHIFT) & 0x8000) != 0) {
        return {rawX, rawY};
    }

    const auto m = GetWidgetMetrics(cfg_);
    const int marg = static_cast<int>(m.margin);
    const int cw = static_cast<int>(std::round(m.cardWidth));
    const int ch = static_cast<int>(std::round(m.cardHeight));

    const int cardX = rawX + marg;
    const int cardY = rawY + marg;

    constexpr int kSnapThresh = 14;
    constexpr int kGap = 14;

    int bestX = cardX;
    int bestDx = kSnapThresh + 1;
    int bestY = cardY;
    int bestDy = kSnapThresh + 1;

    auto tryX = [&](int candidate) {
        const int d = std::abs(cardX - candidate);
        if (d < bestDx) {
            bestDx = d;
            bestX = candidate;
        }
    };
    auto tryY = [&](int candidate) {
        const int d = std::abs(cardY - candidate);
        if (d < bestDy) {
            bestDy = d;
            bestY = candidate;
        }
    };

    if (getSnapRects_) {
        const auto siblings = getSnapRects_(cfg_.id);
        for (const auto& o : siblings) {
            // Same vertical lines (Left, Right, CenterX) & side-by-side grid slots (+-14px gap)
            tryX(o.left);
            tryX(o.right - cw);
            tryX((o.left + o.right) / 2 - cw / 2);
            tryX(o.right + kGap);
            tryX(o.left - kGap - cw);

            // Same horizontal lines (Top, Bottom, CenterY) & stacked grid slots (+-14px gap)
            tryY(o.top);
            tryY(o.bottom - ch);
            tryY((o.top + o.bottom) / 2 - ch / 2);
            tryY(o.bottom + kGap);
            tryY(o.top - kGap - ch);
        }
    }

    RECT work{};
    ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    constexpr int kScreenMargin = 16;
    if (std::abs(cardX - (work.left + kScreenMargin)) <= 10 && bestDx > 10) {
        bestX = work.left + kScreenMargin;
    }
    if (std::abs(cardX - (work.right - kScreenMargin - cw)) <= 10 && bestDx > 10) {
        bestX = work.right - kScreenMargin - cw;
    }
    if (std::abs(cardY - (work.top + kScreenMargin)) <= 10 && bestDy > 10) {
        bestY = work.top + kScreenMargin;
    }
    if (std::abs(cardY - (work.bottom - kScreenMargin - ch)) <= 10 && bestDy > 10) {
        bestY = work.bottom - kScreenMargin - ch;
    }

    return {bestX - marg, bestY - marg};
}

LRESULT CALLBACK WidgetWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WidgetWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<WidgetWindow*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<WidgetWindow*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleMessage(msg, wParam, lParam);
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT WidgetWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case WM_WINDOWPOSCHANGING: {
        auto* wp = reinterpret_cast<WINDOWPOS*>(lParam);
        if (pinBehindApps_ && !placeMode_ && !(wp->flags & SWP_NOZORDER)) {
            wp->hwndInsertAfter = HWND_BOTTOM;
        }
        return 0;
    }

    case WM_MOUSEMOVE: {
        if (dragging_) {
            POINT cursor{};
            ::GetCursorPos(&cursor);
            if (isClockMode_) {
                int nx = cursor.x - dragOffset_.x;
                int ny = cursor.y - dragOffset_.y;
                RECT work{};
                ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
                const auto m = GetClockMetrics(clockCfg_);
                const int pxW = static_cast<int>(std::ceil(m.totalWidth));
                const int pxH = static_cast<int>(std::ceil(m.totalHeight));
                const int midX = work.left + ((work.right - work.left) - pxW) / 2;
                const int midY = work.top + ((work.bottom - work.top) - pxH) / 2;
                if (std::abs(nx - midX) <= 12) nx = midX;
                if (std::abs(ny - midY) <= 12) ny = midY;
                clockCfg_.freePosition = true;
                clockCfg_.x = nx;
                clockCfg_.y = ny;
                ::SetWindowPos(hwnd_, nullptr, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
            } else {
                const POINT snapped = SnapPositionIfNear(cursor.x - dragOffset_.x, cursor.y - dragOffset_.y);
                cfg_.customX = snapped.x;
                cfg_.customY = snapped.y;
                ::SetWindowPos(hwnd_, nullptr, snapped.x, snapped.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
            }
        }
        return 0;
    }

    case WM_LBUTTONDOWN:
        if (placeMode_) {
            dragging_ = true;
            ::SetCapture(hwnd_);
            POINT cursor{};
            ::GetCursorPos(&cursor);
            RECT wr{};
            ::GetWindowRect(hwnd_, &wr);
            dragOffset_.x = cursor.x - wr.left;
            dragOffset_.y = cursor.y - wr.top;
        }
        return 0;

    case WM_LBUTTONUP:
        if (dragging_) {
            dragging_ = false;
            ::ReleaseCapture();
            RECT wr{};
            ::GetWindowRect(hwnd_, &wr);
            if (isClockMode_) {
                clockCfg_.freePosition = true;
                clockCfg_.x = wr.left;
                clockCfg_.y = wr.top;
                if (onPosChanged_) {
                    onPosChanged_("__clock__", wr.left, wr.top);
                }
            } else {
                const POINT snapped = SnapPositionIfNear(wr.left, wr.top);
                cfg_.corner = CornerPreset::Custom;
                cfg_.customX = snapped.x;
                cfg_.customY = snapped.y;
                ::SetWindowPos(hwnd_, nullptr, snapped.x, snapped.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
                if (onPosChanged_) {
                    onPosChanged_(cfg_.id, snapped.x, snapped.y);
                }
            }
        }
        return 0;

    case WM_LBUTTONDBLCLK:
        // Do not open Settings app on clicking/double-clicking desktop widgets
        return 0;

    case WM_TIMER:
        if (wParam == kAnimTimerId) {
            StepAnimations();
        } else if (wParam == kClockTimerId) {
            OnClockTick();
        }
        return 0;

    default:
        break;
    }
    return ::DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace inex
