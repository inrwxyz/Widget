#include "json_store.hpp"
#include "countdown_math.hpp"
#include "win_raii.hpp"

#include <shlobj.h>
#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <random>
#include <sstream>

namespace inex {

namespace {

class JsonParser {
public:
    explicit JsonParser(std::string_view src) noexcept : src_(src) {}

    [[nodiscard]] std::optional<JsonValue> parse() {
        skipWs();
        auto val = parseValue(0);
        if (!val.has_value()) return std::nullopt;
        skipWs();
        if (pos_ != src_.size()) return std::nullopt;
        return val;
    }

private:
    static constexpr int kMaxDepth = 64;
    std::string_view src_;
    size_t pos_{0};

    void skipWs() noexcept {
        while (pos_ < src_.size()) {
            const char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    [[nodiscard]] bool consume(char expected) noexcept {
        if (pos_ < src_.size() && src_[pos_] == expected) {
            ++pos_;
            return true;
        }
        return false;
    }

    [[nodiscard]] std::optional<JsonValue> parseValue(int depth) {
        if (depth > kMaxDepth) return std::nullopt;
        skipWs();
        if (pos_ >= src_.size()) return std::nullopt;
        const char c = src_[pos_];
        if (c == '{') return parseObject(depth + 1);
        if (c == '[') return parseArray(depth + 1);
        if (c == '"') {
            auto s = parseString();
            if (!s.has_value()) return std::nullopt;
            return JsonValue{*std::move(s)};
        }
        if (c == 't' && src_.substr(pos_, 4) == "true") {
            pos_ += 4;
            return JsonValue{true};
        }
        if (c == 'f' && src_.substr(pos_, 5) == "false") {
            pos_ += 5;
            return JsonValue{false};
        }
        if (c == 'n' && src_.substr(pos_, 4) == "null") {
            pos_ += 4;
            return JsonValue{nullptr};
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return parseNumber();
        }
        return std::nullopt;
    }

    static void appendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7Fu) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFu) {
            out.push_back(static_cast<char>(0xC0u | ((cp >> 6) & 0x1Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0xFFFFu) {
            out.push_back(static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0x10FFFFu) {
            out.push_back(static_cast<char>(0xF0u | ((cp >> 18) & 0x07u)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    }

    [[nodiscard]] std::optional<uint32_t> parseHex4() noexcept {
        if (pos_ + 4 > src_.size()) return std::nullopt;
        uint32_t val = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = src_[pos_++];
            val <<= 4;
            if (c >= '0' && c <= '9') val |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') val |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') val |= static_cast<uint32_t>(c - 'A' + 10);
            else return std::nullopt;
        }
        return val;
    }

    [[nodiscard]] std::optional<std::string> parseString() {
        if (!consume('"')) return std::nullopt;
        std::string out;
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20u) return std::nullopt;
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (pos_ >= src_.size()) return std::nullopt;
            const char esc = src_[pos_++];
            switch (esc) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                auto u1 = parseHex4();
                if (!u1.has_value()) return std::nullopt;
                uint32_t cp = *u1;
                if (cp >= 0xD800u && cp <= 0xDBFFu && pos_ + 2 <= src_.size() &&
                    src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                    pos_ += 2;
                    auto u2 = parseHex4();
                    if (!u2.has_value()) return std::nullopt;
                    if (*u2 >= 0xDC00u && *u2 <= 0xDFFFu) {
                        cp = 0x10000u + (((cp - 0xD800u) << 10) | (*u2 - 0xDC00u));
                    }
                }
                appendUtf8(out, cp);
                break;
            }
            default:
                return std::nullopt;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<JsonValue> parseNumber() noexcept {
        const size_t start = pos_;
        if (src_[pos_] == '-') ++pos_;
        if (pos_ >= src_.size()) return std::nullopt;
        if (src_[pos_] == '0') {
            ++pos_;
        } else if (src_[pos_] >= '1' && src_[pos_] <= '9') {
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        } else {
            return std::nullopt;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') return std::nullopt;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') return std::nullopt;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        double val = 0.0;
        const auto [ptr, ec] = std::from_chars(src_.data() + start, src_.data() + pos_, val);
        if (ec != std::errc{} || ptr != src_.data() + pos_) {
            return std::nullopt;
        }
        return JsonValue{val};
    }

    [[nodiscard]] std::optional<JsonValue> parseArray(int depth) {
        if (!consume('[')) return std::nullopt;
        JsonArray arr;
        skipWs();
        if (consume(']')) return JsonValue{std::move(arr)};
        while (true) {
            auto item = parseValue(depth);
            if (!item.has_value()) return std::nullopt;
            arr.push_back(std::move(*item));
            skipWs();
            if (consume(']')) return JsonValue{std::move(arr)};
            if (!consume(',')) return std::nullopt;
        }
    }

    [[nodiscard]] std::optional<JsonValue> parseObject(int depth) {
        if (!consume('{')) return std::nullopt;
        JsonObject obj;
        skipWs();
        if (consume('}')) return JsonValue{std::move(obj)};
        while (true) {
            skipWs();
            auto key = parseString();
            if (!key.has_value()) return std::nullopt;
            skipWs();
            if (!consume(':')) return std::nullopt;
            auto val = parseValue(depth);
            if (!val.has_value()) return std::nullopt;
            obj.insert_or_assign(std::move(*key), std::move(*val));
            skipWs();
            if (consume('}')) return JsonValue{std::move(obj)};
            if (!consume(',')) return std::nullopt;
        }
    }
};

} // namespace

std::optional<JsonValue> ParseJson(std::string_view input) {
    JsonParser parser{input};
    return parser.parse();
}

std::string EscapeJsonString(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20u) {
                char hex[8]{};
                std::snprintf(hex, sizeof(hex), "\\u%04x", static_cast<unsigned>(c));
                out += hex;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    out.push_back('"');
    return out;
}

std::string GenerateWidgetId() {
    static std::mt19937_64 rng{std::random_device{}()};
    const uint64_t a = rng();
    char buf[24]{};
    std::snprintf(buf, sizeof(buf), "w_%012llx", static_cast<unsigned long long>(a & 0xFFFFFFFFFFFFull));
    return std::string(buf);
}

AppConfig CreateDefaultConfig() {
    AppConfig cfg{};
    cfg.launchAtStartup = false;
    cfg.pinBehindApps = true;
    cfg.dailyTearAnimation = true;

    const auto today = GetLocalToday();
    const auto sampleTarget = AddDateOffset(today, 0, 0, 14);
    const std::string todayIso = FormatIsoDate(today);

    WidgetConfig def{};
    def.id = "w_default";
    def.title = "Countdown";
    def.eyebrow = "";
    def.targetDate = FormatIsoDate(sampleTarget);
    def.lastSeenDate = todayIso;
    def.style = CardStyle::CouponTop;
    def.animStyle = TearAnimStyle::PageTear;
    def.color = WidgetColorId::MatteObsidian;
    def.scale = 1.0f;
    def.cycle = CycleMode::OneTime;
    def.corner = CornerPreset::Custom;
    def.customX = 1600;
    def.customY = 42;
    def.opacity = 0.96f;
    def.pinned = true;
    def.visible = true;

    cfg.selectedWidgetId = def.id;
    cfg.widgets.push_back(std::move(def));
    return cfg;
}

std::string SerializeAppConfig(const AppConfig& cfg) {
    std::ostringstream os;
    os << "{\n";
    os << "  \"pinBehindApps\": " << (cfg.pinBehindApps ? "true" : "false") << ",\n";
    os << "  \"dailyTearAnimation\": " << (cfg.dailyTearAnimation ? "true" : "false") << ",\n";
    os << "  \"snapToGrid\": " << (cfg.snapToGrid ? "true" : "false") << ",\n";
    os << "  \"autoUpdate\": " << (cfg.autoUpdate ? "true" : "false") << ",\n";
    os << "  \"selectedWidgetId\": " << EscapeJsonString(cfg.selectedWidgetId) << ",\n";
    os << "  \"widgets\": [\n";
    for (size_t i = 0; i < cfg.widgets.size(); ++i) {
        const auto& w = cfg.widgets[i];
        os << "    {\n";
        os << "      \"id\": " << EscapeJsonString(w.id) << ",\n";
        os << "      \"kind\": " << EscapeJsonString(KindToKey(w.kind)) << ",\n";
        os << "      \"title\": " << EscapeJsonString(w.title) << ",\n";
        os << "      \"eyebrow\": " << EscapeJsonString(w.eyebrow) << ",\n";
        os << "      \"targetDate\": " << EscapeJsonString(w.targetDate) << ",\n";
        os << "      \"posterPath\": " << EscapeJsonString(w.posterPath) << ",\n";
        os << "      \"lastSeenDate\": " << EscapeJsonString(w.lastSeenDate) << ",\n";
        os << "      \"targetDrive\": " << EscapeJsonString(w.targetDrive) << ",\n";
        os << "      \"targetDevice\": " << EscapeJsonString(w.targetDevice) << ",\n";
        os << "      \"style\": " << EscapeJsonString(StyleToKey(w.style)) << ",\n";
        os << "      \"animStyle\": " << static_cast<int>(w.animStyle) << ",\n";
        os << "      \"color\": " << EscapeJsonString(ColorToKey(w.color)) << ",\n";
        char hexBuf[16]{};
        std::snprintf(hexBuf, sizeof(hexBuf), "%06X", static_cast<unsigned>(w.customColorRgb & 0xFFFFFFu));
        os << "      \"customColorHex\": " << EscapeJsonString(hexBuf) << ",\n";
        char scBuf[16]{};
        std::snprintf(scBuf, sizeof(scBuf), "%.2f", std::clamp(w.scale, 0.60f, 1.60f));
        os << "      \"scale\": " << scBuf << ",\n";
        os << "      \"cycle\": " << EscapeJsonString(CycleToKey(w.cycle)) << ",\n";
        os << "      \"corner\": " << EscapeJsonString(CornerToKey(w.corner)) << ",\n";
        os << "      \"customX\": " << w.customX << ",\n";
        os << "      \"customY\": " << w.customY << ",\n";
        char opBuf[16]{};
        std::snprintf(opBuf, sizeof(opBuf), "%.2f", std::clamp(w.opacity, 0.15f, 1.0f));
        os << "      \"opacity\": " << opBuf << ",\n";
        os << "      \"pinned\": " << (w.pinned ? "true" : "false") << ",\n";
        os << "      \"visible\": " << (w.visible ? "true" : "false") << "\n";
        os << "    }" << (i + 1 < cfg.widgets.size() ? "," : "") << "\n";
    }
    os << "  ]\n";
    os << "}\n";
    return os.str();
}

AppConfig DeserializeAppConfig(std::string_view jsonText) {
    const auto parsed = ParseJson(jsonText);
    if (!parsed.has_value() || !parsed->isObject()) {
        return CreateDefaultConfig();
    }

    AppConfig cfg{};
    if (const auto* v = parsed->find("pinBehindApps")) cfg.pinBehindApps = v->asBool(true);
    if (const auto* v = parsed->find("dailyTearAnimation")) cfg.dailyTearAnimation = v->asBool(true);
    if (const auto* v = parsed->find("snapToGrid")) cfg.snapToGrid = v->asBool(true);
    if (const auto* v = parsed->find("autoUpdate")) cfg.autoUpdate = v->asBool(false);
    if (const auto* v = parsed->find("selectedWidgetId")) cfg.selectedWidgetId = v->asString();

    if (const auto* arrVal = parsed->find("widgets"); arrVal && arrVal->isArray()) {
        for (const auto& item : std::get<JsonArray>(arrVal->data)) {
            if (!item.isObject()) continue;
            WidgetConfig w{};
            if (const auto* f = item.find("id")) w.id = f->asString();
            if (w.id.empty()) w.id = GenerateWidgetId();
            if (const auto* f = item.find("kind")) w.kind = KindFromKey(f->asString("countdown"));
            if (const auto* f = item.find("title")) w.title = f->asString("Countdown");
            if (const auto* f = item.find("eyebrow")) w.eyebrow = f->asString("");
            if (const auto* f = item.find("targetDate")) w.targetDate = f->asString();
            if (!ParseIsoDate(w.targetDate).has_value()) {
                w.targetDate = FormatIsoDate(GetLocalToday());
            }
            if (const auto* f = item.find("posterPath")) w.posterPath = f->asString();
            if (const auto* f = item.find("lastSeenDate")) w.lastSeenDate = f->asString();
            if (const auto* f = item.find("targetDrive")) w.targetDrive = f->asString("C:\\");
            if (const auto* f = item.find("targetDevice")) w.targetDevice = f->asString();
            if (const auto* f = item.find("style")) w.style = StyleFromKey(f->asString("coupon_top"));
            if (const auto* f = item.find("animStyle")) {
                const int a = f->asInt(0);
                w.animStyle = (a == 1) ? TearAnimStyle::FlipFold : ((a == 2) ? TearAnimStyle::QuickFade : TearAnimStyle::PageTear);
            }
            if (const auto* f = item.find("color")) w.color = ColorIdFromKey(f->asString("obsidian"));
            if (const auto* f = item.find("customColorHex"); f && f->isString()) {
                const auto hexStr = f->asString();
                uint32_t hexVal = 0;
                const auto [ptr, ec] = std::from_chars(hexStr.data(), hexStr.data() + hexStr.size(), hexVal, 16);
                if (ec == std::errc{} && ptr == hexStr.data() + hexStr.size()) {
                    w.customColorRgb = hexVal & 0xFFFFFFu;
                }
            }
            if (const auto* f = item.find("scale")) {
                w.scale = static_cast<float>(std::clamp(f->asNumber(1.0), 0.60, 1.60));
            } else if (const auto* fSz = item.find("size")) {
                const auto s = fSz->asString("medium");
                w.scale = (s == "compact") ? 0.83f : ((s == "large") ? 1.22f : 1.0f);
            }
            if (const auto* f = item.find("cycle")) w.cycle = CycleFromKey(f->asString("onetime"));
            if (const auto* f = item.find("corner")) w.corner = CornerFromKey(f->asString("custom"));
            if (const auto* f = item.find("customX")) w.customX = f->asInt(42);
            if (const auto* f = item.find("customY")) w.customY = f->asInt(42);
            if (const auto* f = item.find("opacity")) {
                w.opacity = static_cast<float>(std::clamp(f->asNumber(0.96), 0.15, 1.0));
            }
            if (const auto* f = item.find("pinned")) w.pinned = f->asBool(true);
            if (const auto* f = item.find("visible")) w.visible = f->asBool(true);
            cfg.widgets.push_back(std::move(w));
        }
    }

    if (cfg.selectedWidgetId.empty() && !cfg.widgets.empty()) {
        cfg.selectedWidgetId = cfg.widgets.front().id;
    }
    return cfg;
}

std::filesystem::path GetAppDataDir() {
    PWSTR localAppData = nullptr;
    std::filesystem::path base;
    if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
        base = std::filesystem::path(localAppData);
        ::CoTaskMemFree(localAppData);
    } else {
        base = std::filesystem::temp_directory_path();
    }
    std::filesystem::path dir = base / L"Widget";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::filesystem::path GetPostersDir() {
    auto dir = GetAppDataDir() / L"posters";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::filesystem::path GetConfigPath() {
    return GetAppDataDir() / L"config.json";
}

AppConfig LoadConfigFromDisk() {
    const auto path = GetConfigPath();
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        auto def = CreateDefaultConfig();
        SaveConfigToDisk(def);
        return def;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return DeserializeAppConfig(ss.str());
}

bool SaveConfigToDisk(const AppConfig& cfg) {
    const auto path = GetConfigPath();
    auto tmpPath = path;
    tmpPath += L".tmp";

    const std::string data = SerializeAppConfig(cfg);
    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        out.flush();
        if (!out.good()) return false;
    }
    return ::MoveFileExW(tmpPath.c_str(), path.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

} // namespace inex
