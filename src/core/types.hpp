#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace inex {

enum class WidgetKind {
    Countdown = 0,
    CpuMonitor,
    RamMonitor,
    DiskMonitor,
    BatteryMonitor,
    BluetoothMonitor
};

enum class ClockStyle {
    FlipClock = 0,
    AnalogDial,
    StackedBento,
    ChronoRing,
    CouponClock
};

enum class CardStyle {
    CouponTop = 0,   // Countdown: Coupon Card | CPU/RAM: Graph | Disk: Storage Bar | Bat: Power | BT: Stack
    DeskPad,         // Countdown: Desk Pad    | Sys: Gauge Ring / BT: Quad Rings
    CinemaSlate,     // Countdown: Cinema Slate| Sys (CPU/RAM/Disk/Bat/BT): Liquid Glass
    CompactStrip     // Compact horizontal strip across all widget kinds
};

enum class TearAnimStyle {
    PageTear = 0,
    FlipFold = 1,
    QuickFade = 2
};

enum class WidgetColorId {
    MatteObsidian = 0,
    CrimsonTicket,
    CobaltInk,
    ForestMoss,
    AmberKraft,
    PlumVelvet,
    WarmIvory,
    LiquidGlass,
    Transparent,
    Custom,
    Count
};

enum class CycleMode {
    OneTime = 0,
    Yearly
};

enum class CornerPreset {
    TopLeft = 0,
    TopRight,
    BottomLeft,
    BottomRight,
    Custom
};

struct ColorRgba {
    float r{};
    float g{};
    float b{};
    float a{1.0f};
};

struct WidgetThemePalette {
    WidgetColorId id{WidgetColorId::MatteObsidian};
    const char* key{"obsidian"};
    const wchar_t* displayName{L"Matte Obsidian"};
    ColorRgba cardBg{};
    ColorRgba stubBg{};
    ColorRgba posterBg{};
    ColorRgba border{};
    ColorRgba stubLine{};
    ColorRgba punchHole{};
    ColorRgba inkPrimary{};
    ColorRgba inkSecondary{};
    ColorRgba inkMuted{};
    ColorRgba accent{};
    ColorRgba swatchPreview{};
    bool isLight{false};
};

struct WidgetConfig {
    std::string id;
    WidgetKind kind{WidgetKind::Countdown};
    std::string title{"Countdown"};
    std::string eyebrow;
    std::string targetDate{"2026-12-18"};
    std::string posterPath;
    std::string lastSeenDate;
    std::string targetDrive{"C:\\"};
    std::string targetDevice;
    CardStyle style{CardStyle::CouponTop};
    TearAnimStyle animStyle{TearAnimStyle::PageTear};
    WidgetColorId color{WidgetColorId::MatteObsidian};
    uint32_t customColorRgb{0x2F7BFF};
    float scale{1.0f}; // 0.60 .. 1.60
    CycleMode cycle{CycleMode::OneTime};
    CornerPreset corner{CornerPreset::Custom};
    int customX{1600};
    int customY{42};
    float opacity{0.96f};
    bool pinned{true};
    bool visible{true};
};

struct DesktopClockConfig {
    bool enabled{false};
    ClockStyle style{ClockStyle::FlipClock};
    bool showSeconds{false};
    bool hour24{false};
    bool dateMode{false};
    bool freePosition{false};
    int x{0};
    int y{0};
    float scale{1.0f}; // 0.35 .. 1.35
    float opacity{0.96f};
    int wallpaperPreset{0}; // 0=Solid Color, 1=Midnight Wave, 2=Ocean Mesh, 3=Sunset Silk, 4=Carbon Brushed
    std::string wallpaperPath;
    uint32_t bgRgb{0xEBEEF4u};
    uint32_t fgRgb{0x1C2330u};
};

struct AppConfig {
    bool launchAtStartup{false};
    bool pinBehindApps{true};
    bool dailyTearAnimation{true};
    bool snapToGrid{true};
    bool autoUpdate{false};
    std::string selectedWidgetId;
    std::vector<WidgetConfig> widgets;
    DesktopClockConfig clock;
};

struct SearchPosterResult {
    std::string title;
    std::string year;
    std::string releaseDate;
    std::string kind;
    std::string imageUrl;
    std::string localPosterPath;
};

