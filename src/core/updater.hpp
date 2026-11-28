#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace inex {

inline constexpr UINT WM_APP_UPDATE_CHECK_DONE    = WM_APP + 20;
inline constexpr UINT WM_APP_UPDATE_DOWNLOAD_DONE = WM_APP + 21;

inline constexpr char kGithubRepoOwner[]   = "inrwxyz";
inline constexpr char kGithubRepoName[]    = "Widget";
inline constexpr char kCurrentAppVersion[] = "1.0.0";

struct SemVer {
    int major{0};
    int minor{0};
    int patch{0};
};

struct GithubReleaseInfo {
    std::string tagName;
    std::string releaseUrl;
    std::string installerUrl;
    uint64_t installerBytes{0};
};

struct UpdateCheckOutcome {
    bool ok{false};
    bool updateAvailable{false};
    bool autoInstallRequested{false};
    std::string currentVersion;
    std::string latestTag;
    std::string releaseUrl;
    std::string downloadUrl;
    std::string error;
};

struct UpdateDownloadOutcome {
    bool ok{false};
    std::string installerPath;
    std::string error;
};

[[nodiscard]] std::optional<SemVer> ParseSemver(std::string_view text) noexcept;
[[nodiscard]] bool IsNewerVersion(std::string_view remoteTag, std::string_view currentVer) noexcept;
[[nodiscard]] std::optional<GithubReleaseInfo> ParseGithubLatestReleaseJson(std::string_view jsonText);

class UpdateService {
public:
    UpdateService() = default;
    ~UpdateService();

    UpdateService(const UpdateService&) = delete;
    UpdateService& operator=(const UpdateService&) = delete;

    void CheckForUpdatesAsync(HWND notifyHwnd, bool autoInstallIfNewer);
    void DownloadInstallerAsync(HWND notifyHwnd, std::string downloadUrl);

    [[nodiscard]] bool PopCheckOutcome(UpdateCheckOutcome& out);
    [[nodiscard]] bool PopDownloadOutcome(UpdateDownloadOutcome& out);

private:
    std::atomic<bool> shuttingDown_{false};
    std::mutex workerMu_;
    std::jthread worker_;

    std::mutex queueMu_;
    std::deque<UpdateCheckOutcome> checkQueue_;
    std::deque<UpdateDownloadOutcome> downloadQueue_;
};

} // namespace inex
