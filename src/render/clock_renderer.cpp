#include "clock_renderer.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace inex {

namespace {

constexpr float kPi = 3.14159265f;

[[nodiscard]] D2D1_COLOR_F RgbHexToD2D(uint32_t hex, float alpha = 1.0f) noexcept {
    return D2D1::ColorF(
        static_cast<float>((hex >> 16) & 0xFFu) / 255.0f,
        static_cast<float>((hex >> 8) & 0xFFu) / 255.0f,
        static_cast<float>(hex & 0xFFu) / 255.0f,
        alpha);
}

[[nodiscard]] float RgbLum(uint32_t hex) noexcept {
    const float r = static_cast<float>((hex >> 16) & 0xFFu) / 255.0f;
    const float g = static_cast<float>((hex >> 8) & 0xFFu) / 255.0f;
    const float b = static_cast<float>(hex & 0xFFu) / 255.0f;
    return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

[[nodiscard]] bool IsLightRgb(uint32_t hex) noexcept {
    return RgbLum(hex) > 0.52f;
}

[[nodiscard]] D2D1_COLOR_F ResolveClockFgColor(const DesktopClockConfig& clk, bool lightSurf, float alpha) noexcept {
    const float fgLum = RgbLum(clk.fgRgb);
    if (clk.wallpaperPath.empty() && clk.wallpaperPreset == 0) {
        const float bgLum = RgbLum(clk.bgRgb);
        const float hi = std::max(fgLum, bgLum) + 0.05f;
        const float lo = std::min(fgLum, bgLum) + 0.05f;
        if ((hi / lo) < 2.6f) {
            return lightSurf
                ? D2D1::ColorF(0.08f, 0.11f, 0.16f, alpha)
                : D2D1::ColorF(0.95f, 0.96f, 0.99f, alpha);
        }
    } else {
        if (lightSurf && fgLum > 0.54f) return D2D1::ColorF(0.08f, 0.11f, 0.16f, alpha);
        if (!lightSurf && fgLum < 0.22f) return D2D1::ColorF(0.95f, 0.96f, 0.99f, alpha);
    }
    return RgbHexToD2D(clk.fgRgb, alpha);
}

void DrawD2DText(ID2D1RenderTarget* target,
                 IDWriteFactory* dw,
                 ID2D1SolidColorBrush* brush,
                 const wchar_t* text,
                 D2D1_RECT_F rect,
                 float ptSize,
                 DWRITE_FONT_WEIGHT weight,
                 DWRITE_TEXT_ALIGNMENT align,
                 D2D1_COLOR_F col,
                 const wchar_t* face = L"Segoe UI") {
    if (!dw || !text || !text[0]) return;
    ComPtr<IDWriteTextFormat> fmt;
    if (FAILED(dw->CreateTextFormat(face, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                    DWRITE_FONT_STRETCH_NORMAL, std::max(7.0f, ptSize), L"en-US", &fmt))) {
        return;
    }
    fmt->SetTextAlignment(align);
    fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    brush->SetColor(col);
    target->DrawText(text, static_cast<UINT32>(wcslen(text)), fmt.Get(), rect, brush);
}

void DrawArc(ID2D1RenderTarget* target,
             ID2D1Factory* factory,
             ID2D1SolidColorBrush* brush,
             float cx,
             float cy,
             float radius,
             float strokeW,
             float frac) {
    frac = std::clamp(frac, 0.005f, 0.9999f);
    const float a0 = -kPi * 0.5f;
    const float a1 = a0 + frac * 2.0f * kPi;
    const D2D1_POINT_2F p0{cx + std::cos(a0) * radius, cy + std::sin(a0) * radius};
    const D2D1_POINT_2F p1{cx + std::cos(a1) * radius, cy + std::sin(a1) * radius};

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
    target->DrawGeometry(geo.Get(), brush, strokeW, roundCap.Get());
}

void DrawWaveBand(ID2D1RenderTarget* target,
                  ID2D1Factory* factory,
                  ID2D1SolidColorBrush* brush,
                  D2D1_RECT_F rect,
                  float yStartFrac,
                  float yCtrl1Frac,
                  float yCtrl2Frac,
                  float yEndFrac,
                  D2D1_COLOR_F fillCol) {
    if (!factory) return;
    const float bw = rect.right - rect.left;
    const float bh = rect.bottom - rect.top;
    ComPtr<ID2D1PathGeometry> waveGeo;
    if (FAILED(factory->CreatePathGeometry(&waveGeo))) return;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(waveGeo->Open(&sink))) return;
    sink->BeginFigure(D2D1::Point2F(rect.left, rect.top + bh * yStartFrac), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddBezier(D2D1::BezierSegment(
        D2D1::Point2F(rect.left + bw * 0.34f, rect.top + bh * yCtrl1Frac),
        D2D1::Point2F(rect.left + bw * 0.68f, rect.top + bh * yCtrl2Frac),
        D2D1::Point2F(rect.right, rect.top + bh * yEndFrac)));
    sink->AddLine(D2D1::Point2F(rect.right, rect.bottom));
    sink->AddLine(D2D1::Point2F(rect.left, rect.bottom));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    brush->SetColor(fillCol);
    target->FillGeometry(waveGeo.Get(), brush);
}

void FillClockSurface(ID2D1RenderTarget* target,
                      ID2D1Factory* factory,
                      D2dContext& ctx,
                      ID2D1SolidColorBrush* brush,
                      const DesktopClockConfig& clk,
                      D2D1_RECT_F rect,
                      float radius,
                      float alpha,
                      bool& outLightSurface) {
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, radius, radius);
    outLightSurface = IsLightRgb(clk.bgRgb);

    if (!clk.wallpaperPath.empty() && factory) {
        if (auto wicSrc = ctx.LoadCachedWicImage(clk.wallpaperPath, 960)) {
            ComPtr<ID2D1Bitmap> bmp;
            ComPtr<ID2D1RoundedRectangleGeometry> clip;
            if (SUCCEEDED(target->CreateBitmapFromWicBitmap(wicSrc.Get(), nullptr, &bmp)) &&
                SUCCEEDED(factory->CreateRoundedRectangleGeometry(rr, &clip))) {
                const auto bmpSz = bmp->GetSize();
                if (bmpSz.width > 0.0f && bmpSz.height > 0.0f) {
                    target->PushLayer(D2D1::LayerParameters(rect, clip.Get()), nullptr);
                    const float bw = rect.right - rect.left;
                    const float bh = rect.bottom - rect.top;
                    const float sc = std::max(bw / bmpSz.width, bh / bmpSz.height);
                    const float dw = bmpSz.width * sc;
                    const float dh = bmpSz.height * sc;
                    const float dx = rect.left + (bw - dw) * 0.5f;
                    const float dy = rect.top + (bh - dh) * 0.5f;
                    target->DrawBitmap(bmp.Get(), D2D1::RectF(dx, dy, dx + dw, dy + dh),
                                       alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);

                    const bool fgIsLight = IsLightRgb(clk.fgRgb);
                    outLightSurface = !fgIsLight;
                    brush->SetColor(fgIsLight
                        ? D2D1::ColorF(0.06f, 0.07f, 0.10f, 0.42f * alpha)
                        : D2D1::ColorF(0.92f, 0.94f, 0.97f, 0.46f * alpha));
                    target->FillRectangle(rect, brush);
                    target->PopLayer();
                    return;
                }
            }
        }
    }

    const int preset = std::clamp(clk.wallpaperPreset, 0, 4);
    if (preset == 0 || !factory) {
        brush->SetColor(RgbHexToD2D(clk.bgRgb, alpha));
        target->FillRoundedRectangle(rr, brush);
        return;
    }

    ComPtr<ID2D1RoundedRectangleGeometry> clip;
    if (FAILED(factory->CreateRoundedRectangleGeometry(rr, &clip))) {
        brush->SetColor(RgbHexToD2D(clk.bgRgb, alpha));
        target->FillRoundedRectangle(rr, brush);
        return;
    }

    target->PushLayer(D2D1::LayerParameters(rect, clip.Get()), nullptr);
    outLightSurface = false;

    D2D1_COLOR_F c0{}, c1{}, c2{};
    if (preset == 1) {
        // Midnight Wave: Cobalt -> Indigo -> Deep Violet
        c0 = D2D1::ColorF(12.0f / 255.0f, 76.0f / 255.0f, 178.0f / 255.0f, alpha);
        c1 = D2D1::ColorF(26.0f / 255.0f, 20.0f / 255.0f, 92.0f / 255.0f, alpha);
        c2 = D2D1::ColorF(140.0f / 255.0f, 20.0f / 255.0f, 108.0f / 255.0f, alpha);
    } else if (preset == 2) {
        // Ocean Mesh: Deep Navy -> Teal -> Glacier Slate
        c0 = D2D1::ColorF(10.0f / 255.0f, 28.0f / 255.0f, 68.0f / 255.0f, alpha);
        c1 = D2D1::ColorF(16.0f / 255.0f, 88.0f / 255.0f, 128.0f / 255.0f, alpha);
        c2 = D2D1::ColorF(20.0f / 255.0f, 148.0f / 255.0f, 146.0f / 255.0f, alpha);
    } else if (preset == 3) {
        // Sunset Silk: Rich Espresso Plum -> Coral Dusk
        c0 = D2D1::ColorF(24.0f / 255.0f, 20.0f / 255.0f, 42.0f / 255.0f, alpha);
        c1 = D2D1::ColorF(108.0f / 255.0f, 34.0f / 255.0f, 78.0f / 255.0f, alpha);
        c2 = D2D1::ColorF(214.0f / 255.0f, 92.0f / 255.0f, 64.0f / 255.0f, alpha);
    } else {
        // Carbon Brushed: Anodized Gunmetal Charcoal
        c0 = D2D1::ColorF(36.0f / 255.0f, 40.0f / 255.0f, 48.0f / 255.0f, alpha);
        c1 = D2D1::ColorF(24.0f / 255.0f, 27.0f / 255.0f, 34.0f / 255.0f, alpha);
        c2 = D2D1::ColorF(16.0f / 255.0f, 18.0f / 255.0f, 24.0f / 255.0f, alpha);
    }

    {
        ComPtr<ID2D1GradientStopCollection> stops;
        D2D1_GRADIENT_STOP gs[3]{{0.0f, c0}, {0.55f, c1}, {1.0f, c2}};
        if (SUCCEEDED(target->CreateGradientStopCollection(gs, 3, &stops))) {
            ComPtr<ID2D1LinearGradientBrush> lgb;
            if (SUCCEEDED(target->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(
                        D2D1::Point2F(rect.left, rect.top),
                        D2D1::Point2F(rect.right, rect.bottom)),
                    stops.Get(), &lgb))) {
                target->FillRectangle(rect, lgb.Get());
            }
        }
    }

