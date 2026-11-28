#include "../src/core/countdown_math.hpp"
#include "../src/core/json_store.hpp"
#include "../src/core/poster_search.hpp"
#include "../src/core/sys_telemetry.hpp"
#include "../src/core/types.hpp"
#include "../src/core/updater.hpp"

#include <cassert>
#include <cstdio>
#include <string>

namespace {

using namespace inex;

void TestIsoDateParsingAndFormatting() {
    assert(ParseIsoDate("2026-12-18").has_value());
    assert(!ParseIsoDate("2026-02-30").has_value());
    assert(!ParseIsoDate("bad-date").has_value());

    const auto ymd = ParseIsoDate("2026-12-18").value();
    assert(FormatIsoDate(ymd) == "2026-12-18");

    const auto plus7 = AddDateOffset(ymd, 0, 0, 7);
    assert(FormatIsoDate(plus7) == "2026-12-25");
}

void TestCountdownAndYearlyRollover() {
    const auto today = ParseIsoDate("2026-11-27").value();

    const auto futureOne = CalculateCountdown("2026-12-18", today, CycleMode::OneTime);
    assert(futureOne.daysLeft == 21);
    assert(!futureOne.isToday);
    assert(!futureOne.isPassed);
    assert(futureOne.formattedDateBadge == "DEC 18");

    const auto dayZero = CalculateCountdown("2026-11-27", today, CycleMode::OneTime);
    assert(dayZero.daysLeft == 0);
    assert(dayZero.isToday);

    const auto pastYearly = CalculateCountdown("1998-03-10", today, CycleMode::Yearly);
    assert(pastYearly.daysLeft > 0);
    assert(static_cast<int>(pastYearly.resolvedTarget.year()) == 2027);

    // Leap-day yearly birthday on non-leap year 2027 falls safely on Feb 28
    const auto leapYearly = CalculateCountdown("2000-02-29", today, CycleMode::Yearly);
    assert(static_cast<int>(leapYearly.resolvedTarget.year()) == 2027);
    assert(static_cast<unsigned>(leapYearly.resolvedTarget.month()) == 2u);
    assert(static_cast<unsigned>(leapYearly.resolvedTarget.day()) == 28u);
}

void TestMorningTearOffTrigger() {
    const auto today = ParseIsoDate("2026-11-27").value();
    WidgetConfig w{};
    w.targetDate = "2026-12-18";
    w.lastSeenDate = "2026-11-26";
    w.visible = true;
    assert(ShouldTriggerMorningTearOff(w, today, true));
    assert(!ShouldTriggerMorningTearOff(w, today, false));

    w.lastSeenDate = "2026-11-27";
    assert(!ShouldTriggerMorningTearOff(w, today, true));
}

void TestJsonRoundTripAndThemes() {
    AppConfig cfg = CreateDefaultConfig();
    cfg.snapToGrid = false;
    cfg.autoUpdate = true;
    cfg.widgets[0].title = "Avengers: \"Doomsday\"\nPart I";
    cfg.widgets[0].style = CardStyle::DeskPad;
    cfg.widgets[0].animStyle = TearAnimStyle::FlipFold;
    cfg.widgets[0].color = WidgetColorId::Custom;
    cfg.widgets[0].customColorRgb = 0x223344u;
    cfg.widgets[0].scale = 0.72f;
    cfg.widgets[0].cycle = CycleMode::Yearly;

    const std::string json = SerializeAppConfig(cfg);
    const AppConfig decoded = DeserializeAppConfig(json);

    assert(decoded.launchAtStartup == false);
    assert(decoded.snapToGrid == false);
    assert(decoded.autoUpdate == true);
    assert(decoded.widgets.size() == 1);
    assert(decoded.widgets[0].title == "Avengers: \"Doomsday\"\nPart I");
    assert(decoded.widgets[0].style == CardStyle::DeskPad);
    assert(decoded.widgets[0].animStyle == TearAnimStyle::FlipFold);
    assert(decoded.widgets[0].color == WidgetColorId::Custom);
    assert(decoded.widgets[0].customColorRgb == 0x223344u);
    assert(decoded.widgets[0].scale > 0.71f && decoded.widgets[0].scale < 0.73f);
    assert(decoded.widgets[0].cycle == CycleMode::Yearly);

    // WidgetKind round-trip (CpuMonitor / RamMonitor / BatteryMonitor)
    WidgetConfig cpuW{};
    cpuW.id = "cpu-1";
    cpuW.kind = WidgetKind::CpuMonitor;
    cpuW.title = "CPU";
    WidgetConfig ramW{};
    ramW.id = "ram-1";
    ramW.kind = WidgetKind::RamMonitor;
    ramW.title = "RAM";
    WidgetConfig batW{};
    batW.id = "bat-1";
    batW.kind = WidgetKind::BatteryMonitor;
    batW.title = "Battery";
    WidgetConfig diskW{};
    diskW.id = "disk-1";
    diskW.kind = WidgetKind::DiskMonitor;
    diskW.targetDrive = "D:\\";
    diskW.title = "Disk D:";
    WidgetConfig btW{};
    btW.id = "bt-1";
    btW.kind = WidgetKind::BluetoothMonitor;
    btW.targetDevice = "Sony XM5";
    btW.title = "Sony XM5";
    cfg.clock.enabled = true;
    cfg.clock.style = ClockStyle::AnalogDial;
    cfg.clock.showSeconds = true;
    cfg.clock.hour24 = true;
    cfg.clock.dateMode = true;
    cfg.clock.freePosition = true;
    cfg.clock.x = 320;
    cfg.clock.y = 140;
    cfg.clock.scale = 0.85f;
    cfg.clock.opacity = 0.90f;
    cfg.clock.wallpaperPreset = 2;
    cfg.clock.bgRgb = 0x1E2330u;
    cfg.clock.fgRgb = 0xD9482Du;
    cfg.widgets.push_back(cpuW);
    cfg.widgets.push_back(ramW);
    cfg.widgets.push_back(batW);
    cfg.widgets.push_back(diskW);
    cfg.widgets.push_back(btW);
    const AppConfig multiDecoded = DeserializeAppConfig(SerializeAppConfig(cfg));
    assert(multiDecoded.widgets.size() == 6);
    assert(multiDecoded.widgets[1].kind == WidgetKind::CpuMonitor);
    assert(multiDecoded.widgets[2].kind == WidgetKind::RamMonitor);
    assert(multiDecoded.widgets[3].kind == WidgetKind::BatteryMonitor);
    assert(multiDecoded.widgets[4].kind == WidgetKind::DiskMonitor);
    assert(multiDecoded.widgets[4].targetDrive == "D:\\");
    assert(multiDecoded.widgets[5].kind == WidgetKind::BluetoothMonitor);
    assert(multiDecoded.widgets[5].targetDevice == "Sony XM5");
    assert(multiDecoded.clock.enabled == true);
    assert(multiDecoded.clock.style == ClockStyle::AnalogDial);
    assert(multiDecoded.clock.showSeconds == true);
    assert(multiDecoded.clock.hour24 == true);
    assert(multiDecoded.clock.dateMode == true);
    assert(multiDecoded.clock.freePosition == true);
    assert(multiDecoded.clock.x == 320);
    assert(multiDecoded.clock.y == 140);
    assert(multiDecoded.clock.wallpaperPreset == 2);
    assert(multiDecoded.clock.bgRgb == 0x1E2330u);
    assert(multiDecoded.clock.fgRgb == 0xD9482Du);

    // Deleting all widgets preserves empty widget list cleanly
    cfg.widgets.clear();
    const AppConfig emptyDecoded = DeserializeAppConfig(SerializeAppConfig(cfg));
    assert(emptyDecoded.widgets.empty());

    SystemTelemetrySampler sampler;
    sampler.SampleCpuAndRam();
    sampler.SampleBatteriesAndBluetooth();
    sampler.SampleDisks();
    assert(sampler.snapshot().cpuCores >= 1);
    assert(sampler.snapshot().ramTotalGb > 0.0f);
    assert(!sampler.snapshot().disks.empty());

    assert(GetThemePalette(WidgetColorId::MatteObsidian).id == WidgetColorId::MatteObsidian);
    assert(GetThemePalette(WidgetColorId::WarmIvory).isLight == true);
    assert(GetThemePalette(WidgetColorId::LiquidGlass).id == WidgetColorId::LiquidGlass);
    assert(ColorIdFromKey("liquid_glass") == WidgetColorId::LiquidGlass);
    assert(ColorToKey(WidgetColorId::LiquidGlass) == "liquid_glass");
    assert(GetThemePalette(WidgetColorId::Transparent).id == WidgetColorId::Transparent);
    assert(GetThemePalette(WidgetColorId::Transparent).cardBg.a < 0.2f);
    assert(ColorIdFromKey("transparent") == WidgetColorId::Transparent);
    assert(ColorToKey(WidgetColorId::Transparent) == "transparent");

    const auto lightCustom = BuildCustomPalette(0xF5F2ECu);
    assert(lightCustom.isLight == true);
    const auto darkCustom = BuildCustomPalette(0x10141Cu);
    assert(darkCustom.isLight == false);
}

void TestPosterSearchParsers() {
    constexpr std::string_view kImdbSample = R"({
      "d": [
        {
          "l": "Avengers: Doomsday",
          "qid": "movie",
          "y": 2026,
          "i": { "imageUrl": "https://m.media-amazon.com/images/M/TEST._V1_.jpg" }
        }
      ]
    })";
    const auto imdbRes = ParseImdbSuggestionJson(kImdbSample);
    assert(imdbRes.size() == 1);
    assert(imdbRes[0].title == "Avengers: Doomsday");
    assert(imdbRes[0].year == "2026");
    assert(imdbRes[0].imageUrl == "https://m.media-amazon.com/images/M/TEST._V1_UX540_.jpg");

    constexpr std::string_view kTvSample = R"([
      {
        "show": {
          "name": "Dark",
          "premiered": "2017-12-01",
          "image": { "medium": "https://static.tvmaze.com/test.jpg" }
        }
      }
    ])";
    const auto tvRes = ParseTvmazeSearchJson(kTvSample);
    assert(tvRes.size() == 1);
    assert(tvRes[0].title == "Dark");
    assert(tvRes[0].releaseDate == "2017-12-01");

    SearchPosterResult pastItem{};
    pastItem.title = "Old Film";
    pastItem.kind = "movie";
    pastItem.year = "2017";
    pastItem.releaseDate = "2017-12-01";
    pastItem.imageUrl = "https://example.com/old.jpg";

    SearchPosterResult futureItem{};
    futureItem.title = "Future Hit";
    futureItem.kind = "movie";
    futureItem.year = "2029";
    futureItem.releaseDate = "2029-05-14";
    futureItem.imageUrl = "https://example.com/new.jpg";

    const auto upcoming = FilterUpcomingPosterResults({pastItem, futureItem}, 2026, "2026-11-28");
    assert(upcoming.size() == 1);
    assert(upcoming[0].title == "Future Hit");

    // TVmaze search + nextepisode date extraction for returning series (e.g. old S1 year, new upcoming season)
    constexpr std::string_view kTvNextSample = R"([
      {
        "show": {
          "id": 9001,
          "name": "Panchayat",
          "status": "Running",
          "premiered": "2020-04-03",
          "image": { "medium": "https://static.tvmaze.com/panchayat_s1.jpg" },
          "_links": {
            "nextepisode": { "href": "https://api.tvmaze.com/episodes/99901" }
          }
        }
      }
    ])";
    const auto matches = ParseTvmazeSearchMatches(kTvNextSample);
    assert(matches.size() == 1);
    assert(matches[0].showId == 9001);
    assert(matches[0].nextEpisodeUrl == "https://api.tvmaze.com/episodes/99901");
    assert(matches[0].item.imageUrl == "https://static.tvmaze.com/panchayat_s1.jpg");

    int nextSeason = 0;
    const auto nextDate = ParseTvmazeNextEpisodeDateJson(
        R"({"id":99901,"season":5,"number":1,"airdate":"2027-06-15"})", nextSeason);
    assert(nextDate.has_value() && *nextDate == "2027-06-15");
    assert(nextSeason == 5);
}

