#include "settings_window.hpp"
#include "../core/countdown_math.hpp"
#include "../core/json_store.hpp"
#include "../core/memory_trim.hpp"
#include "../core/startup.hpp"

#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

namespace inex {

namespace {
constexpr wchar_t kSettingsWndClass[] = L"WidgetSettingsWindow";

bool ReadClipboardUtf8(HWND hwnd, std::string& out) {
    if (!::OpenClipboard(hwnd)) return false;
    bool ok = false;
    if (HANDLE hData = ::GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* wide = static_cast<const wchar_t*>(::GlobalLock(hData))) {
            out = Utf16ToUtf8(wide);
            ::GlobalUnlock(hData);
            ok = true;
        }
    }
    ::CloseClipboard();
    return ok;
}

bool WriteClipboardUtf8(HWND hwnd, const std::string& text) {
    if (!::OpenClipboard(hwnd)) return false;
    ::EmptyClipboard();
    const std::wstring wide = Utf8ToUtf16(text);
    const size_t bytes = (wide.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL mem = ::GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        if (void* ptr = ::GlobalLock(mem)) {
            memcpy(ptr, wide.c_str(), bytes);
            ::GlobalUnlock(mem);
            ::SetClipboardData(CF_UNICODETEXT, mem);
        } else {
            ::GlobalFree(mem);
        }
    }
    ::CloseClipboard();
    return true;
}

[[nodiscard]] uint32_t HsvToRgbHex(float hDeg, float s, float v) noexcept {
    const float h = std::fmod(std::max(0.0f, hDeg), 360.0f) / 60.0f;
    const int sector = static_cast<int>(h) % 6;
    const float f = h - std::floor(h);
    const float p = v * (1.0f - s);
    const float q = v * (1.0f - s * f);
    const float t = v * (1.0f - s * (1.0f - f));
    float r = v, g = t, b = p;
    switch (sector) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
    }
    const auto toByte = [](float x) noexcept -> uint32_t {
        return static_cast<uint32_t>(std::clamp(std::round(x * 255.0f), 0.0f, 255.0f));
    };
    return (toByte(r) << 16) | (toByte(g) << 8) | toByte(b);
}

void RgbHexToHsv(uint32_t rgbHex, float& hDeg, float& s, float& v) noexcept {
    const float r = static_cast<float>((rgbHex >> 16) & 0xFFu) / 255.0f;
    const float g = static_cast<float>((rgbHex >> 8) & 0xFFu) / 255.0f;
    const float b = static_cast<float>(rgbHex & 0xFFu) / 255.0f;
    const float mx = std::max({r, g, b});
    const float mn = std::min({r, g, b});
    const float d = mx - mn;
    v = mx;
    s = (mx > 0.0001f) ? (d / mx) : 0.0f;
    if (d < 0.0001f) {
        hDeg = 0.0f;
    } else if (mx == r) {
        hDeg = 60.0f * std::fmod((g - b) / d + 6.0f, 6.0f);
    } else if (mx == g) {
        hDeg = 60.0f * ((b - r) / d + 2.0f);
    } else {
        hDeg = 60.0f * ((r - g) / d + 4.0f);
    }
}

} // namespace

SettingsWindow::SettingsWindow(D2dContext& d2dCtx,
                               CouponRenderer& couponRenderer,
                               PosterSearchService& searchService,
                               const SystemTelemetrySampler& telemetry,
                               AppConfig& appCfg,
                               HostActions actions)
    : d2dCtx_(d2dCtx),
      couponRenderer_(couponRenderer),
      searchService_(searchService),
      telemetry_(telemetry),
      appCfg_(appCfg),
      actions_(std::move(actions)) {}

SettingsWindow::~SettingsWindow() {
    Destroy();
}

bool SettingsWindow::Create(HINSTANCE hInst, UniqueIcon appIcon) {
    if (!renderer_.Initialize(d2dCtx_)) return false;
    appIcon_ = std::move(appIcon);

    static bool classRegistered = false;
    if (!classRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &SettingsWindow::WndProc;
        wc.hInstance = hInst;
        wc.hIcon = appIcon_.get();
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kSettingsWndClass;
        ::RegisterClassExW(&wc);
        classRegistered = true;
    }

    const int pxW = static_cast<int>(SettingsRenderer::kWindowWidth);
    const int pxH = static_cast<int>(SettingsRenderer::kWindowHeight);

    RECT work{};
    ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int x = work.left + ((work.right - work.left) - pxW) / 2;
    const int y = work.top + ((work.bottom - work.top) - pxH) / 2;

    hwnd_ = ::CreateWindowExW(
        WS_EX_APPWINDOW | WS_EX_ACCEPTFILES,
        kSettingsWndClass,
        L"Widget",
        WS_POPUP | WS_CLIPCHILDREN,
        x, y, pxW, pxH,
        nullptr, nullptr, hInst, this);

    if (!hwnd_) return false;

    const UINT dpi = ::GetDpiForWindow(hwnd_);
    dpiScale_ = static_cast<float>(dpi) / 96.0f;
    if (dpiScale_ > 1.01f) {
        const int scaledW = static_cast<int>(std::round(SettingsRenderer::kWindowWidth * dpiScale_));
        const int scaledH = static_cast<int>(std::round(SettingsRenderer::kWindowHeight * dpiScale_));
        ::SetWindowPos(hwnd_, nullptr,
                       work.left + ((work.right - work.left) - scaledW) / 2,
                       work.top + ((work.bottom - work.top) - scaledH) / 2,
                       scaledW, scaledH, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    const BOOL dark = TRUE;
    ::DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    const DWORD cornerPref = DWMWCP_ROUND;
    ::DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));

    if (appIcon_) {
        ::SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(appIcon_.get()));
        ::SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(appIcon_.get()));
    }

    return true;
}

void SettingsWindow::ReleaseBackbuffer() noexcept {
    dcTarget_.Reset();
    dib_.reset();
    memDc_.reset();
    dibBits_ = nullptr;
    bufW_ = 0;
    bufH_ = 0;
}

