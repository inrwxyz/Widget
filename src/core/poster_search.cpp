#include "poster_search.hpp"
#include "countdown_math.hpp"
#include "json_store.hpp"
#include "win_raii.hpp"

#include <winhttp.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace inex {

namespace {

[[nodiscard]] std::string UrlEncode(std::string_view s) {
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.') {
            out.push_back(static_cast<char>(c));
        } else if (c == ' ') {
            out += "%20";
        } else {
            char hex[4]{};
            std::snprintf(hex, sizeof(hex), "%%%02X", static_cast<unsigned>(c));
            out += hex;
        }
    }
    return out;
}

[[nodiscard]] char FirstAlnumLower(std::string_view s) noexcept {
    for (unsigned char c : s) {
        if (std::isalnum(c)) {
            return static_cast<char>(std::tolower(c));
        }
    }
    return 'a';
}

[[nodiscard]] std::string ShrinkAmazonPosterUrl(std::string url) {
    const auto pos = url.find("._V1_");
    if (pos != std::string::npos) {
        return url.substr(0, pos) + "._V1_UX540_.jpg";
    }
    return url;
}

[[nodiscard]] bool HttpGetBytes(std::wstring_view fullUrl,
                                std::string& outBytes,
                                std::string& outError,
                                size_t maxBytes = 8 * 1024 * 1024) {
    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));

    if (!::WinHttpCrackUrl(fullUrl.data(), static_cast<DWORD>(fullUrl.size()), 0, &uc)) {
        outError = "Invalid URL";
        return false;
    }

    UniqueHInternet session{::WinHttpOpen(L"Widget/0.2", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                          WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session) {
        outError = "Failed to initialize WinHTTP session";
        return false;
    }
    ::WinHttpSetTimeouts(session.get(), 4000, 5000, 5000, 8000);

    UniqueHInternet conn{::WinHttpConnect(session.get(), host, uc.nPort, 0)};
    if (!conn) {
        outError = "Connection failed";
        return false;
    }

    const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    UniqueHInternet req{::WinHttpOpenRequest(conn.get(), L"GET", path, nullptr,
                                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags)};
    if (!req) {
        outError = "Failed to open HTTP request";
        return false;
    }

    if (!::WinHttpSendRequest(req.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                              WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !::WinHttpReceiveResponse(req.get(), nullptr)) {
        outError = "Network request failed";
        return false;
    }

    DWORD status = 0;
    DWORD statusSz = sizeof(status);
    if (::WinHttpQueryHeaders(req.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                              WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSz, WINHTTP_NO_HEADER_INDEX)) {
        if (status < 200 || status >= 300) {
            outError = "HTTP error " + std::to_string(status);
            return false;
        }
    }

    outBytes.clear();
    std::array<char, 16384> chunk{};
    while (true) {
        DWORD avail = 0;
        if (!::WinHttpQueryDataAvailable(req.get(), &avail)) {
            outError = "Network read failed";
            return false;
        }
        if (avail == 0) break;
        const DWORD toRead = std::min<DWORD>(avail, static_cast<DWORD>(chunk.size()));
        DWORD readBytes = 0;
        if (!::WinHttpReadData(req.get(), chunk.data(), toRead, &readBytes)) {
            outError = "Network read interrupted";
            return false;
        }
        if (readBytes == 0) break;
        if (outBytes.size() + readBytes > maxBytes) {
            outError = "Response exceeds 8 MB limit";
            return false;
        }
        outBytes.append(chunk.data(), readBytes);
    }
    return true;
}

[[nodiscard]] std::string SimpleHashHex(std::string_view s) {
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    char buf[20]{};
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(h));
    return std::string(buf);
}

} // namespace

PosterSearchService::~PosterSearchService() = default;

std::vector<SearchPosterResult> ParseImdbSuggestionJson(std::string_view json) {
    std::vector<SearchPosterResult> results;
    const auto root = ParseJson(json);
    if (!root.has_value() || !root->isObject()) return results;
    const auto* d = root->find("d");
    if (!d || !d->isArray()) return results;

    for (const auto& item : std::get<JsonArray>(d->data)) {
        if (!item.isObject()) continue;
        const auto* titleV = item.find("l");
        if (!titleV || !titleV->isString()) continue;
        SearchPosterResult r{};
        r.title = titleV->asString();
        if (const auto* yV = item.find("y"); yV && yV->isNumber()) {
            const int yr = yV->asInt(0);
            if (yr > 1900) {
                r.year = std::to_string(yr);
                r.releaseDate = r.year + "-12-18";
            }
        }
        if (const auto* qV = item.find("qid"); qV && qV->isString()) {
            r.kind = qV->asString("movie");
        } else {
            r.kind = "movie";
        }
        if (const auto* imgObj = item.find("i"); imgObj && imgObj->isObject()) {
            if (const auto* urlV = imgObj->find("imageUrl"); urlV && urlV->isString()) {
                r.imageUrl = ShrinkAmazonPosterUrl(urlV->asString());
            }
        }
        if (!r.imageUrl.empty()) {
            results.push_back(std::move(r));
        }
        if (results.size() >= 6) break;
    }
    return results;
}