    if (preset == 1) {
        DrawWaveBand(target, factory, brush, rect, 0.56f, 0.28f, 0.72f, 0.40f,
                     D2D1::ColorF(48.0f / 255.0f, 16.0f / 255.0f, 118.0f / 255.0f, 0.62f * alpha));
        DrawWaveBand(target, factory, brush, rect, 0.78f, 0.54f, 0.88f, 0.52f,
                     D2D1::ColorF(214.0f / 255.0f, 16.0f / 255.0f, 126.0f / 255.0f, 0.58f * alpha));
    } else if (preset == 2) {
        DrawWaveBand(target, factory, brush, rect, 0.64f, 0.38f, 0.76f, 0.44f,
                     D2D1::ColorF(45.0f / 255.0f, 212.0f / 255.0f, 191.0f / 255.0f, 0.22f * alpha));
    } else if (preset == 3) {
        DrawWaveBand(target, factory, brush, rect, 0.60f, 0.34f, 0.80f, 0.46f,
                     D2D1::ColorF(245.0f / 255.0f, 158.0f / 255.0f, 11.0f / 255.0f, 0.18f * alpha));
    } else if (preset == 4) {
        // Fine horizontal brushed gunmetal lines (no noisy dots)
        const float bw = rect.right - rect.left;
        const float bh = rect.bottom - rect.top;
        brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.035f * alpha));
        const float step = std::max(3.5f, bh / 42.0f);
        for (float ly = rect.top + 2.0f; ly < rect.bottom - 2.0f; ly += step) {
            target->DrawLine(D2D1::Point2F(rect.left + bw * 0.04f, ly),
                             D2D1::Point2F(rect.right - bw * 0.04f, ly), brush, 0.8f);
        }
    }

    target->PopLayer();
}

