#include "updater.hpp"
#include "countdown_math.hpp"
#include "json_store.hpp"
#include "win_raii.hpp"

#include <winhttp.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <filesystem>
#include <fstream>

namespace inex {

namespace {

[[nodiscard]] bool EqualsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool HttpDownloadToBufferOrFile(std::wstring_view url,
                                              std::string* outMem,
                                              const std::filesystem::path* outFile,
                                              std::string& outError,
                                              size_t maxBytes) {
    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));

    if (!::WinHttpCrackUrl(url.data(), static_cast<DWORD>(url.size()), 0, &uc)) {
        outError = "Invalid update URL";
        return false;
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTPS) {
        outError = "Only HTTPS update URLs are allowed";
        return false;
    }

    UniqueHInternet session{::WinHttpOpen(L"Widget/1.0.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                          WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session) {
        outError = "Failed to initialize network session";
        return false;
    }
    ::WinHttpSetTimeouts(session.get(), 5000, 6000, 6000, 15000);

    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    ::WinHttpSetOption(session.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    UniqueHInternet conn{::WinHttpConnect(session.get(), host, uc.nPort, 0)};
    if (!conn) {
        outError = "Could not connect to GitHub";
        return false;
    }

    UniqueHInternet req{::WinHttpOpenRequest(conn.get(), L"GET", path, nullptr,
                                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             WINHTTP_FLAG_SECURE)};
    if (!req) {
        outError = "Failed to open HTTPS request";
        return false;
    }

    const wchar_t* headers = L"Accept: application/vnd.github+json\r\n";
    if (!::WinHttpSendRequest(req.get(), headers, static_cast<DWORD>(wcslen(headers)),
                              WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !::WinHttpReceiveResponse(req.get(), nullptr)) {
        outError = "No response from GitHub";
        return false;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    ::WinHttpQueryHeaders(req.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
    if (statusCode == 404) {
        outError = "No GitHub releases published yet";
        return false;
    }
    if (statusCode < 200 || statusCode >= 300) {
        outError = "GitHub returned HTTP " + std::to_string(statusCode);
        return false;
    }

    std::ofstream fileStream;
    if (outFile) {
        fileStream.open(*outFile, std::ios::binary | std::ios::trunc);
        if (!fileStream.is_open()) {
            outError = "Could not create temp installer file";
            return false;
        }
    }

    size_t totalRead = 0;
    char buf[16384]{};
    DWORD bytesAvail = 0;
    while (::WinHttpQueryDataAvailable(req.get(), &bytesAvail) && bytesAvail > 0) {
        const DWORD toRead = std::min<DWORD>(bytesAvail, static_cast<DWORD>(sizeof(buf)));
        DWORD actual = 0;
        if (!::WinHttpReadData(req.get(), buf, toRead, &actual) || actual == 0) break;
        totalRead += actual;
        if (totalRead > maxBytes) {
            outError = "Downloaded file exceeded safety limit";
            return false;
        }
        if (outMem) outMem->append(buf, actual);
        if (outFile) {
            fileStream.write(buf, static_cast<std::streamsize>(actual));
            if (!fileStream.good()) {
                outError = "Disk write failed while saving update";
                return false;
            }
        }
        bytesAvail = 0;
    }

    if (outFile) {
        fileStream.flush();
        fileStream.close();
    }
    return totalRead > 0;
}

} // namespace

std::optional<SemVer> ParseSemver(std::string_view text) noexcept {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
        text.remove_prefix(1);
    }
    if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) {
        text.remove_prefix(1);
    }
    SemVer v{};
    const char* p = text.data();
    const char* end = text.data() + text.size();

    auto r1 = std::from_chars(p, end, v.major);
    if (r1.ec != std::errc{}) return std::nullopt;
    p = r1.ptr;

    if (p < end && *p == '.') {
        ++p;
        auto r2 = std::from_chars(p, end, v.minor);
        if (r2.ec != std::errc{}) return std::nullopt;
        p = r2.ptr;
    }
    if (p < end && *p == '.') {
        ++p;
        auto r3 = std::from_chars(p, end, v.patch);
        if (r3.ec != std::errc{}) return std::nullopt;
    }
    return v;
}

bool IsNewerVersion(std::string_view remoteTag, std::string_view currentVer) noexcept {
    const auto r = ParseSemver(remoteTag);
    const auto c = ParseSemver(currentVer);
    if (!r.has_value() || !c.has_value()) return false;
    if (r->major != c->major) return r->major > c->major;
    if (r->minor != c->minor) return r->minor > c->minor;
    return r->patch > c->patch;
}

std::optional<GithubReleaseInfo> ParseGithubLatestReleaseJson(std::string_view jsonText) {
    const auto parsed = ParseJson(jsonText);
    if (!parsed.has_value() || !parsed->isObject()) return std::nullopt;

    GithubReleaseInfo info{};
    if (const auto* f = parsed->find("tag_name")) info.tagName = f->asString();
    if (const auto* f = parsed->find("html_url")) info.releaseUrl = f->asString();
    if (info.tagName.empty()) return std::nullopt;

    if (const auto* assets = parsed->find("assets"); assets && assets->isArray()) {
        for (const auto& item : std::get<JsonArray>(assets->data)) {
            if (!item.isObject()) continue;
            const auto* nameVal = item.find("name");
            const auto* urlVal = item.find("browser_download_url");
            if (!nameVal || !urlVal) continue;
            const std::string name = nameVal->asString();
            const std::string url = urlVal->asString();
            if (EqualsIgnoreCaseAscii(name, "WidgetSetup.exe") &&
                url.rfind("https://", 0) == 0) {
                info.installerUrl = url;
                if (const auto* szVal = item.find("size")) {
                    info.installerBytes = static_cast<uint64_t>(std::max(0.0, szVal->asNumber(0.0)));
                }
                break;
            }
        }
    }
    return info;
}

UpdateService::~UpdateService() {
    shuttingDown_.store(true);
    std::lock_guard lk(workerMu_);
    if (worker_.joinable()) {
        worker_.join();
    }
}

void UpdateService::CheckForUpdatesAsync(HWND notifyHwnd, bool autoInstallIfNewer) {
    std::lock_guard lk(workerMu_);
    if (worker_.joinable()) {
        worker_.join();
    }
    worker_ = std::jthread([this, notifyHwnd, autoInstallIfNewer](std::stop_token) {
        UpdateCheckOutcome out{};
        out.currentVersion = kCurrentAppVersion;
        out.autoInstallRequested = autoInstallIfNewer;

        const std::string apiUrl = std::string("https://api.github.com/repos/") +
                                   kGithubRepoOwner + "/" + kGithubRepoName + "/releases/latest";
        std::string body;
        std::string err;
        if (!HttpDownloadToBufferOrFile(Utf8ToUtf16(apiUrl), &body, nullptr, err, 1024 * 1024)) {
            out.ok = false;
            out.error = err;
        } else {
            const auto rel = ParseGithubLatestReleaseJson(body);
            if (!rel.has_value()) {
                out.ok = false;
                out.error = "Invalid release response from GitHub";
            } else {
                out.ok = true;
                out.latestTag = rel->tagName;
                out.releaseUrl = rel->releaseUrl;
                out.downloadUrl = rel->installerUrl;
                out.updateAvailable = IsNewerVersion(rel->tagName, kCurrentAppVersion);
                if (out.updateAvailable && out.downloadUrl.empty()) {
                    out.ok = false;
                    out.error = "Release " + rel->tagName + " has no WidgetSetup.exe asset";
                }
            }
        }

        if (!shuttingDown_.load()) {
            {
                std::lock_guard qlk(queueMu_);
                checkQueue_.push_back(std::move(out));
            }
            if (notifyHwnd && ::IsWindow(notifyHwnd)) {
                ::PostMessageW(notifyHwnd, WM_APP_UPDATE_CHECK_DONE, 0, 0);
            }
        }
    });
}

void UpdateService::DownloadInstallerAsync(HWND notifyHwnd, std::string downloadUrl) {
    std::lock_guard lk(workerMu_);
    if (worker_.joinable()) {
        worker_.join();
    }
    worker_ = std::jthread([this, notifyHwnd, downloadUrl = std::move(downloadUrl)](std::stop_token) {
        UpdateDownloadOutcome out{};
        if (downloadUrl.rfind("https://", 0) != 0) {
            out.error = "Refused non-HTTPS download URL";
        } else {
            std::error_code ec;
            const auto tmpDir = std::filesystem::temp_directory_path(ec);
            const auto setupPath = tmpDir / L"WidgetSetup_update.exe";
            std::string err;
            if (!HttpDownloadToBufferOrFile(Utf8ToUtf16(downloadUrl), nullptr, &setupPath, err, 64 * 1024 * 1024)) {
                out.error = err;
            } else {
                // Verify valid Windows PE executable ('MZ' magic + reasonable size)
                const auto fileSz = std::filesystem::file_size(setupPath, ec);
                std::ifstream peek(setupPath, std::ios::binary);
                char magic[2]{};
                peek.read(magic, 2);
                if (ec || fileSz < 128 * 1024 || magic[0] != 'M' || magic[1] != 'Z') {
                    std::filesystem::remove(setupPath, ec);
                    out.error = "Downloaded installer failed integrity check";
                } else {
                    out.ok = true;
                    out.installerPath = Utf16ToUtf8(setupPath.wstring());
                }
            }
        }

        if (!shuttingDown_.load()) {
            {
                std::lock_guard qlk(queueMu_);
                downloadQueue_.push_back(std::move(out));
            }
            if (notifyHwnd && ::IsWindow(notifyHwnd)) {
                ::PostMessageW(notifyHwnd, WM_APP_UPDATE_DOWNLOAD_DONE, 0, 0);
            }
        }
    });
}

bool UpdateService::PopCheckOutcome(UpdateCheckOutcome& out) {
    std::lock_guard qlk(queueMu_);
    if (checkQueue_.empty()) return false;
    out = std::move(checkQueue_.front());
    checkQueue_.pop_front();
    return true;
}

bool UpdateService::PopDownloadOutcome(UpdateDownloadOutcome& out) {
    std::lock_guard qlk(queueMu_);
    if (downloadQueue_.empty()) return false;
    out = std::move(downloadQueue_.front());
    downloadQueue_.pop_front();
    return true;
}

} // namespace inex