std::vector<SearchPosterResult> ParseTvmazeSearchJson(std::string_view json) {
    std::vector<SearchPosterResult> results;
    const auto root = ParseJson(json);
    if (!root.has_value() || !root->isArray()) return results;

    for (const auto& entry : std::get<JsonArray>(root->data)) {
        if (!entry.isObject()) continue;
        const auto* show = entry.find("show");
        if (!show || !show->isObject()) continue;
        SearchPosterResult r{};
        if (const auto* nV = show->find("name")) r.title = nV->asString();
        if (r.title.empty()) continue;
        r.kind = "series";
        if (const auto* pV = show->find("premiered"); pV && pV->isString()) {
            const auto s = pV->asString();
            if (ParseIsoDate(s).has_value()) {
                r.releaseDate = s;
                r.year = s.substr(0, 4);
            }
        }
        if (const auto* imgObj = show->find("image"); imgObj && imgObj->isObject()) {
            if (const auto* medV = imgObj->find("medium"); medV && medV->isString()) {
                r.imageUrl = medV->asString();
            } else if (const auto* origV = imgObj->find("original"); origV && origV->isString()) {
                r.imageUrl = origV->asString();
            }
        }
        if (!r.imageUrl.empty()) {
            results.push_back(std::move(r));
        }
        if (results.size() >= 4) break;
    }
    return results;
}

uint64_t PosterSearchService::SearchOnline(HWND notifyHwnd, const std::string& query) {
    uint64_t reqId = 0;
    {
        std::scoped_lock lk(mu_);
        reqId = nextRequestId_++;
    }
    if (query.empty()) {
        return reqId;
    }

    searchThread_ = std::jthread([this, notifyHwnd, reqId, query](std::stop_token st) {
        PosterSearchOutcome out{};
        out.requestId = reqId;

        const char firstChar = FirstAlnumLower(query);
        const std::string encoded = UrlEncode(query);
        const std::wstring imdbUrl = Utf8ToUtf16(
            std::string("https://v3.sg.media-imdb.com/suggestion/") + firstChar + "/" + encoded + ".json");

        std::string body;
        std::string err;
        if (HttpGetBytes(imdbUrl, body, err)) {
            out.results = ParseImdbSuggestionJson(body);
        }

        if (!st.stop_requested() && out.results.size() < 2) {
            std::string tvBody;
            std::string tvErr;
            const std::wstring tvUrl = Utf8ToUtf16(
                "https://api.tvmaze.com/search/shows?q=" + encoded);
            if (HttpGetBytes(tvUrl, tvBody, tvErr)) {
                auto tv = ParseTvmazeSearchJson(tvBody);
                for (auto& item : tv) {
                    out.results.push_back(std::move(item));
                    if (out.results.size() >= 6) break;
                }
            }
            if (err.empty() && !tvErr.empty()) err = tvErr;
        }

        if (st.stop_requested()) return;

        out.ok = !out.results.empty();
        if (!out.ok && out.error.empty()) {
            out.error = err.empty() ? "No matching poster found" : err;
        }

        {
            std::scoped_lock lk(mu_);
            searchQueue_.push_back(std::move(out));
        }
        if (::IsWindow(notifyHwnd)) {
            ::PostMessageW(notifyHwnd, WM_APP_SEARCH_DONE, static_cast<WPARAM>(reqId), 0);
        }
    });

    return reqId;
}

uint64_t PosterSearchService::DownloadPoster(HWND notifyHwnd,
                                             const std::string& widgetId,
                                             const SearchPosterResult& selected) {
    uint64_t reqId = 0;
    {
        std::scoped_lock lk(mu_);
        reqId = nextRequestId_++;
    }

    downloadThread_ = std::jthread([this, notifyHwnd, reqId, widgetId, selected](std::stop_token st) {
        PosterDownloadOutcome out{};
        out.requestId = reqId;
        out.widgetId = widgetId;
        out.title = selected.title;
        out.releaseDate = selected.releaseDate;

        if (selected.imageUrl.empty()) {
            out.error = "Missing image URL";
        } else {
            std::string imgBytes;
            std::string err;
            if (HttpGetBytes(Utf8ToUtf16(selected.imageUrl), imgBytes, err)) {
                const auto postersDir = GetPostersDir();
                const auto fileName = Utf8ToUtf16("poster_" + SimpleHashHex(selected.imageUrl) + ".jpg");
                const auto targetPath = postersDir / fileName;
                std::ofstream f(targetPath, std::ios::binary | std::ios::trunc);
                if (f.is_open()) {
                    f.write(imgBytes.data(), static_cast<std::streamsize>(imgBytes.size()));
                    f.flush();
                    if (f.good()) {
                        out.localPosterPath = Utf16ToUtf8(targetPath.wstring());
                        out.ok = true;
                    } else {
                        out.error = "Failed to write poster cache file";
                    }
                } else {
                    out.error = "Could not open poster cache path";
                }
            } else {
                out.error = err;
            }
        }

        if (st.stop_requested()) return;
        {
            std::scoped_lock lk(mu_);
            downloadQueue_.push_back(std::move(out));
        }
        if (::IsWindow(notifyHwnd)) {
            ::PostMessageW(notifyHwnd, WM_APP_POSTER_DONE, static_cast<WPARAM>(reqId), 0);
        }
    });

    return reqId;
}

bool PosterSearchService::PopSearchOutcome(PosterSearchOutcome& out) {
    std::scoped_lock lk(mu_);
    if (searchQueue_.empty()) return false;
    out = std::move(searchQueue_.front());
    searchQueue_.erase(searchQueue_.begin());
    return true;
}

bool PosterSearchService::PopDownloadOutcome(PosterDownloadOutcome& out) {
    std::scoped_lock lk(mu_);
    if (downloadQueue_.empty()) return false;
    out = std::move(downloadQueue_.front());
    downloadQueue_.erase(downloadQueue_.begin());
    return true;
}

} // namespace inex