void DrawFlipTile(ID2D1RenderTarget* target,
                  ID2D1Factory* factory,
                  IDWriteFactory* dw,
                  D2dContext& ctx,
                  ID2D1SolidColorBrush* brush,
                  const DesktopClockConfig& clk,
                  D2D1_RECT_F tileR,
                  int oldVal,
                  int newVal,
                  float flipT,
                  const wchar_t* cornerTag,
                  float vScale,
                  float alpha,
                  const wchar_t* textOverride = nullptr) {
    const float rad = 16.0f * vScale;
    const float tw = tileR.right - tileR.left;
    const float th = tileR.bottom - tileR.top;
    const float midY = (tileR.top + tileR.bottom) * 0.5f;

    brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.24f * alpha));
    target->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(tileR.left + 1.0f, tileR.top + 3.0f * vScale, tileR.right + 1.0f, tileR.bottom + 5.0f * vScale), rad, rad),
        brush);

    bool lightSurf = false;
    FillClockSurface(target, factory, ctx, brush, clk, tileR, rad, alpha, lightSurf);

    const D2D1_COLOR_F fgCol = ResolveClockFgColor(clk, lightSurf, alpha);
    const D2D1_COLOR_F subtleCol = lightSurf
        ? D2D1::ColorF(0.08f, 0.10f, 0.14f, 0.60f * alpha)
        : D2D1::ColorF(0.95f, 0.96f, 0.98f, 0.64f * alpha);

    if (clk.wallpaperPath.empty() && clk.wallpaperPreset == 0) {
        brush->SetColor(lightSurf
            ? D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.24f * alpha)
            : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.05f * alpha));
        target->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(tileR.left, tileR.top, tileR.right, midY), rad, rad), brush);
        brush->SetColor(lightSurf
            ? D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.05f * alpha)
            : D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.16f * alpha));
        target->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(tileR.left, midY, tileR.right, tileR.bottom), rad, rad), brush);
    }

    auto drawDigitInHalf = [&](int val, D2D1_RECT_F clipR, float yScale, float yAnchor, float shadeAlpha) {
        wchar_t buf[16]{};
        if (textOverride && textOverride[0]) {
            std::swprintf(buf, std::size(buf), L"%s", textOverride);
        } else {
            std::swprintf(buf, std::size(buf), L"%02d", val);
        }

        target->PushAxisAlignedClip(clipR, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        D2D1::Matrix3x2F prevXform;
        target->GetTransform(&prevXform);
        if (std::abs(yScale - 1.0f) > 0.001f) {
            target->SetTransform(
                D2D1::Matrix3x2F::Scale(1.0f, yScale, D2D1::Point2F((tileR.left + tileR.right) * 0.5f, yAnchor)) *
                prevXform);
        }
        const float fontScale = (textOverride && wcslen(textOverride) >= 3)
            ? std::min(tw * 0.44f, th * 0.46f)
            : std::min(tw * 0.64f, th * 0.66f);
        DrawD2DText(target, dw, brush, buf,
                    D2D1::RectF(tileR.left - 4.0f, tileR.top - 4.0f * vScale, tileR.right + 4.0f, tileR.bottom + 2.0f * vScale),
                    fontScale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, fgCol);
        if (shadeAlpha > 0.001f) {
            brush->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, shadeAlpha * alpha));
            target->FillRectangle(tileR, brush);
        }
        target->SetTransform(prevXform);
        target->PopAxisAlignedClip();
    };

    const bool flipping = (!textOverride && flipT > 0.0f && flipT < 1.0f && oldVal != newVal);
    if (!flipping) {
        drawDigitInHalf(newVal, tileR, 1.0f, midY, 0.0f);
    } else if (flipT < 0.5f) {
        const float fold = 1.0f - std::sin((flipT / 0.5f) * (kPi * 0.5f));
        drawDigitInHalf(newVal, D2D1::RectF(tileR.left, tileR.top, tileR.right, midY), 1.0f, midY, 0.0f);
        drawDigitInHalf(oldVal, D2D1::RectF(tileR.left, midY, tileR.right, tileR.bottom), 1.0f, midY, 0.0f);

        const float flapTop = midY - (th * 0.5f) * fold;
        if (flapTop < midY - 0.5f) {
            drawDigitInHalf(oldVal, D2D1::RectF(tileR.left, flapTop, tileR.right, midY),
                            std::max(0.02f, fold), midY, (1.0f - fold) * 0.28f);
        }
    } else {
        const float open = std::sin(((flipT - 0.5f) / 0.5f) * (kPi * 0.5f));
        drawDigitInHalf(newVal, D2D1::RectF(tileR.left, tileR.top, tileR.right, midY), 1.0f, midY, 0.0f);
        drawDigitInHalf(oldVal, D2D1::RectF(tileR.left, midY, tileR.right, tileR.bottom), 1.0f, midY, 0.0f);

        const float flapBot = midY + (th * 0.5f) * open;
        if (flapBot > midY + 0.5f) {
            drawDigitInHalf(newVal, D2D1::RectF(tileR.left, midY, tileR.right, flapBot),
                            std::max(0.02f, open), midY, (1.0f - open) * 0.24f);
        }
    }

    if (cornerTag && cornerTag[0]) {
        DrawD2DText(target, dw, brush, cornerTag,
                    D2D1::RectF(tileR.left + 10.0f * vScale, tileR.top + 8.0f * vScale,
                                tileR.left + 48.0f * vScale, tileR.top + 26.0f * vScale),
                    10.5f * vScale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, subtleCol);
    }

    brush->SetColor(lightSurf
        ? D2D1::ColorF(0.10f, 0.13f, 0.18f, 0.22f * alpha)
        : D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.62f * alpha));
    target->DrawLine(D2D1::Point2F(tileR.left + 1.0f, midY), D2D1::Point2F(tileR.right - 1.0f, midY),
                     brush, std::max(1.2f, 1.8f * vScale));
    brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, (lightSurf ? 0.45f : 0.09f) * alpha));
    target->DrawLine(D2D1::Point2F(tileR.left + 1.0f, midY + 1.3f * vScale),
                     D2D1::Point2F(tileR.right - 1.0f, midY + 1.3f * vScale), brush, 0.9f);

    brush->SetColor(lightSurf
        ? D2D1::ColorF(0.12f, 0.14f, 0.18f, 0.28f * alpha)
        : D2D1::ColorF(0.85f, 0.88f, 0.95f, 0.22f * alpha));
    target->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(tileR.left - 1.0f, midY - 4.0f * vScale, tileR.left + 3.5f * vScale, midY + 4.0f * vScale), 1.5f, 1.5f), brush);
    target->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(tileR.right - 3.5f * vScale, midY - 4.0f * vScale, tileR.right + 1.0f, midY + 4.0f * vScale), 1.5f, 1.5f), brush);

    brush->SetColor(lightSurf
        ? D2D1::ColorF(0.11f, 0.14f, 0.19f, 0.14f * alpha)
        : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f * alpha));
    target->DrawRoundedRectangle(D2D1::RoundedRect(tileR, rad, rad), brush, 1.0f);
}

} // namespace