void TestGithubUpdaterParsers() {
    assert(ParseSemver("v1.0.0").has_value());
    assert(ParseSemver("v1.12.3").value().minor == 12);
    assert(IsNewerVersion("v1.1.0", "1.0.0"));
    assert(IsNewerVersion("v2.0.0", "1.0.0"));
    assert(!IsNewerVersion("v1.0.0", "1.0.0"));
    assert(!IsNewerVersion("v0.9.9", "1.0.0"));

    constexpr std::string_view kGithubReleaseSample = R"({
      "tag_name": "v1.1.0",
      "html_url": "https://github.com/inrwxyz/Widget/releases/tag/v1.1.0",
      "assets": [
        {
          "name": "Widget.exe",
          "browser_download_url": "https://github.com/inrwxyz/Widget/releases/download/v1.1.0/Widget.exe",
          "size": 660000
        },
        {
          "name": "WidgetSetup.exe",
          "browser_download_url": "https://github.com/inrwxyz/Widget/releases/download/v1.1.0/WidgetSetup.exe",
          "size": 2540000
        }
      ]
    })";
    const auto rel = ParseGithubLatestReleaseJson(kGithubReleaseSample);
    assert(rel.has_value());
    assert(rel->tagName == "v1.1.0");
    assert(rel->installerUrl == "https://github.com/inrwxyz/Widget/releases/download/v1.1.0/WidgetSetup.exe");
    assert(rel->installerBytes == 2540000u);
}

} // namespace

int main() {
    TestIsoDateParsingAndFormatting();
    TestCountdownAndYearlyRollover();
    TestMorningTearOffTrigger();
    TestJsonRoundTripAndThemes();
    TestPosterSearchParsers();
    TestGithubUpdaterParsers();
    std::puts("All Widget core C++20 unit tests passed!");
    return 0;
}