void SettingsWindow::Destroy() noexcept {
    if (hwnd_) {
        ::KillTimer(hwnd_, kCaretTimerId);
        ::DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    ReleaseBackbuffer();
}

void SettingsWindow::ShowAndFocus(const std::string* focusWidgetId, bool openEditor) {
    if (!hwnd_) return;
    if (focusWidgetId && !focusWidgetId->empty()) {
        appCfg_.selectedWidgetId = *focusWidgetId;
    }
    if (openEditor) {
        uiState_.section = SettingsSection::Widgets;
        uiState_.editingWidget = true;
        uiState_.contentScrollY = 0.0f;
    }
    uiState_.styleDropdownOpen = false;
    uiState_.placementDropdownOpen = false;
    if (const auto* w = StyleTargetWidget()) {
        SyncHsvFromWidget(*w);
    }
    ::ShowWindow(hwnd_, SW_RESTORE);
    ::ShowWindow(hwnd_, SW_SHOW);
    ::SetForegroundWindow(hwnd_);
    Repaint();
}

void SettingsWindow::HideWindow() {
    if (hwnd_) {
        ::KillTimer(hwnd_, kCaretTimerId);
        uiState_.focusedField = ActiveTextField::None;
        uiState_.selectAll = false;
        uiState_.styleDropdownOpen = false;
        uiState_.placementDropdownOpen = false;
        uiState_.searchResults.clear();
        ::ShowWindow(hwnd_, SW_HIDE);
        ReleaseBackbuffer();
        d2dCtx_.TrimCache();
        TrimProcessMemory();
    }
}

void SettingsWindow::SetPlacingWidgetId(const std::string& widgetId) {
    uiState_.placingWidgetId = widgetId;
    Repaint();
}

void SettingsWindow::SetUpdateState(bool checking, bool downloading, bool available,
                                    const std::string& latestTag, const std::string& downloadUrl,
                                    const std::string& statusText) {
    uiState_.checkingUpdates = checking;
    uiState_.downloadingUpdate = downloading;
    uiState_.updateAvailable = available;
    uiState_.latestVersionTag = latestTag;
    uiState_.updateDownloadUrl = downloadUrl;
    uiState_.updateStatusText = statusText;
    Repaint();
}

void SettingsWindow::Repaint() {
    if (hwnd_ && ::IsWindowVisible(hwnd_)) {
        RenderFrame();
    }
}

WidgetConfig* SettingsWindow::FindWidgetMutable(const std::string& id) noexcept {
    if (id.empty()) return nullptr;
    for (auto& w : appCfg_.widgets) {
        if (w.id == id) return &w;
    }
    return nullptr;
}

WidgetConfig* SettingsWindow::SelectedWidget() noexcept {
    if (auto* found = FindWidgetMutable(appCfg_.selectedWidgetId)) return found;
    return appCfg_.widgets.empty() ? nullptr : &appCfg_.widgets.front();
}

const WidgetConfig* SettingsWindow::SelectedWidget() const noexcept {
    if (!appCfg_.selectedWidgetId.empty()) {
        for (const auto& w : appCfg_.widgets) {
            if (w.id == appCfg_.selectedWidgetId) return &w;
        }
    }
    return appCfg_.widgets.empty() ? nullptr : &appCfg_.widgets.front();
}

WidgetConfig* SettingsWindow::StyleTargetWidget() noexcept {
    return FindWidgetMutable(uiState_.styleTargetId);
}

WidgetConfig* SettingsWindow::ActiveContextWidget() noexcept {
    if (uiState_.section == SettingsSection::StyleColor) {
        if (auto* st = StyleTargetWidget()) return st;
    }
    return SelectedWidget();
}

std::string* SettingsWindow::ActiveFieldString() {
    switch (uiState_.focusedField) {
    case ActiveTextField::SearchQuery: return &uiState_.searchQuery;
    case ActiveTextField::Title:
        if (auto* w = SelectedWidget()) return &w->title;
        return nullptr;
    case ActiveTextField::Eyebrow:
        if (auto* w = SelectedWidget()) return &w->eyebrow;
        return nullptr;
    case ActiveTextField::TargetDate:
        if (auto* w = SelectedWidget()) return &w->targetDate;
        return nullptr;
    default:
        return nullptr;
    }
}

void SettingsWindow::SyncHsvFromClock() {
    const uint32_t src = (uiState_.hsvEditTarget == 1) ? appCfg_.clock.bgRgb : appCfg_.clock.fgRgb;
    RgbHexToHsv(src, uiState_.hsvHue, uiState_.hsvSat, uiState_.hsvVal);
}

void SettingsWindow::SyncHsvFromWidget(const WidgetConfig& w) {
    RgbHexToHsv(w.customColorRgb, uiState_.hsvHue, uiState_.hsvSat, uiState_.hsvVal);
}

void SettingsWindow::ApplyHsvToTarget(WidgetConfig* w) {
    const uint32_t rgb = HsvToRgbHex(uiState_.hsvHue, uiState_.hsvSat, uiState_.hsvVal);
    if (uiState_.hsvEditTarget == 1) {
        appCfg_.clock.bgRgb = rgb;
        appCfg_.clock.wallpaperPreset = 0;
    } else if (uiState_.hsvEditTarget == 2) {
        appCfg_.clock.fgRgb = rgb;
    } else if (w) {
        w->customColorRgb = rgb;
        w->color = WidgetColorId::Custom;
    }
}

void SettingsWindow::EnsureBackbuffer(int wPx, int hPx) {
    if (wPx <= 0 || hPx <= 0) return;
    if (bufW_ == wPx && bufH_ == hPx && memDc_ && dib_ && dcTarget_) return;

    ReleaseBackbuffer();

    ScreenDcGuard screenDc;
    memDc_.reset(::CreateCompatibleDC(screenDc.get()));
    if (!memDc_) return;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = wPx;
    bmi.bmiHeader.biHeight = -hPx;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    dib_.reset(::CreateDIBSection(memDc_.get(), &bmi, DIB_RGB_COLORS, &dibBits_, nullptr, 0));
    if (!dib_ || !dibBits_) return;

    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f * dpiScale_, 96.0f * dpiScale_);

    if (SUCCEEDED(d2dCtx_.d2dFactory()->CreateDCRenderTarget(&props, &dcTarget_))) {
        bufW_ = wPx;
        bufH_ = hPx;
    }
}

void SettingsWindow::RenderFrame(HDC targetDc) {
    if (!hwnd_) return;
    RECT rc{};
    ::GetClientRect(hwnd_, &rc);
    const int wPx = std::max<int>(1, rc.right - rc.left);
    const int hPx = std::max<int>(1, rc.bottom - rc.top);

    EnsureBackbuffer(wPx, hPx);
    if (!memDc_ || !dib_ || !dcTarget_) return;

    GdiObjectSelector sel(memDc_.get(), dib_.get());
    const RECT bindRc{0, 0, wPx, hPx};
    if (FAILED(dcTarget_->BindDC(memDc_.get(), &bindRc))) return;

    const float wDip = static_cast<float>(wPx) / dpiScale_;
    const float hDip = static_cast<float>(hPx) / dpiScale_;

    dcTarget_->BeginDraw();
    renderer_.Render(dcTarget_.Get(), d2dCtx_, couponRenderer_, appCfg_, SelectedWidget(),
                     telemetry_.snapshot(), uiState_, hits_, wDip, hDip);
    const HRESULT hr = dcTarget_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        ReleaseBackbuffer();
        return;
    }

    if (targetDc) {
        ::BitBlt(targetDc, 0, 0, wPx, hPx, memDc_.get(), 0, 0, SRCCOPY);
    } else {
        ScreenDcGuard winDc(hwnd_);
        if (winDc) {
            ::BitBlt(winDc.get(), 0, 0, wPx, hPx, memDc_.get(), 0, 0, SRCCOPY);
        }
    }
}

