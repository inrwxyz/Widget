#include "coupon_renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace inex {

namespace {

constexpr float kPi = 3.14159265f;

[[nodiscard]] float Lerp(float a, float b, float t) noexcept {
    return a + (b - a) * std::clamp(t, 0.0f, 1.0f);
}

[[nodiscard]] float EaseOutCubic(float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    const float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

[[nodiscard]] float EaseInQuad(float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t;
}

void DrawCircularArc(ID2D1RenderTarget* target, ID2D1Factory* factory,
                     ID2D1Brush* brush, float cx, float cy, float radius,
                     float thickness, float frac) {
    frac = std::clamp(frac, 0.01f, 0.9999f);
    const float startDeg = -90.0f;
    const float endDeg = startDeg + frac * 360.0f;
    const float startRad = startDeg * (kPi / 180.0f);
    const float endRad = endDeg * (kPi / 180.0f);

    const D2D1_POINT_2F p0{cx + std::cos(startRad) * radius, cy + std::sin(startRad) * radius};
    const D2D1_POINT_2F p1{cx + std::cos(endRad) * radius, cy + std::sin(endRad) * radius};

    ComPtr<ID2D1PathGeometry> geo;
    if (FAILED(factory->CreatePathGeometry(&geo))) return;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(geo->Open(&sink))) return;
    sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddArc(D2D1::ArcSegment(
        p1, D2D1::SizeF(radius, radius), 0.0f,
        D2D1_SWEEP_DIRECTION_CLOCKWISE,
        (frac > 0.5f) ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();

    ComPtr<ID2D1StrokeStyle> roundCap;
    factory->CreateStrokeStyle(
        D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                    D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
        nullptr, 0, &roundCap);
    target->DrawGeometry(geo.Get(), brush, thickness, roundCap.Get());
}

void DrawSparklineArea(ID2D1RenderTarget* target, ID2D1Factory* factory,
                       ID2D1SolidColorBrush* brush, const std::array<float, 24>& hist,
                       D2D1_RECT_F box, D2D1_COLOR_F lineCol, float alpha) {
    const float bw = box.right - box.left;
    const float bh = box.bottom - box.top;
    if (bw <= 4.0f || bh <= 4.0f) return;

    ComPtr<ID2D1PathGeometry> fillGeo;
    ComPtr<ID2D1PathGeometry> lineGeo;
    if (FAILED(factory->CreatePathGeometry(&fillGeo)) ||
        FAILED(factory->CreatePathGeometry(&lineGeo))) {
        return;
    }

    ComPtr<ID2D1GeometrySink> fSink;
    ComPtr<ID2D1GeometrySink> lSink;
    if (FAILED(fillGeo->Open(&fSink)) || FAILED(lineGeo->Open(&lSink))) return;

    const size_t n = hist.size();
    auto ptAt = [&](size_t idx) -> D2D1_POINT_2F {
        const float px = box.left + (static_cast<float>(idx) / static_cast<float>(n - 1)) * bw;
        const float v = std::clamp(hist[idx], 2.0f, 100.0f) / 100.0f;
        const float py = box.bottom - v * (bh - 4.0f) - 2.0f;
        return D2D1::Point2F(px, py);
    };

    const D2D1_POINT_2F first = ptAt(0);
    lSink->BeginFigure(first, D2D1_FIGURE_BEGIN_HOLLOW);
    fSink->BeginFigure(D2D1::Point2F(box.left, box.bottom), D2D1_FIGURE_BEGIN_FILLED);
    fSink->AddLine(first);

    for (size_t i = 1; i < n; ++i) {
        const auto pt = ptAt(i);
        lSink->AddLine(pt);
        fSink->AddLine(pt);
    }
    fSink->AddLine(D2D1::Point2F(box.right, box.bottom));
    lSink->EndFigure(D2D1_FIGURE_END_OPEN);
    fSink->EndFigure(D2D1_FIGURE_END_CLOSED);
    lSink->Close();
    fSink->Close();

    brush->SetColor(D2D1::ColorF(lineCol.r, lineCol.g, lineCol.b, 0.18f * alpha));
    target->FillGeometry(fillGeo.Get(), brush);
    brush->SetColor(D2D1::ColorF(lineCol.r, lineCol.g, lineCol.b, 0.92f * alpha));
    target->DrawGeometry(lineGeo.Get(), brush, 1.8f);
}

} // namespace

WidgetPixelMetrics GetWidgetMetrics(const WidgetConfig& cfg) noexcept {
    return GetWidgetMetrics(cfg.kind, cfg.style, cfg.scale);
}

WidgetPixelMetrics GetWidgetMetrics(WidgetKind kind, CardStyle style, float scale) noexcept {
    const float sc = std::clamp(scale, 0.55f, 1.70f);
    WidgetPixelMetrics m{};
    if (kind == WidgetKind::Countdown) {
        if (style == CardStyle::CompactStrip) {
            m.cardWidth = 256.0f * sc;
            m.cardHeight = 116.0f * sc;
        } else {
            m.cardWidth = 224.0f * sc;
            m.cardHeight = 284.0f * sc;
        }
    } else if (style == CardStyle::CompactStrip) {
        m.cardWidth = 248.0f * sc;
        m.cardHeight = 80.0f * sc;
    } else if (style == CardStyle::DeskPad) { // Gauge Ring / Quad Rings
        m.cardWidth = (kind == WidgetKind::BluetoothMonitor ? 206.0f : 184.0f) * sc;
        m.cardHeight = (kind == WidgetKind::BluetoothMonitor ? 206.0f : 184.0f) * sc;
    } else if (style == CardStyle::CinemaSlate) { // Liquid Glass / Cinema Slate
        m.cardWidth = 192.0f * sc;
        m.cardHeight = 192.0f * sc;
    } else { // Style 0: Activity / Memory / Power / Storage / Stack
        m.cardWidth = 228.0f * sc;
        m.cardHeight = (kind == WidgetKind::BluetoothMonitor ? 186.0f : 168.0f) * sc;
    }
    m.margin = 16.0f;
    m.totalWidth = m.cardWidth + m.margin * 2.0f;
    m.totalHeight = m.cardHeight + m.margin * 2.0f;
    return m;
}

bool CouponRenderer::Initialize(D2dContext& ctx) {
    auto* dw = ctx.dwriteFactory();
    if (!dw) return false;

    auto makeFmt = [&](ComPtr<IDWriteTextFormat>& dst, const wchar_t* face,
                       DWRITE_FONT_WEIGHT weight, float sz,
                       DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
        if (dst) return true;
        if (FAILED(dw->CreateTextFormat(face, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                        DWRITE_FONT_STRETCH_NORMAL, sz, L"en-US", &dst))) {
            return false;
        }
        dst->SetTextAlignment(align);
        dst->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        dst->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        return true;
    };

    bool ok = true;
    ok &= makeFmt(fmtStub_, L"Consolas", DWRITE_FONT_WEIGHT_SEMI_BOLD, 9.5f, DWRITE_TEXT_ALIGNMENT_TRAILING);
    ok &= makeFmt(fmtEyebrow_, L"Segoe UI", DWRITE_FONT_WEIGHT_SEMI_BOLD, 9.5f, DWRITE_TEXT_ALIGNMENT_LEADING);
    ok &= makeFmt(fmtTitle_, L"Segoe UI", DWRITE_FONT_WEIGHT_BOLD, 15.0f, DWRITE_TEXT_ALIGNMENT_LEADING);
    ok &= makeFmt(fmtNumber_, L"Segoe UI", DWRITE_FONT_WEIGHT_BOLD, 34.0f, DWRITE_TEXT_ALIGNMENT_LEADING);
    ok &= makeFmt(fmtLabel_, L"Segoe UI", DWRITE_FONT_WEIGHT_BOLD, 9.5f, DWRITE_TEXT_ALIGNMENT_TRAILING);
    ok &= makeFmt(fmtSub_, L"Consolas", DWRITE_FONT_WEIGHT_NORMAL, 9.0f, DWRITE_TEXT_ALIGNMENT_TRAILING);
    ok &= makeFmt(fmtBadge_, L"Segoe UI", DWRITE_FONT_WEIGHT_BOLD, 9.5f, DWRITE_TEXT_ALIGNMENT_CENTER);

    if (fmtTitle_) {
        fmtTitle_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_FAR);
    }
    return ok;
}

ComPtr<ID2D1PathGeometry> CouponRenderer::BuildCouponCardGeometry(
    ID2D1Factory* factory, float x, float y, float w, float h, float perfY) const {
    ComPtr<ID2D1PathGeometry> geo;
    if (FAILED(factory->CreatePathGeometry(&geo))) return nullptr;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(geo->Open(&sink))) return nullptr;

    const float toothCount = 15.0f;
    const float inset = 7.0f;
    const float step = (w - inset * 2.0f) / toothCount;
    const float toothR = step * 0.34f;
    const float bottomR = 11.0f;
    const float sideNotchR = 6.5f;

