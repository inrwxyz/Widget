#pragma once

#include "types.hpp"

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

namespace inex {

struct CountdownStatus {
    int daysLeft{0};         // 0 on target day, >0 future, <0 passed (OneTime only)
    bool isToday{false};
    bool isPassed{false};
    std::chrono::year_month_day resolvedTarget{};
    std::string formattedDateBadge; // e.g., "DEC 18"
};

[[nodiscard]] std::optional<std::chrono::year_month_day> ParseIsoDate(std::string_view iso) noexcept;
[[nodiscard]] std::string FormatIsoDate(std::chrono::year_month_day ymd);
[[nodiscard]] std::chrono::year_month_day GetLocalToday() noexcept;
[[nodiscard]] std::chrono::year_month_day AddDateOffset(std::chrono::year_month_day ymd,
                                                        int deltaYears,
                                                        int deltaMonths,
                                                        int deltaDays) noexcept;

[[nodiscard]] CountdownStatus CalculateCountdown(std::string_view targetDateIso,
                                                 std::chrono::year_month_day today,
                                                 CycleMode cycle) noexcept;

[[nodiscard]] bool ShouldTriggerMorningTearOff(const WidgetConfig& widget,
                                               std::chrono::year_month_day today,
                                               bool featureEnabled) noexcept;

[[nodiscard]] std::string Utf16ToUtf8(std::wstring_view wide);
[[nodiscard]] std::wstring Utf8ToUtf16(std::string_view utf8);

} // namespace inex