WidgetPixelMetrics GetClockMetrics(const DesktopClockConfig& clk) noexcept {
    const float sc = std::clamp(clk.scale, 0.35f, 1.35f);
    WidgetPixelMetrics m{};
    switch (clk.style) {
    case ClockStyle::FlipClock:
        m.cardWidth = ((!clk.dateMode && clk.showSeconds) ? 760.0f : 560.0f) * sc;
        m.cardHeight = 272.0f * sc;
        break;
    case ClockStyle::AnalogDial:
    case ClockStyle::ChronoRing:
        m.cardWidth = 340.0f * sc;
        m.cardHeight = 340.0f * sc;
        break;
    case ClockStyle::StackedBento:
        m.cardWidth = 320.0f * sc;
        m.cardHeight = 320.0f * sc;
        break;
    case ClockStyle::CouponClock:
        m.cardWidth = 370.0f * sc;
        m.cardHeight = 280.0f * sc;
        break;
    }
    m.margin = 16.0f;
    m.totalWidth = m.cardWidth + m.margin * 2.0f;
    m.totalHeight = m.cardHeight + m.margin * 2.0f;
    return m;
}

void RenderClockWidget(ID2D1RenderTarget* target,
                       ID2D1Factory* factory,
                       IDWriteFactory* dw,
                       D2dContext& ctx,
                       ID2D1SolidColorBrush* brush,
                       const DesktopClockConfig& clk,
                       const ClockRenderInfo& info,
                       float x,
                       float y,
                       float w,
                       float h,
                       float alpha) {
    SYSTEMTIME st{};
    ::GetLocalTime(&st);
    const int rawH = static_cast<int>(st.wHour);
    const int dispH = clk.hour24 ? rawH : ((rawH % 12 == 0) ? 12 : (rawH % 12));
    const int curM = static_cast<int>(st.wMinute);
    const int curS = static_cast<int>(st.wSecond);
    const wchar_t* ampm = (rawH < 12) ? L"AM" : L"PM";

    static constexpr std::array<const wchar_t*, 7> kDaysShort{{L"SUN", L"MON", L"TUE", L"WED", L"THU", L"FRI", L"SAT"}};
    static constexpr std::array<const wchar_t*, 7> kDaysFull{{L"SUNDAY", L"MONDAY", L"TUESDAY", L"WEDNESDAY", L"THURSDAY", L"FRIDAY", L"SATURDAY"}};
    static constexpr std::array<const wchar_t*, 12> kMonthsShort{{
        L"JAN", L"FEB", L"MAR", L"APR", L"MAY", L"JUN",
        L"JUL", L"AUG", L"SEP", L"OCT", L"NOV", L"DEC"
    }};
    const int dowIdx = std::clamp(static_cast<int>(st.wDayOfWeek), 0, 6);
    const int monIdx = std::clamp(static_cast<int>(st.wMonth) - 1, 0, 11);
    const wchar_t* dayStr = kDaysShort[dowIdx];
    const wchar_t* dayFullStr = kDaysFull[dowIdx];
    const wchar_t* monStr = kMonthsShort[monIdx];

    if (clk.style == ClockStyle::FlipClock) {
        const float vScale = h / 134.0f;
        if (clk.dateMode) {
            const float gap = 11.0f * vScale;
            const float tileW = (w - gap) * 0.5f;
            wchar_t yrBuf[12]{};
            std::swprintf(yrBuf, std::size(yrBuf), L"%d", static_cast<int>(st.wYear));
            DrawFlipTile(target, factory, dw, ctx, brush, clk,
                         D2D1::RectF(x, y, x + tileW, y + h),
                         0, 0, 0.0f, dayStr, vScale, alpha, monStr);
            DrawFlipTile(target, factory, dw, ctx, brush, clk,
                         D2D1::RectF(x + tileW + gap, y, x + w, y + h),
                         static_cast<int>(st.wDay), static_cast<int>(st.wDay), 0.0f, yrBuf, vScale, alpha);
        } else {
            const int count = clk.showSeconds ? 3 : 2;
            const float gap = 11.0f * vScale;
            const float tileW = (w - gap * static_cast<float>(count - 1)) / static_cast<float>(count);
            const wchar_t* hTag = clk.hour24 ? nullptr : ampm;

            const int prevDispH = (info.prevHour >= 0)
                ? (clk.hour24 ? info.prevHour : ((info.prevHour % 12 == 0) ? 12 : (info.prevHour % 12)))
                : dispH;
            const int prevM = (info.prevMin >= 0) ? info.prevMin : curM;
            const int prevS = (info.prevSec >= 0) ? info.prevSec : curS;

            DrawFlipTile(target, factory, dw, ctx, brush, clk,
                         D2D1::RectF(x, y, x + tileW, y + h),
                         prevDispH, dispH, info.flipProgress, hTag, vScale, alpha);
            DrawFlipTile(target, factory, dw, ctx, brush, clk,
                         D2D1::RectF(x + tileW + gap, y, x + tileW * 2.0f + gap, y + h),
                         prevM, curM, info.flipProgress, nullptr, vScale, alpha);
            if (clk.showSeconds) {
                DrawFlipTile(target, factory, dw, ctx, brush, clk,
                             D2D1::RectF(x + (tileW + gap) * 2.0f, y, x + w, y + h),
                             prevS, curS, info.flipProgress, nullptr, vScale, alpha);
            }
        }
    } else if (clk.style == ClockStyle::AnalogDial) {
        const float vScale = w / 224.0f;
        const float rad = w * 0.24f;
        const D2D1_RECT_F cardR{x, y, x + w, y + h};
        brush->SetColor(D2D1::ColorF(0, 0, 0, 0.20f * alpha));
        target->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(x + 1.0f, y + 3.0f * vScale, x + w + 1.0f, y + h + 5.0f * vScale), rad, rad), brush);

        bool lightSurf = false;
        FillClockSurface(target, factory, ctx, brush, clk, cardR, rad, alpha, lightSurf);

        const float cx = x + w * 0.5f;
        const float cy = y + h * 0.5f;
        const float dialR = w * 0.42f;
        const D2D1_COLOR_F fgCol = ResolveClockFgColor(clk, lightSurf, alpha);
        const D2D1_COLOR_F mutedCol = lightSurf
            ? D2D1::ColorF(0.18f, 0.22f, 0.30f, 0.52f * alpha)
            : D2D1::ColorF(0.92f, 0.94f, 0.98f, 0.54f * alpha);

        brush->SetColor(lightSurf
            ? D2D1::ColorF(0.08f, 0.12f, 0.20f, 0.04f * alpha)
            : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.04f * alpha));
        target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), dialR, dialR), brush);
        brush->SetColor(lightSurf
            ? D2D1::ColorF(0.10f, 0.14f, 0.22f, 0.14f * alpha)
            : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f * alpha));
        target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), dialR, dialR), brush, 1.2f);

        for (int i = 0; i < 60; ++i) {
            const bool major = (i % 5 == 0);
            const float ang = (static_cast<float>(i) * 6.0f - 90.0f) * (kPi / 180.0f);
            const float rOuter = dialR - 6.0f * vScale;
            const float rInner = rOuter - (major ? 10.0f : 5.0f) * vScale;
            brush->SetColor(major ? fgCol : mutedCol);
            target->DrawLine(
                D2D1::Point2F(cx + std::cos(ang) * rInner, cy + std::sin(ang) * rInner),
                D2D1::Point2F(cx + std::cos(ang) * rOuter, cy + std::sin(ang) * rOuter),
                brush, (major ? 2.4f : 1.0f) * vScale);
        }

        if (clk.dateMode) {
            wchar_t dayNumBuf[8]{};
            std::swprintf(dayNumBuf, std::size(dayNumBuf), L"%02d", static_cast<int>(st.wDay));
            DrawD2DText(target, dw, brush, monStr,
                        D2D1::RectF(cx - 56.0f * vScale, cy - 52.0f * vScale, cx + 56.0f * vScale, cy - 26.0f * vScale),
                        12.0f * vScale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, mutedCol);
            DrawD2DText(target, dw, brush, dayNumBuf,
                        D2D1::RectF(cx - 64.0f * vScale, cy - 32.0f * vScale, cx + 64.0f * vScale, cy + 32.0f * vScale),
                        54.0f * vScale, DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, fgCol);
            DrawD2DText(target, dw, brush, dayFullStr,
                        D2D1::RectF(cx - 64.0f * vScale, cy + 30.0f * vScale, cx + 64.0f * vScale, cy + 50.0f * vScale),
                        9.5f * vScale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, mutedCol);
        } else {
            wchar_t dateLbl[24]{};
            std::swprintf(dateLbl, std::size(dateLbl), L"%s %d", dayStr, static_cast<int>(st.wDay));
            DrawD2DText(target, dw, brush, dateLbl,
                        D2D1::RectF(cx - 46.0f * vScale, cy + dialR * 0.34f, cx + 46.0f * vScale, cy + dialR * 0.58f),
                        9.5f * vScale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, mutedCol);

            ComPtr<ID2D1StrokeStyle> roundCap;
            if (factory) {
                factory->CreateStrokeStyle(
                    D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                    nullptr, 0, &roundCap);
            }

            const float hAng = ((static_cast<float>(rawH % 12) + static_cast<float>(curM) / 60.0f) * 30.0f - 90.0f) * (kPi / 180.0f);
            brush->SetColor(fgCol);
            target->DrawLine(
                D2D1::Point2F(cx - std::cos(hAng) * 8.0f * vScale, cy - std::sin(hAng) * 8.0f * vScale),
                D2D1::Point2F(cx + std::cos(hAng) * dialR * 0.50f, cy + std::sin(hAng) * dialR * 0.50f),
                brush, 5.2f * vScale, roundCap.Get());

            const float mAng = ((static_cast<float>(curM) + static_cast<float>(curS) / 60.0f) * 6.0f - 90.0f) * (kPi / 180.0f);
            target->DrawLine(
                D2D1::Point2F(cx - std::cos(mAng) * 10.0f * vScale, cy - std::sin(mAng) * 10.0f * vScale),
                D2D1::Point2F(cx + std::cos(mAng) * dialR * 0.74f, cy + std::sin(mAng) * dialR * 0.74f),
                brush, 3.4f * vScale, roundCap.Get());

            const D2D1_COLOR_F secAccent = D2D1::ColorF(238.0f / 255.0f, 94.0f / 255.0f, 52.0f / 255.0f, alpha);
            if (clk.showSeconds) {
                const float sAng = (static_cast<float>(curS) * 6.0f - 90.0f) * (kPi / 180.0f);
                brush->SetColor(secAccent);
                target->DrawLine(
                    D2D1::Point2F(cx - std::cos(sAng) * 14.0f * vScale, cy - std::sin(sAng) * 14.0f * vScale),
                    D2D1::Point2F(cx + std::cos(sAng) * dialR * 0.84f, cy + std::sin(sAng) * dialR * 0.84f),
                    brush, 1.8f * vScale, roundCap.Get());
            }

            brush->SetColor(clk.showSeconds ? secAccent : fgCol);
            target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 4.6f * vScale, 4.6f * vScale), brush);
            brush->SetColor(RgbHexToD2D(clk.bgRgb, alpha));
            target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 1.8f * vScale, 1.8f * vScale), brush);
        }

        brush->SetColor(lightSurf
            ? D2D1::ColorF(0.11f, 0.14f, 0.19f, 0.14f * alpha)
            : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f * alpha));
        target->DrawRoundedRectangle(D2D1::RoundedRect(cardR, rad, rad), brush, 1.0f);
    } else if (clk.style == ClockStyle::StackedBento) {
        const float vScale = w / 214.0f;
        const float rad = 24.0f * vScale;
        const D2D1_RECT_F cardR{x, y, x + w, y + h};
        brush->SetColor(D2D1::ColorF(0, 0, 0, 0.22f * alpha));
        target->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(x + 1.0f, y + 3.0f * vScale, x + w + 1.0f, y + h + 5.0f * vScale), rad, rad), brush);

        bool lightSurf = false;
        FillClockSurface(target, factory, ctx, brush, clk, cardR, rad, alpha, lightSurf);

        const D2D1_COLOR_F fgCol = ResolveClockFgColor(clk, lightSurf, alpha);
        const D2D1_COLOR_F mutedCol = lightSurf
            ? D2D1::ColorF(0.16f, 0.20f, 0.28f, 0.56f * alpha)
            : D2D1::ColorF(0.92f, 0.94f, 0.98f, 0.56f * alpha);
        const D2D1_COLOR_F accentCol = lightSurf
            ? D2D1::ColorF(217.0f / 255.0f, 72.0f / 255.0f, 45.0f / 255.0f, alpha)
            : D2D1::ColorF(45.0f / 255.0f, 212.0f / 255.0f, 191.0f / 255.0f, alpha);

        const float pad = 18.0f * vScale;
        if (clk.dateMode) {
            wchar_t yrBuf[12]{};
            std::swprintf(yrBuf, std::size(yrBuf), L"%d", static_cast<int>(st.wYear));
            DrawD2DText(target, dw, brush, dayFullStr,
                        D2D1::RectF(x + pad, y + 12.0f * vScale, x + w * 0.65f, y + 30.0f * vScale),
                        10.5f * vScale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, mutedCol);
            DrawD2DText(target, dw, brush, yrBuf,
                        D2D1::RectF(x + w * 0.60f, y + 12.0f * vScale, x + w - pad, y + 30.0f * vScale),
                        10.5f * vScale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, mutedCol);

            wchar_t dBuf[8]{};
            std::swprintf(dBuf, std::size(dBuf), L"%02d", static_cast<int>(st.wDay));
            DrawD2DText(target, dw, brush, monStr,
                        D2D1::RectF(x + pad, y + 26.0f * vScale, x + w - pad, y + h * 0.52f),
                        54.0f * vScale, DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, fgCol);
            DrawD2DText(target, dw, brush, dBuf,
                        D2D1::RectF(x + pad, y + h * 0.44f, x + w - pad, y + h - 24.0f * vScale),
                        68.0f * vScale, DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, accentCol);
        } else {
            wchar_t topL[24]{};
            std::swprintf(topL, std::size(topL), L"%s %d", dayStr, static_cast<int>(st.wDay));
            DrawD2DText(target, dw, brush, topL,
                        D2D1::RectF(x + pad, y + 12.0f * vScale, x + w * 0.58f, y + 30.0f * vScale),
                        10.5f * vScale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, mutedCol);

            wchar_t topR[16]{};
            if (clk.showSeconds) {
                std::swprintf(topR, std::size(topR), L":%02d", curS);
            } else {
                std::swprintf(topR, std::size(topR), L"%s", clk.hour24 ? L"24H" : ampm);
            }
            DrawD2DText(target, dw, brush, topR,
                        D2D1::RectF(x + w * 0.55f, y + 12.0f * vScale, x + w - pad, y + 30.0f * vScale),
                        10.5f * vScale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, mutedCol);

            wchar_t hBuf[8]{}, mBuf[8]{};
            std::swprintf(hBuf, std::size(hBuf), L"%02d", dispH);
            std::swprintf(mBuf, std::size(mBuf), L"%02d", curM);

            DrawD2DText(target, dw, brush, hBuf,
                        D2D1::RectF(x + pad, y + 26.0f * vScale, x + w - pad, y + h * 0.54f),
                        68.0f * vScale, DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, fgCol);
            DrawD2DText(target, dw, brush, mBuf,
                        D2D1::RectF(x + pad, y + h * 0.44f, x + w - pad, y + h - 24.0f * vScale),
                        68.0f * vScale, DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, accentCol);
        }

        const D2D1_RECT_F barR{x + pad, y + h - 18.0f * vScale, x + w - pad, y + h - 13.0f * vScale};
        brush->SetColor(lightSurf
            ? D2D1::ColorF(0.10f, 0.14f, 0.20f, 0.12f * alpha)
            : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.12f * alpha));
        target->FillRoundedRectangle(D2D1::RoundedRect(barR, 3.0f, 3.0f), brush);
        const float frac = clk.dateMode
            ? (static_cast<float>(st.wDay) / 31.0f)
            : (clk.showSeconds ? (static_cast<float>(curS + 1) / 60.0f) : (static_cast<float>(curM + 1) / 60.0f));
        brush->SetColor(accentCol);
        target->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(barR.left, barR.top, barR.left + (barR.right - barR.left) * frac, barR.bottom), 3.0f, 3.0f),
            brush);

        brush->SetColor(lightSurf
            ? D2D1::ColorF(0.11f, 0.14f, 0.19f, 0.14f * alpha)
            : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f * alpha));
        target->DrawRoundedRectangle(D2D1::RoundedRect(cardR, rad, rad), brush, 1.0f);
    } else if (clk.style == ClockStyle::ChronoRing) {
        const float vScale = w / 224.0f;
        const float rad = w * 0.24f;
        const D2D1_RECT_F cardR{x, y, x + w, y + h};
        brush->SetColor(D2D1::ColorF(0, 0, 0, 0.20f * alpha));
        target->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(x + 1.0f, y + 3.0f * vScale, x + w + 1.0f, y + h + 5.0f * vScale), rad, rad), brush);

        bool lightSurf = false;
        FillClockSurface(target, factory, ctx, brush, clk, cardR, rad, alpha, lightSurf);

        const D2D1_COLOR_F fgCol = ResolveClockFgColor(clk, lightSurf, alpha);
        const D2D1_COLOR_F mutedCol = lightSurf
            ? D2D1::ColorF(0.16f, 0.20f, 0.28f, 0.56f * alpha)
            : D2D1::ColorF(0.90f, 0.93f, 0.98f, 0.56f * alpha);
        const D2D1_COLOR_F trackCol = lightSurf
            ? D2D1::ColorF(0.10f, 0.14f, 0.22f, 0.11f * alpha)
            : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.10f * alpha);
        const D2D1_COLOR_F secCol = lightSurf
            ? D2D1::ColorF(47.0f / 255.0f, 123.0f / 255.0f, 255.0f / 255.0f, alpha)
            : D2D1::ColorF(56.0f / 255.0f, 189.0f / 255.0f, 248.0f / 255.0f, alpha);
        const D2D1_COLOR_F minCol = lightSurf
            ? D2D1::ColorF(217.0f / 255.0f, 72.0f / 255.0f, 45.0f / 255.0f, alpha)
            : D2D1::ColorF(45.0f / 255.0f, 212.0f / 255.0f, 191.0f / 255.0f, alpha);

        const float cx = x + w * 0.5f;
        const float cy = y + h * 0.5f;
        const float outerR = w * 0.40f;
        brush->SetColor(trackCol);
        target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), outerR, outerR), brush, 7.5f * vScale);
        if (factory) {
            brush->SetColor(secCol);
            const float outerFrac = clk.dateMode
                ? (static_cast<float>(st.wDay) / 31.0f)
                : ((static_cast<float>(curM) + static_cast<float>(curS) / 60.0f) / 60.0f);
            DrawArc(target, factory, brush, cx, cy, outerR, 7.5f * vScale, outerFrac);
        }

        if (!clk.dateMode && clk.showSeconds) {
            const float innerR = w * 0.325f;
            brush->SetColor(trackCol);
            target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), innerR, innerR), brush, 4.5f * vScale);
            if (factory) {
                brush->SetColor(minCol);
                DrawArc(target, factory, brush, cx, cy, innerR, 4.5f * vScale, static_cast<float>(curS + 1) / 60.0f);
            }
        }

        if (clk.dateMode) {
            wchar_t tBuf[16]{};
            std::swprintf(tBuf, std::size(tBuf), L"%s %d", monStr, static_cast<int>(st.wDay));
            DrawD2DText(target, dw, brush, tBuf,
                        D2D1::RectF(x + 20.0f * vScale, cy - 26.0f * vScale, x + w - 20.0f * vScale, cy + 12.0f * vScale),
                        28.0f * vScale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, fgCol);

            wchar_t subBuf[32]{};
            std::swprintf(subBuf, std::size(subBuf), L"%s · %d", dayStr, static_cast<int>(st.wYear));
            DrawD2DText(target, dw, brush, subBuf,
                        D2D1::RectF(x + 20.0f * vScale, cy + 12.0f * vScale, x + w - 20.0f * vScale, cy + 32.0f * vScale),
                        10.0f * vScale, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, mutedCol);
        } else {
            wchar_t tBuf[16]{};
            std::swprintf(tBuf, std::size(tBuf), L"%02d:%02d", dispH, curM);
            DrawD2DText(target, dw, brush, tBuf,
                        D2D1::RectF(x + 20.0f * vScale, cy - 26.0f * vScale, x + w - 20.0f * vScale, cy + 12.0f * vScale),
                        33.0f * vScale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, fgCol);

            wchar_t subBuf[32]{};
            if (clk.showSeconds) {
                std::swprintf(subBuf, std::size(subBuf), L"%s %d · :%02d", dayStr, static_cast<int>(st.wDay), curS);
            } else {
                std::swprintf(subBuf, std::size(subBuf), L"%s · %s %d", clk.hour24 ? L"24H" : ampm, monStr, static_cast<int>(st.wDay));
            }
            DrawD2DText(target, dw, brush, subBuf,
                        D2D1::RectF(x + 20.0f * vScale, cy + 12.0f * vScale, x + w - 20.0f * vScale, cy + 32.0f * vScale),
                        10.0f * vScale, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, mutedCol);
        }

        brush->SetColor(lightSurf
            ? D2D1::ColorF(0.11f, 0.14f, 0.19f, 0.14f * alpha)
            : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f * alpha));
        target->DrawRoundedRectangle(D2D1::RoundedRect(cardR, rad, rad), brush, 1.0f);
    } else {
        const float vScale = w / 236.0f;
        const float rad = 16.0f * vScale;
        const float stubH = 42.0f * vScale;
        const D2D1_RECT_F cardR{x, y, x + w, y + h};
        brush->SetColor(D2D1::ColorF(0, 0, 0, 0.22f * alpha));
        target->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(x + 1.0f, y + 3.0f * vScale, x + w + 1.0f, y + h + 5.0f * vScale), rad, rad), brush);

        bool lightSurf = false;
        FillClockSurface(target, factory, ctx, brush, clk, cardR, rad, alpha, lightSurf);

        const D2D1_COLOR_F fgCol = ResolveClockFgColor(clk, lightSurf, alpha);
        const D2D1_COLOR_F mutedCol = lightSurf
            ? D2D1::ColorF(0.18f, 0.22f, 0.30f, 0.56f * alpha)
            : D2D1::ColorF(0.92f, 0.94f, 0.98f, 0.56f * alpha);
        const D2D1_COLOR_F stubBg = lightSurf
            ? D2D1::ColorF(217.0f / 255.0f, 72.0f / 255.0f, 45.0f / 255.0f, alpha)
            : D2D1::ColorF(255.0f / 255.0f, 210.0f / 255.0f, 102.0f / 255.0f, alpha);
        const D2D1_COLOR_F stubInk = lightSurf
            ? D2D1::ColorF(1.0f, 1.0f, 1.0f, alpha)
            : D2D1::ColorF(20.0f / 255.0f, 22.0f / 255.0f, 27.0f / 255.0f, alpha);

        ComPtr<ID2D1RoundedRectangleGeometry> cardClip;
        if (factory && SUCCEEDED(factory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(cardR, rad, rad), &cardClip))) {
            target->PushLayer(D2D1::LayerParameters(cardR, cardClip.Get()), nullptr);
            brush->SetColor(stubBg);
            target->FillRectangle(D2D1::RectF(x, y, x + w, y + stubH), brush);

            if (clk.dateMode) {
                wchar_t yrBuf[12]{};
                std::swprintf(yrBuf, std::size(yrBuf), L"%d", static_cast<int>(st.wYear));
                DrawD2DText(target, dw, brush, L"TODAY",
                            D2D1::RectF(x + 16.0f * vScale, y, x + w * 0.55f, y + stubH),
                            11.0f * vScale, DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, stubInk);
                DrawD2DText(target, dw, brush, yrBuf,
                            D2D1::RectF(x + w * 0.50f, y, x + w - 16.0f * vScale, y + stubH),
                            11.0f * vScale, DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, stubInk);
            } else {
                wchar_t stubL[24]{};
                std::swprintf(stubL, std::size(stubL), L"%s %d", monStr, static_cast<int>(st.wDay));
                DrawD2DText(target, dw, brush, stubL,
                            D2D1::RectF(x + 16.0f * vScale, y, x + w * 0.55f, y + stubH),
                            11.0f * vScale, DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, stubInk);
                DrawD2DText(target, dw, brush, dayStr,
                            D2D1::RectF(x + w * 0.50f, y, x + w - 16.0f * vScale, y + stubH),
                            11.0f * vScale, DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, stubInk);
            }

            target->PopLayer();
        }

        if (factory) {
            ComPtr<ID2D1StrokeStyle> dashSt;
            const float dashes[2]{4.0f * vScale, 4.0f * vScale};
            factory->CreateStrokeStyle(
                D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                                            D2D1_LINE_JOIN_MITER, 10.0f, D2D1_DASH_STYLE_CUSTOM, 0.0f),
                dashes, 2, &dashSt);
            brush->SetColor(lightSurf ? D2D1::ColorF(0.12f, 0.14f, 0.18f, 0.25f * alpha)
                                      : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.20f * alpha));
            target->DrawLine(D2D1::Point2F(x + 12.0f * vScale, y + stubH + 3.0f * vScale),
                             D2D1::Point2F(x + w - 12.0f * vScale, y + stubH + 3.0f * vScale),
                             brush, 1.2f, dashSt.Get());
        }

        if (clk.dateMode) {
            wchar_t dBuf[20]{};
            std::swprintf(dBuf, std::size(dBuf), L"%d %s", static_cast<int>(st.wDay), monStr);
            DrawD2DText(target, dw, brush, dBuf,
                        D2D1::RectF(x + 14.0f * vScale, y + stubH + 14.0f * vScale, x + w - 14.0f * vScale, y + h - 42.0f * vScale),
                        42.0f * vScale, DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, fgCol);
            DrawD2DText(target, dw, brush, dayFullStr,
                        D2D1::RectF(x + 16.0f * vScale, y + h - 42.0f * vScale, x + w - 16.0f * vScale, y + h - 22.0f * vScale),
                        10.5f * vScale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, mutedCol);
        } else {
            wchar_t tBuf[20]{};
            if (clk.showSeconds) {
                std::swprintf(tBuf, std::size(tBuf), L"%02d:%02d:%02d", dispH, curM, curS);
            } else {
                std::swprintf(tBuf, std::size(tBuf), L"%02d:%02d", dispH, curM);
            }
            DrawD2DText(target, dw, brush, tBuf,
                        D2D1::RectF(x + 14.0f * vScale, y + stubH + 14.0f * vScale, x + w - 14.0f * vScale, y + h - 42.0f * vScale),
                        (clk.showSeconds ? 36.0f : 48.0f) * vScale,
                        DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, fgCol);

            DrawD2DText(target, dw, brush, clk.hour24 ? L"24-HOUR TIME" : ampm,
                        D2D1::RectF(x + 16.0f * vScale, y + h - 42.0f * vScale, x + w - 16.0f * vScale, y + h - 22.0f * vScale),
                        10.5f * vScale, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, mutedCol);
        }

        const D2D1_RECT_F barR{x + 18.0f * vScale, y + h - 18.0f * vScale, x + w - 18.0f * vScale, y + h - 12.0f * vScale};
        brush->SetColor(lightSurf
            ? D2D1::ColorF(0.10f, 0.14f, 0.20f, 0.12f * alpha)
            : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.10f * alpha));
        target->FillRoundedRectangle(D2D1::RoundedRect(barR, 3.0f, 3.0f), brush);
        const float dayFrac = clk.dateMode
            ? (static_cast<float>(st.wDay) / 31.0f)
            : (static_cast<float>(rawH * 60 + curM) / 1440.0f);
        brush->SetColor(stubBg);
        target->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(barR.left, barR.top, barR.left + (barR.right - barR.left) * dayFrac, barR.bottom), 3.0f, 3.0f),
            brush);

        brush->SetColor(lightSurf
            ? D2D1::ColorF(0.11f, 0.14f, 0.19f, 0.14f * alpha)
            : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f * alpha));
        target->DrawRoundedRectangle(D2D1::RoundedRect(cardR, rad, rad), brush, 1.0f);
    }
}

} // namespace inex
