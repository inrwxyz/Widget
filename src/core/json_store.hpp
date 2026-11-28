#pragma once

#include "types.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace inex {

struct JsonValue;
using JsonArray = std::vector<JsonValue>;
using JsonObject = std::map<std::string, JsonValue, std::less<>>;

struct JsonValue {
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, JsonArray, JsonObject>;
    Storage data{nullptr};

    [[nodiscard]] bool isNull() const noexcept { return std::holds_alternative<std::nullptr_t>(data); }
    [[nodiscard]] bool isBool() const noexcept { return std::holds_alternative<bool>(data); }
    [[nodiscard]] bool isNumber() const noexcept { return std::holds_alternative<double>(data); }
    [[nodiscard]] bool isString() const noexcept { return std::holds_alternative<std::string>(data); }
    [[nodiscard]] bool isArray() const noexcept { return std::holds_alternative<JsonArray>(data); }
    [[nodiscard]] bool isObject() const noexcept { return std::holds_alternative<JsonObject>(data); }

    [[nodiscard]] std::string asString(std::string_view fallback = "") const {
        if (const auto* s = std::get_if<std::string>(&data)) return *s;
        return std::string(fallback);
    }
    [[nodiscard]] double asNumber(double fallback = 0.0) const noexcept {
        if (const auto* n = std::get_if<double>(&data)) return *n;
        return fallback;
    }
    [[nodiscard]] int asInt(int fallback = 0) const noexcept {
        if (const auto* n = std::get_if<double>(&data)) return static_cast<int>(*n);
        return fallback;
    }
    [[nodiscard]] bool asBool(bool fallback = false) const noexcept {
        if (const auto* b = std::get_if<bool>(&data)) return *b;
        return fallback;
    }
    [[nodiscard]] const JsonValue* find(std::string_view key) const noexcept {
        const auto* obj = std::get_if<JsonObject>(&data);
        if (!obj) return nullptr;
        auto it = obj->find(key);
        return it == obj->end() ? nullptr : &it->second;
    }
};

[[nodiscard]] std::optional<JsonValue> ParseJson(std::string_view input);
[[nodiscard]] std::string EscapeJsonString(std::string_view s);

[[nodiscard]] std::string SerializeAppConfig(const AppConfig& cfg);
[[nodiscard]] AppConfig DeserializeAppConfig(std::string_view jsonText);
[[nodiscard]] AppConfig CreateDefaultConfig();

[[nodiscard]] std::filesystem::path GetAppDataDir();
[[nodiscard]] std::filesystem::path GetPostersDir();
[[nodiscard]] std::filesystem::path GetConfigPath();

[[nodiscard]] AppConfig LoadConfigFromDisk();
bool SaveConfigToDisk(const AppConfig& cfg);

[[nodiscard]] std::string GenerateWidgetId();

} // namespace inex