[[nodiscard]] constexpr std::array<WidgetThemePalette, 9> GetPresetThemePalettes() noexcept {
    constexpr auto rgb = [](uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) constexpr -> ColorRgba {
        return {static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f,
                static_cast<float>(b) / 255.0f, a};
    };

    return {{
        {
            WidgetColorId::MatteObsidian,
            "obsidian",
            L"Matte Obsidian (Default)",
            rgb(17, 17, 21),
            rgb(25, 25, 31),
            rgb(20, 22, 24),
            rgb(255, 255, 255, 0.10f),
            rgb(255, 255, 255, 0.08f),
            rgb(5, 5, 8, 0.92f),
            rgb(245, 245, 247),
            rgb(196, 196, 204),
            rgb(122, 122, 132),
            rgb(45, 184, 166),
            rgb(26, 26, 32),
            false,
        },
        {
            WidgetColorId::CrimsonTicket,
            "crimson",
            L"Crimson Ticket",
            rgb(28, 14, 17),
            rgb(40, 19, 23),
            rgb(34, 17, 21),
            rgb(255, 118, 132, 0.18f),
            rgb(255, 140, 152, 0.14f),
            rgb(8, 4, 6, 0.94f),
            rgb(255, 240, 242),
            rgb(228, 176, 184),
            rgb(164, 108, 118),
            rgb(255, 77, 94),
            rgb(185, 42, 58),
            false,
        },
        {
            WidgetColorId::CobaltInk,
            "cobalt",
            L"Cobalt Ink",
            rgb(14, 21, 33),
            rgb(20, 30, 47),
            rgb(17, 25, 38),
            rgb(120, 182, 255, 0.18f),
            rgb(138, 192, 255, 0.14f),
            rgb(5, 8, 14, 0.94f),
            rgb(238, 245, 255),
            rgb(176, 198, 228),
            rgb(106, 130, 162),
            rgb(92, 168, 255),
            rgb(46, 112, 204),
            false,
        },
        {
            WidgetColorId::ForestMoss,
            "moss",
            L"Forest Moss",
            rgb(14, 25, 20),
            rgb(20, 36, 28),
            rgb(17, 30, 24),
            rgb(92, 224, 156, 0.16f),
            rgb(112, 224, 164, 0.12f),
            rgb(4, 9, 7, 0.94f),
            rgb(236, 252, 242),
            rgb(174, 212, 188),
            rgb(104, 146, 120),
            rgb(74, 222, 128),
            rgb(36, 148, 86),
            false,
        },
        {
            WidgetColorId::AmberKraft,
            "kraft",
            L"Amber Kraft",
            rgb(29, 22, 15),
            rgb(42, 31, 21),
            rgb(35, 26, 18),
            rgb(245, 178, 82, 0.18f),
            rgb(245, 190, 108, 0.14f),
            rgb(10, 7, 4, 0.94f),
            rgb(255, 245, 228),
            rgb(226, 196, 152),
            rgb(156, 128, 92),
            rgb(245, 166, 35),
            rgb(194, 124, 34),
            false,
        },
        {
            WidgetColorId::PlumVelvet,
            "plum",
            L"Plum Velvet",
            rgb(24, 16, 30),
            rgb(34, 22, 43),
            rgb(29, 19, 36),
            rgb(212, 158, 255, 0.18f),
            rgb(218, 174, 255, 0.14f),
            rgb(8, 5, 11, 0.94f),
            rgb(248, 240, 255),
            rgb(208, 184, 226),
            rgb(138, 114, 156),
            rgb(210, 156, 255),
            rgb(140, 82, 196),
            false,
        },
        {
            WidgetColorId::WarmIvory,
            "ivory",
            L"Warm Paper",
            rgb(234, 229, 220),
            rgb(220, 213, 201),
            rgb(212, 205, 194),
            rgb(24, 22, 20, 0.14f),
            rgb(24, 22, 20, 0.14f),
            rgb(20, 18, 16, 0.85f),
            rgb(22, 22, 26),
            rgb(72, 70, 66),
            rgb(120, 116, 110),
            rgb(24, 24, 28),
            rgb(228, 222, 210),
            true,
        },
        {
            WidgetColorId::LiquidGlass,
            "liquid_glass",
            L"Liquid Glass",
            rgb(190, 220, 255, 0.18f),
            rgb(210, 232, 255, 0.22f),
            rgb(16, 22, 34, 0.28f),
            rgb(255, 255, 255, 0.42f),
            rgb(255, 255, 255, 0.26f),
            rgb(10, 14, 20, 0.40f),
            rgb(255, 255, 255),
            rgb(236, 244, 255),
            rgb(210, 224, 244),
            rgb(88, 226, 255),
            rgb(138, 204, 255, 0.65f),
            false,
        },
        {
            WidgetColorId::Transparent,
            "transparent",
            L"Transparent Clear",
            rgb(16, 18, 24, 0.06f),
            rgb(20, 22, 28, 0.10f),
            rgb(16, 18, 24, 0.14f),
            rgb(255, 255, 255, 0.24f),
            rgb(255, 255, 255, 0.18f),
            rgb(0, 0, 0, 0.0f),
            rgb(255, 255, 255),
            rgb(232, 236, 244),
            rgb(205, 212, 224),
            rgb(72, 222, 198),
            rgb(255, 255, 255, 0.20f),
            false,
        },
    }};
}

