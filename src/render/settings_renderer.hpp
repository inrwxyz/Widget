#pragma once

#include "../core/sys_telemetry.hpp"
#include "../core/types.hpp"
#include "coupon_renderer.hpp"
#include "d2d_context.hpp"

#include <d2d1_1.h>

#include <string>
#include <vector>

namespace inex {

enum class SettingsSection {
    Widgets = 0,
    Clock,
    StyleColor,
    PlacementSystem,
    About
};

enum class ActiveTextField {
    None = 0,
    SearchQuery,
    Title,
    Eyebrow,
    TargetDate
};

enum class HitAction {
    None = 0,
    TitlebarDrag,
    WinMinimize,
    WinClose,
    NavSection,
    CreateWidgetOfKind,
    SelectWidget,
    EditWidget,
    ExitWidgetEditor,
    GoToStyleForSelected,
    ToggleWidgetVisible,
    DeleteWidget,
    TriggerTearPreview,
    TriggerFinalePreview,
    FocusTextField,
    RunOnlineSearch,
    ToggleUpcomingFilter,
    PickSearchResult,
    BrowseLocalPoster,
    ClearLocalPoster,
    DateStep,
    SetCycleMode,
    SetWidgetDrive,
    SetWidgetBtDevice,
    ToggleStyleDropdown,
    PickStyleWidget,
    TogglePlacementDropdown,
    PickPlacementWidget,
    PickColorTheme,
    ToggleCustomColorPicker,
    HsvSatValDrag,
    HsvHueDrag,
    SelectCardStyle,
    SelectAnimStyle,
    ToggleClockEnabled,
    ToggleClockPlaceMode,
    ResetClockCenter,
    SelectClockStyle,
    ToggleClockSeconds,
    SetClock24Hour,
    SetClockDateMode,
    SelectClockWallpaper,
    BrowseClockWallpaper,
    ClearClockWallpaper,
    PickClockBgColor,
    PickClockFgColor,
    ToggleClockBgPicker,
    ToggleClockFgPicker,
    ClockScaleSlider,
    ClockOpacitySlider,
    WidgetScaleSlider,
    OpacitySlider,
    TogglePlaceMode,
    TogglePinBehind,
    ToggleDailyTear,
    ToggleSnapToGrid,
    ToggleLaunchStartup,
    ToggleAutoUpdate,
    CheckForUpdates,
    InstallPendingUpdate,
    OpenDataFolder,
    OpenDeveloperGithub,
    OpenRepoIssues,
    OpenRepoReleases,
};

struct HitTarget {
    D2D1_RECT_F rect{};
    HitAction action{HitAction::None};
    int payload{0};
    std::string strPayload;
    bool inContentScroll{false};
};

struct SettingsUiState {
    SettingsSection section{SettingsSection::Widgets};
    bool editingWidget{false};
    ActiveTextField focusedField{ActiveTextField::None};
    bool selectAll{false};
    std::string searchQuery;
    bool upcomingOnly{false};
    bool isSearching{false};
    bool isDownloadingPoster{false};
    std::string statusBanner;
    std::vector<SearchPosterResult> searchResults;

    // "Choose widget first" dropdown selections
    std::string styleTargetId;
    bool styleDropdownOpen{false};
    std::string placementTargetId;
    bool placementDropdownOpen{false};

    // Non-empty only for the single widget currently in desktop drag mode
    std::string placingWidgetId;

    // Auto-Updater UI state
    bool checkingUpdates{false};
    bool downloadingUpdate{false};
    bool updateAvailable{false};
    std::string latestVersionTag;
    std::string updateDownloadUrl;
    std::string updateStatusText;

    // Inline dark HSV Color Picker state
    bool colorPickerOpen{false};
    int hsvEditTarget{0}; // 0=customColorRgb, 1=clockBgRgb, 2=clockFgRgb
    float hsvHue{215.0f};
    float hsvSat{0.82f};
    float hsvVal{0.96f};

    float contentScrollY{0.0f};
    float maxScrollY{0.0f};
    int hoveredHitIndex{-1};
    bool caretVisible{true};
    size_t caretPos{0};
};

class SettingsRenderer {
public:
    static constexpr float kWindowWidth = 880.0f;
    static constexpr float kWindowHeight = 620.0f;
    static constexpr float kTitlebarHeight = 46.0f;
    static constexpr float kSidebarWidth = 190.0f;

    SettingsRenderer() = default;
    ~SettingsRenderer() = default;

    [[nodiscard]] bool Initialize(D2dContext& ctx);

    void Render(ID2D1RenderTarget* target,
                D2dContext& ctx,
                CouponRenderer& couponRenderer,
                const AppConfig& appCfg,
                const WidgetConfig* editorWidget,
                const SystemTelemetrySnapshot& telemetry,
                SettingsUiState& uiState,
                std::vector<HitTarget>& outHits,
                float widthDip,
                float heightDip);

private:
    ComPtr<IDWriteTextFormat> fmtBrand_;
    ComPtr<IDWriteTextFormat> fmtNav_;
    ComPtr<IDWriteTextFormat> fmtSectionLbl_;
    ComPtr<IDWriteTextFormat> fmtBody_;
    ComPtr<IDWriteTextFormat> fmtBodyCenter_;
    ComPtr<IDWriteTextFormat> fmtDim_;
    ComPtr<IDWriteTextFormat> fmtDimRight_;
    ComPtr<IDWriteTextFormat> fmtSmallBold_;
    ComPtr<IDWriteTextFormat> fmtHeroTitle_;
    ComPtr<IDWriteTextFormat> fmtQuoteMark_;
    ComPtr<IDWriteTextFormat> fmtQuoteBody_;

    void DrawNavIcon(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush,
                     SettingsSection sec, D2D1_RECT_F box) const;
    void DrawBrandSquircleLogo(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush,
                               D2D1_RECT_F box) const;
    void DrawKindBadgeIcon(ID2D1RenderTarget* target, ID2D1SolidColorBrush* brush,
                           WidgetKind kind, D2D1_RECT_F box) const;
};

} // namespace inex