    sink->BeginFigure(D2D1::Point2F(x + 2.0f, y), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine(D2D1::Point2F(x + inset, y));
    for (int i = 0; i < static_cast<int>(toothCount); ++i) {
        const float cx = x + inset + (static_cast<float>(i) + 0.5f) * step;
        sink->AddLine(D2D1::Point2F(cx - toothR, y));
        sink->AddArc(D2D1::ArcSegment(
            D2D1::Point2F(cx + toothR, y), D2D1::SizeF(toothR, toothR * 0.92f), 0.0f,
            D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    }
    sink->AddLine(D2D1::Point2F(x + w - 2.0f, y));
    sink->AddLine(D2D1::Point2F(x + w, y + 2.0f));
    sink->AddLine(D2D1::Point2F(x + w, perfY - sideNotchR));
    sink->AddArc(D2D1::ArcSegment(
        D2D1::Point2F(x + w, perfY + sideNotchR), D2D1::SizeF(sideNotchR, sideNotchR), 0.0f,
        D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->AddLine(D2D1::Point2F(x + w, y + h - bottomR));
    sink->AddArc(D2D1::ArcSegment(
        D2D1::Point2F(x + w - bottomR, y + h), D2D1::SizeF(bottomR, bottomR), 0.0f,
        D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->AddLine(D2D1::Point2F(x + bottomR, y + h));
    sink->AddArc(D2D1::ArcSegment(
        D2D1::Point2F(x, y + h - bottomR), D2D1::SizeF(bottomR, bottomR), 0.0f,
        D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->AddLine(D2D1::Point2F(x, perfY + sideNotchR));
    sink->AddArc(D2D1::ArcSegment(
        D2D1::Point2F(x, perfY - sideNotchR), D2D1::SizeF(sideNotchR, sideNotchR), 0.0f,
        D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->AddLine(D2D1::Point2F(x, y + 2.0f));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    return geo;
}

ComPtr<ID2D1PathGeometry> CouponRenderer::BuildRoundedCardGeometry(
    ID2D1Factory* factory, float x, float y, float w, float h, float r) const {
    ComPtr<ID2D1PathGeometry> geo;
    if (FAILED(factory->CreatePathGeometry(&geo))) return nullptr;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(geo->Open(&sink))) return nullptr;
    sink->BeginFigure(D2D1::Point2F(x + r, y), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine(D2D1::Point2F(x + w - r, y));
    sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(x + w, y + r), D2D1::SizeF(r, r), 0.0f,
                                  D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->AddLine(D2D1::Point2F(x + w, y + h - r));
    sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(x + w - r, y + h), D2D1::SizeF(r, r), 0.0f,
                                  D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->AddLine(D2D1::Point2F(x + r, y + h));
    sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(x, y + h - r), D2D1::SizeF(r, r), 0.0f,
                                  D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->AddLine(D2D1::Point2F(x, y + r));
    sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(x + r, y), D2D1::SizeF(r, r), 0.0f,
                                  D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    return geo;
}

void CouponRenderer::RenderTelemetryWidget(ID2D1RenderTarget* target,
                                           ID2D1Factory* factory,
                                           IDWriteFactory* dw,
                                           ID2D1SolidColorBrush* brush,
                                           const WidgetConfig& cfg,
                                           const WidgetThemePalette& pal,
                                           const SystemTelemetrySnapshot& tel,
                                           float wavePhase,
                                           bool isPlacingMode,
                                           float x, float y, float w, float h,
                                           float scale, float alpha) {
    const float rad = (cfg.style == CardStyle::CompactStrip) ? (12.0f * scale) : (16.0f * scale);
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), rad, rad);
    const bool isGlassMode = (cfg.style == CardStyle::CinemaSlate || cfg.color == WidgetColorId::LiquidGlass);
    if (cfg.style == CardStyle::CinemaSlate) {
        // Real translucent frosted glass shell around Liquid Glass vessel
        brush->SetColor(D2D1::ColorF(pal.cardBg.r, pal.cardBg.g, pal.cardBg.b, std::min(pal.cardBg.a, 0.28f) * alpha));
    } else {
        brush->SetColor(ToD2DColor(pal.cardBg, alpha));
    }
    target->FillRoundedRectangle(rr, brush);

    if (isGlassMode) {
        ComPtr<ID2D1GradientStopCollection> glassStops;
        D2D1_GRADIENT_STOP gs[2]{
            {0.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.16f * alpha)},
            {0.48f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.0f)},
        };
        if (SUCCEEDED(target->CreateGradientStopCollection(gs, 2, &glassStops))) {
            ComPtr<ID2D1LinearGradientBrush> lgb;
            if (SUCCEEDED(target->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(x, y), D2D1::Point2F(x + w * 0.4f, y + h * 0.65f)),
                    glassStops.Get(), &lgb))) {
                target->FillRoundedRectangle(rr, lgb.Get());
            }
        }
    }

    auto drawScaledText = [&](const std::wstring& txt, D2D1_RECT_F r, float sz,
                              DWRITE_FONT_WEIGHT wt, DWRITE_TEXT_ALIGNMENT align, D2D1_COLOR_F col) {
        const float baseSz = sz / std::max(0.10f, scale);
        const float textMul = std::clamp(0.42f + 0.58f * scale, 0.78f, 1.45f);
        const float finalSz = std::max(9.8f, baseSz * textMul);
        ComPtr<IDWriteTextFormat> fmt;
        if (SUCCEEDED(dw->CreateTextFormat(L"Segoe UI", nullptr, wt, DWRITE_FONT_STYLE_NORMAL,
                                           DWRITE_FONT_STRETCH_NORMAL, finalSz, L"en-US", &fmt))) {
            fmt->SetTextAlignment(align);
            fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            ComPtr<IDWriteInlineObject> ellipsis;
            if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(fmt.Get(), &ellipsis))) {
                fmt->SetTrimming(&trim, ellipsis.Get());
            }
            brush->SetColor(col);
            target->DrawText(txt.c_str(), static_cast<UINT32>(txt.size()), fmt.Get(), r, brush);
        }
    };

    const bool isCpu = (cfg.kind == WidgetKind::CpuMonitor);
    const bool isRam = (cfg.kind == WidgetKind::RamMonitor);
    const bool isDisk = (cfg.kind == WidgetKind::DiskMonitor);
    const bool isBatt = (cfg.kind == WidgetKind::BatteryMonitor);
    const bool isBt = (cfg.kind == WidgetKind::BluetoothMonitor);

    const D2D1_COLOR_F accentCol = (cfg.color == WidgetColorId::MatteObsidian)
        ? (isCpu ? D2D1::ColorF(0.28f, 0.72f, 1.0f, alpha)
                 : (isRam ? D2D1::ColorF(0.68f, 0.48f, 1.0f, alpha)
                          : (isDisk ? D2D1::ColorF(0.98f, 0.62f, 0.18f, alpha)
                                    : (isBt ? D2D1::ColorF(0.22f, 0.76f, 0.96f, alpha)
                                            : D2D1::ColorF(0.20f, 0.85f, 0.48f, alpha)))))
        : ToD2DColor(pal.accent, alpha);

    // Shared animated Liquid Glass vessel helper (used by CPU, RAM, Disk, Battery & Bluetooth)
    auto drawLiquidGlassVessel = [&](float fillPct, D2D1_COLOR_F liqBaseCol,
                                     const std::wstring& bigVal, const std::wstring& midTxt, const std::wstring& footTxt) {
        const float pad = 5.0f * scale;
        const D2D1_RECT_F tankR{x + pad, y + pad, x + w - pad, y + h - pad};
        const D2D1_ROUNDED_RECT tankRr = D2D1::RoundedRect(tankR, 13.0f * scale, 13.0f * scale);
        ComPtr<ID2D1RoundedRectangleGeometry> tankClip;
        if (SUCCEEDED(factory->CreateRoundedRectangleGeometry(tankRr, &tankClip))) {
            target->PushLayer(D2D1::LayerParameters(tankR, tankClip.Get()), nullptr);

            brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.05f * alpha));
            target->FillRectangle(tankR, brush);

            const float tankH = tankR.bottom - tankR.top;
            const float tankW = tankR.right - tankR.left;
            const float fillFrac = std::clamp(fillPct / 100.0f, 0.05f, 0.96f);
            const float baseY = tankR.bottom - fillFrac * tankH;

            auto drawWaveLayer = [&](float phase, float amp, float freq, float layerAlpha, bool drawMeniscus) {
                ComPtr<ID2D1PathGeometry> wGeo;
                ComPtr<ID2D1PathGeometry> crestGeo;
                if (FAILED(factory->CreatePathGeometry(&wGeo))) return;
                ComPtr<ID2D1GeometrySink> sink;
                if (FAILED(wGeo->Open(&sink))) return;
                ComPtr<ID2D1GeometrySink> cSink;
                if (drawMeniscus && SUCCEEDED(factory->CreatePathGeometry(&crestGeo))) {
                    if (FAILED(crestGeo->Open(&cSink))) crestGeo.Reset();
                }

                constexpr int kSegs = 28;
                auto waveY = [&](float nx) noexcept -> float {
                    return baseY + std::sin(nx * kPi * 2.0f * freq + phase) * amp;
                };
                const float y0 = waveY(0.0f);
                sink->BeginFigure(D2D1::Point2F(tankR.left, tankR.bottom + 2.0f), D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine(D2D1::Point2F(tankR.left, y0));
                if (cSink) cSink->BeginFigure(D2D1::Point2F(tankR.left, y0), D2D1_FIGURE_BEGIN_HOLLOW);

                for (int s = 1; s <= kSegs; ++s) {
                    const float nx = static_cast<float>(s) / static_cast<float>(kSegs);
                    const float px = tankR.left + nx * tankW;
                    const float py = waveY(nx);
                    sink->AddLine(D2D1::Point2F(px, py));
                    if (cSink) cSink->AddLine(D2D1::Point2F(px, py));
                }
                sink->AddLine(D2D1::Point2F(tankR.right, tankR.bottom + 2.0f));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();

                brush->SetColor(D2D1::ColorF(liqBaseCol.r, liqBaseCol.g, liqBaseCol.b, layerAlpha));
                target->FillGeometry(wGeo.Get(), brush);

                if (cSink && crestGeo) {
                    cSink->EndFigure(D2D1_FIGURE_END_OPEN);
                    cSink->Close();
                    brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.45f * alpha));
                    target->DrawGeometry(crestGeo.Get(), brush, 1.8f * scale);
                }
            };

            drawWaveLayer(wavePhase * 0.75f + 2.1f, 4.5f * scale, 1.15f, 0.36f * alpha, false);
            drawWaveLayer(wavePhase, 5.2f * scale, 1.35f, 0.68f * alpha, true);

            for (int b = 0; b < 4; ++b) {
                const float seed = static_cast<float>(b) * 1.37f;
                const float cycle = std::fmod(wavePhase * 0.16f + seed, 1.0f);
                const float bx = tankR.left + (0.20f + 0.19f * static_cast<float>(b)) * tankW
                                 + std::sin(wavePhase + seed * 3.0f) * 4.0f * scale;
                const float span = std::max(8.0f * scale, tankR.bottom - (baseY + 8.0f * scale));
                const float by = tankR.bottom - cycle * span;
                if (by > baseY + 6.0f * scale) {
                    brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, (1.0f - cycle) * 0.38f * alpha));
                    target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx, by),
                                                      (2.2f + (b % 2) * 1.1f) * scale,
                                                      (2.2f + (b % 2) * 1.1f) * scale), brush);
                }
            }

            ComPtr<ID2D1GradientStopCollection> sheenStops;
            D2D1_GRADIENT_STOP sg[2]{
                {0.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.18f * alpha)},
                {0.55f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.0f)},
            };
            if (SUCCEEDED(target->CreateGradientStopCollection(sg, 2, &sheenStops))) {
                ComPtr<ID2D1LinearGradientBrush> sgb;
                if (SUCCEEDED(target->CreateLinearGradientBrush(
                        D2D1::LinearGradientBrushProperties(D2D1::Point2F(tankR.left, tankR.top),
                                                            D2D1::Point2F(tankR.right * 0.5f, tankR.bottom)),
                        sheenStops.Get(), &sgb))) {
                    target->FillRectangle(tankR, sgb.Get());
                }
            }

            target->PopLayer();
        }

        brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.22f * alpha));
        target->DrawRoundedRectangle(tankRr, brush, 1.1f * scale);

        drawScaledText(bigVal, D2D1::RectF(x + 8.0f * scale, y + h * 0.20f, x + w - 8.0f * scale, y + h * 0.56f),
                       29.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkPrimary, alpha));
        drawScaledText(midTxt, D2D1::RectF(x + 8.0f * scale, y + h * 0.54f, x + w - 8.0f * scale, y + h * 0.74f),
                       11.0f * scale, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkPrimary, std::min(1.0f, alpha * 0.96f)));
        drawScaledText(footTxt, D2D1::RectF(x + 8.0f * scale, y + h - 30.0f * scale, x + w - 8.0f * scale, y + h - 10.0f * scale),
                       9.5f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkPrimary, std::min(1.0f, alpha * 0.90f)));
    };

    // -------------------------------------------------------------------------
    // 1. BLUETOOTH BATTERY WIDGET (device picker or multi-device stack)
    // -------------------------------------------------------------------------
    if (isBt) {
        struct Entry { std::wstring name; int pct; };
        std::vector<Entry> items;
        if (!cfg.targetDevice.empty()) {
            if (const auto* dev = tel.FindBluetoothDevice(cfg.targetDevice); dev && dev->name == cfg.targetDevice) {
                items.push_back({Utf8ToUtf16(dev->name), dev->percent});
            }
        } else {
            for (const auto& bt : tel.bluetoothDevices) {
                items.push_back({Utf8ToUtf16(bt.name), bt.percent});
            }
        }
        const bool hasAny = !items.empty();
        if (!hasAny) {
            items.push_back({cfg.targetDevice.empty() ? L"No Bluetooth" : Utf8ToUtf16(cfg.targetDevice), 0});
        }

        if (cfg.style == CardStyle::CompactStrip) {
            const float pad = 12.0f * scale;
            const auto& first = items[0];
            drawScaledText(first.name, D2D1::RectF(x + pad, y + 10.0f * scale, x + w * 0.68f, y + 32.0f * scale),
                           11.5f * scale, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkPrimary, alpha));
            wchar_t pBuf[16]{};
            if (hasAny) swprintf_s(pBuf, L"%d%%", first.pct); else swprintf_s(pBuf, L"--");
            drawScaledText(pBuf, D2D1::RectF(x + w * 0.65f, y + 8.0f * scale, x + w - pad, y + 34.0f * scale),
                           16.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, accentCol);

            const D2D1_RECT_F barBg{x + pad, y + 40.0f * scale, x + w - pad, y + 48.0f * scale};
            brush->SetColor(ToD2DColor(pal.stubLine, alpha * 1.4f));
            target->FillRoundedRectangle(D2D1::RoundedRect(barBg, 4.0f * scale, 4.0f * scale), brush);
            if (hasAny) {
                const float fillW = (barBg.right - barBg.left) * (static_cast<float>(first.pct) / 100.0f);
                brush->SetColor(accentCol);
                target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(barBg.left, barBg.top, barBg.left + fillW, barBg.bottom), 4.0f * scale, 4.0f * scale), brush);
            }
            const std::wstring btLine = (items.size() > 1)
                ? (items[1].name + L" · " + std::to_wstring(items[1].pct) + L"%")
                : (hasAny ? L"BLUETOOTH BATTERY" : L"Connect Bluetooth device");
            drawScaledText(btLine, D2D1::RectF(x + pad, y + 53.0f * scale, x + w - pad, y + h - 8.0f * scale),
                           9.5f * scale, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkMuted, alpha));
        } else if (cfg.style == CardStyle::DeskPad) {
            const float pad = 16.0f * scale;
            const float cellW = (w - pad * 2.0f) * 0.5f;
            const float cellH = (h - pad * 2.0f) * 0.5f;
            for (size_t i = 0; i < 4; ++i) {
                const float cx = x + pad + (static_cast<float>(i % 2) + 0.5f) * cellW;
                const float cy = y + pad + (static_cast<float>(i / 2) + 0.5f) * cellH - 6.0f * scale;
                const float ringR = std::min(cellW, cellH) * 0.34f;
                brush->SetColor(ToD2DColor(pal.stubLine, alpha * 1.5f));
                target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), ringR, ringR), brush, 4.5f * scale);
                if (hasAny && i < items.size()) {
                    brush->SetColor(items[i].pct <= 20 ? D2D1::ColorF(1.0f, 0.28f, 0.25f, alpha) : accentCol);
                    DrawCircularArc(target, factory, brush, cx, cy, ringR, 4.5f * scale, static_cast<float>(items[i].pct) / 100.0f);
                    wchar_t pb[12]{};
                    swprintf_s(pb, L"%d%%", items[i].pct);
                    drawScaledText(pb, D2D1::RectF(cx - ringR, cy - 10.0f * scale, cx + ringR, cy + 10.0f * scale),
                                   11.5f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkPrimary, alpha));
                    std::wstring shortName = items[i].name;
                    if (shortName.size() > 11) shortName = shortName.substr(0, 10) + L"…";
                    drawScaledText(shortName, D2D1::RectF(cx - cellW * 0.48f, cy + ringR + 4.0f * scale, cx + cellW * 0.48f, cy + ringR + 18.0f * scale),
                                   8.5f * scale, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkSecondary, alpha));
                } else {
                    brush->SetColor(ToD2DColor(pal.inkMuted, alpha * 0.25f));
                    target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 3.0f * scale, 3.0f * scale), brush);
                }
            }
        } else if (cfg.style == CardStyle::CinemaSlate) {
            wchar_t pb[16]{};
            if (hasAny) swprintf_s(pb, L"%d%%", items[0].pct); else swprintf_s(pb, L"--");
            const D2D1_COLOR_F liq = (hasAny && items[0].pct <= 20) ? D2D1::ColorF(1.0f, 0.30f, 0.28f, alpha) : accentCol;
            drawLiquidGlassVessel(hasAny ? static_cast<float>(items[0].pct) : 8.0f, liq, pb, items[0].name, L"BLUETOOTH");
        } else {
            const float pad = 14.0f * scale;
            drawScaledText(L"BLUETOOTH BATTERY", D2D1::RectF(x + pad, y + 10.0f * scale, x + w - pad, y + 26.0f * scale),
                           9.5f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkMuted, alpha));
            if (!hasAny) {
                drawScaledText(L"No device reporting battery", D2D1::RectF(x + pad, y + 48.0f * scale, x + w - pad, y + 86.0f * scale),
                               11.0f * scale, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkSecondary, alpha));
            } else {
                float ry = y + 32.0f * scale;
                for (size_t i = 0; i < std::min<size_t>(items.size(), 3); ++i) {
                    const auto& it = items[i];
                    drawScaledText(it.name, D2D1::RectF(x + pad, ry, x + w - 58.0f * scale, ry + 18.0f * scale),
                                   11.5f * scale, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkPrimary, alpha));
                    wchar_t pb[12]{};
                    swprintf_s(pb, L"%d%%", it.pct);
                    drawScaledText(pb, D2D1::RectF(x + w - 54.0f * scale, ry, x + w - pad, ry + 18.0f * scale),
                                   11.5f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, accentCol);
                    const D2D1_RECT_F br{x + pad, ry + 20.0f * scale, x + w - pad, ry + 26.0f * scale};
                    brush->SetColor(ToD2DColor(pal.stubLine, alpha * 1.4f));
                    target->FillRoundedRectangle(D2D1::RoundedRect(br, 3.0f * scale, 3.0f * scale), brush);
                    brush->SetColor(it.pct <= 20 ? D2D1::ColorF(1.0f, 0.28f, 0.25f, alpha) : accentCol);
                    target->FillRoundedRectangle(D2D1::RoundedRect(
                        D2D1::RectF(br.left, br.top, br.left + (br.right - br.left) * (static_cast<float>(it.pct) / 100.0f), br.bottom),
                        3.0f * scale, 3.0f * scale), brush);
                    ry += 38.0f * scale;
                }
            }
        }
    }
    // -------------------------------------------------------------------------
    // 2. LAPTOP BATTERY WIDGET (dedicated internal laptop power)
    // -------------------------------------------------------------------------
    else if (isBatt) {
        const int pct = tel.sysBatteryPercent;
        const std::wstring devTitle = tel.hasSystemBattery
            ? (tel.sysCharging ? L"Laptop · Charging" : L"Laptop Battery")
            : L"AC Power";
        std::wstring subLine = L"ON BATTERY";
        if (!tel.hasSystemBattery) {
            subLine = L"NO INTERNAL BATTERY";
        } else if (tel.sysCharging) {
            subLine = L"PLUGGED IN";
        } else if (tel.sysBatteryLifeMinutes > 0) {
            wchar_t tbuf[32]{};
            swprintf_s(tbuf, L"%dh %02dm LEFT", tel.sysBatteryLifeMinutes / 60, tel.sysBatteryLifeMinutes % 60);
            subLine = tbuf;
        }
        wchar_t pb[16]{};
        swprintf_s(pb, L"%d%%", pct);
        const D2D1_COLOR_F liqCol = (pct <= 20 && !tel.sysCharging) ? D2D1::ColorF(1.0f, 0.30f, 0.28f, alpha) : accentCol;

        if (cfg.style == CardStyle::CompactStrip) {
            const float pad = 12.0f * scale;
            drawScaledText(devTitle, D2D1::RectF(x + pad, y + 10.0f * scale, x + w * 0.66f, y + 32.0f * scale),
                           11.5f * scale, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkPrimary, alpha));
            drawScaledText(pb, D2D1::RectF(x + w * 0.62f, y + 8.0f * scale, x + w - pad, y + 34.0f * scale),
                           16.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, liqCol);
            const D2D1_RECT_F barBg{x + pad, y + 40.0f * scale, x + w - pad, y + 48.0f * scale};
            brush->SetColor(ToD2DColor(pal.stubLine, alpha * 1.4f));
            target->FillRoundedRectangle(D2D1::RoundedRect(barBg, 4.0f * scale, 4.0f * scale), brush);
            const float fillW = (barBg.right - barBg.left) * (static_cast<float>(pct) / 100.0f);
            brush->SetColor(liqCol);
            target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(barBg.left, barBg.top, barBg.left + fillW, barBg.bottom), 4.0f * scale, 4.0f * scale), brush);
            drawScaledText(subLine, D2D1::RectF(x + pad, y + 53.0f * scale, x + w - pad, y + h - 8.0f * scale),
                           9.5f * scale, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkMuted, alpha));
        } else if (cfg.style == CardStyle::DeskPad) {
            const float cx = x + w * 0.5f;
            const float cy = y + h * 0.46f;
            const float ringR = 52.0f * scale;
            brush->SetColor(ToD2DColor(pal.stubLine, alpha * 1.5f));
            target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), ringR, ringR), brush, 8.0f * scale);
            brush->SetColor(liqCol);
            DrawCircularArc(target, factory, brush, cx, cy, ringR, 8.0f * scale, static_cast<float>(pct) / 100.0f);
            drawScaledText(L"BATTERY", D2D1::RectF(cx - ringR, cy - 28.0f * scale, cx + ringR, cy - 10.0f * scale),
                           9.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkMuted, alpha));
            drawScaledText(pb, D2D1::RectF(cx - ringR, cy - 12.0f * scale, cx + ringR, cy + 20.0f * scale),
                           25.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkPrimary, alpha));
            drawScaledText(subLine, D2D1::RectF(x + 12.0f * scale, y + h - 30.0f * scale, x + w - 12.0f * scale, y + h - 10.0f * scale),
                           9.5f * scale, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkSecondary, alpha));
        } else if (cfg.style == CardStyle::CinemaSlate) {
            drawLiquidGlassVessel(static_cast<float>(pct), liqCol, pb, devTitle, subLine);
        } else {
            // Style 0: Power Card
            const float pad = 16.0f * scale;
            drawScaledText(L"LAPTOP BATTERY", D2D1::RectF(x + pad, y + 14.0f * scale, x + w - pad, y + 30.0f * scale),
                           10.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkMuted, alpha));
            drawScaledText(pb, D2D1::RectF(x + pad, y + 36.0f * scale, x + w - pad, y + 82.0f * scale),
                           34.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkPrimary, alpha));
            drawScaledText(subLine, D2D1::RectF(x + pad, y + 84.0f * scale, x + w - pad, y + 102.0f * scale),
                           10.0f * scale, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, liqCol);
            const D2D1_RECT_F barBg{x + pad, y + h - 36.0f * scale, x + w - pad, y + h - 20.0f * scale};
            brush->SetColor(ToD2DColor(pal.stubLine, alpha * 1.4f));
            target->FillRoundedRectangle(D2D1::RoundedRect(barBg, 6.0f * scale, 6.0f * scale), brush);
            const float fillW = (barBg.right - barBg.left) * (static_cast<float>(pct) / 100.0f);
            brush->SetColor(liqCol);
            target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(barBg.left, barBg.top, barBg.left + fillW, barBg.bottom), 6.0f * scale, 6.0f * scale), brush);
        }
    }
    // -------------------------------------------------------------------------
    // 3. DISK DRIVE WIDGET (drive picker + Storage Bar / Ring / Liquid Glass / Strip)
    // -------------------------------------------------------------------------
    else if (isDisk) {
        const auto* disk = tel.FindDisk(cfg.targetDrive);
        const float usedPct = disk ? disk->usedPercent : 0.0f;
        const std::wstring driveTag = disk ? Utf8ToUtf16(disk->rootPath + " · " + disk->label) : L"DISK";
        wchar_t valStr[24]{};
        swprintf_s(valStr, L"%.0f%%", usedPct);
        wchar_t freeStr[48]{};
        if (disk) swprintf_s(freeStr, L"%.0f GB FREE / %.0f GB", disk->freeGb, disk->totalGb);
        else swprintf_s(freeStr, L"NO DRIVE");

        if (cfg.style == CardStyle::CompactStrip) {
            const float pad = 12.0f * scale;
            drawScaledText(driveTag, D2D1::RectF(x + pad, y + 10.0f * scale, x + w * 0.72f, y + 32.0f * scale),
                           11.0f * scale, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkPrimary, alpha));
            drawScaledText(valStr, D2D1::RectF(x + w * 0.68f, y + 8.0f * scale, x + w - pad, y + 34.0f * scale),
                           16.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, accentCol);
            const D2D1_RECT_F barBg{x + pad, y + 40.0f * scale, x + w - pad, y + 48.0f * scale};
            brush->SetColor(ToD2DColor(pal.stubLine, alpha * 1.4f));
            target->FillRoundedRectangle(D2D1::RoundedRect(barBg, 4.0f * scale, 4.0f * scale), brush);
            const float fillW = (barBg.right - barBg.left) * (usedPct / 100.0f);
            brush->SetColor(accentCol);
            target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(barBg.left, barBg.top, barBg.left + fillW, barBg.bottom), 4.0f * scale, 4.0f * scale), brush);
            drawScaledText(freeStr, D2D1::RectF(x + pad, y + 53.0f * scale, x + w - pad, y + h - 8.0f * scale),
                           9.5f * scale, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkMuted, alpha));
        } else if (cfg.style == CardStyle::DeskPad) {
            const float cx = x + w * 0.5f;
            const float cy = y + h * 0.46f;
            const float ringR = 52.0f * scale;
            brush->SetColor(ToD2DColor(pal.stubLine, alpha * 1.5f));
            target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), ringR, ringR), brush, 8.0f * scale);
            brush->SetColor(accentCol);
            DrawCircularArc(target, factory, brush, cx, cy, ringR, 8.0f * scale, usedPct / 100.0f);
            drawScaledText(disk ? Utf8ToUtf16(disk->rootPath) : L"DISK",
                           D2D1::RectF(cx - ringR, cy - 28.0f * scale, cx + ringR, cy - 10.0f * scale),
                           9.5f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkMuted, alpha));
            drawScaledText(valStr, D2D1::RectF(cx - ringR, cy - 12.0f * scale, cx + ringR, cy + 20.0f * scale),
                           25.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkPrimary, alpha));
            drawScaledText(freeStr, D2D1::RectF(x + 12.0f * scale, y + h - 30.0f * scale, x + w - 12.0f * scale, y + h - 10.0f * scale),
                           9.0f * scale, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkSecondary, alpha));
        } else if (cfg.style == CardStyle::CinemaSlate) {
            drawLiquidGlassVessel(usedPct, accentCol, valStr, driveTag, freeStr);
        } else {
            // Storage Bar card
            const float pad = 16.0f * scale;
            drawScaledText(driveTag, D2D1::RectF(x + pad, y + 14.0f * scale, x + w - pad, y + 32.0f * scale),
                           10.5f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, accentCol);
            drawScaledText(valStr, D2D1::RectF(x + pad, y + 38.0f * scale, x + w - pad, y + 82.0f * scale),
                           32.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkPrimary, alpha));
            drawScaledText(freeStr, D2D1::RectF(x + pad, y + 84.0f * scale, x + w - pad, y + 104.0f * scale),
                           10.0f * scale, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkSecondary, alpha));
            const D2D1_RECT_F barBg{x + pad, y + h - 36.0f * scale, x + w - pad, y + h - 20.0f * scale};
            brush->SetColor(ToD2DColor(pal.stubLine, alpha * 1.4f));
            target->FillRoundedRectangle(D2D1::RoundedRect(barBg, 6.0f * scale, 6.0f * scale), brush);
            const float fillW = (barBg.right - barBg.left) * (usedPct / 100.0f);
            brush->SetColor(accentCol);
            target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(barBg.left, barBg.top, barBg.left + fillW, barBg.bottom), 6.0f * scale, 6.0f * scale), brush);
        }
    }
    // -------------------------------------------------------------------------
    // 4. CPU & RAM MONITORS (RAM also gets Liquid Glass on CinemaSlate!)
    // -------------------------------------------------------------------------
    else {
        const float metricPct = isCpu ? tel.cpuPercent : tel.ramPercent;
        const std::wstring headerLbl = isCpu ? L"CPU" : L"MEMORY";
        wchar_t valStr[24]{};
        swprintf_s(valStr, L"%.0f%%", metricPct);
        wchar_t subStr[64]{};
        if (isCpu) {
            swprintf_s(subStr, L"%d CORES", tel.cpuCores);
        } else {
            swprintf_s(subStr, L"%.1f / %.0f GB", tel.ramUsedGb, tel.ramTotalGb);
        }
        const auto& hist = isCpu ? tel.cpuHistory : tel.ramHistory;

        if (cfg.style == CardStyle::CompactStrip) {
            const float pad = 14.0f * scale;
            drawScaledText(headerLbl, D2D1::RectF(x + pad, y + 12.0f * scale, x + 90.0f * scale, y + 30.0f * scale),
                           10.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkMuted, alpha));
            drawScaledText(valStr, D2D1::RectF(x + pad, y + 28.0f * scale, x + 100.0f * scale, y + 60.0f * scale),
                           24.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkPrimary, alpha));
            drawScaledText(subStr, D2D1::RectF(x + 110.0f * scale, y + 10.0f * scale, x + w - pad, y + 26.0f * scale),
                           9.0f * scale, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, ToD2DColor(pal.inkMuted, alpha));
            DrawSparklineArea(target, factory, brush, hist,
                              D2D1::RectF(x + 108.0f * scale, y + 30.0f * scale, x + w - pad, y + h - 12.0f * scale),
                              accentCol, alpha);
        } else if (cfg.style == CardStyle::DeskPad) {
            // Gauge Ring
            const float cx = x + w * 0.5f;
            const float cy = y + h * 0.46f;
            const float ringR = 52.0f * scale;
            brush->SetColor(ToD2DColor(pal.stubLine, alpha * 1.5f));
            target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), ringR, ringR), brush, 8.0f * scale);
            brush->SetColor(accentCol);
            DrawCircularArc(target, factory, brush, cx, cy, ringR, 8.0f * scale, metricPct / 100.0f);
            drawScaledText(headerLbl, D2D1::RectF(cx - ringR, cy - 28.0f * scale, cx + ringR, cy - 10.0f * scale),
                           9.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkMuted, alpha));
            drawScaledText(valStr, D2D1::RectF(cx - ringR, cy - 12.0f * scale, cx + ringR, cy + 20.0f * scale),
                           25.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkPrimary, alpha));
            drawScaledText(subStr, D2D1::RectF(x + 12.0f * scale, y + h - 30.0f * scale, x + w - 12.0f * scale, y + h - 10.0f * scale),
                           10.0f * scale, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, ToD2DColor(pal.inkSecondary, alpha));
        } else if (cfg.style == CardStyle::CinemaSlate) {
            drawLiquidGlassVessel(metricPct, accentCol, valStr, isCpu ? L"CPU Load" : L"Memory Used", subStr);
        } else {
            // Style 0: Activity / Memory Graph
            const float pad = 14.0f * scale;
            drawScaledText(headerLbl, D2D1::RectF(x + pad, y + 12.0f * scale, x + 120.0f * scale, y + 28.0f * scale),
                           10.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkMuted, alpha));
            drawScaledText(subStr, D2D1::RectF(x + 90.0f * scale, y + 12.0f * scale, x + w - pad, y + 28.0f * scale),
                           9.5f * scale, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, ToD2DColor(pal.inkSecondary, alpha));
            drawScaledText(valStr, D2D1::RectF(x + pad, y + 28.0f * scale, x + w - pad, y + 64.0f * scale),
                           28.0f * scale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, ToD2DColor(pal.inkPrimary, alpha));

            const D2D1_RECT_F graphR{x + pad, y + 70.0f * scale, x + w - pad, y + h - 16.0f * scale};
            brush->SetColor(ToD2DColor(pal.posterBg, alpha));
            target->FillRoundedRectangle(D2D1::RoundedRect(graphR, 6.0f * scale, 6.0f * scale), brush);
            DrawSparklineArea(target, factory, brush, hist, graphR, accentCol, alpha);
            brush->SetColor(ToD2DColor(pal.border, alpha));
            target->DrawRoundedRectangle(D2D1::RoundedRect(graphR, 6.0f * scale, 6.0f * scale), brush, 0.8f);
        }
    }

    brush->SetColor(ToD2DColor(pal.border, alpha));
    target->DrawRoundedRectangle(rr, brush, 1.0f);

    if (isPlacingMode) {
        ComPtr<ID2D1StrokeStyle> dashPin;
        const float dashes[2]{5.0f, 4.0f};
        factory->CreateStrokeStyle(
            D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                                        D2D1_LINE_JOIN_MITER, 10.0f, D2D1_DASH_STYLE_CUSTOM, 0.0f),
            dashes, 2, &dashPin);
        brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.88f));
        target->DrawRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(x - 4.0f, y - 4.0f, x + w + 4.0f, y + h + 4.0f), rad + 3.0f, rad + 3.0f),
            brush, 1.6f, dashPin.Get());
    }
}