[[nodiscard]] inline WidgetThemePalette BuildCustomPalette(uint32_t rgbHex) noexcept {
    const float r = static_cast<float>((rgbHex >> 16) & 0xFFu) / 255.0f;
    const float g = static_cast<float>((rgbHex >> 8) & 0xFFu) / 255.0f;
    const float b = static_cast<float>(rgbHex & 0xFFu) / 255.0f;
    const float lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    const bool light = (lum > 0.52f);

    auto shift = [](float v, float delta) noexcept -> float {
        return std::clamp(v + delta, 0.0f, 1.0f);
    };

    WidgetThemePalette p{};
    p.id = WidgetColorId::Custom;
    p.key = "custom";
    p.displayName = L"Custom Color";
    p.cardBg = {r, g, b, 1.0f};
    p.stubBg = light ? ColorRgba{shift(r, -0.06f), shift(g, -0.06f), shift(b, -0.06f), 1.0f}
                     : ColorRgba{shift(r, +0.05f), shift(g, +0.05f), shift(b, +0.05f), 1.0f};
    p.posterBg = light ? ColorRgba{shift(r, -0.10f), shift(g, -0.10f), shift(b, -0.10f), 1.0f}
                       : ColorRgba{shift(r, +0.02f), shift(g, +0.02f), shift(b, +0.02f), 1.0f};
    p.border = light ? ColorRgba{0.08f, 0.08f, 0.10f, 0.16f}
                     : ColorRgba{1.0f, 1.0f, 1.0f, 0.14f};
    p.stubLine = light ? ColorRgba{0.08f, 0.08f, 0.10f, 0.12f}
                       : ColorRgba{1.0f, 1.0f, 1.0f, 0.10f};
    p.punchHole = ColorRgba{0.03f, 0.03f, 0.05f, 0.90f};
    p.inkPrimary = light ? ColorRgba{0.09f, 0.09f, 0.11f, 1.0f} : ColorRgba{0.96f, 0.96f, 0.98f, 1.0f};
    p.inkSecondary = light ? ColorRgba{0.26f, 0.26f, 0.30f, 1.0f} : ColorRgba{0.80f, 0.80f, 0.86f, 1.0f};
    p.inkMuted = light ? ColorRgba{0.44f, 0.44f, 0.48f, 1.0f} : ColorRgba{0.58f, 0.58f, 0.64f, 1.0f};
    p.accent = light ? ColorRgba{0.10f, 0.10f, 0.12f, 1.0f} : ColorRgba{0.96f, 0.96f, 0.98f, 1.0f};
    p.swatchPreview = {r, g, b, 1.0f};
    p.isLight = light;
    return p;
}

[[nodiscard]] inline WidgetThemePalette ResolveWidgetPalette(const WidgetConfig& w) noexcept {
    if (w.color == WidgetColorId::Custom) {
        return BuildCustomPalette(w.customColorRgb);
    }
    static constexpr auto kPresets = GetPresetThemePalettes();
    const auto idx = static_cast<size_t>(w.color);
    if (idx < kPresets.size()) {
        return kPresets[idx];
    }
    return kPresets[0];
}

[[nodiscard]] inline const WidgetThemePalette& GetThemePalette(WidgetColorId id) noexcept {
    static constexpr auto kPresets = GetPresetThemePalettes();
    const auto idx = static_cast<size_t>(id);
    if (idx < kPresets.size()) {
        return kPresets[idx];
    }
    return kPresets[0];
}

[[nodiscard]] inline WidgetColorId ColorIdFromKey(std::string_view key) noexcept {
    if (key == "custom") return WidgetColorId::Custom;
    constexpr auto kPresets = GetPresetThemePalettes();
    for (const auto& p : kPresets) {
        if (key == p.key) {
            return p.id;
        }
    }
    return WidgetColorId::MatteObsidian;
}

[[nodiscard]] inline std::string ColorToKey(WidgetColorId id) {
    if (id == WidgetColorId::Custom) return "custom";
    return GetThemePalette(id).key;
}

