#pragma once

#include "../core/types.hpp"
#include "coupon_renderer.hpp"
#include "d2d_context.hpp"

#include <d2d1_1.h>
#include <dwrite.h>

namespace inex {

struct ClockRenderInfo {
    int prevHour{0};
    int prevMin{0};
    int prevSec{0};
    float flipProgress{0.0f};
};

[[nodiscard]] WidgetPixelMetrics GetClockMetrics(const DesktopClockConfig& clk) noexcept;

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
                       float alpha);

} // namespace inex