D2D1_POINT_2F SettingsWindow::ClientPtToDip(LPARAM lParam) const noexcept {
    const float px = static_cast<float>(GET_X_LPARAM(lParam));
    const float py = static_cast<float>(GET_Y_LPARAM(lParam));
    return D2D1::Point2F(px / dpiScale_, py / dpiScale_);
}

int SettingsWindow::HitTestAt(D2D1_POINT_2F pt) const noexcept {
    for (int i = static_cast<int>(hits_.size()) - 1; i >= 0; --i) {
        const auto& r = hits_[static_cast<size_t>(i)].rect;
        if (pt.x >= r.left && pt.x <= r.right && pt.y >= r.top && pt.y <= r.bottom) {
            return i;
        }
    }
    return -1;
}

POINT SettingsWindow::FindFreeSpotForNewWidget(const WidgetConfig& cfg) const {
    RECT work{};
    ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const auto m = GetWidgetMetrics(cfg);
    const int cardW = static_cast<int>(m.cardWidth);
    const int cardH = static_cast<int>(m.cardHeight);
    const int marg = static_cast<int>(m.margin);
    const int gap = 16;

    const std::array<POINT, 6> anchors{{
        {static_cast<LONG>(work.right - cardW - 34 - marg), static_cast<LONG>(work.top + 34 - marg)},
        {static_cast<LONG>(work.left + 34 - marg), static_cast<LONG>(work.top + 34 - marg)},
        {static_cast<LONG>(work.right - cardW - 34 - marg), static_cast<LONG>(work.bottom - cardH - 34 - marg)},
        {static_cast<LONG>(work.left + 34 - marg), static_cast<LONG>(work.bottom - cardH - 34 - marg)},
        {static_cast<LONG>(work.right - cardW * 2 - 58 - marg), static_cast<LONG>(work.top + 34 - marg)},
        {static_cast<LONG>(work.left + 34 - marg), static_cast<LONG>(work.top + cardH + 58 - marg)},
    }};
    for (const auto& pt : anchors) {
        const int cx = std::clamp(static_cast<int>(pt.x), static_cast<int>(work.left + 12 - marg),
                                  static_cast<int>(work.right - cardW - 12 - marg));
        const int cy = std::clamp(static_cast<int>(pt.y), static_cast<int>(work.top + 12 - marg),
                                  static_cast<int>(work.bottom - cardH - 12 - marg));
        bool overlaps = false;
        for (const auto& w : appCfg_.widgets) {
            if (!w.visible) continue;
            const auto om = GetWidgetMetrics(w);
            const int oL = w.customX + static_cast<int>(om.margin);
            const int oT = w.customY + static_cast<int>(om.margin);
            const int nL = cx + marg;
            const int nT = cy + marg;
            if (nL < oL + static_cast<int>(om.cardWidth) + gap && nL + cardW + gap > oL &&
                nT < oT + static_cast<int>(om.cardHeight) + gap && nT + cardH + gap > oT) {
                overlaps = true;
                break;
            }
        }
        if (!overlaps) return {cx, cy};
    }
    const int offset = static_cast<int>(appCfg_.widgets.size() % 4) * 36;
    return {
        std::clamp(static_cast<int>(anchors[0].x) - offset, static_cast<int>(work.left + 16 - marg),
                   static_cast<int>(work.right - cardW - 16 - marg)),
        std::clamp(static_cast<int>(anchors[0].y) + offset, static_cast<int>(work.top + 16 - marg),
                   static_cast<int>(work.bottom - cardH - 16 - marg))
    };
}

void SettingsWindow::UpdateDragFromPt(D2D1_POINT_2F pt) {
    WidgetConfig* w = StyleTargetWidget();
    const bool draggingClock = (activeDrag_ == ActiveDragKind::ClockOpacity ||
                                activeDrag_ == ActiveDragKind::ClockScale ||
                                ((activeDrag_ == ActiveDragKind::HsvSatVal || activeDrag_ == ActiveDragKind::HsvHue) &&
                                 (uiState_.hsvEditTarget == 1 || uiState_.hsvEditTarget == 2)));
    if (!draggingClock && !w) return;

    HitAction targetAct = HitAction::None;
    switch (activeDrag_) {
    case ActiveDragKind::Opacity: targetAct = HitAction::OpacitySlider; break;
    case ActiveDragKind::WidgetScale: targetAct = HitAction::WidgetScaleSlider; break;
    case ActiveDragKind::ClockOpacity: targetAct = HitAction::ClockOpacitySlider; break;
    case ActiveDragKind::ClockScale: targetAct = HitAction::ClockScaleSlider; break;
    case ActiveDragKind::HsvSatVal: targetAct = HitAction::HsvSatValDrag; break;
    case ActiveDragKind::HsvHue: targetAct = HitAction::HsvHueDrag; break;
    default: return;
    }

    for (const auto& h : hits_) {
        if (h.action != targetAct) continue;

        const float spanX = std::max(1.0f, h.rect.right - h.rect.left);
        const float spanY = std::max(1.0f, h.rect.bottom - h.rect.top);
        const float nx = std::clamp((pt.x - h.rect.left) / spanX, 0.0f, 1.0f);
        const float ny = std::clamp((pt.y - h.rect.top) / spanY, 0.0f, 1.0f);

        if (activeDrag_ == ActiveDragKind::Opacity && w) {
            w->opacity = 0.15f + nx * 0.85f;
        } else if (activeDrag_ == ActiveDragKind::WidgetScale && w) {
            w->scale = 0.60f + nx * 1.00f;
        } else if (activeDrag_ == ActiveDragKind::ClockOpacity) {
            appCfg_.clock.opacity = 0.15f + nx * 0.85f;
        } else if (activeDrag_ == ActiveDragKind::ClockScale) {
            appCfg_.clock.scale = 0.35f + nx * 1.00f; // 35% .. 135%
        } else if (activeDrag_ == ActiveDragKind::HsvSatVal) {
            uiState_.hsvSat = nx;
            uiState_.hsvVal = 1.0f - ny;
            ApplyHsvToTarget(w);
        } else if (activeDrag_ == ActiveDragKind::HsvHue) {
            uiState_.hsvHue = ny * 359.5f;
            ApplyHsvToTarget(w);
        }

        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;
    }
}

