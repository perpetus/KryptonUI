#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "krypton/ui/core/result.hpp"
#include "krypton/ui/model/appearance_controls.hpp"
#include "krypton/ui/model/glass.hpp"
#include "krypton/ui/model/model.hpp"

namespace kr {
enum class SettingsSection : std::uint32_t {
  kGeneral,
  kAppearance,
  kPrivacy,
  kSearch,
  kDownloads,
  kLanguages,
  kAccessibility,
  kAbout,
  kWorkspaces,
  kKeyboardShortcuts = 10,
  kLinks = 11,
  kBrowserIcon = 12,
  kContainers = 13
};

struct ShortcutCommand {
  std::uint32_t id;
  std::string group, label;
  std::vector<std::string> defaults;
  std::string binding;
};
struct ShortcutChord {
  std::uint32_t key, modifiers;
};
enum class ShortcutStatus { kOk, kConflict, kRejected };
struct ShortcutResult {
  ShortcutStatus status = ShortcutStatus::kRejected;
  std::uint32_t conflict = 0;
};
enum class ColorScheme : std::uint32_t { kSystem, kLight, kDark };
enum class MenuMaterialKind : std::uint32_t {
  kDefault,
  kSolid,
  kMica,
  kAcrylic,
  kAcrylicThin
};
enum class AppearanceFlag : std::uint32_t {
  kHideHoverImages = 1u << 0,
  kHideHoverMemory = 1u << 1,
  kAttachedSearchBar = 1u << 2,
  kSearchBarFloatingOnType = 1u << 3,
  kSearchBarMenuBackdrop = 1u << 4,
  // New tab buttons open a New Tab Page instead of the search bar.
  kNewTabPage = 1u << 5,
  kSwitcherAwakeOnly = 1u << 6,
  kFullColorSleepingTabs = 1u << 7,
  kHideShadows = 1u << 8,
  kNewTabAgentChat = 1u << 9,
  kAgentChatAvailable = 1u << 10,
  kHideAddressGlow = 1u << 11,
  kBrowserIconAvailable = 1u << 12,
  kShortcutSymbols = 1u << 13,
  // UI preferences stored in the existing opaque appearance flags word.
  kMonochromeIcons = 1u << 14,
  // Two-tone icons and switches use the Windows accent colour.
  kWindowsAccent = 1u << 15,
  kMinimalMenus = 1u << 16,
  kNormalMenus = 1u << 17,
  kHideDefaultContainerMarkers = 1u << 18
};
template <>
inline constexpr bool kIsFlagEnum<AppearanceFlag> = true;

enum class MenuDensity { kMinimal, kCompact, kNormal };

[[nodiscard]] constexpr MenuDensity MenuDensityOf(
    Flags<AppearanceFlag> flags) noexcept {
  if (flags.Has(AppearanceFlag::kMinimalMenus))
    return MenuDensity::kMinimal;
  if (flags.Has(AppearanceFlag::kNormalMenus))
    return MenuDensity::kNormal;
  return MenuDensity::kCompact;
}

// Matches KrIconPack; the first is the default.
enum class IconPack : std::uint32_t {
  kFluent,
  kLucide,
  kPhosphor,
  kTabler,
  kRadix
};
inline constexpr std::size_t kIconPackCount = 5;
enum class WindowMaterialKind : std::uint32_t {
  kSolid,
  kMica,
  kMicaAlt,
  kAcrylic
};
enum class BrowserIcon : std::uint32_t {
  kDefault,
  kClassicBlue,
  kBlackGold,
  kIridescentPearl,
  kNeonPurple,
  kEmeraldTeal,
  kRubyRed,
  kSunsetOrange,
  kRosePink,
  kIcyChrome,
  kCosmicGalaxy
};
inline constexpr std::size_t kBrowserIconCount =
    static_cast<std::size_t>(BrowserIcon::kCosmicGalaxy) + 1;
struct AppearancePrefs {
  ColorScheme scheme = ColorScheme::kSystem;
  MenuMaterialKind menu_material = MenuMaterialKind::kDefault;
  Flags<AppearanceFlag> flags;
  IconPack icon_pack = IconPack::kFluent;
  GlassMode glass_mode = GlassMode::kOff;
  WindowMaterialKind window_material = WindowMaterialKind::kSolid;
  BrowserIcon browser_icon = BrowserIcon::kDefault;
  AppearanceControls customization;
  friend bool operator==(const AppearancePrefs&,
                         const AppearancePrefs&) = default;
};
enum class AppearanceOption {
  kColorScheme,
  kMenuMaterial,
  kHoverImages,
  kHoverMemory,
  kIconPack,
  kGlassMode,
  kSearchBarBehavior,
  kSearchBarMenuBackdrop,
  kShowAddressGlow,
  kNewTabBehavior,
  kSwitcherAwakeOnly,
  kGraySleepingTabs,
  kShowShadows,
  kWindowMaterial,
  kBrowserIcon,
  kShortcutSymbols,
  kTwoToneIcons,
  kWindowsAccent,
  kMenuDensity,
  kCornerStyle,
  kRowHeight,
  kReduceMotion,
  kAnimationSpeed,
  kInterfaceFontSize,
  kChromeOpacity
};
[[nodiscard]] constexpr bool IsNativeWindowMaterial(
    WindowMaterialKind material) noexcept {
  return material >= WindowMaterialKind::kMica &&
         material <= WindowMaterialKind::kAcrylic;
}
enum class SearchBarBehavior { kNormal, kFloatingOnType, kAlwaysFloating };
enum class NewTabBehavior : std::uint32_t {
  kSearchBar,
  kNewTabPage,
  kAgentChat
};

[[nodiscard]] constexpr NewTabBehavior SelectedNewTabBehavior(
    const AppearancePrefs& prefs) noexcept {
  if (prefs.flags.Has(AppearanceFlag::kAgentChatAvailable) &&
      prefs.flags.Has(AppearanceFlag::kNewTabAgentChat)) {
    return NewTabBehavior::kAgentChat;
  }
  return prefs.flags.Has(AppearanceFlag::kNewTabPage)
             ? NewTabBehavior::kNewTabPage
             : NewTabBehavior::kSearchBar;
}
struct AppearanceEdit {
  AppearanceOption option;
  std::uint32_t value = 0;
};
enum class LayoutChoice : std::uint32_t {
  kClassic,
  kCompact,
  kDynamic,
  kSidebar,
  kSidebarAndToolbar,
  kCollapsed
};
enum class LayoutOption {
  kSeamlessToolbar,
  kSidebarRight,
  kCenteredAddress,
  kMinimalAddress,
  kRoundedFrame,
  kPageMargins,
  kNarrowSidebarRail,
  kCompactMode,
  kPinTop,
  kPinSidebar,
  kWorkspaceSwipe,
  kNewTabsAtTop,
  kMiddleClickSleep,
  kQuickWindowForExternalLinks,
  kQuickWindowGlobalShortcut,
  kGlanceShiftClick,
  kGlanceCrossSite
};
struct LayoutEdit {
  LayoutOption option;
  bool enabled = false;
  PageMargins page_margins = PageMargins::kMinimal;
};

enum class BrowserSetting : std::uint32_t {
  kStartup,
  kAskDownloadLocation,
  kReleaseNotes,
  kArchiveInactiveTabs,
  kInboxPreviews,  // This interface doesn't offer inbox previews.
  kLegacyInterface,
  kCount
};
enum class SettingsAction : std::uint32_t {
  kMakeDefault,
  kChooseDownloadFolder,
  kManageStartup,
  kImport,
  kPerformance,
  kSystem,
  kReset,
  kManageProfile,
  kAddProfile,
  kProfilePicker,
  kFonts,
  kClearData,
  kCookies,
  kSecurity,
  kPrivacyServices,
  kManageSearch,
  kDownloads,
  kLanguages,
  kAccessibility,
  kAbout,
  kCredits,
  kLicense,
  kBrowserSettings,
  kLocalModels,
  kRestart,
  kCount
};
enum class SettingsControl : std::uint32_t {
  kDefaultBrowser,
  kStartup,
  kProfile,
  kDownloadLocation,
  kAskDownloadLocation,
  kVersion,
  kSearch,
  kReleaseNotes,
  kArchiveInactiveTabs,
  kInboxPreviews,
  kLegacyInterface,
  kCount
};
constexpr SettingsControl ControlFor(BrowserSetting setting) noexcept {
  switch (setting) {
    case BrowserSetting::kStartup:
      return SettingsControl::kStartup;
    case BrowserSetting::kAskDownloadLocation:
      return SettingsControl::kAskDownloadLocation;
    case BrowserSetting::kReleaseNotes:
      return SettingsControl::kReleaseNotes;
    case BrowserSetting::kArchiveInactiveTabs:
      return SettingsControl::kArchiveInactiveTabs;
    case BrowserSetting::kInboxPreviews:
      return SettingsControl::kInboxPreviews;
    case BrowserSetting::kLegacyInterface:
      return SettingsControl::kLegacyInterface;
    default:
      return SettingsControl::kCount;
  }
}
constexpr std::uint64_t SettingsBit(SettingsControl value) noexcept {
  return std::uint64_t{1} << std::to_underlying(value);
}
constexpr std::uint64_t SettingsBit(SettingsAction value) noexcept {
  return std::uint64_t{1} << std::to_underlying(value);
}
struct BrowserSettingsSnapshot {
  std::uint64_t revision = 0, controls = 0, managed = 0, actions = 0;
  std::uint32_t startup = 0;
  bool ask_download_location = false;
  std::string profile_name, download_location, product, version, build;
  std::string base_product, base_version, engine_product, engine_version,
      platform;
  bool show_release_notes = true;
  std::uint32_t archive_inactive_tabs = 0;
  bool legacy_interface = false;