[[nodiscard]] inline const char* KindToKey(WidgetKind k) noexcept {
    switch (k) {
    case WidgetKind::Countdown: return "countdown";
    case WidgetKind::CpuMonitor: return "cpu";
    case WidgetKind::RamMonitor: return "ram";
    case WidgetKind::DiskMonitor: return "disk";
    case WidgetKind::BatteryMonitor: return "battery";
    case WidgetKind::BluetoothMonitor: return "bluetooth";
    }
    return "countdown";
}

[[nodiscard]] inline WidgetKind KindFromKey(std::string_view k) noexcept {
    if (k == "cpu") return WidgetKind::CpuMonitor;
    if (k == "ram") return WidgetKind::RamMonitor;
    if (k == "disk") return WidgetKind::DiskMonitor;
    if (k == "battery") return WidgetKind::BatteryMonitor;
    if (k == "bluetooth") return WidgetKind::BluetoothMonitor;
    return WidgetKind::Countdown;
}

[[nodiscard]] inline const wchar_t* KindDisplayName(WidgetKind k) noexcept {
    switch (k) {
    case WidgetKind::Countdown: return L"Countdown";
    case WidgetKind::CpuMonitor: return L"CPU Monitor";
    case WidgetKind::RamMonitor: return L"RAM Monitor";
    case WidgetKind::DiskMonitor: return L"Disk Drive";
    case WidgetKind::BatteryMonitor: return L"Laptop Battery";
    case WidgetKind::BluetoothMonitor: return L"Bluetooth";
    }
    return L"Countdown";
}

[[nodiscard]] inline const char* ClockStyleToKey(ClockStyle s) noexcept {
    switch (s) {
    case ClockStyle::FlipClock: return "flip";
    case ClockStyle::AnalogDial: return "analog";
    case ClockStyle::StackedBento: return "bento";
    case ClockStyle::ChronoRing: return "chrono";
    case ClockStyle::CouponClock: return "coupon";
    }
    return "flip";
}

[[nodiscard]] inline ClockStyle ClockStyleFromKey(std::string_view k) noexcept {
    if (k == "analog") return ClockStyle::AnalogDial;
    if (k == "bento") return ClockStyle::StackedBento;
    if (k == "chrono") return ClockStyle::ChronoRing;
    if (k == "coupon") return ClockStyle::CouponClock;
    return ClockStyle::FlipClock;
}

[[nodiscard]] inline const wchar_t* ClockStyleDisplayName(ClockStyle s) noexcept {
    switch (s) {
    case ClockStyle::FlipClock: return L"Flip Clock";
    case ClockStyle::AnalogDial: return L"Studio Analog";
    case ClockStyle::StackedBento: return L"Stacked Bold";
    case ClockStyle::ChronoRing: return L"Chrono Ring";
    case ClockStyle::CouponClock: return L"Coupon Clock";
    }
    return L"Flip Clock";
}

[[nodiscard]] inline const char* StyleToKey(CardStyle s) noexcept {
    switch (s) {
    case CardStyle::CouponTop: return "coupon_top";
    case CardStyle::DeskPad: return "desk_pad";
    case CardStyle::CinemaSlate: return "cinema_slate";
    case CardStyle::CompactStrip: return "compact_strip";
    }
    return "coupon_top";
}

[[nodiscard]] inline CardStyle StyleFromKey(std::string_view k) noexcept {
    if (k == "desk_pad") return CardStyle::DeskPad;
    if (k == "cinema_slate") return CardStyle::CinemaSlate;
    if (k == "compact_strip") return CardStyle::CompactStrip;
    return CardStyle::CouponTop;
}

[[nodiscard]] inline const char* CycleToKey(CycleMode c) noexcept {
    return c == CycleMode::Yearly ? "yearly" : "onetime";
}

[[nodiscard]] inline CycleMode CycleFromKey(std::string_view k) noexcept {
    return k == "yearly" ? CycleMode::Yearly : CycleMode::OneTime;
}

[[nodiscard]] inline const char* CornerToKey(CornerPreset c) noexcept {
    switch (c) {
    case CornerPreset::TopLeft: return "tl";
    case CornerPreset::TopRight: return "tr";
    case CornerPreset::BottomLeft: return "bl";
    case CornerPreset::BottomRight: return "br";
    case CornerPreset::Custom: return "custom";
    }
    return "tl";
}

[[nodiscard]] inline CornerPreset CornerFromKey(std::string_view k) noexcept {
    if (k == "tr") return CornerPreset::TopRight;
    if (k == "bl") return CornerPreset::BottomLeft;
    if (k == "br") return CornerPreset::BottomRight;
    if (k == "custom") return CornerPreset::Custom;
    return CornerPreset::TopLeft;
}

} // namespace inex
