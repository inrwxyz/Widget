#include "settings_renderer.hpp"
#include "clock_renderer.hpp"
#include "../core/countdown_math.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace inex {

namespace {

constexpr D2D1_COLOR_F Rgba(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) noexcept {
    return D2D1_COLOR_F{static_cast<float>(r) / 255.0f,
                        static_cast<float>(g) / 255.0f,
                        static_cast<float>(b) / 255.0f, a};
}

constexpr D2D1_COLOR_F kColWinBg     = Rgba(29, 29, 35, 1.0f);
constexpr D2D1_COLOR_F kColWinBorder = Rgba(255, 255, 255, 0.14f);
constexpr D2D1_COLOR_F kColPanelBg   = Rgba(0, 0, 0, 0.24f);
constexpr D2D1_COLOR_F kColCard      = Rgba(255, 255, 255, 0.08f);
constexpr D2D1_COLOR_F kColLine      = Rgba(255, 255, 255, 0.09f);
constexpr D2D1_COLOR_F kColText      = Rgba(245, 245, 247, 1.0f);
constexpr D2D1_COLOR_F kColDim       = Rgba(176, 176, 182, 1.0f);
constexpr D2D1_COLOR_F kColFaint     = Rgba(142, 142, 147, 1.0f);
constexpr D2D1_COLOR_F kColField     = Rgba(255, 255, 255, 0.10f);
constexpr D2D1_COLOR_F kColTrack     = Rgba(255, 255, 255, 0.22f);
constexpr D2D1_COLOR_F kColSegOn     = Rgba(255, 255, 255, 0.22f);
constexpr D2D1_COLOR_F kColSel       = Rgba(255, 255, 255, 0.16f);
constexpr D2D1_COLOR_F kColHov       = Rgba(255, 255, 255, 0.07f);
constexpr D2D1_COLOR_F kColDropdown  = Rgba(36, 36, 44, 0.99f);
constexpr D2D1_COLOR_F kColAccent    = Rgba(45, 184, 166, 1.0f);
constexpr D2D1_COLOR_F kColDanger    = Rgba(255, 69, 58, 1.0f);

struct NavItemDef {
    SettingsSection sec;
    const wchar_t* label;
    D2D1_COLOR_F badgeCol;
};

constexpr std::array<NavItemDef, 5> kNavItems{{
    {SettingsSection::Widgets,         L"Widgets",          Rgba(45, 184, 166)},
    {SettingsSection::Clock,           L"Clock",            Rgba(217, 72, 45)},
    {SettingsSection::StyleColor,      L"Style & Color",    Rgba(191, 90, 242)},
    {SettingsSection::PlacementSystem, L"Placement & Host", Rgba(255, 159, 10)},
    {SettingsSection::About,           L"About",            Rgba(99, 102, 241)},
}};

struct GalleryCardDef {
    WidgetKind kind;
    const wchar_t* title;
    const wchar_t* subtitle;
    D2D1_COLOR_F badgeCol;
};

constexpr std::array<GalleryCardDef, 6> kGalleryCards{{
    {WidgetKind::Countdown,        L"Countdown", L"Movies & Dates",   Rgba(47, 123, 255)},
    {WidgetKind::CpuMonitor,       L"CPU",       L"Load & Graph",     Rgba(45, 184, 166)},
    {WidgetKind::RamMonitor,       L"RAM",       L"Memory Usage",     Rgba(191, 90, 242)},
    {WidgetKind::DiskMonitor,      L"Disk",      L"Drive Storage",    Rgba(255, 159, 10)},
    {WidgetKind::BatteryMonitor,   L"Battery",   L"Laptop Power",     Rgba(48, 209, 88)},
    {WidgetKind::BluetoothMonitor, L"Bluetooth", L"Device Battery",   Rgba(56, 189, 248)},
}};

[[nodiscard]] D2D1_COLOR_F BadgeColorForKind(WidgetKind kind) noexcept {
    for (const auto& card : kGalleryCards) {
        if (card.kind == kind) return card.badgeCol;
    }
    return Rgba(47, 123, 255);
}

[[nodiscard]] D2D1_COLOR_F HsvToColor(float hDeg, float s, float v) noexcept {
    const float h = std::fmod(std::max(0.0f, hDeg), 360.0f) / 60.0f;
    const int sector = static_cast<int>(h) % 6;
    const float f = h - std::floor(h);
    const float p = v * (1.0f - s);
    const float q = v * (1.0f - s * f);
    const float t = v * (1.0f - s * (1.0f - f));
    switch (sector) {
    case 0: return D2D1::ColorF(v, t, p, 1.0f);
    case 1: return D2D1::ColorF(q, v, p, 1.0f);
    case 2: return D2D1::ColorF(p, v, t, 1.0f);
    case 3: return D2D1::ColorF(p, q, v, 1.0f);
    case 4: return D2D1::ColorF(t, p, v, 1.0f);
    default: return D2D1::ColorF(v, p, q, 1.0f);
    }
}

[[nodiscard]] const WidgetConfig* FindWidgetById(const AppConfig& cfg, const std::string& id) noexcept {
    if (id.empty()) return nullptr;
    for (const auto& w : cfg.widgets) {
        if (w.id == id) return &w;
    }
    return nullptr;
}

[[nodiscard]] std::array<const wchar_t*, 4> StyleLabelsForKind(WidgetKind kind) noexcept {
    switch (kind) {
    case WidgetKind::CpuMonitor:
        return {L"Activity Graph", L"Gauge Ring", L"Liquid Glass", L"Compact Strip"};
    case WidgetKind::RamMonitor:
        return {L"Memory Graph", L"Gauge Ring", L"Liquid Glass", L"Compact Strip"};
    case WidgetKind::DiskMonitor:
        return {L"Storage Bar", L"Gauge Ring", L"Liquid Glass", L"Compact Strip"};
    case WidgetKind::BatteryMonitor:
        return {L"Power Card", L"Gauge Ring", L"Liquid Glass", L"Compact Strip"};
    case WidgetKind::BluetoothMonitor:
        return {L"Device Stack", L"Quad Rings", L"Liquid Glass", L"Compact Strip"};
    case WidgetKind::Countdown:
    default:
        return {L"Coupon Card", L"Desk Pad", L"Cinema Slate", L"Compact Strip"};
    }
}

} // namespace

bool SettingsRenderer::Initialize(D2dContext& ctx) {
    auto* dw = ctx.dwriteFactory();
    if (!dw) return false;

    auto mk = [&](ComPtr<IDWriteTextFormat>& out, float sz, DWRITE_FONT_WEIGHT w,
                  DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
                  const wchar_t* face = L"Segoe UI") {
        if (out) return true;
        if (FAILED(dw->CreateTextFormat(face, nullptr, w, DWRITE_FONT_STYLE_NORMAL,
                                        DWRITE_FONT_STRETCH_NORMAL, sz, L"en-US", &out))) {
            return false;
        }
        out->SetTextAlignment(align);
        out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        return true;
    };

    bool ok = true;
    ok &= mk(fmtBrand_, 13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    ok &= mk(fmtNav_, 13.0f, DWRITE_FONT_WEIGHT_MEDIUM);
    ok &= mk(fmtSectionLbl_, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    ok &= mk(fmtBody_, 12.5f, DWRITE_FONT_WEIGHT_MEDIUM);
    ok &= mk(fmtBodyCenter_, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    ok &= mk(fmtDim_, 11.5f, DWRITE_FONT_WEIGHT_NORMAL);
    ok &= mk(fmtDimRight_, 11.5f, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_TEXT_ALIGNMENT_TRAILING);
    ok &= mk(fmtSmallBold_, 10.0f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    ok &= mk(fmtHeroTitle_, 18.0f, DWRITE_FONT_WEIGHT_BOLD);
    ok &= mk(fmtQuoteMark_, 30.0f, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, L"Georgia");
    ok &= mk(fmtQuoteBody_, 11.5f, DWRITE_FONT_WEIGHT_NORMAL);
    if (fmtQuoteBody_) {
        fmtQuoteBody_->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        fmtQuoteBody_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    }
    return ok;
}

void SettingsRenderer::DrawBrandSquircleLogo(ID2D1RenderTarget* target,
                                             ID2D1SolidColorBrush* brush,
                                             D2D1_RECT_F box) const {
    const float sz = box.right - box.left;
    const float sqRad = sz * 0.225f;

    // Matte black squircle + crisp hairline border
    brush->SetColor(Rgba(12, 12, 12));
    target->FillRoundedRectangle(D2D1::RoundedRect(box, sqRad, sqRad), brush);
    brush->SetColor(Rgba(52, 52, 60));
    target->DrawRoundedRectangle(D2D1::RoundedRect(box, sqRad, sqRad), brush, std::max(0.75f, sz * 0.025f));

    // Monochrome Modular Bento Grid (matching Widget Option 1 icon)
    brush->SetColor(Rgba(255, 255, 255));
    const auto r = [&](float lx, float ty, float rx, float by) -> D2D1_RECT_F {
        return D2D1::RectF(box.left + sz * lx, box.top + sz * ty, box.left + sz * rx, box.top + sz * by);
    };
    // Left vertical pill
    target->FillRoundedRectangle(D2D1::RoundedRect(r(0.18f, 0.23f, 0.37f, 0.77f), sz * 0.095f, sz * 0.095f), brush);
    // Top-right wide card
    target->FillRoundedRectangle(D2D1::RoundedRect(r(0.43f, 0.23f, 0.82f, 0.46f), sz * 0.08f, sz * 0.08f), brush);
    // Bottom-middle rounded square
    target->FillRoundedRectangle(D2D1::RoundedRect(r(0.43f, 0.52f, 0.60f, 0.77f), sz * 0.055f, sz * 0.055f), brush);
    // Bottom-right circle
    target->FillEllipse(D2D1::Ellipse(
        D2D1::Point2F(box.left + sz * 0.725f, box.top + sz * 0.645f),
        sz * 0.115f, sz * 0.115f), brush);
}

void SettingsRenderer::DrawNavIcon(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush,
                                   SettingsSection sec, D2D1_RECT_F box) const {
    const float cx = (box.left + box.right) * 0.5f;
    const float cy = (box.top + box.bottom) * 0.5f;
    brush->SetColor(kColText);

    switch (sec) {
    case SettingsSection::Widgets: {
        // Crisp bento dashboard icon (1 card + 2 mini tiles, clean 1.35px stroke)
        target->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 5.2f, cy - 5.2f, cx - 0.8f, cy + 5.2f), 1.3f, 1.3f), brush, 1.35f);
        target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx + 0.9f, cy - 5.2f, cx + 5.2f, cy - 0.8f), 1.3f, 1.3f), brush);
        target->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx + 0.9f, cy + 0.9f, cx + 5.2f, cy + 5.2f), 1.3f, 1.3f), brush, 1.35f);
        break;
    }
    case SettingsSection::Clock: {
        target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 4.9f, 4.9f), brush, 1.3f);
        target->DrawLine(D2D1::Point2F(cx, cy), D2D1::Point2F(cx, cy - 3.0f), brush, 1.3f);
        target->DrawLine(D2D1::Point2F(cx, cy), D2D1::Point2F(cx + 2.4f, cy + 1.2f), brush, 1.2f);
        break;
    }
    case SettingsSection::StyleColor: {
        target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 4.5f, 4.5f), brush, 1.4f);
        target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 1.8f, 1.8f), brush);
        break;
    }
    case SettingsSection::PlacementSystem: {
        target->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 5.2f, cy - 4.2f, cx + 5.2f, cy + 2.6f), 1.3f, 1.3f), brush, 1.3f);
        target->DrawLine(D2D1::Point2F(cx - 2.8f, cy + 4.8f), D2D1::Point2F(cx + 2.8f, cy + 4.8f), brush, 1.3f);
        break;
    }
    case SettingsSection::About: {
        target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - 3.3f), 1.1f, 1.1f), brush);
        target->DrawLine(D2D1::Point2F(cx, cy - 0.7f), D2D1::Point2F(cx, cy + 4.2f), brush, 1.6f);
        break;
    }
    }
}

void SettingsRenderer::DrawKindBadgeIcon(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush,
                                         WidgetKind kind, D2D1_RECT_F box) const {
    const float cx = (box.left + box.right) * 0.5f;
    const float cy = (box.top + box.bottom) * 0.5f;
    const float s = (box.right - box.left) * 0.34f;
    brush->SetColor(Rgba(255, 255, 255, 0.96f));

    switch (kind) {
    case WidgetKind::Countdown: {
        const D2D1_RECT_F r{cx - s, cy - s * 0.9f, cx + s, cy + s * 0.9f};
        target->DrawRoundedRectangle(D2D1::RoundedRect(r, 2.2f, 2.2f), brush, 1.5f);
        target->DrawLine(D2D1::Point2F(r.left, r.top + s * 0.55f), D2D1::Point2F(r.right, r.top + s * 0.55f), brush, 1.3f);
        target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + s * 0.22f), 1.6f, 1.6f), brush);
        break;
    }
    case WidgetKind::CpuMonitor: {
        const float core = s * 0.68f;
        target->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - core, cy - core, cx + core, cy + core), 2.0f, 2.0f), brush, 1.4f);
        target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - core * 0.45f, cy - core * 0.45f, cx + core * 0.45f, cy + core * 0.45f), 1.0f, 1.0f), brush);
        for (float d : {-core * 0.45f, core * 0.45f}) {
            target->DrawLine(D2D1::Point2F(cx + d, cy - core), D2D1::Point2F(cx + d, cy - s), brush, 1.3f);
            target->DrawLine(D2D1::Point2F(cx + d, cy + core), D2D1::Point2F(cx + d, cy + s), brush, 1.3f);
            target->DrawLine(D2D1::Point2F(cx - core, cy + d), D2D1::Point2F(cx - s, cy + d), brush, 1.3f);
            target->DrawLine(D2D1::Point2F(cx + core, cy + d), D2D1::Point2F(cx + s, cy + d), brush, 1.3f);
        }
        break;
    }
    case WidgetKind::RamMonitor: {
        const D2D1_RECT_F r{cx - s, cy - s * 0.58f, cx + s, cy + s * 0.58f};
        target->DrawRoundedRectangle(D2D1::RoundedRect(r, 1.8f, 1.8f), brush, 1.4f);
        for (float ox : {-s * 0.45f, 0.0f, s * 0.45f}) {
            target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx + ox - 1.5f, cy - s * 0.25f, cx + ox + 1.5f, cy + s * 0.25f), 0.7f, 0.7f), brush);
        }
        break;
    }
    case WidgetKind::DiskMonitor: {
        const D2D1_RECT_F r{cx - s, cy - s * 0.62f, cx + s, cy + s * 0.62f};
        target->DrawRoundedRectangle(D2D1::RoundedRect(r, 2.2f, 2.2f), brush, 1.4f);
        target->DrawLine(D2D1::Point2F(r.left + 2.0f, cy + s * 0.16f), D2D1::Point2F(r.right - 2.0f, cy + s * 0.16f), brush, 1.1f);
        target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.right - 3.0f, cy + s * 0.38f), 1.1f, 1.1f), brush);
        break;
    }
    case WidgetKind::BatteryMonitor: {
        const D2D1_RECT_F r{cx - s, cy - s * 0.58f, cx + s * 0.8f, cy + s * 0.58f};
        target->DrawRoundedRectangle(D2D1::RoundedRect(r, 2.0f, 2.0f), brush, 1.4f);
        target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 2.2f, r.top + 2.2f, cx + s * 0.3f, r.bottom - 2.2f), 1.0f, 1.0f), brush);
        target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.right + 1.0f, cy - s * 0.25f, r.right + 3.0f, cy + s * 0.25f), 0.8f, 0.8f), brush);
        break;
    }
    case WidgetKind::BluetoothMonitor: {
        target->DrawLine(D2D1::Point2F(cx, cy - s), D2D1::Point2F(cx, cy + s), brush, 1.5f);
        target->DrawLine(D2D1::Point2F(cx, cy - s), D2D1::Point2F(cx + s * 0.62f, cy - s * 0.38f), brush, 1.4f);
        target->DrawLine(D2D1::Point2F(cx + s * 0.62f, cy - s * 0.38f), D2D1::Point2F(cx - s * 0.5f, cy + s * 0.36f), brush, 1.4f);
        target->DrawLine(D2D1::Point2F(cx, cy + s), D2D1::Point2F(cx + s * 0.62f, cy + s * 0.38f), brush, 1.4f);
        target->DrawLine(D2D1::Point2F(cx + s * 0.62f, cy + s * 0.38f), D2D1::Point2F(cx - s * 0.5f, cy - s * 0.36f), brush, 1.4f);
        break;
    }
    }
}

