#pragma once

#include "../core/countdown_math.hpp"
#include "../core/sys_telemetry.hpp"
#include "../core/types.hpp"
#include "d2d_context.hpp"

#include <d2d1_1.h>

namespace inex {

struct WidgetPixelMetrics {
    float cardWidth{224.0f};
    float cardHeight{284.0f};
    float margin{16.0f};
    float totalWidth{256.0f};
    float totalHeight{316.0f};
};

struct WidgetRenderState {
    float tearProgress{0.0f};
    float finaleProgress{0.0f};
    float wavePhase{0.0f};
    bool isPlacingMode{false};
};

[[nodiscard]] WidgetPixelMetrics GetWidgetMetrics(WidgetKind kind, CardStyle style, float scale) noexcept;
[[nodiscard]] WidgetPixelMetrics GetWidgetMetrics(const WidgetConfig& cfg) noexcept;

class CouponRenderer {
public:
    CouponRenderer() = default;
    ~CouponRenderer() = default;

    [[nodiscard]] bool Initialize(D2dContext& ctx);

    void RenderWidget(ID2D1RenderTarget* target,
                      D2dContext& ctx,
                      const WidgetConfig& cfg,
                      const CountdownStatus& status,
                      const SystemTelemetrySnapshot& telemetry,
                      const WidgetRenderState& state,
                      float originX,
                      float originY);

private:
    ComPtr<IDWriteTextFormat> fmtStub_;
    ComPtr<IDWriteTextFormat> fmtEyebrow_;
    ComPtr<IDWriteTextFormat> fmtTitle_;
    ComPtr<IDWriteTextFormat> fmtNumber_;
    ComPtr<IDWriteTextFormat> fmtLabel_;
    ComPtr<IDWriteTextFormat> fmtSub_;
    ComPtr<IDWriteTextFormat> fmtBadge_;

    [[nodiscard]] ComPtr<ID2D1PathGeometry> BuildCouponCardGeometry(
        ID2D1Factory* factory, float x, float y, float w, float h, float perfY) const;
    [[nodiscard]] ComPtr<ID2D1PathGeometry> BuildRoundedCardGeometry(
        ID2D1Factory* factory, float x, float y, float w, float h, float radius) const;

    void RenderTelemetryWidget(ID2D1RenderTarget* target,
                               ID2D1Factory* factory,
                               IDWriteFactory* dw,
                               ID2D1SolidColorBrush* brush,
                               const WidgetConfig& cfg,
                               const WidgetThemePalette& pal,
                               const SystemTelemetrySnapshot& tel,
                               float wavePhase,
                               bool isPlacingMode,
                               float x, float y, float w, float h,
                               float scale, float alpha);
};

} // namespace inex