void SettingsWindow::BrowseLocalImage(bool forClockWallpaper) {
    WidgetConfig* w = forClockWallpaper ? nullptr : ActiveContextWidget();
    if (!forClockWallpaper && !w) return;
    std::wstring fileBuf(MAX_PATH * 2, L'\0');
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"Images (*.png;*.jpg;*.jpeg;*.webp;*.bmp)\0*.png;*.jpg;*.jpeg;*.webp;*.bmp\0All Files\0*.*\0";
    ofn.lpstrFile = fileBuf.data();
    ofn.nMaxFile = static_cast<DWORD>(fileBuf.size());
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (::GetOpenFileNameW(&ofn)) {
        const std::string pathUtf8 = Utf16ToUtf8(fileBuf.c_str());
        if (forClockWallpaper) {
            appCfg_.clock.wallpaperPath = pathUtf8;
            if (uiState_.hsvEditTarget == 1) uiState_.colorPickerOpen = false;
            uiState_.statusBanner = "Custom clock wallpaper attached.";
        } else if (w) {
            w->posterPath = pathUtf8;
            uiState_.statusBanner = "Custom poster attached.";
        }
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
    }
}

void SettingsWindow::HandleDropFiles(HDROP hDrop) {
    const UINT count = ::DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
    if (count > 0) {
        const UINT len = ::DragQueryFileW(hDrop, 0, nullptr, 0);
        std::wstring path(len + 1, L'\0');
        ::DragQueryFileW(hDrop, 0, path.data(), len + 1);
        path.resize(len);
        const std::filesystem::path p(path);
        std::wstring ext = p.extension().wstring();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
        if (ext == L".png" || ext == L".jpg" || ext == L".jpeg" || ext == L".webp" || ext == L".bmp") {
            if (uiState_.section == SettingsSection::Clock) {
                appCfg_.clock.wallpaperPath = Utf16ToUtf8(path);
                if (uiState_.hsvEditTarget == 1) uiState_.colorPickerOpen = false;
                uiState_.statusBanner = "Dropped clock wallpaper applied!";
                if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
                Repaint();
            } else if (auto* w = ActiveContextWidget()) {
                w->posterPath = Utf16ToUtf8(path);
                uiState_.statusBanner = "Dropped poster applied!";
                if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
                Repaint();
            }
        } else {
            uiState_.statusBanner = "Drop a PNG, JPG, WEBP, or BMP image.";
            Repaint();
        }
    }
    ::DragFinish(hDrop);
}

void SettingsWindow::ApplyDateInputSanitized(WidgetConfig& w) {
    if (!ParseIsoDate(w.targetDate).has_value()) {
        w.targetDate = FormatIsoDate(GetLocalToday());
    }
}