void SettingsRenderer::Render(ID2D1RenderTarget* target,
                              D2dContext& ctx,
                              CouponRenderer& couponRenderer,
                              const AppConfig& appCfg,
                              const WidgetConfig* editorWidget,
                              const SystemTelemetrySnapshot& telemetry,
                              SettingsUiState& uiState,
                              std::vector<HitTarget>& outHits,
                              float widthDip,
                              float heightDip) {
    if (!target) return;
    outHits.clear();

    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(target->CreateSolidColorBrush(kColWinBg, &brush))) return;

    auto addHit = [&](D2D1_RECT_F r, HitAction act, int payload = 0,
                      std::string strPayload = {}, bool inScroll = false) -> int {
        const int idx = static_cast<int>(outHits.size());
        outHits.push_back(HitTarget{r, act, payload, std::move(strPayload), inScroll});
        return idx;
    };
    auto isHovered = [&](int idx) -> bool { return idx >= 0 && idx == uiState.hoveredHitIndex; };

    // 1. Base Window Fill + subtle InX ambient gradient
    brush->SetColor(kColWinBg);
    target->FillRectangle(D2D1::RectF(0, 0, widthDip, heightDip), brush.Get());
    {
        ComPtr<ID2D1GradientStopCollection> stops;
        D2D1_GRADIENT_STOP gs[3]{
            {0.0f, Rgba(110, 130, 255, 0.11f)},
            {0.44f, Rgba(29, 29, 35, 0.0f)},
            {1.0f, Rgba(255, 110, 170, 0.08f)},
        };
        if (SUCCEEDED(target->CreateGradientStopCollection(gs, 3, &stops))) {
            ComPtr<ID2D1LinearGradientBrush> lgb;
            if (SUCCEEDED(target->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(widthDip, heightDip)),
                    stops.Get(), &lgb))) {
                target->FillRectangle(D2D1::RectF(0, 0, widthDip, heightDip), lgb.Get());
            }
        }
    }

    brush->SetColor(kColWinBorder);
    target->DrawRectangle(D2D1::RectF(0.5f, 0.5f, widthDip - 0.5f, heightDip - 0.5f), brush.Get(), 1.0f);

    // 2. Clean 46px Titlebar: ONLY Left Logo+"Widget" and Right Minimize/Close
    addHit(D2D1::RectF(0, 0, widthDip - 76.0f, kTitlebarHeight), HitAction::TitlebarDrag);
    DrawBrandSquircleLogo(target, brush.Get(), D2D1::RectF(18.0f, 10.0f, 44.0f, 36.0f));
    brush->SetColor(kColText);
    target->DrawText(L"Widget", 6, fmtBrand_.Get(),
                     D2D1::RectF(52.0f, 0.0f, 180.0f, kTitlebarHeight), brush.Get());

    {
        const D2D1_RECT_F minR = D2D1::RectF(widthDip - 70.0f, 11.0f, widthDip - 44.0f, 35.0f);
        const int minIdx = addHit(minR, HitAction::WinMinimize);
        if (isHovered(minIdx)) {
            brush->SetColor(kColHov);
            target->FillRoundedRectangle(D2D1::RoundedRect(minR, 7.0f, 7.0f), brush.Get());
        }
        brush->SetColor(isHovered(minIdx) ? kColText : kColDim);
        target->DrawLine(D2D1::Point2F(minR.left + 8.0f, minR.top + 12.0f),
                         D2D1::Point2F(minR.right - 8.0f, minR.top + 12.0f), brush.Get(), 1.4f);

        const D2D1_RECT_F closeR = D2D1::RectF(widthDip - 40.0f, 11.0f, widthDip - 14.0f, 35.0f);
        const int closeIdx = addHit(closeR, HitAction::WinClose);
        if (isHovered(closeIdx)) {
            brush->SetColor(kColDanger);
            target->FillRoundedRectangle(D2D1::RoundedRect(closeR, 7.0f, 7.0f), brush.Get());
        }
        brush->SetColor(isHovered(closeIdx) ? kColText : kColDim);
        const float pad = 8.0f;
        target->DrawLine(D2D1::Point2F(closeR.left + pad, closeR.top + pad),
                         D2D1::Point2F(closeR.right - pad, closeR.bottom - pad), brush.Get(), 1.5f);
        target->DrawLine(D2D1::Point2F(closeR.right - pad, closeR.top + pad),
                         D2D1::Point2F(closeR.left + pad, closeR.bottom - pad), brush.Get(), 1.5f);
    }

    // 3. Left Floating Sidebar
    {
        float sy = kTitlebarHeight + 6.0f;
        for (const auto& item : kNavItems) {
            const D2D1_RECT_F nr = D2D1::RectF(12.0f, sy, kSidebarWidth - 12.0f, sy + 32.0f);
            const int hitIdx = addHit(nr, HitAction::NavSection, static_cast<int>(item.sec));
            const bool active = (uiState.section == item.sec);
            const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(nr, 5.0f, 5.0f);
            if (active) {
                brush->SetColor(kColSel);
                target->FillRoundedRectangle(rr, brush.Get());
                brush->SetColor(Rgba(255, 255, 255, 0.12f));
                target->DrawRoundedRectangle(rr, brush.Get(), 0.7f);
            } else if (isHovered(hitIdx)) {
                brush->SetColor(kColHov);
                target->FillRoundedRectangle(rr, brush.Get());
            }

            const D2D1_ROUNDED_RECT icoRr = D2D1::RoundedRect(
                D2D1::RectF(nr.left + 8.0f, nr.top + 6.0f, nr.left + 28.0f, nr.top + 26.0f), 6.0f, 6.0f);
            brush->SetColor(item.badgeCol);
            target->FillRoundedRectangle(icoRr, brush.Get());
            DrawNavIcon(target, brush.Get(), item.sec, icoRr.rect);

            brush->SetColor(kColText);
            target->DrawText(item.label, static_cast<UINT32>(wcslen(item.label)),
                             fmtNav_.Get(), D2D1::RectF(nr.left + 36.0f, nr.top, nr.right - 6.0f, nr.bottom),
                             brush.Get());
            sy += 36.0f;
        }
    }

    // 4. Inset Rounded Content Panel
    const D2D1_RECT_F panelR = D2D1::RectF(kSidebarWidth, kTitlebarHeight, widthDip - 12.0f, heightDip - 12.0f);
    const D2D1_ROUNDED_RECT panelRr = D2D1::RoundedRect(panelR, 7.0f, 7.0f);
    brush->SetColor(kColPanelBg);
    target->FillRoundedRectangle(panelRr, brush.Get());
    brush->SetColor(kColLine);
    target->DrawRoundedRectangle(panelRr, brush.Get(), 0.8f);

    const float padX = 16.0f;
    const float cLeft = panelR.left + padX;
    const float cRight = panelR.right - padX;

    target->PushAxisAlignedClip(D2D1::RectF(panelR.left + 1.0f, panelR.top + 1.0f,
                                            panelR.right - 1.0f, panelR.bottom - 1.0f),
                                D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    float y = panelR.top + 14.0f - uiState.contentScrollY;

    // Deferred floating dropdown menu so it always paints and hit-tests cleanly on top
    D2D1_RECT_F activeDropdownBox{};
    bool renderStyleDropdownMenu = false;
    bool renderPlacementDropdownMenu = false;

    auto sectionLabel = [&](const wchar_t* text) {
        brush->SetColor(kColDim);
        target->DrawText(text, static_cast<UINT32>(wcslen(text)), fmtSectionLbl_.Get(),
                         D2D1::RectF(cLeft + 4.0f, y, cRight, y + 18.0f), brush.Get());
        y += 24.0f;
    };

    auto beginGroupCard = [&](float height) -> D2D1_RECT_F {
        const D2D1_RECT_F gr{cLeft, y, cRight, y + height};
        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(gr, 6.0f, 6.0f);
        brush->SetColor(kColCard);
        target->FillRoundedRectangle(rr, brush.Get());
        brush->SetColor(kColLine);
        target->DrawRoundedRectangle(rr, brush.Get(), 0.75f);
        return gr;
    };

    auto drawRowDivider = [&](float rowTopY) {
        brush->SetColor(kColLine);
        target->DrawLine(D2D1::Point2F(cLeft + 14.0f, rowTopY),
                         D2D1::Point2F(cRight, rowTopY), brush.Get(), 0.75f);
    };

    auto drawSwitch = [&](float rightEdgeX, float centerY, bool on, HitAction act, int payload = 0) {
        const D2D1_RECT_F swR{rightEdgeX - 38.0f, centerY - 11.0f, rightEdgeX, centerY + 11.0f};
        addHit(swR, act, payload, {}, true);
        brush->SetColor(on ? kColAccent : kColTrack);
        target->FillRoundedRectangle(D2D1::RoundedRect(swR, 11.0f, 11.0f), brush.Get());
        const float knobX = on ? (swR.right - 11.0f) : (swR.left + 11.0f);
        brush->SetColor(kColText);
        target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, centerY), 9.0f, 9.0f), brush.Get());
    };

    auto drawButton = [&](D2D1_RECT_F r, const wchar_t* label, HitAction act, int payload = 0,
                          std::string strPayload = {}, bool accentFill = false) {
        const int idx = addHit(r, act, payload, std::move(strPayload), true);
        if (accentFill) {
            brush->SetColor(isHovered(idx) ? Rgba(56, 204, 185) : kColAccent);
        } else {
            brush->SetColor(isHovered(idx) ? Rgba(255, 255, 255, 0.16f) : kColField);
        }
        target->FillRoundedRectangle(D2D1::RoundedRect(r, 5.0f, 5.0f), brush.Get());
        brush->SetColor(accentFill ? Rgba(12, 16, 18) : kColText);
        target->DrawText(label, static_cast<UINT32>(wcslen(label)), fmtBodyCenter_.Get(), r, brush.Get());
    };

    auto drawTextBox = [&](D2D1_RECT_F r, const std::string& value, const wchar_t* placeholder,
                           ActiveTextField fieldId, HitAction act) {
        const int idx = addHit(r, act, static_cast<int>(fieldId), {}, true);
        const bool focused = (uiState.focusedField == fieldId);
        brush->SetColor(kColField);
        target->FillRoundedRectangle(D2D1::RoundedRect(r, 5.0f, 5.0f), brush.Get());
        brush->SetColor(focused ? kColAccent : (isHovered(idx) ? Rgba(255, 255, 255, 0.2f) : kColLine));
        target->DrawRoundedRectangle(D2D1::RoundedRect(r, 5.0f, 5.0f), brush.Get(), focused ? 1.2f : 0.7f);

        const D2D1_RECT_F txR{r.left + 10.0f, r.top, r.right - 10.0f, r.bottom};
        if (focused && uiState.selectAll && !value.empty()) {
            brush->SetColor(Rgba(45, 184, 166, 0.28f));
            target->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(r.left + 6.0f, r.top + 4.0f, r.right - 6.0f, r.bottom - 4.0f), 3.0f, 3.0f),
                brush.Get());
        }

        if (value.empty() && !focused) {
            brush->SetColor(kColFaint);
            target->DrawText(placeholder, static_cast<UINT32>(wcslen(placeholder)), fmtDim_.Get(), txR, brush.Get());
        } else {
            const std::wstring wVal = Utf8ToUtf16(value);
            brush->SetColor(kColText);
            target->DrawText(wVal.c_str(), static_cast<UINT32>(wVal.size()), fmtBody_.Get(), txR, brush.Get());
            if (focused && uiState.caretVisible) {
                const size_t safePos = std::min(uiState.caretPos, wVal.size());
                ComPtr<IDWriteTextLayout> layout;
                if (SUCCEEDED(ctx.dwriteFactory()->CreateTextLayout(
                        wVal.c_str(), static_cast<UINT32>(wVal.size()), fmtBody_.Get(),
                        txR.right - txR.left, txR.bottom - txR.top, &layout))) {
                    DWRITE_HIT_TEST_METRICS htm{};
                    float cx = 0.0f, cy = 0.0f;
                    layout->HitTestTextPosition(static_cast<UINT32>(safePos), FALSE, &cx, &cy, &htm);
                    brush->SetColor(kColAccent);
                    target->DrawLine(D2D1::Point2F(txR.left + cx, r.top + 6.0f),
                                     D2D1::Point2F(txR.left + cx, r.bottom - 6.0f), brush.Get(), 1.5f);
                }
            }
        }
    };

    auto drawSegmented = [&](float rightX, float topY,
                             const std::vector<std::pair<const wchar_t*, int>>& items,
                             int activeVal, HitAction act, float itemW = 68.0f) {
        const float totalW = itemW * static_cast<float>(items.size()) + 4.0f;
        const D2D1_RECT_F bar{rightX - totalW, topY, rightX, topY + 26.0f};
        brush->SetColor(kColField);
        target->FillRoundedRectangle(D2D1::RoundedRect(bar, 6.0f, 6.0f), brush.Get());
        for (size_t i = 0; i < items.size(); ++i) {
            const D2D1_RECT_F segR{bar.left + 2.0f + static_cast<float>(i) * itemW, bar.top + 2.0f,
                                   bar.left + 2.0f + static_cast<float>(i + 1) * itemW, bar.bottom - 2.0f};
            const int idx = addHit(segR, act, items[i].second, {}, true);
            const bool on = (items[i].second == activeVal);
            if (on) {
                brush->SetColor(kColSegOn);
                target->FillRoundedRectangle(D2D1::RoundedRect(segR, 4.0f, 4.0f), brush.Get());
            } else if (isHovered(idx)) {
                brush->SetColor(kColHov);
                target->FillRoundedRectangle(D2D1::RoundedRect(segR, 4.0f, 4.0f), brush.Get());
            }
            brush->SetColor(on ? kColText : kColDim);
            target->DrawText(items[i].first, static_cast<UINT32>(wcslen(items[i].first)),
                             fmtBodyCenter_.Get(), segR, brush.Get());
        }
    };

    ComPtr<ID2D1Factory> baseFactory;
    target->GetFactory(&baseFactory);

    auto drawWidgetListIcon = [&](D2D1_RECT_F icoBox, const WidgetConfig& w, float radius) {
        bool drewPoster = false;
        if (!w.posterPath.empty() && baseFactory) {
            if (auto wicSrc = ctx.LoadCachedWicImage(w.posterPath, 96)) {
                ComPtr<ID2D1Bitmap> d2dBmp;
                if (SUCCEEDED(target->CreateBitmapFromWicBitmap(wicSrc.Get(), nullptr, &d2dBmp))) {
                    const auto bmpSz = d2dBmp->GetSize();
                    ComPtr<ID2D1RoundedRectangleGeometry> clipGeo;
                    if (bmpSz.width > 0.0f && bmpSz.height > 0.0f &&
                        SUCCEEDED(baseFactory->CreateRoundedRectangleGeometry(
                            D2D1::RoundedRect(icoBox, radius, radius), &clipGeo))) {
                        target->PushLayer(D2D1::LayerParameters(icoBox, clipGeo.Get()), nullptr);
                        brush->SetColor(Rgba(18, 20, 26));
                        target->FillRectangle(icoBox, brush.Get());
                        const float boxW = icoBox.right - icoBox.left;
                        const float boxH = icoBox.bottom - icoBox.top;
                        const float sc = std::max(boxW / bmpSz.width, boxH / bmpSz.height);
                        const float drawW = bmpSz.width * sc;
                        const float drawH = bmpSz.height * sc;
                        const float drawX = icoBox.left + (boxW - drawW) * 0.5f;
                        const float drawY = icoBox.top + (boxH - drawH) * 0.38f;
                        target->DrawBitmap(
                            d2dBmp.Get(),
                            D2D1::RectF(drawX, drawY, drawX + drawW, drawY + drawH),
                            1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                        target->PopLayer();
                        drewPoster = true;
                    }
                }
            }
        }

        if (!drewPoster) {
            brush->SetColor(BadgeColorForKind(w.kind));
            target->FillRoundedRectangle(D2D1::RoundedRect(icoBox, radius, radius), brush.Get());
            DrawKindBadgeIcon(target, brush.Get(), w.kind, icoBox);
        }

        brush->SetColor(Rgba(255, 255, 255, drewPoster ? 0.24f : 0.16f));
        target->DrawRoundedRectangle(D2D1::RoundedRect(icoBox, radius, radius), brush.Get(), 0.9f);
    };

    auto drawDropdownTrigger = [&](D2D1_RECT_F r, const WidgetConfig* chosen, bool open, HitAction toggleAct) {
        const int idx = addHit(r, toggleAct, 0, {}, true);
        brush->SetColor(open ? Rgba(255, 255, 255, 0.14f) : (isHovered(idx) ? Rgba(255, 255, 255, 0.13f) : kColField));
        target->FillRoundedRectangle(D2D1::RoundedRect(r, 6.0f, 6.0f), brush.Get());
        brush->SetColor(open ? kColAccent : kColLine);
        target->DrawRoundedRectangle(D2D1::RoundedRect(r, 6.0f, 6.0f), brush.Get(), open ? 1.2f : 0.8f);

        if (chosen) {
            const float cy = (r.top + r.bottom) * 0.5f;
            drawWidgetListIcon(D2D1::RectF(r.left + 8.0f, cy - 10.0f, r.left + 28.0f, cy + 10.0f), *chosen, 5.0f);

            const std::wstring label = Utf8ToUtf16(chosen->title) + L"  ·  " + KindDisplayName(chosen->kind);
            brush->SetColor(kColText);
            target->DrawText(label.c_str(), static_cast<UINT32>(label.size()), fmtBody_.Get(),
                             D2D1::RectF(r.left + 36.0f, r.top, r.right - 28.0f, r.bottom), brush.Get());
        } else {
            const wchar_t* ph = appCfg.widgets.empty() ? L"No widgets created yet" : L"Choose a widget...";
            brush->SetColor(kColDim);
            target->DrawText(ph, static_cast<UINT32>(wcslen(ph)), fmtBody_.Get(),
                             D2D1::RectF(r.left + 12.0f, r.top, r.right - 28.0f, r.bottom), brush.Get());
        }

        // Chevron arrow
        const float cx = r.right - 16.0f;
        const float cy = (r.top + r.bottom) * 0.5f;
        brush->SetColor(kColDim);
        if (open) {
            target->DrawLine(D2D1::Point2F(cx - 4.0f, cy + 2.0f), D2D1::Point2F(cx, cy - 2.0f), brush.Get(), 1.5f);
            target->DrawLine(D2D1::Point2F(cx, cy - 2.0f), D2D1::Point2F(cx + 4.0f, cy + 2.0f), brush.Get(), 1.5f);
        } else {
            target->DrawLine(D2D1::Point2F(cx - 4.0f, cy - 2.0f), D2D1::Point2F(cx, cy + 2.0f), brush.Get(), 1.5f);
            target->DrawLine(D2D1::Point2F(cx, cy + 2.0f), D2D1::Point2F(cx + 4.0f, cy - 2.0f), brush.Get(), 1.5f);
        }
    };

    auto drawHsvPickerPanel = [&](float topY, uint32_t activeRgb) {
        drawRowDivider(topY);
        const float cpx = cLeft + 16.0f;
        const float cpy = topY + 12.0f;
        const float svW = 240.0f;
        const float svH = 116.0f;
        const D2D1_RECT_F svR{cpx, cpy, cpx + svW, cpy + svH};
        addHit(svR, HitAction::HsvSatValDrag, 0, {}, true);

        brush->SetColor(HsvToColor(uiState.hsvHue, 1.0f, 1.0f));
        target->FillRoundedRectangle(D2D1::RoundedRect(svR, 5.0f, 5.0f), brush.Get());
        {
            ComPtr<ID2D1GradientStopCollection> stW;
            D2D1_GRADIENT_STOP gW[2]{{0.0f, Rgba(255, 255, 255, 1.0f)}, {1.0f, Rgba(255, 255, 255, 0.0f)}};
            if (SUCCEEDED(target->CreateGradientStopCollection(gW, 2, &stW))) {
                ComPtr<ID2D1LinearGradientBrush> lgW;
                if (SUCCEEDED(target->CreateLinearGradientBrush(
                        D2D1::LinearGradientBrushProperties(D2D1::Point2F(svR.left, 0), D2D1::Point2F(svR.right, 0)),
                        stW.Get(), &lgW))) {
                    target->FillRoundedRectangle(D2D1::RoundedRect(svR, 5.0f, 5.0f), lgW.Get());
                }
            }
            ComPtr<ID2D1GradientStopCollection> stB;
            D2D1_GRADIENT_STOP gB[2]{{0.0f, Rgba(0, 0, 0, 0.0f)}, {1.0f, Rgba(0, 0, 0, 1.0f)}};
            if (SUCCEEDED(target->CreateGradientStopCollection(gB, 2, &stB))) {
                ComPtr<ID2D1LinearGradientBrush> lgB;
                if (SUCCEEDED(target->CreateLinearGradientBrush(
                        D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, svR.top), D2D1::Point2F(0, svR.bottom)),
                        stB.Get(), &lgB))) {
                    target->FillRoundedRectangle(D2D1::RoundedRect(svR, 5.0f, 5.0f), lgB.Get());
                }
            }
        }
        brush->SetColor(kColLine);
        target->DrawRoundedRectangle(D2D1::RoundedRect(svR, 5.0f, 5.0f), brush.Get(), 0.9f);

        const float rx = svR.left + uiState.hsvSat * svW;
        const float ry = svR.top + (1.0f - uiState.hsvVal) * svH;
        brush->SetColor(Rgba(255, 255, 255));
        target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(rx, ry), 5.5f, 5.5f), brush.Get(), 1.8f);

        const D2D1_RECT_F hueR{svR.right + 16.0f, cpy, svR.right + 40.0f, cpy + svH};
        addHit(hueR, HitAction::HsvHueDrag, 0, {}, true);
        {
            ComPtr<ID2D1GradientStopCollection> stH;
            D2D1_GRADIENT_STOP gH[7]{
                {0.00f, Rgba(255, 0, 0)}, {0.17f, Rgba(255, 255, 0)}, {0.33f, Rgba(0, 255, 0)},
                {0.50f, Rgba(0, 255, 255)}, {0.67f, Rgba(0, 0, 255)}, {0.83f, Rgba(255, 0, 255)}, {1.00f, Rgba(255, 0, 0)}
            };
            if (SUCCEEDED(target->CreateGradientStopCollection(gH, 7, &stH))) {
                ComPtr<ID2D1LinearGradientBrush> lgH;
                if (SUCCEEDED(target->CreateLinearGradientBrush(
                        D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, hueR.top), D2D1::Point2F(0, hueR.bottom)),
                        stH.Get(), &lgH))) {
                    target->FillRoundedRectangle(D2D1::RoundedRect(hueR, 5.0f, 5.0f), lgH.Get());
                }
            }
        }
        const float hueKnobY = hueR.top + (std::clamp(uiState.hsvHue, 0.0f, 360.0f) / 360.0f) * svH;
        brush->SetColor(kColText);
        target->DrawRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(hueR.left - 2.0f, hueKnobY - 3.0f, hueR.right + 2.0f, hueKnobY + 3.0f), 2.5f, 2.5f),
            brush.Get(), 1.8f);

        char hexTxt[16]{};
        std::snprintf(hexTxt, sizeof(hexTxt), "#%06X", static_cast<unsigned>(activeRgb & 0xFFFFFFu));
        const std::wstring hexW = Utf8ToUtf16(hexTxt);
        const float infoX = hueR.right + 24.0f;
        brush->SetColor(ToD2DColor(BuildCustomPalette(activeRgb).swatchPreview));
        target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(infoX + 20.0f, cpy + 24.0f), 18.0f, 18.0f), brush.Get());
        brush->SetColor(kColWinBorder);
        target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(infoX + 20.0f, cpy + 24.0f), 18.0f, 18.0f), brush.Get(), 1.0f);
        brush->SetColor(kColText);
        target->DrawText(hexW.c_str(), static_cast<UINT32>(hexW.size()), fmtBody_.Get(),
                         D2D1::RectF(infoX, cpy + 52.0f, cRight - 14.0f, cpy + 76.0f), brush.Get());
        brush->SetColor(kColFaint);
        target->DrawText(L"Drag to update live", 19, fmtDim_.Get(),
                         D2D1::RectF(infoX, cpy + 76.0f, cRight - 14.0f, cpy + 98.0f), brush.Get());
    };

    auto drawClockStyleGrid = [&](const DesktopClockConfig& clk) {
        sectionLabel(L"Clock Style");
        beginGroupCard(94.0f);
        struct ClockCardDef { ClockStyle st; const wchar_t* title; };
        constexpr std::array<ClockCardDef, 5> kClkCards{{
            {ClockStyle::FlipClock,    L"Flip Clock"},
            {ClockStyle::AnalogDial,   L"Analog"},
            {ClockStyle::StackedBento, L"Stacked Bold"},
            {ClockStyle::ChronoRing,   L"Chrono Ring"},
            {ClockStyle::CouponClock,  L"Coupon"},
        }};
        const float innerW = (cRight - cLeft) - 28.0f;
        const float gap = 8.0f;
        const float tileW = (innerW - gap * 4.0f) / 5.0f;
        for (size_t i = 0; i < kClkCards.size(); ++i) {
            const float tx = cLeft + 14.0f + static_cast<float>(i) * (tileW + gap);
            const D2D1_RECT_F tr{tx, y + 10.0f, tx + tileW, y + 84.0f};
            const int idx = addHit(tr, HitAction::SelectClockStyle, static_cast<int>(kClkCards[i].st), {}, true);
            const bool on = (clk.style == kClkCards[i].st);
            brush->SetColor(on ? kColCard : (isHovered(idx) ? kColHov : kColField));
            target->FillRoundedRectangle(D2D1::RoundedRect(tr, 8.0f, 8.0f), brush.Get());
            brush->SetColor(on ? kColAccent : kColLine);
            target->DrawRoundedRectangle(D2D1::RoundedRect(tr, 8.0f, 8.0f), brush.Get(), on ? 1.8f : 0.7f);

            const float mx = (tr.left + tr.right) * 0.5f;
            const float my = tr.top + 26.0f;
            if (kClkCards[i].st == ClockStyle::FlipClock) {
                brush->SetColor(Rgba(232, 236, 244, 0.92f));
                target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx - 19.0f, my - 11.0f, mx - 2.0f, my + 11.0f), 3.0f, 3.0f), brush.Get());
                target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx + 2.0f, my - 11.0f, mx + 19.0f, my + 11.0f), 3.0f, 3.0f), brush.Get());
                brush->SetColor(Rgba(24, 28, 38, 0.65f));
                target->DrawLine(D2D1::Point2F(mx - 19.0f, my), D2D1::Point2F(mx - 2.0f, my), brush.Get(), 1.1f);
                target->DrawLine(D2D1::Point2F(mx + 2.0f, my), D2D1::Point2F(mx + 19.0f, my), brush.Get(), 1.1f);
            } else if (kClkCards[i].st == ClockStyle::AnalogDial) {
                brush->SetColor(Rgba(235, 239, 246, 0.92f));
                target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx - 14.0f, my - 14.0f, mx + 14.0f, my + 14.0f), 6.0f, 6.0f), brush.Get());
                brush->SetColor(Rgba(28, 35, 48, 0.85f));
                target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(mx, my), 9.5f, 9.5f), brush.Get(), 1.1f);
                target->DrawLine(D2D1::Point2F(mx, my), D2D1::Point2F(mx, my - 6.0f), brush.Get(), 1.5f);
                target->DrawLine(D2D1::Point2F(mx, my), D2D1::Point2F(mx + 5.0f, my + 2.0f), brush.Get(), 1.3f);
            } else if (kClkCards[i].st == ClockStyle::StackedBento) {
                brush->SetColor(Rgba(24, 28, 38));
                target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx - 14.0f, my - 14.0f, mx + 14.0f, my + 14.0f), 5.0f, 5.0f), brush.Get());
                brush->SetColor(Rgba(245, 247, 250, 0.90f));
                target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx - 9.0f, my - 9.0f, mx + 1.0f, my - 1.0f), 2.0f, 2.0f), brush.Get());
                brush->SetColor(Rgba(45, 212, 191));
                target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx - 1.0f, my + 1.0f, mx + 9.0f, my + 9.0f), 2.0f, 2.0f), brush.Get());
            } else if (kClkCards[i].st == ClockStyle::ChronoRing) {
                brush->SetColor(Rgba(24, 28, 38));
                target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx - 14.0f, my - 14.0f, mx + 14.0f, my + 14.0f), 6.0f, 6.0f), brush.Get());
                brush->SetColor(Rgba(56, 189, 248));
                target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(mx, my), 9.0f, 9.0f), brush.Get(), 2.2f);
                brush->SetColor(Rgba(45, 212, 191));
                target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(mx, my), 5.0f, 5.0f), brush.Get(), 1.4f);
            } else {
                brush->SetColor(Rgba(26, 28, 34));
                target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx - 15.0f, my - 13.0f, mx + 15.0f, my + 13.0f), 4.0f, 4.0f), brush.Get());
                brush->SetColor(Rgba(255, 210, 102));
                target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx - 15.0f, my - 13.0f, mx + 15.0f, my - 5.0f), 3.0f, 3.0f), brush.Get());
                brush->SetColor(Rgba(240, 244, 250, 0.85f));
                target->DrawLine(D2D1::Point2F(mx - 8.0f, my + 4.0f), D2D1::Point2F(mx + 8.0f, my + 4.0f), brush.Get(), 2.4f);
            }

            brush->SetColor(on ? kColText : kColDim);
            target->DrawText(kClkCards[i].title, static_cast<UINT32>(wcslen(kClkCards[i].title)), fmtSmallBold_.Get(),
                             D2D1::RectF(tr.left + 2.0f, tr.bottom - 22.0f, tr.right - 2.0f, tr.bottom - 4.0f), brush.Get());
        }
        y += 104.0f;
    };

    auto drawClockWallpaperGrid = [&](const DesktopClockConfig& clk) {
        sectionLabel(L"Wallpaper & Backdrop");
        beginGroupCard(136.0f);
        struct WpCardDef { int id; const wchar_t* title; D2D1_COLOR_F c0; D2D1_COLOR_F c1; };
        constexpr std::array<WpCardDef, 5> kWpCards{{
            {0, L"Solid Color",   Rgba(235, 238, 244), Rgba(205, 212, 224)},
            {1, L"Midnight Wave", Rgba(16, 84, 186),   Rgba(148, 22, 114)},
            {2, L"Ocean Mesh",    Rgba(12, 36, 78),    Rgba(22, 152, 148)},
            {3, L"Sunset Silk",   Rgba(44, 24, 62),    Rgba(214, 92, 64)},
            {4, L"Carbon Metal",  Rgba(40, 44, 52),    Rgba(18, 20, 26)},
        }};
        const bool hasCustomImg = !clk.wallpaperPath.empty();
        const float innerW = (cRight - cLeft) - 28.0f;
        const float gap = 8.0f;
        const float tileW = (innerW - gap * 4.0f) / 5.0f;
        for (size_t i = 0; i < kWpCards.size(); ++i) {
            const float tx = cLeft + 14.0f + static_cast<float>(i) * (tileW + gap);
            const D2D1_RECT_F tr{tx, y + 10.0f, tx + tileW, y + 76.0f};
            const int idx = addHit(tr, HitAction::SelectClockWallpaper, kWpCards[i].id, {}, true);
            const bool on = (!hasCustomImg && clk.wallpaperPreset == kWpCards[i].id);
            brush->SetColor(on ? kColCard : (isHovered(idx) ? kColHov : kColField));
            target->FillRoundedRectangle(D2D1::RoundedRect(tr, 8.0f, 8.0f), brush.Get());
            brush->SetColor(on ? kColAccent : kColLine);
            target->DrawRoundedRectangle(D2D1::RoundedRect(tr, 8.0f, 8.0f), brush.Get(), on ? 1.8f : 0.7f);

            const D2D1_RECT_F sw{tx + 12.0f, y + 17.0f, tx + tileW - 12.0f, y + 48.0f};
            if (kWpCards[i].id == 0) {
                brush->SetColor(ToD2DColor(BuildCustomPalette(clk.bgRgb).swatchPreview));
                target->FillRoundedRectangle(D2D1::RoundedRect(sw, 6.0f, 6.0f), brush.Get());
            } else {
                ComPtr<ID2D1GradientStopCollection> stW;
                D2D1_GRADIENT_STOP gW[2]{{0.0f, kWpCards[i].c0}, {1.0f, kWpCards[i].c1}};
                if (SUCCEEDED(target->CreateGradientStopCollection(gW, 2, &stW))) {
                    ComPtr<ID2D1LinearGradientBrush> lgW;
                    if (SUCCEEDED(target->CreateLinearGradientBrush(
                            D2D1::LinearGradientBrushProperties(D2D1::Point2F(sw.left, sw.top),
                                                                D2D1::Point2F(sw.right, sw.bottom)),
                            stW.Get(), &lgW))) {
                        target->FillRoundedRectangle(D2D1::RoundedRect(sw, 6.0f, 6.0f), lgW.Get());
                    }
                }
                if (kWpCards[i].id == 4) {
                    brush->SetColor(Rgba(255, 255, 255, 0.08f));
                    for (float ly = sw.top + 6.0f; ly < sw.bottom - 4.0f; ly += 5.0f) {
                        target->DrawLine(D2D1::Point2F(sw.left + 4.0f, ly),
                                         D2D1::Point2F(sw.right - 4.0f, ly), brush.Get(), 0.8f);
                    }
                }
            }
            brush->SetColor(Rgba(255, 255, 255, 0.18f));
            target->DrawRoundedRectangle(D2D1::RoundedRect(sw, 6.0f, 6.0f), brush.Get(), 0.8f);

            brush->SetColor(on ? kColText : kColDim);
            target->DrawText(kWpCards[i].title, static_cast<UINT32>(wcslen(kWpCards[i].title)), fmtSmallBold_.Get(),
                             D2D1::RectF(tr.left + 2.0f, tr.bottom - 22.0f, tr.right - 2.0f, tr.bottom - 4.0f), brush.Get());
        }
        y += 86.0f;

        drawRowDivider(y);
        brush->SetColor(kColText);
        target->DrawText(L"Custom Image", 12, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cLeft + 140.0f, y + 50.0f), brush.Get());
        brush->SetColor(hasCustomImg ? kColAccent : kColFaint);
        const wchar_t* wpStatus = hasCustomImg ? L"Wallpaper active (BG color hidden)" : L"Optional PNG/JPG backdrop";
        target->DrawText(wpStatus, static_cast<UINT32>(wcslen(wpStatus)), fmtDim_.Get(),
                         D2D1::RectF(cLeft + 132.0f, y, cRight - (hasCustomImg ? 204.0f : 134.0f), y + 50.0f), brush.Get());
        if (hasCustomImg) {
            drawButton(D2D1::RectF(cRight - 196.0f, y + 11.0f, cRight - 90.0f, y + 39.0f),
                       L"Change...", HitAction::BrowseClockWallpaper);
            drawButton(D2D1::RectF(cRight - 82.0f, y + 11.0f, cRight - 14.0f, y + 39.0f),
                       L"Remove", HitAction::ClearClockWallpaper);
        } else {
            drawButton(D2D1::RectF(cRight - 128.0f, y + 11.0f, cRight - 14.0f, y + 39.0f),
                       L"Browse Image...", HitAction::BrowseClockWallpaper);
        }
        y += 60.0f;
    };

    auto drawHexSwatchRow = [&](const wchar_t* title, uint32_t currentRgb,
                                std::initializer_list<uint32_t> presetsRgb,
                                HitAction pickAct, HitAction pickerToggleAct, int targetId) {
        brush->SetColor(kColText);
        target->DrawText(title, static_cast<UINT32>(wcslen(title)), fmtBody_.Get(),
                         D2D1::RectF(cLeft + 14.0f, y + 6.0f, cRight - 140.0f, y + 32.0f), brush.Get());
        const bool isPickerOnThis = (uiState.colorPickerOpen && uiState.hsvEditTarget == targetId);
        drawButton(D2D1::RectF(cRight - 134.0f, y + 8.0f, cRight - 14.0f, y + 34.0f),
                   isPickerOnThis ? L"Close Picker" : L"Custom Picker", pickerToggleAct);

        const float swStartX = cLeft + 16.0f;
        const float swY = y + 43.0f;
        const float swSize = 30.0f;
        const float swGap = 10.0f;
        size_t i = 0;
        bool matchedPreset = false;
        for (uint32_t rgb : presetsRgb) {
            const float sx = swStartX + static_cast<float>(i) * (swSize + swGap);
            const D2D1_RECT_F hitR{sx, swY, sx + swSize, swY + swSize};
            const int idx = addHit(hitR, pickAct, static_cast<int>(rgb), {}, true);
            const bool active = ((currentRgb & 0xFFFFFFu) == (rgb & 0xFFFFFFu));
            if (active) matchedPreset = true;
            const D2D1_ELLIPSE el = D2D1::Ellipse(D2D1::Point2F(sx + swSize * 0.5f, swY + swSize * 0.5f),
                                                  swSize * 0.44f, swSize * 0.44f);
            brush->SetColor(ToD2DColor(BuildCustomPalette(rgb).swatchPreview));
            target->FillEllipse(el, brush.Get());
            if (active) {
                brush->SetColor(kColAccent);
                target->DrawEllipse(D2D1::Ellipse(el.point, swSize * 0.50f, swSize * 0.50f), brush.Get(), 2.0f);
            } else if (isHovered(idx)) {
                brush->SetColor(kColText);
                target->DrawEllipse(D2D1::Ellipse(el.point, swSize * 0.48f, swSize * 0.48f), brush.Get(), 1.2f);
            } else {
                brush->SetColor(Rgba(255, 255, 255, 0.24f));
                target->DrawEllipse(el, brush.Get(), 0.9f);
            }
            ++i;
        }
        const float sx = swStartX + static_cast<float>(i) * (swSize + swGap);
        const D2D1_RECT_F hitR{sx, swY, sx + swSize, swY + swSize};
        const int idx = addHit(hitR, pickerToggleAct, 0, {}, true);
        const auto curPal = BuildCustomPalette(currentRgb);
        const D2D1_ELLIPSE el = D2D1::Ellipse(D2D1::Point2F(sx + swSize * 0.5f, swY + swSize * 0.5f),
                                              swSize * 0.44f, swSize * 0.44f);
        brush->SetColor(ToD2DColor(curPal.swatchPreview));
        target->FillEllipse(el, brush.Get());
        if (!matchedPreset || isPickerOnThis) {
            brush->SetColor(kColAccent);
            target->DrawEllipse(D2D1::Ellipse(el.point, swSize * 0.50f, swSize * 0.50f), brush.Get(), 2.0f);
        } else if (isHovered(idx)) {
            brush->SetColor(kColText);
            target->DrawEllipse(D2D1::Ellipse(el.point, swSize * 0.48f, swSize * 0.48f), brush.Get(), 1.2f);
        } else {
            brush->SetColor(Rgba(255, 255, 255, 0.35f));
            target->DrawEllipse(el, brush.Get(), 1.0f);
        }
        brush->SetColor(curPal.isLight ? Rgba(18, 18, 22) : kColText);
        target->DrawText(L"+", 1, fmtSmallBold_.Get(), hitR, brush.Get());
        y += 92.0f;
    };

    auto drawSliderRow = [&](const wchar_t* label, float normVal, int pctValue, HitAction sliderAct, float rowH) {
        brush->SetColor(kColText);
        target->DrawText(label, static_cast<UINT32>(wcslen(label)), fmtBody_.Get(),
                         D2D1::RectF(cLeft + 14.0f, y, cRight - 220.0f, y + rowH), brush.Get());
        const D2D1_RECT_F slR{cRight - 210.0f, y + 10.0f, cRight - 58.0f, y + 34.0f};
        addHit(slR, sliderAct, 0, {}, true);
        const float cy = y + 22.0f;
        brush->SetColor(kColTrack);
        target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(slR.left, cy - 2.0f, slR.right, cy + 2.0f), 2.0f, 2.0f), brush.Get());
        const float clamped = std::clamp(normVal, 0.0f, 1.0f);
        const float fillX = slR.left + clamped * (slR.right - slR.left);
        brush->SetColor(kColAccent);
        target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(slR.left, cy - 2.0f, fillX, cy + 2.0f), 2.0f, 2.0f), brush.Get());
        brush->SetColor(kColText);
        target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(fillX, cy), 6.5f, 6.5f), brush.Get());

        char buf[16]{};
        std::snprintf(buf, sizeof(buf), "%d%%", pctValue);
        const std::wstring pctW = Utf8ToUtf16(buf);
        brush->SetColor(kColDim);
        target->DrawText(pctW.c_str(), static_cast<UINT32>(pctW.size()), fmtDimRight_.Get(),
                         D2D1::RectF(cRight - 54.0f, y, cRight - 14.0f, y + rowH), brush.Get());
        y += rowH;
    };

    const auto today = GetLocalToday();

    // =========================================================================
    // PAGE CONTENT BY SECTION
    // =========================================================================
    if (uiState.section == SettingsSection::Widgets) {
        if (!uiState.editingWidget || !editorWidget) {
            uiState.editingWidget = false;

            // 1. Clean 3x2 Squircle Gallery Cards to Create Any Widget Type
            sectionLabel(L"Create Widget");
            const float galleryGap = 10.0f;
            const float galleryW = ((cRight - cLeft) - galleryGap * 2.0f) / 3.0f;
            const float galleryH = 88.0f;
            for (size_t i = 0; i < kGalleryCards.size(); ++i) {
                const auto& gc = kGalleryCards[i];
                const size_t col = i % 3;
                const size_t row = i / 3;
                const float gx = cLeft + static_cast<float>(col) * (galleryW + galleryGap);
                const float gy = y + static_cast<float>(row) * (galleryH + galleryGap);
                const D2D1_RECT_F gr{gx, gy, gx + galleryW, gy + galleryH};
                const int idx = addHit(gr, HitAction::CreateWidgetOfKind, static_cast<int>(gc.kind), {}, true);
                const bool singleAdded = (gc.kind == WidgetKind::CpuMonitor || gc.kind == WidgetKind::RamMonitor) &&
                    std::any_of(appCfg.widgets.begin(), appCfg.widgets.end(), [&](const auto& w) { return w.kind == gc.kind; });

                const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(gr, 12.0f, 12.0f);
                brush->SetColor(isHovered(idx) ? Rgba(255, 255, 255, 0.13f) : kColCard);
                target->FillRoundedRectangle(rr, brush.Get());
                brush->SetColor(isHovered(idx) ? Rgba(255, 255, 255, 0.24f) : kColLine);
                target->DrawRoundedRectangle(rr, brush.Get(), 0.9f);

                const float cx = (gr.left + gr.right) * 0.5f;
                const D2D1_RECT_F icoBox{cx - 17.0f, gr.top + 11.0f, cx + 17.0f, gr.top + 45.0f};
                brush->SetColor(gc.badgeCol);
                target->FillRoundedRectangle(D2D1::RoundedRect(icoBox, 9.5f, 9.5f), brush.Get());
                DrawKindBadgeIcon(target, brush.Get(), gc.kind, icoBox);

                brush->SetColor(kColText);
                target->DrawText(gc.title, static_cast<UINT32>(wcslen(gc.title)), fmtBodyCenter_.Get(),
                                 D2D1::RectF(gr.left + 4.0f, gr.top + 48.0f, gr.right - 4.0f, gr.top + 66.0f), brush.Get());
                const wchar_t* subLbl = singleAdded ? L"Added · Open" : gc.subtitle;
                brush->SetColor(singleAdded ? kColAccent : kColFaint);
                target->DrawText(subLbl, static_cast<UINT32>(wcslen(subLbl)), fmtSmallBold_.Get(),
                                 D2D1::RectF(gr.left + 4.0f, gr.top + 66.0f, gr.right - 4.0f, gr.top + 81.0f), brush.Get());
            }
            const size_t galleryRows = (kGalleryCards.size() + 2) / 3;
            y += galleryH * static_cast<float>(galleryRows) + galleryGap * static_cast<float>(galleryRows - 1) + 14.0f;

            // 2. User's Created Widgets List (all removable!)
            sectionLabel(L"Your Widgets");
            if (appCfg.widgets.empty()) {
                beginGroupCard(62.0f);
                brush->SetColor(kColFaint);
                target->DrawText(L"No widgets pinned yet · Click any card above to create one",
                                 56, fmtBodyCenter_.Get(),
                                 D2D1::RectF(cLeft + 14.0f, y, cRight - 14.0f, y + 62.0f), brush.Get());
                y += 72.0f;
            } else {
                const float rowH = 50.0f;
                beginGroupCard(static_cast<float>(appCfg.widgets.size()) * rowH);
                for (size_t i = 0; i < appCfg.widgets.size(); ++i) {
                    const auto& w = appCfg.widgets[i];
                    if (i > 0) drawRowDivider(y);

                    const D2D1_RECT_F rowR{cLeft, y, cRight - 148.0f, y + rowH};
                    const int rowIdx = addHit(rowR, HitAction::SelectWidget, static_cast<int>(i), w.id, true);
                    if (isHovered(rowIdx)) {
                        brush->SetColor(kColHov);
                        target->FillRoundedRectangle(
                            D2D1::RoundedRect(D2D1::RectF(cLeft + 3.0f, y + 2.0f, cRight - 3.0f, y + rowH - 2.0f), 4.0f, 4.0f),
                            brush.Get());
                    }

                    drawWidgetListIcon(D2D1::RectF(cLeft + 12.0f, y + 9.0f, cLeft + 44.0f, y + 41.0f), w, 7.0f);

                    std::string sub;
                    if (w.kind == WidgetKind::Countdown) {
                        const auto st = CalculateCountdown(w.targetDate, today, w.cycle);
                        sub = st.formattedDateBadge + " · " +
                              (w.cycle == CycleMode::Yearly ? "Yearly" : "One-time") + " · " +
                              (st.isToday ? "TODAY" : std::to_string(std::abs(st.daysLeft)) + "d");
                    } else if (w.kind == WidgetKind::CpuMonitor) {
                        char buf[64]{};
                        std::snprintf(buf, sizeof(buf), "CPU Monitor · %d%% Load · %d Cores",
                                      static_cast<int>(std::round(telemetry.cpuPercent)), telemetry.cpuCores);
                        sub = buf;
                    } else if (w.kind == WidgetKind::RamMonitor) {
                        char buf[64]{};
                        std::snprintf(buf, sizeof(buf), "RAM Monitor · %.1f / %.0f GB",
                                      telemetry.ramUsedGb, telemetry.ramTotalGb);
                        sub = buf;
                    } else if (w.kind == WidgetKind::DiskMonitor) {
                        const auto* d = telemetry.FindDisk(w.targetDrive);
                        char buf[64]{};
                        if (d) {
                            std::snprintf(buf, sizeof(buf), "Disk (%s) · %.0f GB free · %d%% used",
                                          d->rootPath.c_str(), d->freeGb, static_cast<int>(std::round(d->usedPercent)));
                        } else {
                            std::snprintf(buf, sizeof(buf), "Disk Drive · %s", w.targetDrive.c_str());
                        }
                        sub = buf;
                    } else if (w.kind == WidgetKind::BatteryMonitor) {
                        char buf[64]{};
                        if (telemetry.hasSystemBattery) {
                            std::snprintf(buf, sizeof(buf), "Laptop Battery · %d%%%s",
                                          telemetry.sysBatteryPercent, telemetry.sysCharging ? " (Charging)" : "");
                        } else {
                            std::snprintf(buf, sizeof(buf), "Laptop Battery · AC Power");
                        }
                        sub = buf;
                    } else {
                        char buf[64]{};
                        const int btCount = static_cast<int>(telemetry.bluetoothDevices.size());
                        if (!w.targetDevice.empty()) {
                            const auto* dev = telemetry.FindBluetoothDevice(w.targetDevice);
                            if (dev && dev->name == w.targetDevice) {
                                std::snprintf(buf, sizeof(buf), "Bluetooth · %s (%d%%)", dev->name.c_str(), dev->percent);
                            } else {
                                std::snprintf(buf, sizeof(buf), "Bluetooth · %s", w.targetDevice.c_str());
                            }
                        } else {
                            std::snprintf(buf, sizeof(buf), "Bluetooth · %d Device%s Connected",
                                          btCount, btCount == 1 ? "" : "s");
                        }
                        sub = buf;
                    }

                    const std::wstring titleW = Utf8ToUtf16(w.title);
                    const std::wstring subW = Utf8ToUtf16(sub);
                    brush->SetColor(kColText);
                    target->DrawText(titleW.c_str(), static_cast<UINT32>(titleW.size()), fmtBody_.Get(),
                                     D2D1::RectF(cLeft + 54.0f, y + 5.0f, cRight - 156.0f, y + 26.0f), brush.Get());
                    brush->SetColor(kColFaint);
                    target->DrawText(subW.c_str(), static_cast<UINT32>(subW.size()), fmtDim_.Get(),
                                     D2D1::RectF(cLeft + 54.0f, y + 24.0f, cRight - 156.0f, y + 43.0f), brush.Get());

                    drawButton(D2D1::RectF(cRight - 144.0f, y + 13.0f, cRight - 92.0f, y + 37.0f),
                               L"Edit", HitAction::EditWidget, static_cast<int>(i), w.id, false);
                    drawSwitch(cRight - 46.0f, y + rowH * 0.5f, w.visible, HitAction::ToggleWidgetVisible, static_cast<int>(i));
                    drawButton(D2D1::RectF(cRight - 36.0f, y + 13.0f, cRight - 10.0f, y + 37.0f),
                               L"×", HitAction::DeleteWidget, static_cast<int>(i), w.id, false);
                    y += rowH;
                }
                y += 12.0f;
            }
        } else {
            // -----------------------------------------------------------------
            // INLINE WIDGET EDITOR (tailored cleanly per WidgetKind!)
            // -----------------------------------------------------------------
            drawButton(D2D1::RectF(cLeft, y, cLeft + 146.0f, y + 28.0f),
                       L"← Back to Widgets", HitAction::ExitWidgetEditor);
            drawButton(D2D1::RectF(cRight - 144.0f, y, cRight, y + 28.0f),
                       L"Style & Color →", HitAction::GoToStyleForSelected, 0, editorWidget->id, true);
            const std::wstring edTitle = Utf8ToUtf16(editorWidget->title);
            brush->SetColor(kColText);
            target->DrawText(edTitle.c_str(), static_cast<UINT32>(edTitle.size()), fmtDimRight_.Get(),
                             D2D1::RectF(cLeft + 158.0f, y, cRight - 156.0f, y + 28.0f), brush.Get());
            y += 38.0f;

            if (editorWidget->kind == WidgetKind::Countdown) {
                sectionLabel(L"Online Movie / Show Lookup");
                const float resCount = static_cast<float>(std::min<size_t>(uiState.searchResults.size(), 4));
                const float searchCardH = 86.0f + (resCount > 0 ? (resCount * 42.0f + 8.0f) : 0.0f);
                beginGroupCard(searchCardH);

                drawTextBox(D2D1::RectF(cLeft + 14.0f, y + 12.0f, cRight - 126.0f, y + 42.0f),
                            uiState.searchQuery, L"Search movie or show...",
                            ActiveTextField::SearchQuery, HitAction::FocusTextField);
                drawButton(D2D1::RectF(cRight - 116.0f, y + 12.0f, cRight - 14.0f, y + 42.0f),
                           uiState.isSearching ? L"Searching..." : L"Find Poster",
                           HitAction::RunOnlineSearch, 0, {}, true);
                y += 54.0f;

                {
                    const D2D1_RECT_F chkRow{cLeft + 14.0f, y, cLeft + 220.0f, y + 26.0f};
                    const int chkIdx = addHit(chkRow, HitAction::ToggleUpcomingFilter, 0, {}, true);
                    const D2D1_RECT_F boxR{cLeft + 14.0f, y + 3.0f, cLeft + 30.0f, y + 19.0f};
                    brush->SetColor(uiState.upcomingOnly ? kColAccent : (isHovered(chkIdx) ? kColHov : kColField));
                    target->FillRoundedRectangle(D2D1::RoundedRect(boxR, 4.0f, 4.0f), brush.Get());
                    brush->SetColor(uiState.upcomingOnly ? kColAccent : kColLine);
                    target->DrawRoundedRectangle(D2D1::RoundedRect(boxR, 4.0f, 4.0f), brush.Get(), 1.0f);
                    if (uiState.upcomingOnly) {
                        brush->SetColor(Rgba(12, 16, 18));
                        target->DrawLine(D2D1::Point2F(boxR.left + 3.5f, boxR.top + 8.5f),
                                         D2D1::Point2F(boxR.left + 6.8f, boxR.top + 11.8f), brush.Get(), 1.8f);
                        target->DrawLine(D2D1::Point2F(boxR.left + 6.8f, boxR.top + 11.8f),
                                         D2D1::Point2F(boxR.right - 3.2f, boxR.top + 4.4f), brush.Get(), 1.8f);
                    }
                    brush->SetColor(uiState.upcomingOnly ? kColText : kColDim);
                    target->DrawText(L"Upcoming Movie Only", 19, fmtSmallBold_.Get(),
                                     D2D1::RectF(cLeft + 38.0f, y, cLeft + 220.0f, y + 22.0f), brush.Get());
                    brush->SetColor(kColFaint);
                    target->DrawText(L"Auto-picks upcoming date & poster", 33, fmtDimRight_.Get(),
                                     D2D1::RectF(cLeft + 220.0f, y, cRight - 14.0f, y + 22.0f), brush.Get());
                }
                y += 32.0f;

                for (size_t i = 0; i < uiState.searchResults.size() && i < 4; ++i) {
                    const auto& r = uiState.searchResults[i];
                    drawRowDivider(y);
                    const D2D1_RECT_F rr{cLeft + 8.0f, y + 4.0f, cRight - 8.0f, y + 38.0f};
                    const int idx = addHit(rr, HitAction::PickSearchResult, static_cast<int>(i), {}, true);
                    if (isHovered(idx)) {
                        brush->SetColor(kColHov);
                        target->FillRoundedRectangle(D2D1::RoundedRect(rr, 5.0f, 5.0f), brush.Get());
                    }
                    const std::string dateTag = (r.releaseDate.size() == 10) ? r.releaseDate : r.year;
                    const std::string line = r.title + (dateTag.empty() ? "" : " (" + dateTag + ")") + " · " + r.kind;
                    const std::wstring wLine = Utf8ToUtf16(line);
                    brush->SetColor(kColText);
                    target->DrawText(wLine.c_str(), static_cast<UINT32>(wLine.size()), fmtBody_.Get(),
                                     D2D1::RectF(cLeft + 16.0f, y, cRight - 110.0f, y + 42.0f), brush.Get());
                    brush->SetColor(kColAccent);
                    target->DrawText(L"Apply →", 7, fmtDimRight_.Get(),
                                     D2D1::RectF(cRight - 120.0f, y, cRight - 16.0f, y + 42.0f), brush.Get());
                    y += 42.0f;
                }
                if (resCount > 0) y += 8.0f;
                y += 10.0f;

                sectionLabel(L"Title & Poster");
                beginGroupCard(138.0f);
                brush->SetColor(kColText);
                target->DrawText(L"Title", 5, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cLeft + 140.0f, y + 44.0f), brush.Get());
                drawTextBox(D2D1::RectF(cLeft + 150.0f, y + 7.0f, cRight - 14.0f, y + 37.0f),
                            editorWidget->title, L"Event or Movie Title",
                            ActiveTextField::Title, HitAction::FocusTextField);
                y += 44.0f;

                drawRowDivider(y);
                brush->SetColor(kColText);
                target->DrawText(L"Subtitle (Optional)", 19, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cLeft + 145.0f, y + 44.0f), brush.Get());
                drawTextBox(D2D1::RectF(cLeft + 150.0f, y + 7.0f, cRight - 14.0f, y + 37.0f),
                            editorWidget->eyebrow, L"Optional tag (e.g. Birthday, Premiere)",
                            ActiveTextField::Eyebrow, HitAction::FocusTextField);
                y += 44.0f;

                drawRowDivider(y);
                brush->SetColor(kColText);
                target->DrawText(L"Poster Image", 12, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cLeft + 140.0f, y + 50.0f), brush.Get());
                brush->SetColor(kColFaint);
                const wchar_t* imgStatus = editorWidget->posterPath.empty()
                    ? L"Drop PNG/JPG onto window or browse"
                    : L"Poster attached";
                target->DrawText(imgStatus, static_cast<UINT32>(wcslen(imgStatus)), fmtDim_.Get(),
                                 D2D1::RectF(cLeft + 150.0f, y, cRight - 200.0f, y + 50.0f), brush.Get());
                drawButton(D2D1::RectF(cRight - 190.0f, y + 11.0f, cRight - 84.0f, y + 39.0f),
                           L"Choose File...", HitAction::BrowseLocalPoster);
                drawButton(D2D1::RectF(cRight - 76.0f, y + 11.0f, cRight - 14.0f, y + 39.0f),
                           L"Clear", HitAction::ClearLocalPoster);
                y += 60.0f;

                sectionLabel(L"Target Date & Repeat");
                beginGroupCard(94.0f);
                brush->SetColor(kColText);
                target->DrawText(L"Target Date", 11, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cLeft + 130.0f, y + 48.0f), brush.Get());
                drawTextBox(D2D1::RectF(cLeft + 140.0f, y + 9.0f, cLeft + 260.0f, y + 39.0f),
                            editorWidget->targetDate, L"YYYY-MM-DD",
                            ActiveTextField::TargetDate, HitAction::FocusTextField);
                drawButton(D2D1::RectF(cRight - 236.0f, y + 10.0f, cRight - 184.0f, y + 38.0f), L"-1m", HitAction::DateStep, -30);
                drawButton(D2D1::RectF(cRight - 178.0f, y + 10.0f, cRight - 130.0f, y + 38.0f), L"-1d", HitAction::DateStep, -1);
                drawButton(D2D1::RectF(cRight - 124.0f, y + 10.0f, cRight - 76.0f, y + 38.0f),  L"+1d", HitAction::DateStep, +1);
                drawButton(D2D1::RectF(cRight - 70.0f, y + 10.0f, cRight - 14.0f, y + 38.0f),   L"+1m", HitAction::DateStep, +30);
                y += 48.0f;

                drawRowDivider(y);
                brush->SetColor(kColText);
                target->DrawText(L"Repeat Cycle", 12, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cRight - 180.0f, y + 46.0f), brush.Get());
                drawSegmented(cRight - 14.0f, y + 10.0f, {{L"One-time", 0}, {L"Yearly", 1}},
                              static_cast<int>(editorWidget->cycle), HitAction::SetCycleMode, 76.0f);
                y += 56.0f;
            } else {
                // Live Telemetry Widget Editor (CPU / RAM / Battery)
                sectionLabel(L"Widget Settings");
                beginGroupCard(90.0f);
                brush->SetColor(kColText);
                target->DrawText(L"Widget Type", 11, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cLeft + 145.0f, y + 44.0f), brush.Get());
                brush->SetColor(kColDim);
                const wchar_t* typeLabel = KindDisplayName(editorWidget->kind);
                target->DrawText(typeLabel, static_cast<UINT32>(wcslen(typeLabel)), fmtDimRight_.Get(),
                                 D2D1::RectF(cLeft + 150.0f, y, cRight - 16.0f, y + 44.0f), brush.Get());
                y += 44.0f;

                drawRowDivider(y);
                brush->SetColor(kColText);
                target->DrawText(L"Custom Label", 12, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cLeft + 145.0f, y + 46.0f), brush.Get());
                drawTextBox(D2D1::RectF(cLeft + 150.0f, y + 8.0f, cRight - 14.0f, y + 38.0f),
                            editorWidget->title, L"Widget Name",
                            ActiveTextField::Title, HitAction::FocusTextField);
                y += 56.0f;

                if (editorWidget->kind == WidgetKind::DiskMonitor) {
                    y -= 10.0f; // replace empty Sensor Snapshot header spacing with Drive Picker first
                    sectionLabel(L"Select Drive");
                    const float btnGap = 8.0f;
                    const float btnW = ((cRight - cLeft) - 28.0f - btnGap * 2.0f) / 3.0f;
                    const size_t driveRows = std::max<size_t>(1, (telemetry.disks.size() + 2) / 3);
                    beginGroupCard(static_cast<float>(driveRows) * 44.0f + 12.0f);
                    if (telemetry.disks.empty()) {
                        brush->SetColor(kColFaint);
                        target->DrawText(L"No mounted drives detected", 26, fmtDim_.Get(),
                                         D2D1::RectF(cLeft + 14.0f, y, cRight - 14.0f, y + 48.0f), brush.Get());
                        y += 56.0f;
                    } else {
                        for (size_t di = 0; di < telemetry.disks.size(); ++di) {
                            const auto& d = telemetry.disks[di];
                            const size_t r = di / 3;
                            const size_t c = di % 3;
                            const float bx = cLeft + 14.0f + static_cast<float>(c) * (btnW + btnGap);
                            const float by = y + 10.0f + static_cast<float>(r) * 44.0f;
                            const bool active = (editorWidget->targetDrive == d.rootPath);
                            char lbl[48]{};
                            std::snprintf(lbl, sizeof(lbl), "%s (%.0fG free)", d.rootPath.substr(0, 2).c_str(), d.freeGb);
                            drawButton(D2D1::RectF(bx, by, bx + btnW, by + 34.0f),
                                       Utf8ToUtf16(lbl).c_str(), HitAction::SetWidgetDrive, static_cast<int>(di), d.rootPath, active);
                        }
                        y += static_cast<float>(driveRows) * 44.0f + 20.0f;
                    }
                    sectionLabel(L"Selected Drive Usage");
                    const auto* selDisk = telemetry.FindDisk(editorWidget->targetDrive);
                    beginGroupCard(44.0f);
                    if (selDisk) {
                        char dbuf[96]{};
                        std::snprintf(dbuf, sizeof(dbuf), "%s (%s) · %.1f GB used of %.1f GB (%d%%)",
                                      selDisk->rootPath.c_str(), selDisk->label.c_str(),
                                      selDisk->usedGb, selDisk->totalGb, static_cast<int>(std::round(selDisk->usedPercent)));
                        const std::wstring dw = Utf8ToUtf16(dbuf);
                        brush->SetColor(kColText);
                        target->DrawText(dw.c_str(), static_cast<UINT32>(dw.size()), fmtBody_.Get(),
                                         D2D1::RectF(cLeft + 14.0f, y, cRight - 14.0f, y + 44.0f), brush.Get());
                    }
                    y += 54.0f;
                } else if (editorWidget->kind == WidgetKind::BluetoothMonitor) {
                    y -= 10.0f;
                    sectionLabel(L"Select Bluetooth Device");
                    const size_t totalItems = 1 + telemetry.bluetoothDevices.size();
                    beginGroupCard(static_cast<float>(totalItems) * 42.0f);
                    {
                        const bool allOn = editorWidget->targetDevice.empty();
                        const D2D1_RECT_F rr{cLeft + 6.0f, y + 4.0f, cRight - 6.0f, y + 38.0f};
                        const int idx = addHit(rr, HitAction::SetWidgetBtDevice, 0, "", true);
                        if (allOn) {
                            brush->SetColor(Rgba(45, 184, 166, 0.16f));
                            target->FillRoundedRectangle(D2D1::RoundedRect(rr, 5.0f, 5.0f), brush.Get());
                        } else if (isHovered(idx)) {
                            brush->SetColor(kColHov);
                            target->FillRoundedRectangle(D2D1::RoundedRect(rr, 5.0f, 5.0f), brush.Get());
                        }
                        brush->SetColor(kColText);
                        target->DrawText(L"All Connected Devices (Auto Stack)", 34, fmtBody_.Get(),
                                         D2D1::RectF(cLeft + 16.0f, y, cRight - 100.0f, y + 42.0f), brush.Get());
                        brush->SetColor(allOn ? kColAccent : kColFaint);
                        target->DrawText(allOn ? L"Selected" : L"Choose", allOn ? 8 : 6, fmtDimRight_.Get(),
                                         D2D1::RectF(cRight - 100.0f, y, cRight - 16.0f, y + 42.0f), brush.Get());
                        y += 42.0f;
                    }
                    for (size_t bi = 0; bi < telemetry.bluetoothDevices.size(); ++bi) {
                        const auto& bt = telemetry.bluetoothDevices[bi];
                        drawRowDivider(y);
                        const bool isThis = (editorWidget->targetDevice == bt.name);
                        const D2D1_RECT_F rr{cLeft + 6.0f, y + 4.0f, cRight - 6.0f, y + 38.0f};
                        const int idx = addHit(rr, HitAction::SetWidgetBtDevice, static_cast<int>(bi + 1), bt.name, true);
                        if (isThis) {
                            brush->SetColor(Rgba(45, 184, 166, 0.16f));
                            target->FillRoundedRectangle(D2D1::RoundedRect(rr, 5.0f, 5.0f), brush.Get());
                        } else if (isHovered(idx)) {
                            brush->SetColor(kColHov);
                            target->FillRoundedRectangle(D2D1::RoundedRect(rr, 5.0f, 5.0f), brush.Get());
                        }
                        const std::wstring bw = Utf8ToUtf16(bt.name);
                        brush->SetColor(kColText);
                        target->DrawText(bw.c_str(), static_cast<UINT32>(bw.size()), fmtBody_.Get(),
                                         D2D1::RectF(cLeft + 16.0f, y, cRight - 120.0f, y + 42.0f), brush.Get());
                        char pctB[24]{};
                        std::snprintf(pctB, sizeof(pctB), "%d%% %s", bt.percent, isThis ? "· Selected" : "");
                        const std::wstring pw = Utf8ToUtf16(pctB);
                        brush->SetColor(isThis ? kColAccent : kColDim);
                        target->DrawText(pw.c_str(), static_cast<UINT32>(pw.size()), fmtDimRight_.Get(),
                                         D2D1::RectF(cRight - 130.0f, y, cRight - 16.0f, y + 42.0f), brush.Get());
                        y += 42.0f;
                    }
                    y += 12.0f;
                } else {
                    sectionLabel(L"Live Sensor Snapshot");
                    beginGroupCard(80.0f);
                    if (editorWidget->kind == WidgetKind::CpuMonitor) {
                        const std::wstring w1 = Utf8ToUtf16(telemetry.cpuName.empty() ? "Processor" : telemetry.cpuName);
                        brush->SetColor(kColText);
                        target->DrawText(L"Processor", 9, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cLeft + 140.0f, y + 40.0f), brush.Get());
                        brush->SetColor(kColDim);
                        target->DrawText(w1.c_str(), static_cast<UINT32>(w1.size()), fmtDimRight_.Get(),
                                         D2D1::RectF(cLeft + 140.0f, y, cRight - 14.0f, y + 40.0f), brush.Get());
                        y += 40.0f;
                        drawRowDivider(y);
                        char buf2[64]{};
                        std::snprintf(buf2, sizeof(buf2), "%d%% active across %d logical cores",
                                      static_cast<int>(std::round(telemetry.cpuPercent)), telemetry.cpuCores);
                        const std::wstring w2 = Utf8ToUtf16(buf2);
                        brush->SetColor(kColText);
                        target->DrawText(L"Current Load", 12, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cLeft + 140.0f, y + 40.0f), brush.Get());
                        brush->SetColor(kColAccent);
                        target->DrawText(w2.c_str(), static_cast<UINT32>(w2.size()), fmtDimRight_.Get(),
                                         D2D1::RectF(cLeft + 140.0f, y, cRight - 14.0f, y + 40.0f), brush.Get());
                        y += 40.0f;
                    } else if (editorWidget->kind == WidgetKind::RamMonitor) {
                        char buf1[64]{};
                        std::snprintf(buf1, sizeof(buf1), "%.1f GB used of %.1f GB", telemetry.ramUsedGb, telemetry.ramTotalGb);
                        const std::wstring w1 = Utf8ToUtf16(buf1);
                        brush->SetColor(kColText);
                        target->DrawText(L"Physical Memory", 15, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cLeft + 160.0f, y + 40.0f), brush.Get());
                        brush->SetColor(kColDim);
                        target->DrawText(w1.c_str(), static_cast<UINT32>(w1.size()), fmtDimRight_.Get(),
                                         D2D1::RectF(cLeft + 160.0f, y, cRight - 14.0f, y + 40.0f), brush.Get());
                        y += 40.0f;
                        drawRowDivider(y);
                        char buf2[64]{};
                        std::snprintf(buf2, sizeof(buf2), "%d%% committed · %.1f GB free",
                                      static_cast<int>(std::round(telemetry.ramPercent)),
                                      std::max(0.0f, telemetry.ramTotalGb - telemetry.ramUsedGb));
                        const std::wstring w2 = Utf8ToUtf16(buf2);
                        brush->SetColor(kColText);
                        target->DrawText(L"Utilization", 11, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cLeft + 160.0f, y + 40.0f), brush.Get());
                        brush->SetColor(kColAccent);
                        target->DrawText(w2.c_str(), static_cast<UINT32>(w2.size()), fmtDimRight_.Get(),
                                         D2D1::RectF(cLeft + 160.0f, y, cRight - 14.0f, y + 40.0f), brush.Get());
                        y += 40.0f;
                    } else {
                        // Laptop Battery Snapshot
                        brush->SetColor(kColText);
                        target->DrawText(L"Power Source", 12, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cLeft + 160.0f, y + 40.0f), brush.Get());
                        brush->SetColor(kColDim);
                        const wchar_t* srcTxt = telemetry.hasSystemBattery
                            ? (telemetry.sysCharging ? L"AC Adapter · Charging" : L"Internal Laptop Battery")
                            : L"AC Power (No Internal Battery)";
                        target->DrawText(srcTxt, static_cast<UINT32>(wcslen(srcTxt)), fmtDimRight_.Get(),
                                         D2D1::RectF(cLeft + 160.0f, y, cRight - 14.0f, y + 40.0f), brush.Get());
                        y += 40.0f;
                        drawRowDivider(y);
                        char b2[64]{};
                        if (telemetry.hasSystemBattery) {
                            if (telemetry.sysBatteryLifeMinutes > 0) {
                                std::snprintf(b2, sizeof(b2), "%d%% · %dh %02dm remaining",
                                              telemetry.sysBatteryPercent,
                                              telemetry.sysBatteryLifeMinutes / 60,
                                              telemetry.sysBatteryLifeMinutes % 60);
                            } else {
                                std::snprintf(b2, sizeof(b2), "%d%%", telemetry.sysBatteryPercent);
                            }
                        } else {
                            std::snprintf(b2, sizeof(b2), "100%% (Desktop AC)");
                        }
                        const std::wstring w2 = Utf8ToUtf16(b2);
                        brush->SetColor(kColText);
                        target->DrawText(L"Charge Level", 12, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cLeft + 160.0f, y + 40.0f), brush.Get());
                        brush->SetColor(kColAccent);
                        target->DrawText(w2.c_str(), static_cast<UINT32>(w2.size()), fmtDimRight_.Get(),
                                         D2D1::RectF(cLeft + 160.0f, y, cRight - 14.0f, y + 40.0f), brush.Get());
                        y += 40.0f;
                    }
                    y += 10.0f;
                }
            }
        }

    } else if (uiState.section == SettingsSection::Clock) {
        const bool isPlacingClock = (uiState.placingWidgetId == "__clock__");
        sectionLabel(L"Desktop Clock");
        beginGroupCard(102.0f);
        brush->SetColor(kColText);
        target->DrawText(L"Show Desktop Clock", 18, fmtBody_.Get(),
                         D2D1::RectF(cLeft + 14.0f, y + 6.0f, cRight - 90.0f, y + 30.0f), brush.Get());
        brush->SetColor(appCfg.clock.freePosition ? kColAccent : kColFaint);
        const wchar_t* posSub = isPlacingClock
            ? L"Drag clock on desktop, then click Lock Position"
            : (appCfg.clock.freePosition ? L"Custom desktop position active · Or reset to center"
                                         : L"Centered on desktop · Size & look configurable below");
        target->DrawText(posSub, static_cast<UINT32>(wcslen(posSub)), fmtSmallBold_.Get(),
                         D2D1::RectF(cLeft + 14.0f, y + 30.0f, cRight - 90.0f, y + 50.0f), brush.Get());
        drawSwitch(cRight - 14.0f, y + 27.0f, appCfg.clock.enabled, HitAction::ToggleClockEnabled);
        y += 54.0f;

        drawRowDivider(y);
        brush->SetColor(kColText);
        target->DrawText(L"Desktop Position", 16, fmtBody_.Get(),
                         D2D1::RectF(cLeft + 14.0f, y, cRight - 245.0f, y + 48.0f), brush.Get());
        if (appCfg.clock.freePosition) {
            drawButton(D2D1::RectF(cRight - 242.0f, y + 10.0f, cRight - 162.0f, y + 38.0f),
                       L"Center", HitAction::ResetClockCenter);
        }
        drawButton(D2D1::RectF(cRight - 154.0f, y + 10.0f, cRight - 14.0f, y + 38.0f),
                   isPlacingClock ? L"Lock Position" : L"Drag on Desktop",
                   HitAction::ToggleClockPlaceMode, 0, {}, isPlacingClock);
        y += 60.0f;

        // Compact Live Clock Preview Stage
        const float stageH = 196.0f;
        const D2D1_RECT_F stR{cLeft, y, cRight, y + stageH};
        brush->SetColor(kColField);
        target->FillRoundedRectangle(D2D1::RoundedRect(stR, 6.0f, 6.0f), brush.Get());
        brush->SetColor(kColLine);
        target->DrawRoundedRectangle(D2D1::RoundedRect(stR, 6.0f, 6.0f), brush.Get(), 0.75f);

        const float fitMaxW = (cRight - cLeft) - 48.0f;
        const float fitMaxH = stageH - 36.0f;
        const auto rawM = GetClockMetrics(appCfg.clock);
        const float fitFactor = std::min(1.0f, std::min(fitMaxW / std::max(1.0f, rawM.cardWidth),
                                                        fitMaxH / std::max(1.0f, rawM.cardHeight)));
        const float drawW = rawM.cardWidth * fitFactor;
        const float drawH = rawM.cardHeight * fitFactor;
        const float px = (stR.left + stR.right - drawW) * 0.5f;
        const float py = stR.top + (stageH - drawH) * 0.5f;
        ClockRenderInfo clockPreviewInfo{};
        RenderClockWidget(target, baseFactory.Get(), ctx.dwriteFactory(), ctx, brush.Get(),
                          appCfg.clock, clockPreviewInfo, px, py, drawW, drawH,
                          std::clamp(appCfg.clock.opacity, 0.15f, 1.0f));

        const wchar_t* stTag = appCfg.clock.dateMode ? L"Date Mode" : ClockStyleDisplayName(appCfg.clock.style);
        brush->SetColor(kColFaint);
        target->DrawText(stTag, static_cast<UINT32>(wcslen(stTag)), fmtDimRight_.Get(),
                         D2D1::RectF(stR.left + 12.0f, stR.bottom - 22.0f, stR.right - 12.0f, stR.bottom - 4.0f),
                         brush.Get());
        y += stageH + 12.0f;

        drawClockStyleGrid(appCfg.clock);

        sectionLabel(L"Clock & Date Mode");
        beginGroupCard(appCfg.clock.dateMode ? 45.0f : 135.0f);
        brush->SetColor(kColText);
        target->DrawText(L"Display Mode", 12, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cRight - 190.0f, y + 45.0f), brush.Get());
        drawSegmented(cRight - 14.0f, y + 9.5f, {{L"Clock Time", 0}, {L"Today Date", 1}},
                      appCfg.clock.dateMode ? 1 : 0, HitAction::SetClockDateMode, 86.0f);
        y += 45.0f;

        if (!appCfg.clock.dateMode) {
            drawRowDivider(y);
            brush->SetColor(kColText);
            target->DrawText(L"Show Seconds", 12, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cRight - 90.0f, y + 45.0f), brush.Get());
            drawSwitch(cRight - 14.0f, y + 22.5f, appCfg.clock.showSeconds, HitAction::ToggleClockSeconds);
            y += 45.0f;

            drawRowDivider(y);
            brush->SetColor(kColText);
            target->DrawText(L"Time Format", 11, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cRight - 190.0f, y + 45.0f), brush.Get());
            drawSegmented(cRight - 14.0f, y + 9.5f, {{L"12h AM/PM", 0}, {L"24-Hour", 1}},
                          appCfg.clock.hour24 ? 1 : 0, HitAction::SetClock24Hour, 86.0f);
            y += 45.0f;
        }
        y += 10.0f;

        drawClockWallpaperGrid(appCfg.clock);

        const bool showBgColor = (appCfg.clock.wallpaperPreset == 0 && appCfg.clock.wallpaperPath.empty());
        const bool pickerInCard = uiState.colorPickerOpen &&
            (uiState.hsvEditTarget == 2 || (uiState.hsvEditTarget == 1 && showBgColor));
        const float baseClrH = showBgColor ? 184.0f : 92.0f;
        const float totalClrH = baseClrH + (pickerInCard ? 144.0f : 0.0f);

        sectionLabel(showBgColor ? L"Digit & Card Colors" : L"Digit & Accent Color");
        beginGroupCard(totalClrH);
        drawHexSwatchRow(L"Digit & Accent Color", appCfg.clock.fgRgb,
                         {0x161B26u, 0xF4F7FCu, 0xE04832u, 0x14B8A6u, 0x3B82F6u, 0xF59E0Bu},
                         HitAction::PickClockFgColor, HitAction::ToggleClockFgPicker, 2);

        if (showBgColor) {
            drawRowDivider(y);
            drawHexSwatchRow(L"Card / Flip Color", appCfg.clock.bgRgb,
                             {0xF2F4F8u, 0xEAE4D8u, 0xDDE7E1u, 0x1E2432u, 0x12151Eu, 0x2C1421u},
                             HitAction::PickClockBgColor, HitAction::ToggleClockBgPicker, 1);
        }

        if (pickerInCard) {
            const uint32_t editRgb = (uiState.hsvEditTarget == 1) ? appCfg.clock.bgRgb : appCfg.clock.fgRgb;
            drawHsvPickerPanel(y, editRgb);
            y += 144.0f;
        }
        y += 10.0f;

        sectionLabel(L"Clock Size & Opacity");
        beginGroupCard(90.0f);
        drawSliderRow(L"Clock Size",
                      (appCfg.clock.scale - 0.35f) / 1.00f,
                      static_cast<int>(appCfg.clock.scale * 100.0f + 0.5f),
                      HitAction::ClockScaleSlider, 45.0f);
        drawRowDivider(y);
        drawSliderRow(L"Opacity",
                      (appCfg.clock.opacity - 0.15f) / 0.85f,
                      static_cast<int>(appCfg.clock.opacity * 100.0f + 0.5f),
                      HitAction::ClockOpacitySlider, 45.0f);
        y += 10.0f;

    } else if (uiState.section == SettingsSection::StyleColor) {
        const WidgetConfig* styleTarget = FindWidgetById(appCfg, uiState.styleTargetId);
        if (!styleTarget) uiState.styleTargetId.clear();

        sectionLabel(L"Select Widget");
        beginGroupCard(56.0f);
        activeDropdownBox = D2D1::RectF(cLeft + 14.0f, y + 10.0f, cRight - 14.0f, y + 46.0f);
        drawDropdownTrigger(activeDropdownBox, styleTarget, uiState.styleDropdownOpen, HitAction::ToggleStyleDropdown);
        if (uiState.styleDropdownOpen && !appCfg.widgets.empty()) {
            renderStyleDropdownMenu = true;
        }
        y += 68.0f;

        if (!styleTarget) {
            beginGroupCard(76.0f);
            brush->SetColor(kColFaint);
            const wchar_t* msg = appCfg.widgets.empty()
                ? L"Create a widget in the Widgets tab first"
                : L"Choose a widget above to preview and customize its style & color";
            target->DrawText(msg, static_cast<UINT32>(wcslen(msg)), fmtBodyCenter_.Get(),
                             D2D1::RectF(cLeft + 14.0f, y, cRight - 14.0f, y + 76.0f), brush.Get());
            y += 88.0f;
        } else {
            // Compact Live Preview Stage
            const float stageH = 196.0f;
            const D2D1_RECT_F stR{cLeft, y, cRight, y + stageH};
            brush->SetColor(kColField);
            target->FillRoundedRectangle(D2D1::RoundedRect(stR, 6.0f, 6.0f), brush.Get());
            brush->SetColor(kColLine);
            target->DrawRoundedRectangle(D2D1::RoundedRect(stR, 6.0f, 6.0f), brush.Get(), 0.75f);

            WidgetConfig previewCfg = *styleTarget;
            const float fitMaxW = (cRight - cLeft) - 44.0f;
            const float fitMaxH = stageH - 28.0f;
            const auto rawM = GetWidgetMetrics(previewCfg);
            const float fitFactor = std::min(1.0f, std::min(fitMaxW / std::max(1.0f, rawM.cardWidth),
                                                            fitMaxH / std::max(1.0f, rawM.cardHeight)));
            previewCfg.scale = styleTarget->scale * fitFactor;
            const auto m = GetWidgetMetrics(previewCfg);
            const auto countdown = CalculateCountdown(previewCfg.targetDate, today, previewCfg.cycle);
            WidgetRenderState rs{};
            rs.wavePhase = 1.05f;
            const float px = (stR.left + stR.right - m.cardWidth) * 0.5f;
            const float py = stR.top + (stageH - m.cardHeight) * 0.5f;
            couponRenderer.RenderWidget(target, ctx, previewCfg, countdown, telemetry, rs, px, py);

            const auto pal = ResolveWidgetPalette(*styleTarget);
            brush->SetColor(kColFaint);
            target->DrawText(pal.displayName, static_cast<UINT32>(wcslen(pal.displayName)), fmtDimRight_.Get(),
                             D2D1::RectF(stR.left + 12.0f, stR.bottom - 22.0f, stR.right - 12.0f, stR.bottom - 4.0f),
                             brush.Get());
            y += stageH + 12.0f;

            // 1. 4 Style Tiles tailored to WidgetKind
            sectionLabel(L"Widget Style");
            beginGroupCard(92.0f);
            const auto labels = StyleLabelsForKind(styleTarget->kind);
            constexpr std::array<CardStyle, 4> kStyles{{
                CardStyle::CouponTop, CardStyle::DeskPad, CardStyle::CinemaSlate, CardStyle::CompactStrip
            }};
            const float innerW = (cRight - cLeft) - 28.0f;
            const float gap = 8.0f;
            const float tileW = (innerW - gap * 3.0f) / 4.0f;
            for (size_t i = 0; i < 4; ++i) {
                const float tx = cLeft + 14.0f + static_cast<float>(i) * (tileW + gap);
                const D2D1_RECT_F tr{tx, y + 10.0f, tx + tileW, y + 82.0f};
                const int idx = addHit(tr, HitAction::SelectCardStyle, static_cast<int>(kStyles[i]), {}, true);
                const bool on = (styleTarget->style == kStyles[i]);
                brush->SetColor(on ? kColCard : (isHovered(idx) ? kColHov : kColField));
                target->FillRoundedRectangle(D2D1::RoundedRect(tr, 6.0f, 6.0f), brush.Get());
                if (on) {
                    brush->SetColor(kColAccent);
                    target->DrawRoundedRectangle(D2D1::RoundedRect(tr, 6.0f, 6.0f), brush.Get(), 1.8f);
                }

                // Miniature vector thumbnail for style
                const float mx = (tr.left + tr.right) * 0.5f;
                const float my = tr.top + 25.0f;
                brush->SetColor(Rgba(16, 16, 20));
                if (kStyles[i] == CardStyle::CompactStrip) {
                    target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx - 24.0f, my - 10.0f, mx + 24.0f, my + 10.0f), 4.0f, 4.0f), brush.Get());
                    brush->SetColor(Rgba(255, 255, 255, 0.24f));
                    target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx - 19.0f, my - 5.0f, mx - 6.0f, my + 5.0f), 2.0f, 2.0f), brush.Get());
                } else {
                    const bool wideThumb = (styleTarget->kind != WidgetKind::Countdown && i == 0);
                    const float hw = wideThumb ? 22.0f : 15.0f;
                    const float hh = wideThumb ? 13.0f : 16.0f;
                    target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx - hw, my - hh, mx + hw, my + hh), 4.0f, 4.0f), brush.Get());
                    brush->SetColor(Rgba(255, 255, 255, 0.28f));
                    if (styleTarget->kind == WidgetKind::Countdown) {
                        if (i == 0) target->DrawLine(D2D1::Point2F(mx - 12.0f, my + 8.0f), D2D1::Point2F(mx + 12.0f, my + 8.0f), brush.Get(), 1.0f);
                        else if (i == 1) {
                            target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(mx - 6.0f, my - 11.0f), 2.0f, 2.0f), brush.Get());
                            target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(mx + 6.0f, my - 11.0f), 2.0f, 2.0f), brush.Get());
                        }
                    } else if (i == 0) {
                        target->DrawLine(D2D1::Point2F(mx - 17.0f, my + 7.0f), D2D1::Point2F(mx - 5.0f, my + 1.0f), brush.Get(), 1.4f);
                        target->DrawLine(D2D1::Point2F(mx - 5.0f, my + 1.0f), D2D1::Point2F(mx + 5.0f, my + 5.0f), brush.Get(), 1.4f);
                        target->DrawLine(D2D1::Point2F(mx + 5.0f, my + 5.0f), D2D1::Point2F(mx + 17.0f, my - 3.0f), brush.Get(), 1.4f);
                    } else if (i == 1) {
                        target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(mx, my), 8.5f, 8.5f), brush.Get(), 2.2f);
                    } else if (styleTarget->kind != WidgetKind::Countdown && i == 2) {
                        target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx - 11.0f, my, mx + 11.0f, my + 12.0f), 2.5f, 2.5f), brush.Get());
                    } else {
                        target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(mx - 9.0f, my + 3.0f, mx + 9.0f, my + 8.0f), 2.0f, 2.0f), brush.Get());
                    }
                }
                brush->SetColor(on ? kColText : kColDim);
                target->DrawText(labels[i], static_cast<UINT32>(wcslen(labels[i])), fmtBodyCenter_.Get(),
                                 D2D1::RectF(tr.left + 2.0f, tr.bottom - 24.0f, tr.right - 2.0f, tr.bottom - 4.0f), brush.Get());
            }
            y += 102.0f;

            // 2. Color Swatches + Inline Dark HSV Picker
            sectionLabel(L"Color & Custom Picker");
            const float colorCardH = uiState.colorPickerOpen ? 236.0f : 92.0f;
            beginGroupCard(colorCardH);
            brush->SetColor(kColText);
            target->DrawText(pal.displayName, static_cast<UINT32>(wcslen(pal.displayName)),
                             fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y + 6.0f, cRight - 140.0f, y + 32.0f), brush.Get());
            drawButton(D2D1::RectF(cRight - 134.0f, y + 8.0f, cRight - 14.0f, y + 34.0f),
                       uiState.colorPickerOpen ? L"Close Picker" : L"Custom Picker",
                       HitAction::ToggleCustomColorPicker);

            const auto presets = GetPresetThemePalettes();
            const float swStartX = cLeft + 16.0f;
            const float swY = y + 43.0f;
            const float swSize = 30.0f;
            const float swGap = 10.0f;
            for (size_t i = 0; i < presets.size(); ++i) {
                const float sx = swStartX + static_cast<float>(i) * (swSize + swGap);
                const D2D1_RECT_F hitR{sx, swY, sx + swSize, swY + swSize};
                const int idx = addHit(hitR, HitAction::PickColorTheme, static_cast<int>(presets[i].id), {}, true);
                const bool active = (styleTarget->color == presets[i].id);
                const D2D1_ELLIPSE el = D2D1::Ellipse(D2D1::Point2F(sx + swSize * 0.5f, swY + swSize * 0.5f),
                                                      swSize * 0.44f, swSize * 0.44f);
                if (presets[i].id == WidgetColorId::LiquidGlass) {
                    brush->SetColor(Rgba(78, 168, 255, 0.42f));
                    target->FillEllipse(el, brush.Get());
                    brush->SetColor(Rgba(255, 255, 255, 0.72f));
                    target->DrawEllipse(el, brush.Get(), 1.3f);
                    target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(el.point.x - 4.0f, el.point.y - 4.0f), 3.2f, 2.2f), brush.Get());
                } else if (presets[i].id == WidgetColorId::Transparent) {
                    brush->SetColor(Rgba(42, 46, 56, 0.95f));
                    target->FillEllipse(el, brush.Get());
                    const float cx = el.point.x;
                    const float cy = el.point.y;
                    brush->SetColor(Rgba(235, 240, 250, 0.72f));
                    target->FillRectangle(D2D1::RectF(cx - 5.0f, cy - 5.0f, cx, cy), brush.Get());
                    target->FillRectangle(D2D1::RectF(cx, cy, cx + 5.0f, cy + 5.0f), brush.Get());
                    brush->SetColor(Rgba(120, 128, 142, 0.45f));
                    target->FillRectangle(D2D1::RectF(cx, cy - 5.0f, cx + 5.0f, cy), brush.Get());
                    target->FillRectangle(D2D1::RectF(cx - 5.0f, cy, cx, cy + 5.0f), brush.Get());
                } else {
                    brush->SetColor(ToD2DColor(presets[i].swatchPreview));
                    target->FillEllipse(el, brush.Get());
                }
                if (active) {
                    brush->SetColor(kColText);
                    target->DrawEllipse(D2D1::Ellipse(el.point, swSize * 0.50f, swSize * 0.50f), brush.Get(), 2.0f);
                } else if (isHovered(idx)) {
                    brush->SetColor(Rgba(255, 255, 255, 0.5f));
                    target->DrawEllipse(D2D1::Ellipse(el.point, swSize * 0.48f, swSize * 0.48f), brush.Get(), 1.2f);
                } else {
                    brush->SetColor(Rgba(255, 255, 255, 0.22f));
                    target->DrawEllipse(el, brush.Get(), 0.9f);
                }
            }
            {
                const float sx = swStartX + static_cast<float>(presets.size()) * (swSize + swGap);
                const D2D1_RECT_F hitR{sx, swY, sx + swSize, swY + swSize};
                const int idx = addHit(hitR, HitAction::ToggleCustomColorPicker, 0, {}, true);
                const bool active = (styleTarget->color == WidgetColorId::Custom);
                const auto customPal = BuildCustomPalette(styleTarget->customColorRgb);
                const D2D1_ELLIPSE el = D2D1::Ellipse(D2D1::Point2F(sx + swSize * 0.5f, swY + swSize * 0.5f),
                                                      swSize * 0.44f, swSize * 0.44f);
                brush->SetColor(ToD2DColor(customPal.swatchPreview));
                target->FillEllipse(el, brush.Get());
                if (active) {
                    brush->SetColor(kColAccent);
                    target->DrawEllipse(D2D1::Ellipse(el.point, swSize * 0.50f, swSize * 0.50f), brush.Get(), 2.0f);
                } else if (isHovered(idx)) {
                    brush->SetColor(kColText);
                    target->DrawEllipse(D2D1::Ellipse(el.point, swSize * 0.48f, swSize * 0.48f), brush.Get(), 1.2f);
                } else {
                    brush->SetColor(Rgba(255, 255, 255, 0.35f));
                    target->DrawEllipse(el, brush.Get(), 1.0f);
                }
                brush->SetColor(customPal.isLight ? Rgba(18, 18, 22) : kColText);
                target->DrawText(L"+", 1, fmtSmallBold_.Get(), hitR, brush.Get());
            }

            if (uiState.colorPickerOpen) {
                drawHsvPickerPanel(y + 92.0f, styleTarget->customColorRgb);
            }
            y += colorCardH + 10.0f;

            // 3. Scale Slider, Rollover Animation (Countdown only) & Opacity Slider
            const bool isCountdown = (styleTarget->kind == WidgetKind::Countdown);
            sectionLabel(isCountdown ? L"Scale, Animation & Opacity" : L"Scale & Opacity");
            beginGroupCard(isCountdown ? 180.0f : 90.0f);

            drawSliderRow(L"Widget Scale",
                          (styleTarget->scale - 0.60f) / 1.00f,
                          static_cast<int>(styleTarget->scale * 100.0f + 0.5f),
                          HitAction::WidgetScaleSlider, 44.0f);

            if (isCountdown) {
                drawRowDivider(y);
                brush->SetColor(kColText);
                target->DrawText(L"Rollover Animation", 18, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cRight - 290.0f, y + 45.0f), brush.Get());
                drawSegmented(cRight - 14.0f, y + 9.0f,
                              {{L"Page Tear", 0}, {L"Flip Fold", 1}, {L"Quick Fade", 2}},
                              static_cast<int>(styleTarget->animStyle), HitAction::SelectAnimStyle, 84.0f);
                y += 45.0f;

                drawRowDivider(y);
                brush->SetColor(kColText);
                target->DrawText(L"Preview on Desktop", 18, fmtBody_.Get(), D2D1::RectF(cLeft + 14.0f, y, cRight - 240.0f, y + 46.0f), brush.Get());
                drawButton(D2D1::RectF(cRight - 224.0f, y + 9.0f, cRight - 122.0f, y + 37.0f),
                           L"Tear-Off", HitAction::TriggerTearPreview);
                drawButton(D2D1::RectF(cRight - 114.0f, y + 9.0f, cRight - 14.0f, y + 37.0f),
                           L"Day-0", HitAction::TriggerFinalePreview);
                y += 46.0f;
            }

            drawRowDivider(y);
            drawSliderRow(L"Opacity",
                          (styleTarget->opacity - 0.15f) / 0.85f,
                          static_cast<int>(styleTarget->opacity * 100.0f + 0.5f),
                          HitAction::OpacitySlider, 45.0f);
            y += 10.0f;
        }

    } else if (uiState.section == SettingsSection::PlacementSystem) {
        const WidgetConfig* placeTarget = FindWidgetById(appCfg, uiState.placementTargetId);
        if (!placeTarget) uiState.placementTargetId.clear();

        sectionLabel(L"Desktop Placement");
        const float placementCardH = placeTarget ? 104.0f : 56.0f;
        beginGroupCard(placementCardH);

        activeDropdownBox = D2D1::RectF(cLeft + 14.0f, y + 10.0f, cRight - 14.0f, y + 46.0f);
        drawDropdownTrigger(activeDropdownBox, placeTarget, uiState.placementDropdownOpen, HitAction::TogglePlacementDropdown);
        if (uiState.placementDropdownOpen && !appCfg.widgets.empty()) {
            renderPlacementDropdownMenu = true;
        }

        if (placeTarget) {
            drawRowDivider(y + 56.0f);
            const bool isDraggingThis = (!uiState.placingWidgetId.empty() && uiState.placingWidgetId == placeTarget->id);
            brush->SetColor(kColText);
            target->DrawText(L"Desktop Position", 16, fmtBody_.Get(),
                             D2D1::RectF(cLeft + 14.0f, y + 57.0f, cRight - 165.0f, y + 104.0f), brush.Get());
            drawButton(D2D1::RectF(cRight - 154.0f, y + 66.0f, cRight - 14.0f, y + 95.0f),
                       isDraggingThis ? L"Lock Position" : L"Drag on Desktop",
                       HitAction::TogglePlaceMode, 0, placeTarget->id, isDraggingThis);
        }
        y += placementCardH + 14.0f;

        sectionLabel(L"Host Behavior");
        beginGroupCard(224.0f);
        brush->SetColor(kColText);
        target->DrawText(L"Pin widgets behind open apps", 28, fmtBody_.Get(),
                         D2D1::RectF(cLeft + 14.0f, y, cRight - 70.0f, y + 44.0f), brush.Get());
        drawSwitch(cRight - 14.0f, y + 22.0f, appCfg.pinBehindApps, HitAction::TogglePinBehind);
        y += 44.0f;

        drawRowDivider(y);
        brush->SetColor(kColText);
        target->DrawText(L"Snap widgets to alignment grid", 32, fmtBody_.Get(),
                         D2D1::RectF(cLeft + 14.0f, y, cRight - 70.0f, y + 45.0f), brush.Get());
        drawSwitch(cRight - 14.0f, y + 22.5f, appCfg.snapToGrid, HitAction::ToggleSnapToGrid);
        y += 45.0f;

        drawRowDivider(y);
        brush->SetColor(kColText);
        target->DrawText(L"Daily morning tear-off animation", 33, fmtBody_.Get(),
                         D2D1::RectF(cLeft + 14.0f, y, cRight - 70.0f, y + 45.0f), brush.Get());
        drawSwitch(cRight - 14.0f, y + 22.5f, appCfg.dailyTearAnimation, HitAction::ToggleDailyTear);
        y += 45.0f;

        drawRowDivider(y);
        brush->SetColor(kColText);
        target->DrawText(L"Launch when Windows starts", 26, fmtBody_.Get(),
                         D2D1::RectF(cLeft + 14.0f, y, cRight - 70.0f, y + 45.0f), brush.Get());
        drawSwitch(cRight - 14.0f, y + 22.5f, appCfg.launchAtStartup, HitAction::ToggleLaunchStartup);
        y += 45.0f;

        drawRowDivider(y);
        brush->SetColor(kColText);
        target->DrawText(L"Auto update", 11, fmtBody_.Get(),
                         D2D1::RectF(cLeft + 14.0f, y, cRight - 70.0f, y + 45.0f), brush.Get());
        drawSwitch(cRight - 14.0f, y + 22.5f, appCfg.autoUpdate, HitAction::ToggleAutoUpdate);
        y += 55.0f;

    } else if (uiState.section == SettingsSection::About) {
        const D2D1_RECT_F heroR{cLeft, y, cRight, y + 96.0f};
        brush->SetColor(kColCard);
        target->FillRoundedRectangle(D2D1::RoundedRect(heroR, 6.0f, 6.0f), brush.Get());
        brush->SetColor(kColLine);
        target->DrawRoundedRectangle(D2D1::RoundedRect(heroR, 6.0f, 6.0f), brush.Get(), 0.75f);

        DrawBrandSquircleLogo(target, brush.Get(), D2D1::RectF(cLeft + 18.0f, y + 18.0f, cLeft + 78.0f, y + 78.0f));

        brush->SetColor(kColText);
        target->DrawText(L"Widget", 6, fmtHeroTitle_.Get(), D2D1::RectF(cLeft + 94.0f, y + 16.0f, cRight - 180.0f, y + 44.0f), brush.Get());
        brush->SetColor(kColDim);
        target->DrawText(L"Minimalist desktop countdown & system widgets for Windows", 57, fmtDim_.Get(),
                         D2D1::RectF(cLeft + 94.0f, y + 43.0f, cRight - 180.0f, y + 63.0f), brush.Get());

        if (!uiState.updateStatusText.empty()) {
            const std::wstring stW = L"Version 1.0.0  ·  " + Utf8ToUtf16(uiState.updateStatusText);
            brush->SetColor(uiState.updateAvailable ? kColAccent : kColDim);
            target->DrawText(stW.c_str(), static_cast<UINT32>(stW.size()), fmtDim_.Get(),
                             D2D1::RectF(cLeft + 94.0f, y + 63.0f, cRight - 180.0f, y + 83.0f), brush.Get());
        } else {
            brush->SetColor(kColAccent);
            target->DrawText(L"Version 1.0.0", 13, fmtDim_.Get(),
                             D2D1::RectF(cLeft + 94.0f, y + 63.0f, cRight - 180.0f, y + 83.0f), brush.Get());
        }

        const D2D1_RECT_F updBtnR{cRight - 166.0f, y + 32.0f, cRight - 16.0f, y + 64.0f};
        if (uiState.downloadingUpdate) {
            drawButton(updBtnR, L"Downloading...", HitAction::None, 0, {}, false);
        } else if (uiState.checkingUpdates) {
            drawButton(updBtnR, L"Checking...", HitAction::None, 0, {}, false);
        } else if (uiState.updateAvailable && !uiState.updateDownloadUrl.empty()) {
            const std::wstring instLbl = L"Install " + Utf8ToUtf16(uiState.latestVersionTag);
            drawButton(updBtnR, instLbl.c_str(), HitAction::InstallPendingUpdate, 0, {}, true);
        } else {
            drawButton(updBtnR, L"Check for updates", HitAction::CheckForUpdates, 0, {}, false);
        }
        y += 108.0f;

        beginGroupCard(176.0f);
        auto drawLinkRow = [&](const wchar_t* leftTxt, const wchar_t* rightTxt, HitAction act) {
            const D2D1_RECT_F rowR{cLeft, y, cRight, y + 44.0f};
            const int rIdx = addHit(rowR, act, 0, {}, true);
            if (isHovered(rIdx)) {
                brush->SetColor(kColHov);
                target->FillRectangle(rowR, brush.Get());
            }
            brush->SetColor(kColText);
            target->DrawText(leftTxt, static_cast<UINT32>(wcslen(leftTxt)), fmtBody_.Get(),
                             D2D1::RectF(cLeft + 14.0f, y, cRight - 170.0f, y + 44.0f), brush.Get());
            brush->SetColor(kColDim);
            target->DrawText(rightTxt, static_cast<UINT32>(wcslen(rightTxt)), fmtDimRight_.Get(),
                             D2D1::RectF(cLeft + 140.0f, y, cRight - 14.0f, y + 44.0f), brush.Get());
            y += 44.0f;
        };
        drawLinkRow(L"Developer", L"Inexorion  ↗", HitAction::OpenDeveloperGithub);
        drawRowDivider(y);
        drawLinkRow(L"Report a bug or suggest a feature", L"GitHub Issues  ↗", HitAction::OpenRepoIssues);
        drawRowDivider(y);
        drawLinkRow(L"Releases and changelog", L"inrwxyz/Widget  ↗", HitAction::OpenRepoReleases);
        drawRowDivider(y);
        brush->SetColor(kColText);
        target->DrawText(L"Data & Poster Cache Folder", 26, fmtBody_.Get(),
                         D2D1::RectF(cLeft + 14.0f, y, cRight - 140.0f, y + 44.0f), brush.Get());
        drawButton(D2D1::RectF(cRight - 120.0f, y + 8.0f, cRight - 14.0f, y + 36.0f),
                   L"Open Folder", HitAction::OpenDataFolder);
        y += 58.0f;

        const float noteW = 320.0f;
        const float noteH = 112.0f;
        const float noteY = std::max(y, panelR.bottom - noteH - 18.0f);
        const D2D1_RECT_F noteR{cRight - noteW, noteY, cRight, noteY + noteH};
        brush->SetColor(kColCard);
        target->FillRoundedRectangle(D2D1::RoundedRect(noteR, 6.0f, 6.0f), brush.Get());
        brush->SetColor(kColLine);
        target->DrawRoundedRectangle(D2D1::RoundedRect(noteR, 6.0f, 6.0f), brush.Get(), 0.75f);

        brush->SetColor(Rgba(45, 184, 166, 0.70f));
        target->DrawText(L"\u201C", 1, fmtQuoteMark_.Get(),
                         D2D1::RectF(noteR.left + 12.0f, noteR.top - 4.0f, noteR.left + 40.0f, noteR.top + 32.0f), brush.Get());

        const wchar_t* noteMsg = L"Widget started as a small idea: pin a tactile coupon or clean telemetry card on your desktop without bloat. Thank you for trying it.";
        brush->SetColor(kColDim);
        target->DrawText(noteMsg, static_cast<UINT32>(wcslen(noteMsg)), fmtQuoteBody_.Get(),
                         D2D1::RectF(noteR.left + 14.0f, noteR.top + 22.0f, noteR.right - 14.0f, noteR.bottom - 26.0f),
                         brush.Get());

        brush->SetColor(kColText);
        target->DrawText(L"Inexorion \u2665", 11, fmtDimRight_.Get(),
                         D2D1::RectF(noteR.left + 14.0f, noteR.bottom - 26.0f, noteR.right - 14.0f, noteR.bottom - 6.0f),
                         brush.Get());
        y = noteR.bottom + 12.0f;
    }

    if (!uiState.statusBanner.empty()) {
        const std::wstring msgW = Utf8ToUtf16(uiState.statusBanner);
        brush->SetColor(kColAccent);
        target->DrawText(msgW.c_str(), static_cast<UINT32>(msgW.size()), fmtDim_.Get(),
                         D2D1::RectF(cLeft + 4.0f, y, cRight - 4.0f, y + 24.0f), brush.Get());
        y += 28.0f;
    }

    // Floating dropdown overlay (rendered LAST so it stays above all panel content)
    if (renderStyleDropdownMenu || renderPlacementDropdownMenu) {
        const HitAction pickAct = renderStyleDropdownMenu ? HitAction::PickStyleWidget : HitAction::PickPlacementWidget;
        const std::string& activeId = renderStyleDropdownMenu ? uiState.styleTargetId : uiState.placementTargetId;
        const float itemH = 38.0f;
        const float menuH = static_cast<float>(appCfg.widgets.size()) * itemH + 8.0f;
        const D2D1_RECT_F menuR{
            activeDropdownBox.left,
            activeDropdownBox.bottom + 6.0f,
            activeDropdownBox.right,
            activeDropdownBox.bottom + 6.0f + menuH
        };

        brush->SetColor(Rgba(0, 0, 0, 0.42f));
        target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(menuR.left + 2.0f, menuR.top + 4.0f, menuR.right + 2.0f, menuR.bottom + 4.0f), 8.0f, 8.0f), brush.Get());

        brush->SetColor(kColDropdown);
        target->FillRoundedRectangle(D2D1::RoundedRect(menuR, 8.0f, 8.0f), brush.Get());
        brush->SetColor(Rgba(255, 255, 255, 0.16f));
        target->DrawRoundedRectangle(D2D1::RoundedRect(menuR, 8.0f, 8.0f), brush.Get(), 1.0f);

        float my = menuR.top + 4.0f;
        for (size_t i = 0; i < appCfg.widgets.size(); ++i) {
            const auto& w = appCfg.widgets[i];
            const D2D1_RECT_F ir{menuR.left + 4.0f, my, menuR.right - 4.0f, my + itemH};
            const int idx = addHit(ir, pickAct, static_cast<int>(i), w.id, true);
            const bool sel = (w.id == activeId);
            if (sel) {
                brush->SetColor(Rgba(45, 184, 166, 0.18f));
                target->FillRoundedRectangle(D2D1::RoundedRect(ir, 5.0f, 5.0f), brush.Get());
            } else if (isHovered(idx)) {
                brush->SetColor(kColHov);
                target->FillRoundedRectangle(D2D1::RoundedRect(ir, 5.0f, 5.0f), brush.Get());
            }

            const float cy = (ir.top + ir.bottom) * 0.5f;
            drawWidgetListIcon(D2D1::RectF(ir.left + 8.0f, cy - 10.0f, ir.left + 28.0f, cy + 10.0f), w, 5.0f);

            const std::wstring wName = Utf8ToUtf16(w.title);
            brush->SetColor(kColText);
            target->DrawText(wName.c_str(), static_cast<UINT32>(wName.size()), fmtBody_.Get(),
                             D2D1::RectF(ir.left + 36.0f, ir.top, ir.right - 110.0f, ir.bottom), brush.Get());

            const wchar_t* kName = KindDisplayName(w.kind);
            brush->SetColor(sel ? kColAccent : kColFaint);
            target->DrawText(kName, static_cast<UINT32>(wcslen(kName)), fmtDimRight_.Get(),
                             D2D1::RectF(ir.right - 115.0f, ir.top, ir.right - 12.0f, ir.bottom), brush.Get());
            my += itemH;
        }
    }

    const float totalContentHeight = (y + uiState.contentScrollY) - (panelR.top + 14.0f);
    const float visibleHeight = (panelR.bottom - panelR.top) - 24.0f;
    uiState.maxScrollY = std::max(0.0f, totalContentHeight - visibleHeight);
    uiState.contentScrollY = std::clamp(uiState.contentScrollY, 0.0f, uiState.maxScrollY);

    target->PopAxisAlignedClip();
}

} // namespace inex