void CouponRenderer::RenderWidget(ID2D1RenderTarget* target,
                                  D2dContext& ctx,
                                  const WidgetConfig& cfg,
                                  const CountdownStatus& status,
                                  const SystemTelemetrySnapshot& telemetry,
                                  const WidgetRenderState& state,
                                  float originX,
                                  float originY) {
    if (!target) return;

    const auto metrics = GetWidgetMetrics(cfg);
    const float w = metrics.cardWidth;
    const float h = metrics.cardHeight;
    const float scale = (cfg.style == CardStyle::CompactStrip) ? (w / 256.0f) : (w / 224.0f);
    const float alpha = std::clamp(cfg.opacity, 0.15f, 1.0f);
    const auto pal = ResolveWidgetPalette(cfg);

    const float x = originX;
    const float y = originY;

    ComPtr<ID2D1Factory> baseFactory;
    target->GetFactory(&baseFactory);
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(target->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), &brush))) return;

    if (cfg.kind != WidgetKind::Countdown) {
        const float baseW = (cfg.style == CardStyle::CompactStrip)
            ? 248.0f
            : ((cfg.style == CardStyle::DeskPad)
                ? (cfg.kind == WidgetKind::BluetoothMonitor ? 206.0f : 184.0f)
                : ((cfg.style == CardStyle::CinemaSlate) ? 192.0f : 228.0f));
        RenderTelemetryWidget(target, baseFactory.Get(), ctx.dwriteFactory(), brush.Get(),
                              cfg, pal, telemetry, state.wavePhase, state.isPlacingMode, x, y, w, h,
                              w / baseW, alpha);
        return;
    }

    auto drawPosterArea = [&](D2D1_RECT_F posterRect, float radius, bool drawLabels) {
        const D2D1_ROUNDED_RECT posterRounded = D2D1::RoundedRect(posterRect, radius, radius);
        ComPtr<ID2D1RoundedRectangleGeometry> posterClip;
        if (!SUCCEEDED(baseFactory->CreateRoundedRectangleGeometry(posterRounded, &posterClip))) return;

        target->PushLayer(D2D1::LayerParameters(posterRect, posterClip.Get()), nullptr);
        brush->SetColor(ToD2DColor(pal.posterBg, alpha));
        target->FillRectangle(posterRect, brush.Get());

        bool hasPoster = false;
        if (!cfg.posterPath.empty()) {
            if (auto wicSrc = ctx.LoadCachedWicImage(cfg.posterPath, 320)) {
                ComPtr<ID2D1Bitmap> d2dBmp;
                if (SUCCEEDED(target->CreateBitmapFromWicBitmap(wicSrc.Get(), nullptr, &d2dBmp))) {
                    const auto bmpSz = d2dBmp->GetSize();
                    if (bmpSz.width > 0 && bmpSz.height > 0) {
                        const float boxW = posterRect.right - posterRect.left;
                        const float boxH = posterRect.bottom - posterRect.top;
                        const float sc = std::max(boxW / bmpSz.width, boxH / bmpSz.height);
                        const float drawW = bmpSz.width * sc;
                        const float drawH = bmpSz.height * sc;
                        const float drawX = posterRect.left + (boxW - drawW) * 0.5f;
                        const float drawY = posterRect.top + (boxH - drawH) * 0.42f;
                        target->DrawBitmap(
                            d2dBmp.Get(),
                            D2D1::RectF(drawX, drawY, drawX + drawW, drawY + drawH),
                            alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                        hasPoster = true;
                    }
                }
            }
        }

        if (!hasPoster) {
            const float cx = (posterRect.left + posterRect.right) * 0.5f;
            const float cy = posterRect.top + (posterRect.bottom - posterRect.top) * 0.44f;
            const float r = std::min(22.0f * scale, (posterRect.bottom - posterRect.top) * 0.28f);
            brush->SetColor(ToD2DColor(pal.accent, alpha * 0.22f));
            target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush.Get(), 1.4f);
            brush->SetColor(ToD2DColor(pal.accent, alpha * 0.40f));
            target->DrawLine(D2D1::Point2F(cx - r * 0.35f, cy), D2D1::Point2F(cx + r * 0.35f, cy), brush.Get(), 1.4f);
            target->DrawLine(D2D1::Point2F(cx, cy - r * 0.35f), D2D1::Point2F(cx, cy + r * 0.35f), brush.Get(), 1.4f);
        }

        if (drawLabels) {
            ComPtr<ID2D1GradientStopCollection> stops;
            D2D1_GRADIENT_STOP gradStops[3]{
                {0.0f, D2D1::ColorF(0.03f, 0.03f, 0.04f, 0.0f)},
                {0.55f, D2D1::ColorF(0.03f, 0.03f, 0.04f, 0.46f * alpha)},
                {1.0f, D2D1::ColorF(0.03f, 0.03f, 0.04f, 0.90f * alpha)},
            };
            if (SUCCEEDED(target->CreateGradientStopCollection(gradStops, 3, &stops))) {
                ComPtr<ID2D1LinearGradientBrush> lgb;
                const float gradTop = posterRect.top + (posterRect.bottom - posterRect.top) * 0.34f;
                if (SUCCEEDED(target->CreateLinearGradientBrush(
                        D2D1::LinearGradientBrushProperties(
                            D2D1::Point2F(0, gradTop), D2D1::Point2F(0, posterRect.bottom)),
                        stops.Get(), &lgb))) {
                    target->FillRectangle(D2D1::RectF(posterRect.left, gradTop, posterRect.right, posterRect.bottom), lgb.Get());
                }
            }

            const std::wstring titleW = Utf8ToUtf16(cfg.title.empty() ? "Countdown" : cfg.title);
            const D2D1_COLOR_F titleColor = pal.isLight ? D2D1::ColorF(0.97f, 0.97f, 0.98f, alpha)
                                                        : ToD2DColor(pal.inkPrimary, alpha);
            const D2D1_COLOR_F eyeColor = pal.isLight ? D2D1::ColorF(0.84f, 0.84f, 0.88f, alpha)
                                                      : ToD2DColor(pal.accent, alpha * 0.88f);

            if (!cfg.eyebrow.empty()) {
                const std::wstring eyebrowW = Utf8ToUtf16(cfg.eyebrow);
                brush->SetColor(eyeColor);
                const D2D1_RECT_F eyeRect = D2D1::RectF(
                    posterRect.left + 10.0f * scale, posterRect.bottom - 38.0f * scale,
                    posterRect.right - 10.0f * scale, posterRect.bottom - 24.0f * scale);
                target->DrawText(eyebrowW.c_str(), static_cast<UINT32>(eyebrowW.size()), fmtEyebrow_.Get(), eyeRect, brush.Get());
            }

            ComPtr<IDWriteTextLayout> titleLayout;
            const float titleSz = std::max(11.5f, 14.5f * std::clamp(0.45f + 0.55f * scale, 0.78f, 1.45f));
            if (SUCCEEDED(ctx.dwriteFactory()->CreateTextLayout(
                    titleW.c_str(), static_cast<UINT32>(titleW.size()), fmtTitle_.Get(),
                    (posterRect.right - posterRect.left) - 18.0f * scale, std::max(20.0f, 22.0f * scale), &titleLayout))) {
                DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
                ComPtr<IDWriteInlineObject> ellipsis;
                ctx.dwriteFactory()->CreateEllipsisTrimmingSign(fmtTitle_.Get(), &ellipsis);
                titleLayout->SetTrimming(&trim, ellipsis.Get());
                titleLayout->SetFontSize(titleSz, DWRITE_TEXT_RANGE{0, static_cast<UINT32>(titleW.size())});
                brush->SetColor(titleColor);
                target->DrawTextLayout(
                    D2D1::Point2F(posterRect.left + 9.0f * scale, posterRect.bottom - std::max(23.0f, 26.0f * scale)),
                    titleLayout.Get(), brush.Get());
            }
        }
        target->PopLayer();
        brush->SetColor(ToD2DColor(pal.border, alpha * 1.15f));
        target->DrawRoundedRectangle(posterRounded, brush.Get(), 0.9f);
    };

    const int displayNum = status.isPassed ? -status.daysLeft : status.daysLeft;

    if (cfg.style == CardStyle::CompactStrip) {
        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), 11.0f * scale, 11.0f * scale);
        brush->SetColor(ToD2DColor(pal.cardBg, alpha));
        target->FillRoundedRectangle(rr, brush.Get());

        const float pad = 10.0f * scale;
        const float thumbSz = h - pad * 2.0f;
        drawPosterArea(D2D1::RectF(x + pad, y + pad, x + pad + thumbSz, y + pad + thumbSz), 8.0f * scale, false);

        const float rx = x + pad + thumbSz + 14.0f * scale;
        const float rrEdge = x + w - 14.0f * scale;
        const std::wstring titleW = Utf8ToUtf16(cfg.title.empty() ? "Countdown" : cfg.title);
        const float textMul = std::clamp(0.45f + 0.55f * scale, 0.78f, 1.45f);
        ComPtr<IDWriteTextLayout> titleLayout;
        if (SUCCEEDED(ctx.dwriteFactory()->CreateTextLayout(
                titleW.c_str(), static_cast<UINT32>(titleW.size()), fmtTitle_.Get(),
                rrEdge - rx, std::max(20.0f, 22.0f * scale), &titleLayout))) {
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            ComPtr<IDWriteInlineObject> ellipsis;
            ctx.dwriteFactory()->CreateEllipsisTrimmingSign(fmtTitle_.Get(), &ellipsis);
            titleLayout->SetTrimming(&trim, ellipsis.Get());
            titleLayout->SetFontSize(std::max(11.5f, 13.5f * textMul), DWRITE_TEXT_RANGE{0, static_cast<UINT32>(titleW.size())});
            brush->SetColor(ToD2DColor(pal.inkPrimary, alpha));
            target->DrawTextLayout(D2D1::Point2F(rx, y + pad - 2.0f * scale), titleLayout.Get(), brush.Get());
        }

        const std::string sub = status.formattedDateBadge + (cfg.cycle == CycleMode::Yearly ? "  YEARLY" : "");
        const std::wstring subW = Utf8ToUtf16(sub);
        brush->SetColor(ToD2DColor(pal.inkMuted, alpha));
        fmtSub_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        target->DrawText(subW.c_str(), static_cast<UINT32>(subW.size()), fmtSub_.Get(),
                         D2D1::RectF(rx, y + pad + std::max(18.0f, 20.0f * scale), rrEdge, y + pad + std::max(33.0f, 35.0f * scale)), brush.Get());
        fmtSub_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);

        char numBuf[16]{};
        if (displayNum >= 0 && displayNum < 10) std::snprintf(numBuf, sizeof(numBuf), "0%d", displayNum);
        else std::snprintf(numBuf, sizeof(numBuf), "%d", displayNum);
        const std::wstring numW = Utf8ToUtf16(numBuf);
        ComPtr<IDWriteTextLayout> numLayout;
        if (SUCCEEDED(ctx.dwriteFactory()->CreateTextLayout(
                numW.c_str(), static_cast<UINT32>(numW.size()), fmtNumber_.Get(),
                std::max(56.0f, 90.0f * scale), std::max(30.0f, 40.0f * scale), &numLayout))) {
            numLayout->SetFontSize(std::max(21.0f, 29.0f * textMul), DWRITE_TEXT_RANGE{0, static_cast<UINT32>(numW.size())});
            brush->SetColor(ToD2DColor(status.isToday ? pal.accent : pal.inkPrimary, alpha));
            target->DrawTextLayout(D2D1::Point2F(rx, y + h - std::max(36.0f, 44.0f * scale)), numLayout.Get(), brush.Get());
        }

        const wchar_t* tagTxt = status.isToday ? L"TODAY" : (status.isPassed ? L"DAYS AGO" : L"DAYS LEFT");
        brush->SetColor(ToD2DColor(pal.inkSecondary, alpha));
        target->DrawText(tagTxt, static_cast<UINT32>(wcslen(tagTxt)), fmtLabel_.Get(),
                         D2D1::RectF(rx + std::max(34.0f, 42.0f * textMul), y + h - std::max(24.0f, 29.0f * scale), rrEdge, y + h - std::max(10.0f, 13.0f * scale)), brush.Get());

        brush->SetColor(ToD2DColor(pal.border, alpha));
        target->DrawRoundedRectangle(rr, brush.Get(), 1.0f);
        if (state.isPlacingMode) {
            brush->SetColor(D2D1::ColorF(1, 1, 1, 0.85f));
            target->DrawRoundedRectangle(rr, brush.Get(), 1.5f);
        }
        return;
    }

    const float stubH = (cfg.style == CardStyle::CinemaSlate) ? 0.0f : 30.0f * scale;
    const float perfY = y + h * 0.755f;
    ComPtr<ID2D1PathGeometry> cardGeo = (cfg.style == CardStyle::CouponTop)
        ? BuildCouponCardGeometry(baseFactory.Get(), x, y, w, h, perfY)
        : BuildRoundedCardGeometry(baseFactory.Get(), x, y, w, h, 10.0f * scale);
    if (!cardGeo) return;

    target->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), cardGeo.Get()), nullptr);

    brush->SetColor(ToD2DColor(pal.cardBg, alpha));
    target->FillRectangle(D2D1::RectF(x, y, x + w, y + h), brush.Get());

    if (cfg.style == CardStyle::CouponTop || cfg.style == CardStyle::DeskPad) {
        brush->SetColor(ToD2DColor(pal.stubBg, alpha));
        target->FillRectangle(D2D1::RectF(x, y, x + w, y + stubH), brush.Get());
        brush->SetColor(ToD2DColor(pal.stubLine, alpha));
        target->DrawLine(D2D1::Point2F(x + 8.0f, y + stubH), D2D1::Point2F(x + w - 8.0f, y + stubH), brush.Get(), 0.75f);
    }

    if (cfg.style == CardStyle::CouponTop) {
        brush->SetColor(ToD2DColor(pal.punchHole, alpha));
        target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 15.0f * scale, y + 17.0f * scale), 2.1f * scale, 2.1f * scale), brush.Get());
        brush->SetColor(ToD2DColor(pal.inkMuted, alpha * 0.45f));
        target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 23.0f * scale, y + 17.0f * scale), 2.1f * scale, 2.1f * scale), brush.Get());
    } else if (cfg.style == CardStyle::DeskPad) {
        const float ringY = y + 15.0f * scale;
        for (float rx : {x + w * 0.28f, x + w * 0.72f}) {
            brush->SetColor(ToD2DColor(pal.punchHole, alpha));
            target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(rx, ringY), 4.2f * scale, 4.2f * scale), brush.Get());
            brush->SetColor(ToD2DColor(pal.inkSecondary, alpha * 0.65f));
            target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(rx, ringY), 4.2f * scale, 4.2f * scale), brush.Get(), 1.3f);
        }
    }

    if (cfg.cycle == CycleMode::Yearly && cfg.style != CardStyle::CinemaSlate) {
        const wchar_t* tag = L"YEARLY";
        brush->SetColor(ToD2DColor(pal.inkMuted, alpha));
        target->DrawText(tag, 6, fmtStub_.Get(),
                         D2D1::RectF(x + 34.0f * scale, y + 6.0f * scale, x + w - 12.0f * scale, y + stubH - 2.0f),
                         brush.Get());
    }

    const float pPadX = 11.0f * scale;
    const float pTop = (cfg.style == CardStyle::CinemaSlate) ? (y + 11.0f * scale) : (y + stubH + 8.0f * scale);
    const float pBottom = perfY - 10.0f * scale;
    drawPosterArea(D2D1::RectF(x + pPadX, pTop, x + w - pPadX, pBottom), 8.0f * scale, true);

    if (cfg.style == CardStyle::CouponTop || cfg.style == CardStyle::DeskPad) {
        ComPtr<ID2D1StrokeStyle> dashedStyle;
        const float dashes[2]{3.2f, 4.0f};
        D2D1_STROKE_STYLE_PROPERTIES ssp = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
            D2D1_LINE_JOIN_MITER, 10.0f, D2D1_DASH_STYLE_CUSTOM, 0.0f);
        if (SUCCEEDED(baseFactory->CreateStrokeStyle(ssp, dashes, 2, &dashedStyle))) {
            brush->SetColor(ToD2DColor(pal.inkMuted, alpha * 0.55f));
            target->DrawLine(D2D1::Point2F(x + 11.0f, perfY), D2D1::Point2F(x + w - 11.0f, perfY),
                             brush.Get(), 1.1f, dashedStyle.Get());
        }
    } else {
        brush->SetColor(ToD2DColor(pal.stubLine, alpha));
        target->DrawLine(D2D1::Point2F(x + 14.0f, perfY), D2D1::Point2F(x + w - 14.0f, perfY), brush.Get(), 0.8f);
    }

    auto drawCounterContent = [&](float dy, int dayNum, bool isTodayState, bool isPassedState, float localAlpha, bool showYesterdayTag) {
        const float botTop = perfY + 4.0f * scale + dy;
        const float botBottom = y + h - 6.0f * scale + dy;
        const float leftX = x + 14.0f * scale;
        const float rightX = x + w - 14.0f * scale;

        char numBuf[16]{};
        if (dayNum >= 0 && dayNum < 10) std::snprintf(numBuf, sizeof(numBuf), "0%d", dayNum);
        else std::snprintf(numBuf, sizeof(numBuf), "%d", dayNum);
        const std::wstring numW = Utf8ToUtf16(numBuf);

        ComPtr<IDWriteTextLayout> numLayout;
        if (SUCCEEDED(ctx.dwriteFactory()->CreateTextLayout(
                numW.c_str(), static_cast<UINT32>(numW.size()), fmtNumber_.Get(),
                std::max(72.0f, 105.0f * scale), (botBottom - botTop), &numLayout))) {
            const float numSz = std::max(22.0f, 30.0f * std::clamp(0.45f + 0.55f * scale, 0.78f, 1.45f));
            numLayout->SetFontSize(numSz, DWRITE_TEXT_RANGE{0, static_cast<UINT32>(numW.size())});
            brush->SetColor(ToD2DColor(isTodayState ? pal.accent : pal.inkPrimary, alpha * localAlpha));
            target->DrawTextLayout(D2D1::Point2F(leftX, botTop + 2.0f * scale), numLayout.Get(), brush.Get());
        }

        if (isTodayState) {
            const float bw = 74.0f * scale;
            const float bh = 22.0f * scale;
            const D2D1_ROUNDED_RECT badgeRr = D2D1::RoundedRect(
                D2D1::RectF(rightX - bw, botTop + 14.0f * scale, rightX, botTop + 14.0f * scale + bh),
                5.0f * scale, 5.0f * scale);
            brush->SetColor(ToD2DColor(pal.accent, alpha * localAlpha * 0.16f));
            target->FillRoundedRectangle(badgeRr, brush.Get());
            brush->SetColor(ToD2DColor(pal.accent, alpha * localAlpha * 0.72f));
            target->DrawRoundedRectangle(badgeRr, brush.Get(), 1.0f);

            const std::wstring bTxt = L"OUT TODAY";
            brush->SetColor(ToD2DColor(pal.inkPrimary, alpha * localAlpha));
            target->DrawText(bTxt.c_str(), static_cast<UINT32>(bTxt.size()), fmtBadge_.Get(), badgeRr.rect, brush.Get());
        } else {
            const wchar_t* mainLbl = showYesterdayTag
                ? L"YESTERDAY"
                : (isPassedState ? L"DAYS AGO" : L"DAYS LEFT");
            const D2D1_RECT_F lblRect = D2D1::RectF(x + 90.0f * scale, botTop + 12.0f * scale,
                                                    rightX, botTop + 26.0f * scale);
            brush->SetColor(ToD2DColor(pal.inkSecondary, alpha * localAlpha));
            target->DrawText(mainLbl, static_cast<UINT32>(wcslen(mainLbl)), fmtLabel_.Get(), lblRect, brush.Get());

            const std::string subStr = showYesterdayTag
                ? "UPDATING..."
                : (status.formattedDateBadge + (cfg.cycle == CycleMode::Yearly ? "  YEARLY" : ""));
            const std::wstring subW = Utf8ToUtf16(subStr);
            const D2D1_RECT_F subRect = D2D1::RectF(x + 85.0f * scale, botTop + 27.0f * scale,
                                                    rightX, botTop + 42.0f * scale);
            brush->SetColor(ToD2DColor(pal.inkMuted, alpha * localAlpha));
            target->DrawText(subW.c_str(), static_cast<UINT32>(subW.size()), fmtSub_.Get(), subRect, brush.Get());
        }
    };

    if (state.tearProgress > 0.001f && state.tearProgress < 0.999f &&
        cfg.animStyle == TearAnimStyle::QuickFade) {
        const float p = EaseOutCubic(state.tearProgress);
        drawCounterContent((1.0f - p) * 6.0f * scale, displayNum, status.isToday, status.isPassed, p, false);
        drawCounterContent(-p * 6.0f * scale, displayNum + 1, false, false, 1.0f - p, false);
    } else if (state.tearProgress > 0.001f && state.tearProgress < 0.999f &&
               cfg.animStyle == TearAnimStyle::FlipFold) {
        const float p = state.tearProgress;
        if (p < 0.5f) {
            const float f = std::cos(p * kPi);
            D2D1_MATRIX_3X2_F prevTf;
            target->GetTransform(&prevTf);
            target->SetTransform(
                D2D1::Matrix3x2F::Scale(1.0f, std::max(0.05f, f), D2D1::Point2F(x + w * 0.5f, perfY)) * prevTf);
            drawCounterContent(0.0f, displayNum + 1, false, false, 1.0f, false);
            target->SetTransform(prevTf);
        } else {
            const float f = std::sin((p - 0.5f) * kPi);
            D2D1_MATRIX_3X2_F prevTf;
            target->GetTransform(&prevTf);
            target->SetTransform(
                D2D1::Matrix3x2F::Scale(1.0f, std::max(0.05f, f), D2D1::Point2F(x + w * 0.5f, perfY)) * prevTf);
            drawCounterContent(0.0f, displayNum, status.isToday, status.isPassed, 1.0f, false);
            target->SetTransform(prevTf);
        }
    } else {
        drawCounterContent(0.0f, displayNum, status.isToday, status.isPassed, 1.0f, false);
    }

    if (state.finaleProgress > 0.001f && state.finaleProgress < 0.999f) {
        const float p = state.finaleProgress;
        const float sweepX = Lerp(x - w * 0.4f, x + w * 1.4f, EaseOutCubic(p));
        const float sheenFade = std::sin(p * kPi);
        D2D1_MATRIX_3X2_F prevTf;
        target->GetTransform(&prevTf);
        target->SetTransform(
            D2D1::Matrix3x2F::Rotation(18.0f, D2D1::Point2F(sweepX, y + h * 0.5f)) * prevTf);
        brush->SetColor(ToD2DColor(pal.accent, 0.22f * sheenFade * alpha));
        target->FillRectangle(D2D1::RectF(sweepX - 22.0f, y - 40.0f, sweepX + 22.0f, y + h + 40.0f), brush.Get());
        target->SetTransform(prevTf);

        const float cx = x + w * 0.5f;
        const float cy = y + stubH + (perfY - y - stubH) * 0.45f;
        for (int k = 0; k < 8; ++k) {
            const float ang = static_cast<float>(k) * (kPi * 0.25f) + p * 0.4f;
            const float r0 = Lerp(16.0f, 52.0f, EaseOutCubic(p)) * scale;
            const float r1 = r0 + 10.0f * scale;
            brush->SetColor(ToD2DColor(pal.accent, sheenFade * 0.85f * alpha));
            target->DrawLine(D2D1::Point2F(cx + std::cos(ang) * r0, cy + std::sin(ang) * r0),
                             D2D1::Point2F(cx + std::cos(ang) * r1, cy + std::sin(ang) * r1), brush.Get(), 1.8f);
        }
    }

    target->PopLayer();
    brush->SetColor(ToD2DColor(pal.border, alpha));
    target->DrawGeometry(cardGeo.Get(), brush.Get(), 1.0f);

    if (state.tearProgress > 0.001f && state.tearProgress < 0.999f &&
        cfg.animStyle == TearAnimStyle::PageTear) {
        const float tp = state.tearProgress;
        const float dropY = EaseInQuad(tp) * 44.0f * scale;
        const float slideX = tp * -8.0f * scale;
        const float angle = Lerp(0.0f, -6.8f, EaseOutCubic(tp));
        const float flapAlpha = (1.0f - EaseInQuad(tp)) * alpha;

        D2D1_MATRIX_3X2_F prevTf;
        target->GetTransform(&prevTf);
        target->SetTransform(
            D2D1::Matrix3x2F::Translation(slideX, dropY) *
            D2D1::Matrix3x2F::Rotation(angle, D2D1::Point2F(x + w * 0.72f, perfY + dropY)) *
            prevTf);

        const float flapH = (y + h) - perfY;
        const D2D1_ROUNDED_RECT flapRr = D2D1::RoundedRect(
            D2D1::RectF(x + 2.0f, perfY, x + w - 2.0f, perfY + flapH), 9.0f, 9.0f);

        brush->SetColor(D2D1::ColorF(0, 0, 0, 0.42f * flapAlpha));
        target->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(flapRr.rect.left - 2.0f, flapRr.rect.top + 5.0f,
                                          flapRr.rect.right + 2.0f, flapRr.rect.bottom + 8.0f),
                              9.0f, 9.0f),
            brush.Get());

        brush->SetColor(ToD2DColor(pal.stubBg, flapAlpha));
        target->FillRoundedRectangle(flapRr, brush.Get());
        brush->SetColor(ToD2DColor(pal.border, flapAlpha));
        target->DrawRoundedRectangle(flapRr, brush.Get(), 1.0f);

        drawCounterContent(0.0f, displayNum + 1, false, false, flapAlpha, true);
        target->SetTransform(prevTf);
    }

    if (state.isPlacingMode) {
        ComPtr<ID2D1StrokeStyle> dashPin;
        const float dashes[2]{5.0f, 4.0f};
        baseFactory->CreateStrokeStyle(
            D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                                        D2D1_LINE_JOIN_MITER, 10.0f, D2D1_DASH_STYLE_CUSTOM, 0.0f),
            dashes, 2, &dashPin);

        brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.85f));
        target->DrawRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(x - 5.0f, y - 5.0f, x + w + 5.0f, y + h + 5.0f), 14.0f, 14.0f),
            brush.Get(), 1.5f, dashPin.Get());

        const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(
            D2D1::RectF(x + w * 0.5f - 62.0f, y - 20.0f, x + w * 0.5f + 62.0f, y - 2.0f),
            9.0f, 9.0f);
        brush->SetColor(D2D1::ColorF(0.08f, 0.08f, 0.11f, 0.94f));
        target->FillRoundedRectangle(pill, brush.Get());
        brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.90f));
        target->DrawRoundedRectangle(pill, brush.Get(), 1.0f);
        const wchar_t* pinMsg = L"DRAG TO MOVE · PIN";
        target->DrawText(pinMsg, static_cast<UINT32>(wcslen(pinMsg)), fmtBadge_.Get(), pill.rect, brush.Get());
    }
}

} // namespace inex