  [[nodiscard]] std::uint32_t ValueOf(BrowserSetting setting) const noexcept {
    switch (setting) {
      case BrowserSetting::kStartup:
        return startup;
      case BrowserSetting::kAskDownloadLocation:
        return ask_download_location;
      case BrowserSetting::kReleaseNotes:
        return show_release_notes;
      case BrowserSetting::kArchiveInactiveTabs:
        return archive_inactive_tabs;
      case BrowserSetting::kLegacyInterface:
        return legacy_interface;
      default:
        return 0;
    }
  }
};
struct SettingsOperation {
  std::uint64_t request = 0;
  std::optional<BrowserSetting> setting;
  std::optional<SettingsAction> action;
  std::uint32_t value = 0;
  std::uint32_t open_serial = 0;
};
struct BrowserSettingsState {
  std::vector<ShortcutCommand> shortcuts;
  std::uint64_t shortcuts_revision = 0;
  bool shortcuts_available = false, sleep_available = false;
  BrowserSettingsSnapshot value;
  bool available = false, editable = false, actionable = false,
       default_actionable = false;
  std::uint64_t pending_engine = 0;
  std::array<SettingsOperation,
             static_cast<std::size_t>(BrowserSetting::kCount)>
      edits{};
  SettingsOperation action;
  std::uint64_t next_request = 1, revision = 0;
  bool error = false;
  [[nodiscard]] bool Supports(SettingsControl control) const noexcept;
  [[nodiscard]] bool Supports(SettingsAction action) const noexcept;
  [[nodiscard]] bool Managed(SettingsControl control) const noexcept;
  [[nodiscard]] bool Pending(BrowserSetting setting) const noexcept;
  [[nodiscard]] Result<void> Apply(BrowserSettingsSnapshot snapshot);
  [[nodiscard]] Result<void> Complete(std::uint64_t request, bool success);
};
enum class LocalModelKind : std::uint32_t { kTranslation, kVoice };
enum class LocalModelCommand : std::uint32_t { kDownload, kRemove, kSelect };
enum class LocalModelFlag : std::uint32_t {
  kInstalled = 1u << 0,
  kActive = 1u << 1,
  kCanDownload = 1u << 2,
  kCanRemove = 1u << 3,
  kCanSelect = 1u << 4,
  kShowFirstUse = 1u << 5,
  kSuggested = 1u << 6
};
template <>
inline constexpr bool kIsFlagEnum<LocalModelFlag> = true;
enum class VoiceModelSize : std::uint32_t {
  kTiny = 1,
  kSmall = 2,
  kMedium = 3
};
struct VoiceModelVariant {
  std::string language_tag, language_name, family;
  VoiceModelSize size;
  friend bool operator==(const VoiceModelVariant&,
                         const VoiceModelVariant&) = default;
};
struct LocalModelRow {
  std::uint32_t id;
  LocalModelKind kind;
  Flags<LocalModelFlag> flags;
  int progress;
  std::uint64_t download_bytes;
  std::string name, error;
  std::optional<VoiceModelVariant> voice;
  friend bool operator==(const LocalModelRow&, const LocalModelRow&) = default;
};
struct LocalModelsState {
  std::vector<LocalModelRow> rows;
  bool checking = false;
  friend bool operator==(const LocalModelsState&,
                         const LocalModelsState&) = default;
};

struct SettingsState {
  bool open = false;
  bool navigation_collapsed = false;
  SettingsSection section = SettingsSection::kAppearance;
  std::uint32_t open_serial = 0;
  bool appearance_editable = false, layout_editable = false;
  bool icon_pack_editable = false;
  bool workspace_switchable = false;
  bool workspace_editable = false, search_editable = false,
       default_editable = false, permissions_available = false;
};
}  // namespace kr