void SettingsWindow::HandleHitClick(const HitTarget& hit, D2D1_POINT_2F pt) {
    if (hit.action != HitAction::FocusTextField) {
        uiState_.focusedField = ActiveTextField::None;
        uiState_.selectAll = false;
        ::KillTimer(hwnd_, kCaretTimerId);
    }
    if (hit.action != HitAction::ToggleStyleDropdown && hit.action != HitAction::PickStyleWidget) {
        uiState_.styleDropdownOpen = false;
    }
    if (hit.action != HitAction::TogglePlacementDropdown && hit.action != HitAction::PickPlacementWidget) {
        uiState_.placementDropdownOpen = false;
    }

    switch (hit.action) {
    case HitAction::TitlebarDrag:
        ::ReleaseCapture();
        ::SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        return;

    case HitAction::WinMinimize:
        ::ShowWindow(hwnd_, SW_MINIMIZE);
        return;

    case HitAction::WinClose:
        HideWindow();
        return;

    case HitAction::NavSection:
        uiState_.section = static_cast<SettingsSection>(hit.payload);
        uiState_.editingWidget = false;
        uiState_.styleDropdownOpen = false;
        uiState_.placementDropdownOpen = false;
        uiState_.contentScrollY = 0.0f;
        uiState_.statusBanner.clear();
        Repaint();
        return;

    case HitAction::CreateWidgetOfKind: {
        const auto kind = static_cast<WidgetKind>(hit.payload);
        // Single-instance rule for CPU & RAM monitors: open existing instead of duplicating
        if (kind == WidgetKind::CpuMonitor || kind == WidgetKind::RamMonitor) {
            for (const auto& existing : appCfg_.widgets) {
                if (existing.kind == kind) {
                    appCfg_.selectedWidgetId = existing.id;
                    uiState_.section = SettingsSection::Widgets;
                    uiState_.editingWidget = true;
                    uiState_.contentScrollY = 0.0f;
                    uiState_.statusBanner = (kind == WidgetKind::CpuMonitor)
                        ? "Only one CPU widget is allowed — opened existing."
                        : "Only one RAM widget is allowed — opened existing.";
                    Repaint();
                    return;
                }
            }
        }

        WidgetConfig nw{};
        nw.id = GenerateWidgetId();
        nw.kind = kind;
        nw.color = WidgetColorId::MatteObsidian;
        nw.style = CardStyle::CouponTop;
        nw.corner = CornerPreset::Custom;
        nw.lastSeenDate = FormatIsoDate(GetLocalToday());

        switch (kind) {
        case WidgetKind::Countdown:
            nw.title = "New Countdown";
            nw.targetDate = FormatIsoDate(AddDateOffset(GetLocalToday(), 0, 0, 14));
            break;
        case WidgetKind::CpuMonitor:
            nw.title = "CPU";
            break;
        case WidgetKind::RamMonitor:
            nw.title = "RAM";
            break;
        case WidgetKind::DiskMonitor:
            nw.targetDrive = telemetry_.snapshot().disks.empty()
                ? "C:\\"
                : telemetry_.snapshot().disks.front().rootPath;
            nw.title = "Disk " + nw.targetDrive.substr(0, 2);
            break;
        case WidgetKind::BatteryMonitor:
            nw.title = "Battery";
            break;
        case WidgetKind::BluetoothMonitor:
            nw.title = "Bluetooth";
            break;
        }

        const POINT spot = FindFreeSpotForNewWidget(nw);
        nw.customX = spot.x;
        nw.customY = spot.y;
        appCfg_.selectedWidgetId = nw.id;
        appCfg_.widgets.push_back(std::move(nw));

        uiState_.section = SettingsSection::Widgets;
        uiState_.editingWidget = true;
        uiState_.searchResults.clear();
        uiState_.searchQuery.clear();
        uiState_.contentScrollY = 0.0f;
        uiState_.statusBanner.clear();
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;
    }

    case HitAction::SetWidgetDrive:
        if (auto* w = SelectedWidget(); w && w->kind == WidgetKind::DiskMonitor) {
            w->targetDrive = hit.strPayload;
            if (w->title.rfind("Disk", 0) == 0 && w->targetDrive.size() >= 2) {
                w->title = "Disk " + w->targetDrive.substr(0, 2);
            }
            if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
            Repaint();
        }
        return;

    case HitAction::SetWidgetBtDevice:
        if (auto* w = SelectedWidget(); w && w->kind == WidgetKind::BluetoothMonitor) {
            w->targetDevice = hit.strPayload;
            w->title = hit.strPayload.empty() ? "Bluetooth" : hit.strPayload;
            if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
            Repaint();
        }
        return;

    case HitAction::SelectWidget:
        appCfg_.selectedWidgetId = hit.strPayload;
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;

    case HitAction::EditWidget:
        appCfg_.selectedWidgetId = hit.strPayload;
        uiState_.section = SettingsSection::Widgets;
        uiState_.editingWidget = true;
        uiState_.searchResults.clear();
        uiState_.contentScrollY = 0.0f;
        uiState_.statusBanner.clear();
        Repaint();
        return;

    case HitAction::ExitWidgetEditor:
        uiState_.editingWidget = false;
        uiState_.searchResults.clear();
        uiState_.contentScrollY = 0.0f;
        uiState_.statusBanner.clear();
        Repaint();
        return;

    case HitAction::GoToStyleForSelected:
        uiState_.styleTargetId = hit.strPayload;
        uiState_.section = SettingsSection::StyleColor;
        uiState_.editingWidget = false;
        uiState_.styleDropdownOpen = false;
        uiState_.contentScrollY = 0.0f;
        uiState_.statusBanner.clear();
        if (const auto* w = StyleTargetWidget()) SyncHsvFromWidget(*w);
        Repaint();
        return;

    case HitAction::ToggleWidgetVisible: {
        if (hit.payload >= 0 && static_cast<size_t>(hit.payload) < appCfg_.widgets.size()) {
            appCfg_.widgets[static_cast<size_t>(hit.payload)].visible =
                !appCfg_.widgets[static_cast<size_t>(hit.payload)].visible;
            if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
            Repaint();
        }
        return;
    }

    case HitAction::DeleteWidget: {
        if (hit.payload >= 0 && static_cast<size_t>(hit.payload) < appCfg_.widgets.size()) {
            const std::string deletedId = appCfg_.widgets[static_cast<size_t>(hit.payload)].id;
            appCfg_.widgets.erase(appCfg_.widgets.begin() + hit.payload);
            if (uiState_.styleTargetId == deletedId) uiState_.styleTargetId.clear();
            if (uiState_.placementTargetId == deletedId) uiState_.placementTargetId.clear();
            if (uiState_.placingWidgetId == deletedId) {
                uiState_.placingWidgetId.clear();
                if (actions_.onSetPlaceMode) actions_.onSetPlaceMode("");
            }
            if (appCfg_.widgets.empty()) {
                appCfg_.selectedWidgetId.clear();
                uiState_.editingWidget = false;
            } else if (!FindWidgetMutable(appCfg_.selectedWidgetId)) {
                appCfg_.selectedWidgetId = appCfg_.widgets.front().id;
            }
            if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
            Repaint();
        }
        return;
    }

    case HitAction::ToggleStyleDropdown:
        if (!appCfg_.widgets.empty()) {
            uiState_.styleDropdownOpen = !uiState_.styleDropdownOpen;
        }
        Repaint();
        return;

    case HitAction::PickStyleWidget:
        uiState_.styleTargetId = hit.strPayload;
        uiState_.styleDropdownOpen = false;
        if (const auto* w = StyleTargetWidget()) SyncHsvFromWidget(*w);
        Repaint();
        return;

    case HitAction::TogglePlacementDropdown:
        if (!appCfg_.widgets.empty()) {
            uiState_.placementDropdownOpen = !uiState_.placementDropdownOpen;
        }
        Repaint();
        return;

    case HitAction::PickPlacementWidget:
        uiState_.placementTargetId = hit.strPayload;
        uiState_.placementDropdownOpen = false;
        Repaint();
        return;

    case HitAction::TriggerTearPreview:
        if (actions_.onTriggerTearPreview) actions_.onTriggerTearPreview();
        return;

    case HitAction::TriggerFinalePreview:
        if (actions_.onTriggerFinalePreview) actions_.onTriggerFinalePreview();
        return;

    case HitAction::FocusTextField: {
        uiState_.focusedField = static_cast<ActiveTextField>(hit.payload);
        uiState_.selectAll = false;
        uiState_.caretVisible = true;
        if (auto* s = ActiveFieldString()) {
            uiState_.caretPos = Utf8ToUtf16(*s).size();
        }
        ::SetTimer(hwnd_, kCaretTimerId, 520, nullptr);
        Repaint();
        return;
    }

    case HitAction::RunOnlineSearch:
        if (!uiState_.searchQuery.empty()) {
            uiState_.isSearching = true;
            uiState_.statusBanner = uiState_.upcomingOnly ? "Searching upcoming releases..." : "Searching posters online...";
            searchService_.SearchOnline(hwnd_, uiState_.searchQuery, uiState_.upcomingOnly);
            Repaint();
        }
        return;

    case HitAction::ToggleUpcomingFilter:
        uiState_.upcomingOnly = !uiState_.upcomingOnly;
        if (!uiState_.searchQuery.empty() && !uiState_.isSearching) {
            uiState_.isSearching = true;
            uiState_.statusBanner = uiState_.upcomingOnly ? "Filtering upcoming releases..." : "Searching all releases...";
            searchService_.SearchOnline(hwnd_, uiState_.searchQuery, uiState_.upcomingOnly);
        }
        Repaint();
        return;

    case HitAction::PickSearchResult: {
        if (hit.payload >= 0 && static_cast<size_t>(hit.payload) < uiState_.searchResults.size()) {
            if (const auto* w = SelectedWidget()) {
                uiState_.isDownloadingPoster = true;
                uiState_.statusBanner = "Applying poster...";
                searchService_.DownloadPoster(hwnd_, w->id, uiState_.searchResults[static_cast<size_t>(hit.payload)]);
                Repaint();
            }
        }
        return;
    }

    case HitAction::BrowseLocalPoster:
        BrowseLocalImage(false);
        return;

    case HitAction::ClearLocalPoster:
        if (auto* w = ActiveContextWidget()) {
            w->posterPath.clear();
            uiState_.statusBanner = "Poster cleared.";
            if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
            Repaint();
        }
        return;

    case HitAction::DateStep:
        if (auto* w = SelectedWidget()) {
            const auto cur = ParseIsoDate(w->targetDate).value_or(GetLocalToday());
            const int d = hit.payload;
            const auto next = (std::abs(d) >= 28 && std::abs(d) <= 31)
                ? AddDateOffset(cur, 0, (d > 0 ? 1 : -1), 0)
                : AddDateOffset(cur, 0, 0, d);
            w->targetDate = FormatIsoDate(next);
            if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
            Repaint();
        }
        return;

    case HitAction::SetCycleMode:
        if (auto* w = SelectedWidget()) {
            w->cycle = static_cast<CycleMode>(hit.payload);
            if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
            Repaint();
        }
        return;

    case HitAction::PickColorTheme:
        if (auto* w = StyleTargetWidget()) {
            w->color = static_cast<WidgetColorId>(hit.payload);
            uiState_.hsvEditTarget = 0;
            uiState_.colorPickerOpen = false;
            if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
            Repaint();
        }
        return;

    case HitAction::ToggleCustomColorPicker:
        if (uiState_.colorPickerOpen && uiState_.hsvEditTarget == 0) {
            uiState_.colorPickerOpen = false;
        } else {
            uiState_.hsvEditTarget = 0;
            uiState_.colorPickerOpen = true;
            if (auto* w = StyleTargetWidget()) {
                SyncHsvFromWidget(*w);
                w->color = WidgetColorId::Custom;
                if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
            }
        }
        Repaint();
        return;

    case HitAction::HsvSatValDrag:
        activeDrag_ = ActiveDragKind::HsvSatVal;
        ::SetCapture(hwnd_);
        UpdateDragFromPt(pt);
        return;

    case HitAction::HsvHueDrag:
        activeDrag_ = ActiveDragKind::HsvHue;
        ::SetCapture(hwnd_);
        UpdateDragFromPt(pt);
        return;

    case HitAction::SelectCardStyle:
        if (auto* w = StyleTargetWidget()) {
            w->style = static_cast<CardStyle>(hit.payload);
            if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
            Repaint();
        }
        return;

    case HitAction::ToggleClockEnabled:
        appCfg_.clock.enabled = !appCfg_.clock.enabled;
        if (!appCfg_.clock.enabled && uiState_.placingWidgetId == "__clock__") {
            uiState_.placingWidgetId.clear();
            if (actions_.onSetPlaceMode) actions_.onSetPlaceMode("");
        }
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;

    case HitAction::ToggleClockPlaceMode:
        if (!appCfg_.clock.enabled) appCfg_.clock.enabled = true;
        if (uiState_.placingWidgetId == "__clock__") {
            uiState_.placingWidgetId.clear();
        } else {
            uiState_.placingWidgetId = "__clock__";
        }
        if (actions_.onSetPlaceMode) actions_.onSetPlaceMode(uiState_.placingWidgetId);
        Repaint();
        return;

    case HitAction::ResetClockCenter:
        appCfg_.clock.freePosition = false;
        uiState_.placingWidgetId.clear();
        if (actions_.onSetPlaceMode) actions_.onSetPlaceMode("");
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;

    case HitAction::SelectClockStyle:
        appCfg_.clock.style = static_cast<ClockStyle>(std::clamp(hit.payload, 0, 4));
        if (!appCfg_.clock.enabled) appCfg_.clock.enabled = true;
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;

    case HitAction::ToggleClockSeconds:
        appCfg_.clock.showSeconds = !appCfg_.clock.showSeconds;
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;

    case HitAction::SetClock24Hour:
        appCfg_.clock.hour24 = (hit.payload != 0);
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;

    case HitAction::SetClockDateMode:
        appCfg_.clock.dateMode = (hit.payload != 0);
        if (!appCfg_.clock.enabled) appCfg_.clock.enabled = true;
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;

    case HitAction::SelectClockWallpaper: {
        appCfg_.clock.wallpaperPreset = std::clamp(hit.payload, 0, 4);
        appCfg_.clock.wallpaperPath.clear();
        if (!appCfg_.clock.enabled) appCfg_.clock.enabled = true;
        const bool isLightBg = (appCfg_.clock.wallpaperPreset == 0) &&
            ((((appCfg_.clock.bgRgb >> 16) & 0xFFu) * 2126u +
              ((appCfg_.clock.bgRgb >> 8) & 0xFFu) * 7152u +
              (appCfg_.clock.bgRgb & 0xFFu) * 722u) > 5200u * 255u);
        const bool isLightFg = ((((appCfg_.clock.fgRgb >> 16) & 0xFFu) * 2126u +
                                 ((appCfg_.clock.fgRgb >> 8) & 0xFFu) * 7152u +
                                 (appCfg_.clock.fgRgb & 0xFFu) * 722u) > 5200u * 255u);
        if (appCfg_.clock.wallpaperPreset >= 1) {
            if (!isLightFg) appCfg_.clock.fgRgb = 0xF4F7FCu;
        } else {
            if (isLightBg && isLightFg) appCfg_.clock.fgRgb = 0x161B26u;
            else if (!isLightBg && !isLightFg) appCfg_.clock.fgRgb = 0xF4F7FCu;
        }
        if (appCfg_.clock.wallpaperPreset > 0 && uiState_.hsvEditTarget == 1) {
            uiState_.colorPickerOpen = false;
        }
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;
    }

    case HitAction::BrowseClockWallpaper:
        BrowseLocalImage(true);
        return;

    case HitAction::ClearClockWallpaper:
        appCfg_.clock.wallpaperPath.clear();
        uiState_.statusBanner = "Custom clock wallpaper removed.";
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;

    case HitAction::PickClockBgColor: {
        appCfg_.clock.bgRgb = static_cast<uint32_t>(hit.payload) & 0xFFFFFFu;
        appCfg_.clock.wallpaperPreset = 0;
        appCfg_.clock.wallpaperPath.clear();
        const bool isLightBg = (((appCfg_.clock.bgRgb >> 16) & 0xFFu) * 2126u +
                                ((appCfg_.clock.bgRgb >> 8) & 0xFFu) * 7152u +
                                (appCfg_.clock.bgRgb & 0xFFu) * 722u) > 5200u * 255u;
        const bool isLightFg = (((appCfg_.clock.fgRgb >> 16) & 0xFFu) * 2126u +
                                ((appCfg_.clock.fgRgb >> 8) & 0xFFu) * 7152u +
                                (appCfg_.clock.fgRgb & 0xFFu) * 722u) > 5200u * 255u;
        if (isLightBg && isLightFg) appCfg_.clock.fgRgb = 0x161B26u;
        else if (!isLightBg && !isLightFg) appCfg_.clock.fgRgb = 0xF4F7FCu;
        uiState_.colorPickerOpen = false;
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;
    }

    case HitAction::PickClockFgColor: {
        appCfg_.clock.fgRgb = static_cast<uint32_t>(hit.payload) & 0xFFFFFFu;
        if (appCfg_.clock.wallpaperPath.empty() && appCfg_.clock.wallpaperPreset == 0) {
            const bool isLightBg = (((appCfg_.clock.bgRgb >> 16) & 0xFFu) * 2126u +
                                    ((appCfg_.clock.bgRgb >> 8) & 0xFFu) * 7152u +
                                    (appCfg_.clock.bgRgb & 0xFFu) * 722u) > 5200u * 255u;
            const bool isLightFg = (((appCfg_.clock.fgRgb >> 16) & 0xFFu) * 2126u +
                                    ((appCfg_.clock.fgRgb >> 8) & 0xFFu) * 7152u +
                                    (appCfg_.clock.fgRgb & 0xFFu) * 722u) > 5200u * 255u;
            if (isLightBg && isLightFg) appCfg_.clock.bgRgb = 0x161B26u;
            else if (!isLightBg && !isLightFg) appCfg_.clock.bgRgb = 0xEFF2F7u;
        }
        uiState_.colorPickerOpen = false;
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;
    }

    case HitAction::ToggleClockBgPicker:
        if (uiState_.colorPickerOpen && uiState_.hsvEditTarget == 1) {
            uiState_.colorPickerOpen = false;
        } else {
            uiState_.hsvEditTarget = 1;
            uiState_.colorPickerOpen = true;
            SyncHsvFromClock();
        }
        Repaint();
        return;

    case HitAction::ToggleClockFgPicker:
        if (uiState_.colorPickerOpen && uiState_.hsvEditTarget == 2) {
            uiState_.colorPickerOpen = false;
        } else {
            uiState_.hsvEditTarget = 2;
            uiState_.colorPickerOpen = true;
            SyncHsvFromClock();
        }
        Repaint();
        return;

    case HitAction::ClockScaleSlider:
        activeDrag_ = ActiveDragKind::ClockScale;
        ::SetCapture(hwnd_);
        UpdateDragFromPt(pt);
        return;

    case HitAction::ClockOpacitySlider:
        activeDrag_ = ActiveDragKind::ClockOpacity;
        ::SetCapture(hwnd_);
        UpdateDragFromPt(pt);
        return;

    case HitAction::SelectAnimStyle:
        if (auto* w = StyleTargetWidget()) {
            const int p = hit.payload;
            w->animStyle = (p == 1) ? TearAnimStyle::FlipFold : ((p == 2) ? TearAnimStyle::QuickFade : TearAnimStyle::PageTear);
            if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
            Repaint();
        }
        return;

    case HitAction::WidgetScaleSlider:
        activeDrag_ = ActiveDragKind::WidgetScale;
        ::SetCapture(hwnd_);
        UpdateDragFromPt(pt);
        return;

    case HitAction::OpacitySlider:
        activeDrag_ = ActiveDragKind::Opacity;
        ::SetCapture(hwnd_);
        UpdateDragFromPt(pt);
        return;

    case HitAction::TogglePlaceMode:
        if (uiState_.placingWidgetId == hit.strPayload) {
            uiState_.placingWidgetId.clear();
        } else {
            uiState_.placingWidgetId = hit.strPayload;
        }
        if (actions_.onSetPlaceMode) actions_.onSetPlaceMode(uiState_.placingWidgetId);
        Repaint();
        return;

    case HitAction::TogglePinBehind:
        appCfg_.pinBehindApps = !appCfg_.pinBehindApps;
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;

    case HitAction::ToggleDailyTear:
        appCfg_.dailyTearAnimation = !appCfg_.dailyTearAnimation;
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;

    case HitAction::ToggleSnapToGrid:
        appCfg_.snapToGrid = !appCfg_.snapToGrid;
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;

    case HitAction::ToggleLaunchStartup: {
        const bool want = !appCfg_.launchAtStartup;
        SetStartupEnabled(want);
        appCfg_.launchAtStartup = IsStartupEnabled();
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;
    }

    case HitAction::ToggleAutoUpdate:
        appCfg_.autoUpdate = !appCfg_.autoUpdate;
        if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        Repaint();
        return;

    case HitAction::CheckForUpdates:
        if (!uiState_.checkingUpdates && !uiState_.downloadingUpdate && actions_.onCheckForUpdates) {
            uiState_.checkingUpdates = true;
            uiState_.updateStatusText = "Checking GitHub...";
            actions_.onCheckForUpdates();
            Repaint();
        }
        return;

    case HitAction::InstallPendingUpdate:
        if (uiState_.updateAvailable && !uiState_.updateDownloadUrl.empty() &&
            !uiState_.downloadingUpdate && actions_.onInstallUpdate) {
            uiState_.downloadingUpdate = true;
            uiState_.updateStatusText = "Downloading update...";
            actions_.onInstallUpdate(uiState_.updateDownloadUrl);
            Repaint();
        }
        return;

    case HitAction::OpenDataFolder:
        ::ShellExecuteW(hwnd_, L"explore", GetAppDataDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return;

    case HitAction::OpenDeveloperGithub:
        ::ShellExecuteW(hwnd_, L"open", L"https://github.com/inrwxyz", nullptr, nullptr, SW_SHOWNORMAL);
        return;

    case HitAction::OpenRepoIssues:
        ::ShellExecuteW(hwnd_, L"open", L"https://github.com/inrwxyz/Widget/issues", nullptr, nullptr, SW_SHOWNORMAL);
        return;

    case HitAction::OpenRepoReleases:
        ::ShellExecuteW(hwnd_, L"open", L"https://github.com/inrwxyz/Widget/releases", nullptr, nullptr, SW_SHOWNORMAL);
        return;

    default:
        break;
    }
}

void SettingsWindow::HandleSearchDone() {
    PosterSearchOutcome out{};
    while (searchService_.PopSearchOutcome(out)) {
        uiState_.isSearching = false;
        if (out.ok) {
            uiState_.searchResults = std::move(out.results);
            uiState_.statusBanner = "Click a result to apply poster & date.";
        } else {
            uiState_.searchResults.clear();
            uiState_.statusBanner = out.error;
        }
    }
    Repaint();
}

void SettingsWindow::HandlePosterDone() {
    PosterDownloadOutcome out{};
    while (searchService_.PopDownloadOutcome(out)) {
        uiState_.isDownloadingPoster = false;
        if (out.ok) {
            for (auto& w : appCfg_.widgets) {
                if (w.id == out.widgetId) {
                    w.title = out.title;
                    if (!out.releaseDate.empty() && ParseIsoDate(out.releaseDate).has_value()) {
                        w.targetDate = out.releaseDate;
                    }
                    w.posterPath = out.localPosterPath;
                    break;
                }
            }
            uiState_.searchResults.clear();
            uiState_.searchQuery.clear();
            uiState_.statusBanner = "Poster applied!";
            if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        } else {
            uiState_.statusBanner = out.error;
        }
    }
    Repaint();
}

LRESULT CALLBACK SettingsWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<SettingsWindow*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<SettingsWindow*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleMessage(msg, wParam, lParam);
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT SettingsWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        ::BeginPaint(hwnd_, &ps);
        RenderFrame(ps.hdc);
        ::EndPaint(hwnd_, &ps);
        return 0;
    }

    case WM_PRINTCLIENT:
        RenderFrame(reinterpret_cast<HDC>(wParam));
        return 0;

    case WM_SIZE:
        ReleaseBackbuffer();
        return 0;

    case WM_MOUSEMOVE: {
        const auto pt = ClientPtToDip(lParam);
        if (activeDrag_ != ActiveDragKind::None) {
            UpdateDragFromPt(pt);
            return 0;
        }
        const int hit = HitTestAt(pt);
        if (hit != uiState_.hoveredHitIndex) {
            uiState_.hoveredHitIndex = hit;
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
            ::TrackMouseEvent(&tme);
            Repaint();
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        if (uiState_.hoveredHitIndex != -1) {
            uiState_.hoveredHitIndex = -1;
            Repaint();
        }
        return 0;

    case WM_LBUTTONDOWN: {
        const auto pt = ClientPtToDip(lParam);
        const int idx = HitTestAt(pt);
        if (idx >= 0) {
            HandleHitClick(hits_[static_cast<size_t>(idx)], pt);
        } else {
            uiState_.focusedField = ActiveTextField::None;
            uiState_.selectAll = false;
            uiState_.styleDropdownOpen = false;
            uiState_.placementDropdownOpen = false;
            Repaint();
        }
        return 0;
    }

    case WM_LBUTTONUP:
        if (activeDrag_ != ActiveDragKind::None) {
            activeDrag_ = ActiveDragKind::None;
            ::ReleaseCapture();
        }
        return 0;

    case WM_MOUSEWHEEL: {
        const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        uiState_.contentScrollY = std::clamp(
            uiState_.contentScrollY - static_cast<float>(delta) * 0.38f,
            0.0f, uiState_.maxScrollY);
        Repaint();
        return 0;
    }

    case WM_DROPFILES:
        HandleDropFiles(reinterpret_cast<HDROP>(wParam));
        return 0;

    case WM_KEYDOWN: {
        std::string* target = ActiveFieldString();
        if (!target) {
            if (wParam == VK_ESCAPE) {
                if (uiState_.styleDropdownOpen || uiState_.placementDropdownOpen) {
                    uiState_.styleDropdownOpen = false;
                    uiState_.placementDropdownOpen = false;
                    Repaint();
                } else {
                    HideWindow();
                }
            }
            return 0;
        }
        std::wstring wide = Utf8ToUtf16(*target);
        size_t pos = std::min(uiState_.caretPos, wide.size());
        const bool ctrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;

        if (ctrl && wParam == 'A') {
            uiState_.selectAll = !wide.empty();
            uiState_.caretPos = wide.size();
            Repaint();
            return 0;
        }
        if (ctrl && wParam == 'V') {
            std::string clip;
            if (ReadClipboardUtf8(hwnd_, clip)) {
                const std::wstring wClip = Utf8ToUtf16(clip);
                if (uiState_.selectAll) {
                    wide = wClip;
                    pos = wide.size();
                    uiState_.selectAll = false;
                } else {
                    wide.insert(pos, wClip);
                    pos += wClip.size();
                }
            }
        } else if (ctrl && wParam == 'C') {
            WriteClipboardUtf8(hwnd_, *target);
            return 0;
        } else if (wParam == VK_BACK) {
            if (uiState_.selectAll) {
                wide.clear();
                pos = 0;
                uiState_.selectAll = false;
            } else if (pos > 0) {
                wide.erase(pos - 1, 1);
                --pos;
            }
        } else if (wParam == VK_DELETE) {
            if (uiState_.selectAll) {
                wide.clear();
                pos = 0;
                uiState_.selectAll = false;
            } else if (pos < wide.size()) {
                wide.erase(pos, 1);
            }
        } else if (wParam == VK_LEFT) {
            uiState_.selectAll = false;
            if (pos > 0) --pos;
            uiState_.caretPos = pos;
            Repaint();
            return 0;
        } else if (wParam == VK_RIGHT) {
            uiState_.selectAll = false;
            if (pos < wide.size()) ++pos;
            uiState_.caretPos = pos;
            Repaint();
            return 0;
        } else if (wParam == VK_HOME) {
            uiState_.selectAll = false;
            uiState_.caretPos = 0;
            Repaint();
            return 0;
        } else if (wParam == VK_END) {
            uiState_.selectAll = false;
            uiState_.caretPos = wide.size();
            Repaint();
            return 0;
        } else if (wParam == VK_RETURN) {
            uiState_.selectAll = false;
            if (uiState_.focusedField == ActiveTextField::SearchQuery && !uiState_.searchQuery.empty()) {
                uiState_.isSearching = true;
                uiState_.statusBanner = uiState_.upcomingOnly ? "Searching upcoming releases..." : "Searching posters online...";
                searchService_.SearchOnline(hwnd_, uiState_.searchQuery, uiState_.upcomingOnly);
                Repaint();
            } else {
                if (auto* w = SelectedWidget()) ApplyDateInputSanitized(*w);
                uiState_.focusedField = ActiveTextField::None;
                if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
                Repaint();
            }
            return 0;
        } else {
            return 0;
        }

        *target = Utf16ToUtf8(wide);
        uiState_.caretPos = pos;
        uiState_.caretVisible = true;
        if (uiState_.focusedField != ActiveTextField::SearchQuery &&
            uiState_.focusedField != ActiveTextField::TargetDate) {
            if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        }
        Repaint();
        return 0;
    }

    case WM_CHAR: {
        const wchar_t ch = static_cast<wchar_t>(wParam);
        if (ch < 0x20 || ch == 0x7F) return 0;
        std::string* target = ActiveFieldString();
        if (!target) return 0;
        std::wstring wide = Utf8ToUtf16(*target);
        size_t pos = std::min(uiState_.caretPos, wide.size());
        if (uiState_.selectAll) {
            wide.clear();
            pos = 0;
            uiState_.selectAll = false;
        }
        if (wide.size() >= 120) return 0;
        wide.insert(wide.begin() + static_cast<ptrdiff_t>(pos), ch);
        *target = Utf16ToUtf8(wide);
        uiState_.caretPos = pos + 1;
        uiState_.caretVisible = true;
        if (uiState_.focusedField == ActiveTextField::TargetDate) {
            if (ParseIsoDate(*target).has_value() && actions_.onConfigChanged) {
                actions_.onConfigChanged(appCfg_);
            }
        } else if (uiState_.focusedField != ActiveTextField::SearchQuery) {
            if (actions_.onConfigChanged) actions_.onConfigChanged(appCfg_);
        }
        Repaint();
        return 0;
    }

    case WM_TIMER:
        if (wParam == kCaretTimerId) {
            uiState_.caretVisible = !uiState_.caretVisible;
            Repaint();
        }
        return 0;

    case WM_APP_SEARCH_DONE:
        HandleSearchDone();
        return 0;

    case WM_APP_POSTER_DONE:
        HandlePosterDone();
        return 0;

    case WM_CLOSE:
        HideWindow();
        return 0;

    default:
        break;
    }
    return ::DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace inex
