#include "krypton/ui/presentation/settings.hpp"

#include <algorithm>
#include <cmath>

#include "krypton/ui/design/icon_roles.generated.hpp"
#include "krypton/ui/design/tokens.hpp"
#include "krypton/ui/layout/horizontal_layout.hpp"

namespace kr {
namespace {
constexpr std::array kSections{
    SettingsSectionItem{SettingsSection::kGeneral, UiText::kSettingsGeneral,
                        design::icon_packs::IconRole::kSettings},
    SettingsSectionItem{SettingsSection::kWorkspaces,
                        UiText::kSettingsWorkspaces,
                        design::icon_packs::IconRole::kApps},
    SettingsSectionItem{SettingsSection::kContainers,
                        UiText::kSettingsContainers,
                        design::icon_packs::IconRole::kArchive},
    SettingsSectionItem{SettingsSection::kLinks, UiText::kSettingsLinks,
                        design::icon_packs::IconRole::kLink},
    SettingsSectionItem{SettingsSection::kAppearance,
                        UiText::kSettingsAppearance,
                        design::icon_packs::IconRole::kColor},
    SettingsSectionItem{SettingsSection::kBrowserIcon,
                        UiText::kSettingsBrowserIcon,
                        design::icon_packs::IconRole::kImage},
    SettingsSectionItem{SettingsSection::kPrivacy, UiText::kSettingsPrivacy,
                        design::icon_packs::IconRole::kPrivacy},
    SettingsSectionItem{SettingsSection::kSearch, UiText::kSettingsSearch,
                        design::icon_packs::IconRole::kSearch},
    SettingsSectionItem{SettingsSection::kDownloads, UiText::kSettingsDownloads,
                        design::icon_packs::IconRole::kDownload},
    SettingsSectionItem{SettingsSection::kLanguages, UiText::kSettingsLanguages,
                        design::icon_packs::IconRole::kLocalLanguage},
    SettingsSectionItem{SettingsSection::kKeyboardShortcuts,
                        UiText::kSettingsKeyboardShortcuts,
                        design::icon_packs::IconRole::kKeyboard},
    SettingsSectionItem{SettingsSection::kAccessibility,
                        UiText::kSettingsAccessibility,
                        design::icon_packs::IconRole::kAccessibility},
    SettingsSectionItem{SettingsSection::kAbout, UiText::kSettingsAbout,
                        design::icon_packs::IconRole::kInfo}};
constexpr std::array kLayouts{
    LayoutChoiceItem{LayoutChoice::kClassic, UiText::kLayoutClassic, true},
    LayoutChoiceItem{LayoutChoice::kCompact, UiText::kLayoutCompact, true},
    LayoutChoiceItem{LayoutChoice::kDynamic, UiText::kLayoutDynamic, true},
    LayoutChoiceItem{LayoutChoice::kSidebar, UiText::kLayoutSidebar, false},
    LayoutChoiceItem{LayoutChoice::kSidebarAndToolbar,
                     UiText::kLayoutSidebarToolbar, false},
    LayoutChoiceItem{LayoutChoice::kCollapsed, UiText::kLayoutCollapsed,
                     false}};
void ExplicitTargets(Flags<LayoutFlag>& flags) noexcept {
  if (!flags.Has(LayoutFlag::kCompactTargetsExplicit) &&
      !flags.HasAny(LayoutFlag::kCompactHideSidebar |
                    LayoutFlag::kCompactHideToolbar))
    flags.Set(TabLayoutOf(flags) == TabLayout::kVertical
                  ? LayoutFlag::kCompactHideSidebar
                  : LayoutFlag::kCompactHideToolbar);
  flags.Set(LayoutFlag::kCompactTargetsExplicit);
}
}  // namespace

std::span<const SettingsSectionItem> SettingsSections() noexcept {
  return kSections;
}
Rect SettingsWindowBounds(Rect owner, Rect work_area) noexcept {
  const auto available =
      work_area.Inset(design::kTokens.settings.window_margin);
  const float width =
      std::min(design::kTokens.settings.window_width, available.width);
  const float height =
      std::min(design::kTokens.settings.window_height, available.height);
  return {std::clamp(owner.x + (owner.width - width) / 2, available.x,
                     available.right() - width),
          std::clamp(owner.y + (owner.height - height) / 2, available.y,
                     available.bottom() - height),
          width, height};
}
std::span<const SettingsLayoutOption> SettingsLayoutOptions() noexcept {
  static constexpr std::array options{
      SettingsLayoutOption{LayoutOption::kSeamlessToolbar,
                           UiText::kSettingsSeamlessToolbar},
      SettingsLayoutOption{LayoutOption::kSidebarRight,
                           UiText::kSettingsSidebarRight},
      SettingsLayoutOption{LayoutOption::kCenteredAddress,
                           UiText::kSettingsCenteredAddress},
      SettingsLayoutOption{LayoutOption::kMinimalAddress,
                           UiText::kSettingsMinimalAddress},
      SettingsLayoutOption{LayoutOption::kRoundedFrame,
                           UiText::kSettingsRoundedFrame},
      SettingsLayoutOption{LayoutOption::kNarrowSidebarRail,
                           UiText::kSettingsNarrowRail},
      SettingsLayoutOption{LayoutOption::kCompactMode,
                           UiText::kSettingsFrameless},
      SettingsLayoutOption{LayoutOption::kPinSidebar,
                           UiText::kSettingsFramelessPinSidebar},
      SettingsLayoutOption{LayoutOption::kPinTop,
                           UiText::kSettingsFramelessPinTop}};
  return options;
}
std::span<const UiText> SettingsColorSchemes() noexcept {
  static constexpr std::array values{UiText::kThemeSystem, UiText::kThemeLight,
                                     UiText::kThemeDark};
  return values;
}
std::span<const UiText> SettingsMenuMaterials() noexcept {
  static constexpr std::array values{
      UiText::kMaterialDefault, UiText::kMaterialSolid, UiText::kMaterialMica,
      UiText::kMaterialAcrylic, UiText::kMaterialAcrylicThin};
  return values;
}
float SettingsCardWidth(float available,
                        float gap,
                        std::size_t columns) noexcept {
  if (!columns || !std::isfinite(available))
    return 0;
  return std::max(0.0f, (available - std::max(0.0f, gap) *
                                         static_cast<float>(columns - 1)) /
                            static_cast<float>(columns));
}
std::span<const LayoutChoiceItem> SettingsLayouts() noexcept {
  return kLayouts;
}
bool SettingsRowFits(float available,
                     float label,
                     float control,
                     float gap) noexcept {
  return std::isfinite(available) && std::isfinite(label) &&
         std::isfinite(control) && std::isfinite(gap) && available > 0 &&
         std::max(0.0f, label) + std::max(0.0f, control) +
                 std::max(0.0f, gap) <=
             available;
}
LayoutChoice SelectedLayout(const LayoutPrefs& prefs) noexcept {
  switch (TabLayoutOf(prefs.flags)) {
    case TabLayout::kClassic:
      return LayoutChoice::kClassic;
    case TabLayout::kCompact:
      return LayoutChoice::kCompact;
    case TabLayout::kDynamic:
      return LayoutChoice::kDynamic;
    case TabLayout::kVertical:
      break;
  }
  switch (BrowserLayoutOf(prefs.flags)) {
    case ToolbarLayout::kSingle:
      return LayoutChoice::kSidebar;
    case ToolbarLayout::kCollapsed:
      return LayoutChoice::kCollapsed;
    case ToolbarLayout::kMultiple:
      return LayoutChoice::kSidebarAndToolbar;
  }
  return LayoutChoice::kSidebarAndToolbar;
}
LayoutPrefs SelectLayout(LayoutPrefs prefs, LayoutChoice choice) noexcept {
  if (choice <= LayoutChoice::kDynamic) {
    const auto mode = choice == LayoutChoice::kClassic   ? TabLayout::kClassic
                      : choice == LayoutChoice::kCompact ? TabLayout::kCompact
                                                         : TabLayout::kDynamic;
    prefs.flags = WithTabLayout(prefs.flags, mode);
  } else {
    const auto mode = choice == LayoutChoice::kSidebar ? ToolbarLayout::kSingle
                      : choice == LayoutChoice::kCollapsed
                          ? ToolbarLayout::kCollapsed
                          : ToolbarLayout::kMultiple;
    prefs.flags = WithTabLayout(WithBrowserLayout(prefs.flags, mode),
                                TabLayout::kVertical);
  }
  return prefs;
}
LayoutPrefs EditLayout(LayoutPrefs prefs, LayoutEdit edit) noexcept {
  switch (edit.option) {
    case LayoutOption::kSeamlessToolbar:
      prefs.flags.Set(LayoutFlag::kSeamlessToolbar, edit.enabled);
      break;
    case LayoutOption::kSidebarRight:
      prefs.flags.Set(LayoutFlag::kSidebarRight, edit.enabled);
      break;
    case LayoutOption::kCenteredAddress:
      prefs.flags.Set(LayoutFlag::kCenteredAddress, edit.enabled);
      break;
    case LayoutOption::kMinimalAddress:
      prefs.flags.Set(LayoutFlag::kMinimalAddress, edit.enabled);
      break;
    case LayoutOption::kRoundedFrame:
      prefs.flags.Set(LayoutFlag::kSquareFrame, !edit.enabled);
      break;
    case LayoutOption::kCompactMode:
      if (edit.enabled && !prefs.flags.Has(LayoutFlag::kCompactMode) &&
          !prefs.flags.Has(LayoutFlag::kCompactTargetsExplicit) &&
          TabLayoutOf(prefs.flags) == TabLayout::kVertical) {
        prefs.flags.Set(LayoutFlag::kCompactHideSidebar);
        prefs.flags.Set(LayoutFlag::kCompactHideToolbar);
        prefs.flags.Set(LayoutFlag::kCompactTargetsExplicit);
      }
      prefs.flags.Set(LayoutFlag::kCompactMode, edit.enabled);
      prefs.flags.Set(LayoutFlag::kFramelessMode, edit.enabled);
      break;
    case LayoutOption::kNarrowSidebarRail:
      prefs.flags.Set(LayoutFlag::kNarrowSidebarRail, edit.enabled);
      break;
    case LayoutOption::kPageMargins:
      prefs.flags.Set(LayoutFlag::kCompactPageBorders,
                      edit.page_margins == PageMargins::kCompact);
      prefs.flags.Set(LayoutFlag::kMinimalMargins,
                      edit.page_margins == PageMargins::kMinimal);
      break;
    case LayoutOption::kNewTabsAtTop:
      prefs.flags.Set(LayoutFlag::kNewTabsAtEnd, !edit.enabled);
      break;
    case LayoutOption::kMiddleClickSleep:
      prefs.flags.Set(LayoutFlag::kMiddleClickSleep, edit.enabled);
      break;
    case LayoutOption::kQuickWindowForExternalLinks:
      prefs.flags.Set(LayoutFlag::kExternalLinksInMain, !edit.enabled);
      break;
    case LayoutOption::kGlanceShiftClick:
      prefs.flags.Set(LayoutFlag::kGlanceShiftClickOff, !edit.enabled);
      break;
    case LayoutOption::kGlanceCrossSite:
      prefs.flags.Set(LayoutFlag::kGlanceCrossSiteOff, !edit.enabled);
      break;
    case LayoutOption::kQuickWindowGlobalShortcut:
      prefs.flags.Set(LayoutFlag::kQuickWindowGlobalShortcutOff, !edit.enabled);
      break;
    case LayoutOption::kWorkspaceSwipe:
      prefs.flags.Set(LayoutFlag::kWorkspaceSwipe, edit.enabled);
      break;
    case LayoutOption::kPinTop:
    case LayoutOption::kPinSidebar:
      ExplicitTargets(prefs.flags);
      prefs.flags.Set(edit.option == LayoutOption::kPinTop
                          ? LayoutFlag::kCompactHideToolbar
                          : LayoutFlag::kCompactHideSidebar,
                      !edit.enabled);
      break;
  }
  return prefs;
}
bool LayoutOptionValue(const LayoutPrefs& prefs, LayoutOption option) noexcept {
  switch (option) {
    case LayoutOption::kSeamlessToolbar:
      return prefs.flags.Has(LayoutFlag::kSeamlessToolbar);
    case LayoutOption::kSidebarRight:
      return prefs.flags.Has(LayoutFlag::kSidebarRight);
    case LayoutOption::kCenteredAddress:
      return prefs.flags.Has(LayoutFlag::kCenteredAddress);
    case LayoutOption::kMinimalAddress:
      return prefs.flags.Has(LayoutFlag::kMinimalAddress);
    case LayoutOption::kRoundedFrame:
      return !prefs.flags.Has(LayoutFlag::kSquareFrame);
    case LayoutOption::kCompactMode:
      return prefs.flags.Has(LayoutFlag::kCompactMode);
    case LayoutOption::kNarrowSidebarRail:
      return prefs.flags.Has(LayoutFlag::kNarrowSidebarRail);
    case LayoutOption::kPageMargins:
      break;
    case LayoutOption::kNewTabsAtTop:
      return !prefs.flags.Has(LayoutFlag::kNewTabsAtEnd);
    case LayoutOption::kMiddleClickSleep:
      return prefs.flags.Has(LayoutFlag::kMiddleClickSleep);
    case LayoutOption::kQuickWindowForExternalLinks:
      return !prefs.flags.Has(LayoutFlag::kExternalLinksInMain);
    case LayoutOption::kGlanceShiftClick:
      return !prefs.flags.Has(LayoutFlag::kGlanceShiftClickOff);
    case LayoutOption::kGlanceCrossSite:
      return !prefs.flags.Has(LayoutFlag::kGlanceCrossSiteOff);
    case LayoutOption::kQuickWindowGlobalShortcut:
      return !prefs.flags.Has(LayoutFlag::kQuickWindowGlobalShortcutOff);
    case LayoutOption::kWorkspaceSwipe:
      return prefs.flags.Has(LayoutFlag::kWorkspaceSwipe);
    case LayoutOption::kPinTop:
    case LayoutOption::kPinSidebar: {
      auto flags = prefs.flags;
      ExplicitTargets(flags);
      return !flags.Has(option == LayoutOption::kPinTop
                            ? LayoutFlag::kCompactHideToolbar
                            : LayoutFlag::kCompactHideSidebar);
    }
  }
  return false;
}
bool LayoutOptionAvailable(const LayoutPrefs& prefs,
                           LayoutOption option) noexcept {
  const bool vertical = TabLayoutOf(prefs.flags) == TabLayout::kVertical;
  const auto toolbar = BrowserLayoutOf(prefs.flags);
  if (option == LayoutOption::kSeamlessToolbar)
    return TabLayoutOf(prefs.flags) != TabLayout::kDynamic &&
           (!vertical || toolbar != ToolbarLayout::kSingle) &&
           CompactTarget(prefs.flags, toolbar) != CompactMode::kHideToolbar &&
           CompactTarget(prefs.flags, toolbar) != CompactMode::kHideBoth;
  if (option == LayoutOption::kSidebarRight ||
      option == LayoutOption::kNewTabsAtTop)
    return vertical;
  if (option == LayoutOption::kNarrowSidebarRail)
    return vertical && toolbar == ToolbarLayout::kCollapsed;
  if (option == LayoutOption::kPinSidebar)
    return vertical && prefs.flags.Has(LayoutFlag::kCompactMode);
  if (option == LayoutOption::kCenteredAddress)
    return TabLayoutOf(prefs.flags) != TabLayout::kCompact &&
           (!vertical ||
            BrowserLayoutOf(prefs.flags) != ToolbarLayout::kSingle);
  if (option == LayoutOption::kPageMargins)
    return !Frameless(prefs.flags);
  if (option == LayoutOption::kPinTop)
    return vertical && prefs.flags.Has(LayoutFlag::kCompactMode) &&
           toolbar != ToolbarLayout::kSingle;
  return true;
}
SearchBarBehavior SelectedSearchBarBehavior(
    const AppearancePrefs& prefs) noexcept {
  if (prefs.flags.Has(AppearanceFlag::kAttachedSearchBar))
    return SearchBarBehavior::kNormal;
  if (prefs.flags.Has(AppearanceFlag::kSearchBarFloatingOnType))
    return SearchBarBehavior::kFloatingOnType;
  return SearchBarBehavior::kAlwaysFloating;
}

Result<AppearancePrefs> EditAppearance(AppearancePrefs prefs,
                                       AppearanceEdit edit) noexcept {
  switch (edit.option) {
    case AppearanceOption::kCornerStyle:
    case AppearanceOption::kRowHeight:
    case AppearanceOption::kReduceMotion:
    case AppearanceOption::kAnimationSpeed:
    case AppearanceOption::kInterfaceFontSize:
    case AppearanceOption::kChromeOpacity:
      return EditAppearanceControls(prefs, edit);
    case AppearanceOption::kTwoToneIcons:
      if (edit.value > 1)
        return Fail(ErrorCode::kInvalidArgument,
                    "Invalid icon colour preference");
      prefs.flags.Set(AppearanceFlag::kMonochromeIcons, edit.value == 0);
      break;
    case AppearanceOption::kWindowsAccent:
      if (edit.value > 1)
        return Fail(ErrorCode::kInvalidArgument,
                    "Invalid accent colour preference");
      prefs.flags.Set(AppearanceFlag::kWindowsAccent, edit.value != 0);
      break;
    case AppearanceOption::kMenuDensity: {
      if (edit.value > std::to_underlying(MenuDensity::kNormal))
        return Fail(ErrorCode::kInvalidArgument, "Invalid menu density");
      const auto density = static_cast<MenuDensity>(edit.value);
      prefs.flags.Set(AppearanceFlag::kMinimalMenus,
                      density == MenuDensity::kMinimal);
      prefs.flags.Set(AppearanceFlag::kNormalMenus,
                      density == MenuDensity::kNormal);
      break;
    }
    case AppearanceOption::kShortcutSymbols:
      if (edit.value > 1)
        return Fail(ErrorCode::kInvalidArgument, "Invalid shortcut style");
      prefs.flags.Set(AppearanceFlag::kShortcutSymbols, edit.value != 0);
      break;
    case AppearanceOption::kShowAddressGlow:
      if (edit.value > 1)
        return Fail(ErrorCode::kInvalidArgument,
                    "Invalid address glow preference");
      prefs.flags.Set(AppearanceFlag::kHideAddressGlow, edit.value == 0);
      break;
    case AppearanceOption::kSearchBarMenuBackdrop:
      if (edit.value > 1)
        return Fail(ErrorCode::kInvalidArgument, "Invalid search bar backdrop");
      prefs.flags.Set(AppearanceFlag::kSearchBarMenuBackdrop, edit.value != 0);
      break;
    case AppearanceOption::kSwitcherAwakeOnly:
      if (edit.value > 1)
        return Fail(ErrorCode::kInvalidArgument, "Invalid tab switcher mode");
      prefs.flags.Set(AppearanceFlag::kSwitcherAwakeOnly, edit.value != 0);
      break;
    case AppearanceOption::kGraySleepingTabs:
      if (edit.value > 1)
        return Fail(ErrorCode::kInvalidArgument, "Invalid sleeping tab tint");
      prefs.flags.Set(AppearanceFlag::kFullColorSleepingTabs, edit.value == 0);
      break;
    case AppearanceOption::kShowShadows:
      if (edit.value > 1)
        break;
      prefs.flags.Set(AppearanceFlag::kHideShadows, edit.value == 0);
      return prefs;
    case AppearanceOption::kNewTabBehavior:
      if (edit.value > std::to_underlying(NewTabBehavior::kAgentChat) ||
          (edit.value == std::to_underlying(NewTabBehavior::kAgentChat) &&
           !prefs.flags.Has(AppearanceFlag::kAgentChatAvailable)))
        return Fail(ErrorCode::kInvalidArgument, "Invalid new tab behavior");
      prefs.flags.Set(
          AppearanceFlag::kNewTabPage,
          edit.value == std::to_underlying(NewTabBehavior::kNewTabPage));
      prefs.flags.Set(
          AppearanceFlag::kNewTabAgentChat,
          edit.value == std::to_underlying(NewTabBehavior::kAgentChat));
      break;
    case AppearanceOption::kSearchBarBehavior:
      if (edit.value >
          static_cast<std::uint32_t>(SearchBarBehavior::kAlwaysFloating))
        return Fail(ErrorCode::kInvalidArgument, "Invalid URL bar behavior");
      prefs.flags.Set(
          AppearanceFlag::kAttachedSearchBar,
          edit.value == static_cast<std::uint32_t>(SearchBarBehavior::kNormal));
      prefs.flags.Set(AppearanceFlag::kSearchBarFloatingOnType,
                      edit.value == static_cast<std::uint32_t>(
                                        SearchBarBehavior::kFloatingOnType));
      break;
    case AppearanceOption::kColorScheme:
      if (edit.value > std::to_underlying(ColorScheme::kDark))
        return Fail(ErrorCode::kInvalidArgument, "Invalid color scheme");
      prefs.scheme = static_cast<ColorScheme>(edit.value);
      break;
    case AppearanceOption::kBrowserIcon:
      if (edit.value >= kBrowserIconCount ||
          !prefs.flags.Has(AppearanceFlag::kBrowserIconAvailable))
        return Fail(ErrorCode::kInvalidArgument, "Invalid browser icon");
      prefs.browser_icon = static_cast<BrowserIcon>(edit.value);
      break;
    case AppearanceOption::kWindowMaterial:
      if (edit.value > std::to_underlying(WindowMaterialKind::kAcrylic))
        return Fail(ErrorCode::kInvalidArgument, "Invalid window material");
      prefs.window_material = static_cast<WindowMaterialKind>(edit.value);
      break;
    case AppearanceOption::kMenuMaterial:
      if (edit.value > std::to_underlying(MenuMaterialKind::kAcrylicThin))
        return Fail(ErrorCode::kInvalidArgument, "Invalid menu material");
      prefs.menu_material = static_cast<MenuMaterialKind>(edit.value);
      break;
    case AppearanceOption::kHoverImages:
    case AppearanceOption::kHoverMemory:
      if (edit.value > 1)
        return Fail(ErrorCode::kInvalidArgument, "Invalid appearance toggle");
      prefs.flags.Set(edit.option == AppearanceOption::kHoverImages
                          ? AppearanceFlag::kHideHoverImages
                          : AppearanceFlag::kHideHoverMemory,
                      edit.value == 0);
      break;
    case AppearanceOption::kGlassMode:
      if (edit.value > std::to_underlying(GlassMode::kQuality))
        return Fail(ErrorCode::kInvalidArgument, "Invalid glass mode");
      prefs.glass_mode = GlassMode::kOff;
      break;
    case AppearanceOption::kIconPack:
      if (edit.value >= kIconPackCount)
        return Fail(ErrorCode::kInvalidArgument, "Invalid icon pack");
      prefs.icon_pack = static_cast<IconPack>(edit.value);
      break;
  }
  return prefs;
}
std::size_t SettingsCardColumns(float available,
                                float measured_minimum,
                                std::size_t count) noexcept {
  if (!count || !std::isfinite(available) || !std::isfinite(measured_minimum) ||
      measured_minimum <= 0)
    return count ? 1u : 0u;
  const float fitted = std::floor(std::max(0.0f, available) / measured_minimum);
  if (fitted >= static_cast<float>(count))
    return count;
  return static_cast<std::size_t>(std::max(1.0f, fitted));
}
}  // namespace kr
