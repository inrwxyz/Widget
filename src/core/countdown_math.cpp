#include "countdown_math.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>

namespace inex {

namespace {

[[nodiscard]] std::chrono::year_month_day ClampDayInMonth(std::chrono::year y,
                                                          std::chrono::month m,
                                                          std::chrono::day d) noexcept {
    const std::chrono::year_month_day_last lastDay{y / m / std::chrono::last};
    const unsigned maxD = static_cast<unsigned>(lastDay.day());
    const unsigned clamped = std::clamp(static_cast<unsigned>(d), 1u, maxD);
    return y / m / std::chrono::day{clamped};
}

} // namespace

std::optional<std::chrono::year_month_day> ParseIsoDate(std::string_view iso) noexcept {
    if (iso.size() != 10 || iso[4] != '-' || iso[7] != '-') {
        return std::nullopt;
    }
    auto parseDigits = [](std::string_view s) noexcept -> int {
        int val = 0;
        for (char c : s) {
            if (c < '0' || c > '9') return -1;
            val = val * 10 + (c - '0');
        }
        return val;
    };

    const int y = parseDigits(iso.substr(0, 4));
    const int m = parseDigits(iso.substr(5, 2));
    const int d = parseDigits(iso.substr(8, 2));
    if (y < 1900 || y > 2200 || m < 1 || m > 12 || d < 1 || d > 31) {
        return std::nullopt;
    }

    const std::chrono::year_month_day ymd{
        std::chrono::year{y},
        std::chrono::month{static_cast<unsigned>(m)},
        std::chrono::day{static_cast<unsigned>(d)},
    };
    if (!ymd.ok()) {
        return std::nullopt;
    }
    return ymd;
}

std::string FormatIsoDate(std::chrono::year_month_day ymd) {
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "%04d-%02u-%02u",
                  static_cast<int>(ymd.year()),
                  static_cast<unsigned>(ymd.month()),
                  static_cast<unsigned>(ymd.day()));
    return std::string(buf);
}

std::chrono::year_month_day GetLocalToday() noexcept {
    SYSTEMTIME st{};
    ::GetLocalTime(&st);
    return std::chrono::year{st.wYear} /
           std::chrono::month{static_cast<unsigned>(st.wMonth)} /
           std::chrono::day{static_cast<unsigned>(st.wDay)};
}

std::chrono::year_month_day AddDateOffset(std::chrono::year_month_day ymd,
                                          int deltaYears,
                                          int deltaMonths,
                                          int deltaDays) noexcept {
    if (!ymd.ok()) {
        ymd = GetLocalToday();
    }
    int y = static_cast<int>(ymd.year()) + deltaYears;
    int m = static_cast<int>(static_cast<unsigned>(ymd.month())) + deltaMonths;
    while (m > 12) {
        m -= 12;
        ++y;
    }
    while (m < 1) {
        m += 12;
        --y;
    }
    y = std::clamp(y, 1970, 2150);

    const auto adjustedYm = ClampDayInMonth(
        std::chrono::year{y},
        std::chrono::month{static_cast<unsigned>(m)},
        ymd.day());
    const auto sys = std::chrono::sys_days{adjustedYm} + std::chrono::days{deltaDays};
    return std::chrono::year_month_day{sys};
}

CountdownStatus CalculateCountdown(std::string_view targetDateIso,
                                     std::chrono::year_month_day today,
                                     CycleMode cycle) noexcept {
    CountdownStatus status{};
    const auto parsed = ParseIsoDate(targetDateIso);
    const std::chrono::year_month_day baseTarget = parsed.value_or(today);

    std::chrono::year_month_day resolved = baseTarget;
    if (cycle == CycleMode::Yearly) {
        resolved = ClampDayInMonth(today.year(), baseTarget.month(), baseTarget.day());
        if (std::chrono::sys_days{resolved} < std::chrono::sys_days{today}) {
            resolved = ClampDayInMonth(today.year() + std::chrono::years{1},
                                       baseTarget.month(), baseTarget.day());
        }
    }

    const int diff = static_cast<int>(
        (std::chrono::sys_days{resolved} - std::chrono::sys_days{today}).count());

    status.daysLeft = diff;
    status.isToday = (diff == 0);
    status.isPassed = (diff < 0);
    status.resolvedTarget = resolved;

    static constexpr std::array<const char*, 12> kMonths{
        "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
        "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"
    };
    const unsigned monthIdx = static_cast<unsigned>(resolved.month());
    const char* monthStr = (monthIdx >= 1 && monthIdx <= 12) ? kMonths[monthIdx - 1] : "---";
    char badge[24]{};
    std::snprintf(badge, sizeof(badge), "%s %02u", monthStr, static_cast<unsigned>(resolved.day()));
    status.formattedDateBadge = badge;

    return status;
}

bool ShouldTriggerMorningTearOff(const WidgetConfig& widget,
                                 std::chrono::year_month_day today,
                                 bool featureEnabled) noexcept {
    if (!featureEnabled || !widget.visible) {
        return false;
    }
    const std::string todayIso = FormatIsoDate(today);
    if (widget.lastSeenDate.empty() || widget.lastSeenDate == todayIso) {
        return false;
    }
    const auto lastParsed = ParseIsoDate(widget.lastSeenDate);
    if (!lastParsed.has_value() || std::chrono::sys_days{*lastParsed} >= std::chrono::sys_days{today}) {
        return false;
    }
    const auto status = CalculateCountdown(widget.targetDate, today, widget.cycle);
    return status.daysLeft >= 0;
}

std::string Utf16ToUtf8(std::wstring_view wide) {
    if (wide.empty()) return {};
    const int needed = ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToUtf16(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int needed = ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

} // namespace inex
