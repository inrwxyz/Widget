#pragma once

#include "types.hpp"

#include <windows.h>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace inex {

inline constexpr UINT WM_APP_SEARCH_DONE = WM_APP + 201;
inline constexpr UINT WM_APP_POSTER_DONE = WM_APP + 202;

struct PosterSearchOutcome {
    uint64_t requestId{};
    bool ok{false};
    std::string error;
    std::vector<SearchPosterResult> results;
};

struct PosterDownloadOutcome {
    uint64_t requestId{};
    std::string widgetId;
    std::string title;
    std::string releaseDate;
    std::string localPosterPath;
    bool ok{false};
    std::string error;
};

struct TvmazeShowMatch {
    SearchPosterResult item;
    int showId{0};
    std::string status;
    std::string nextEpisodeUrl;
};

[[nodiscard]] std::vector<SearchPosterResult> ParseImdbSuggestionJson(std::string_view json);
[[nodiscard]] std::vector<TvmazeShowMatch> ParseTvmazeSearchMatches(std::string_view json);
[[nodiscard]] std::vector<SearchPosterResult> ParseTvmazeSearchJson(std::string_view json);
[[nodiscard]] std::optional<std::string> ParseTvmazeNextEpisodeDateJson(std::string_view json, int& outSeason);
[[nodiscard]] std::optional<std::string> FindFirstUpcomingEpisodeDateJson(
    std::string_view episodesJson, std::string_view todayIso, int& outSeason);
[[nodiscard]] std::vector<SearchPosterResult> FilterUpcomingPosterResults(
    const std::vector<SearchPosterResult>& items, int todayYear, std::string_view todayIso);

class PosterSearchService {
public:
    PosterSearchService() = default;
    ~PosterSearchService();

    PosterSearchService(const PosterSearchService&) = delete;
    PosterSearchService& operator=(const PosterSearchService&) = delete;

    uint64_t SearchOnline(HWND notifyHwnd, const std::string& query, bool upcomingOnly = false);
    uint64_t DownloadPoster(HWND notifyHwnd,
                            const std::string& widgetId,
                            const SearchPosterResult& selected);

    bool PopSearchOutcome(PosterSearchOutcome& out);
    bool PopDownloadOutcome(PosterDownloadOutcome& out);

private:
    std::mutex mu_;
    uint64_t nextRequestId_{1};
    std::vector<PosterSearchOutcome> searchQueue_;
    std::vector<PosterDownloadOutcome> downloadQueue_;
    std::jthread searchThread_;
    std::jthread downloadThread_;
};

} // namespace inex
