#include "krypton/ui/model/containers.hpp"
#include "krypton/ui/presentation/settings.hpp"
#include "krypton/ui/shell/shell.hpp"

namespace kr {
bool BrowserPort::CanEditAppearance() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, set_appearance_prefs) &&
         table_.set_appearance_prefs;
}
bool BrowserPort::CanEditLayout() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, set_layout_prefs) &&
         table_.set_layout_prefs;
}
void BrowserPort::SetAppearancePrefs(
    const AppearancePrefs& prefs,
    std::optional<std::string_view> interface_font) const {
  if (!CanEditAppearance())
    return;
  const auto family = interface_font.value_or(std::string_view{});
  const KrAppearancePrefs value{
      prefs.customization.available ? sizeof(KrAppearancePrefs)
      : interface_font ? offsetof(KrAppearancePrefs, corner_style)
                       : offsetof(KrAppearancePrefs, interface_font),
      std::to_underlying(prefs.scheme),
      std::to_underlying(prefs.menu_material),
      prefs.flags.bits(),
      std::to_underlying(prefs.icon_pack),
      std::to_underlying(prefs.glass_mode),
      std::to_underlying(prefs.window_material),
      0,
      std::to_underlying(prefs.browser_icon),
      {family.data(), family.size()},
      std::to_underlying(prefs.customization.corners),
      std::to_underlying(prefs.customization.rows),
      std::to_underlying(prefs.customization.reduce_motion),
      std::to_underlying(prefs.customization.animation_speed),
      prefs.customization.font_size,
      prefs.customization.opacity};
  table_.set_appearance_prefs(table_.self, &value);
}
Result<void> Shell::SetAppearancePrefs(
    const AppearancePrefs& prefs,
    bool icon_pack_supplied,
    std::optional<std::string_view> interface_font) {
  const bool marker_visibility_changed =
      store_.appearance_prefs().flags.Has(
          AppearanceFlag::kHideDefaultContainerMarkers) !=
      prefs.flags.Has(AppearanceFlag::kHideDefaultContainerMarkers);
  auto result = store_.SetAppearancePrefs(
      prefs, icon_pack_supplied && browser_.CanEditAppearance(),
      interface_font);
  if (result) {
    if (marker_visibility_changed && containers_) {
      containers_->InvalidateMarkers();
      store_.InvalidateContainers();
    }
    const auto& settings = store_.ui().settings;
    if (settings.section == SettingsSection::kBrowserIcon &&
        !prefs.flags.Has(AppearanceFlag::kBrowserIconAvailable)) {
      if (settings.open)
        OnSettingsSectionSelected(SettingsSection::kAppearance);
      else
        store_.SelectSettingsSection(SettingsSection::kAppearance);
    }
    ScheduleRender();
  }
  return result;
}
Result<void> Shell::ShowSettings(std::optional<SettingsSection> requested) {
  OnTabSwitcherDismissed();
  DismissBoostEditor();
  const auto section = requested.value_or(store_.ui().settings.section);
  if (OnboardingActive())
    return Fail(ErrorCode::kInvalidArgument, "Onboarding is showing");
  if (section > SettingsSection::kContainers)
    return Fail(ErrorCode::kInvalidArgument, "Invalid settings section");
  if (section == SettingsSection::kContainers && !ContainersSettingsAvailable())
    return Fail(ErrorCode::kUnsupported, "Containers are unavailable");
  if (section == SettingsSection::kKeyboardShortcuts &&
      !browser_.CanEditShortcuts())
    return Fail(ErrorCode::kUnsupported, "Shortcut editing is unavailable");
  if (section == SettingsSection::kBrowserIcon &&
      !store_.appearance_prefs().flags.Has(
          AppearanceFlag::kBrowserIconAvailable))
    return Fail(ErrorCode::kUnsupported, "Browser icon selection unavailable");
  RecordShortcut(false);
  OnThemeEditorDismissed();
  OnWorkspaceEditorDismissed();
  OnTabPreviewDismissed(store_.ui().tab_preview.request_id);
  CloseAddress();
  const bool privacy = section == SettingsSection::kPrivacy;
  const bool was_visible = store_.privacy_features().visible;
  store_.EditPrivacyFeatures().SetVisible(
      privacy, browser_.CanEditPrivacyFeatures(), browser_.CanRelaunch());
  const bool settings_was_open = store_.ui().settings.open;
  const auto previous_section = store_.ui().settings.section;
  store_.OpenSettings(section, browser_.CanEditAppearance(),
                      browser_.CanEditLayout());
  auto& settings = store_.EditBrowserSettings();
  settings.shortcuts_available = browser_.CanEditShortcuts();
  settings.sleep_available = browser_.CanSleepTabs();
  settings.editable = browser_.CanEditSettings();
  settings.actionable = browser_.CanInvokeSettings();
  settings.default_actionable = browser_.CanSetDefaultBrowser();
  // Populate capability state before a synchronous host callback.
  store_.SetSettingsCapabilities(
      browser_.CanEditWorkspaces(), browser_.CanChooseSearch(),
      browser_.CanSetDefaultBrowser(), browser_.CanEditSitePermissions(),
      browser_.CanSwitchWorkspaces());
  ScheduleRender();
  if (settings_was_open && previous_section != section)
    browser_.SettingsVisibilityChanged(previous_section, false);
  if (!settings_was_open || previous_section != section)
    browser_.SettingsVisibilityChanged(section, true);
  if (section == SettingsSection::kKeyboardShortcuts &&
      (!settings_was_open || previous_section != section))
    browser_.RequestShortcuts();
  if (privacy != was_visible)
    browser_.PrivacyFeaturesVisibilityChanged(privacy);
  return {};
}
void Shell::OnSettingsDismissed() {
  RecordShortcut(false);
  const bool was_visible = store_.privacy_features().visible;
  store_.EditPrivacyFeatures().SetVisible(
      false, browser_.CanEditPrivacyFeatures(), browser_.CanRelaunch());
  const auto section = store_.ui().settings.section;
  const bool was_open = store_.ui().settings.open;
  store_.CloseSettings();
  if (was_open)
    browser_.SettingsVisibilityChanged(section, false);
  if (was_visible)
    browser_.PrivacyFeaturesVisibilityChanged(false);
  ScheduleRender();
}
void Shell::OnSettingsDeactivated() {
  const auto& settings = store_.ui().settings;
  if (!settings.open)
    return;
  // The host defers browser destinations and owns the folder picker. Keep the
  // settings subscription until the pending action has actually run.
  const auto& action = store_.browser_settings().action;
  if (action.request && action.open_serial == settings.open_serial)
    return;
  OnSettingsDismissed();
}
void Shell::OnSettingsSectionSelected(SettingsSection section) {
  const auto& settings = store_.ui().settings;
  if (section > SettingsSection::kContainers || !settings.open ||
      section == settings.section ||
      (section == SettingsSection::kContainers &&
       !ContainersSettingsAvailable()) ||
      (section == SettingsSection::kBrowserIcon &&
       !store_.appearance_prefs().flags.Has(
           AppearanceFlag::kBrowserIconAvailable)) ||
      (section == SettingsSection::kKeyboardShortcuts &&
       !browser_.CanEditShortcuts()))
    return;
  const bool privacy = section == SettingsSection::kPrivacy;
  const bool was_visible = store_.privacy_features().visible;
  store_.EditPrivacyFeatures().SetVisible(
      privacy, browser_.CanEditPrivacyFeatures(), browser_.CanRelaunch());
  const auto previous_section = settings.section;
  RecordShortcut(false);
  store_.SelectSettingsSection(section);
  browser_.SettingsVisibilityChanged(previous_section, false);
  browser_.SettingsVisibilityChanged(section, true);
  if (section == SettingsSection::kKeyboardShortcuts)
    browser_.RequestShortcuts();
  if (privacy != was_visible)
    browser_.PrivacyFeaturesVisibilityChanged(privacy);
  ScheduleRender();
}
void Shell::OnSettingsNavigationChanged(bool collapsed) {
  const auto& settings = store_.ui().settings;
  if (!settings.open || settings.navigation_collapsed == collapsed)
    return;
  store_.SetSettingsNavigationCollapsed(collapsed);
  ScheduleRender();
}
void Shell::OnAppearanceEdited(AppearanceEdit edit) {
  if (edit.option == AppearanceOption::kIconPack &&
      !store_.ui().settings.icon_pack_editable)
    return;
  const auto section = edit.option == AppearanceOption::kNewTabBehavior
                           ? SettingsSection::kGeneral
                       : edit.option == AppearanceOption::kBrowserIcon
                           ? SettingsSection::kBrowserIcon
                       : edit.option == AppearanceOption::kShortcutSymbols
                           ? SettingsSection::kKeyboardShortcuts
                           : SettingsSection::kAppearance;
  if (!store_.ui().settings.open || store_.ui().settings.section != section ||
      !store_.ui().settings.appearance_editable)
    return;
  const auto prefs = EditAppearance(store_.appearance_prefs(), edit);
  if (prefs && *prefs != store_.appearance_prefs())
    browser_.SetAppearancePrefs(*prefs, store_.interface_font());
}
void Shell::OnInterfaceFontSelected(std::string_view family) {
  const auto& settings = store_.ui().settings;
  const auto current = store_.interface_font();
  if (settings.open && settings.section == SettingsSection::kAppearance &&
      settings.appearance_editable && current && *current != family)
    browser_.SetAppearancePrefs(store_.appearance_prefs(), family);
}
void Shell::OnSettingsLayoutSelected(LayoutChoice choice) {
  if (!store_.ui().settings.open ||
      store_.ui().settings.section != SettingsSection::kAppearance ||
      choice > LayoutChoice::kCollapsed ||
      !store_.ui().settings.layout_editable)
    return;
  const auto prefs = SelectLayout(store_.layout_prefs(), choice);
  if (prefs.flags != store_.layout_prefs().flags)
    browser_.SetLayoutPrefs(prefs);
}
void Shell::OnSettingsLayoutEdited(LayoutEdit edit) {
  const bool workspace_swipe = edit.option == LayoutOption::kWorkspaceSwipe;
  const bool links =
      edit.option == LayoutOption::kQuickWindowForExternalLinks ||
      edit.option == LayoutOption::kQuickWindowGlobalShortcut ||
      edit.option == LayoutOption::kGlanceShiftClick ||
      edit.option == LayoutOption::kGlanceCrossSite;
  const auto section = links             ? SettingsSection::kLinks
                       : workspace_swipe ? SettingsSection::kWorkspaces
                       : edit.option == LayoutOption::kNewTabsAtTop ||
                               edit.option == LayoutOption::kMiddleClickSleep
                           ? SettingsSection::kGeneral
                           : SettingsSection::kAppearance;
  if (!store_.ui().settings.open || store_.ui().settings.section != section ||
      !store_.ui().settings.layout_editable ||
      (workspace_swipe && !browser_.CanSwitchWorkspaces()) ||
      (edit.option == LayoutOption::kMiddleClickSleep &&
       !browser_.CanSleepTabs()) ||
      !LayoutOptionAvailable(store_.layout_prefs(), edit.option))
    return;
  const auto prefs = EditLayout(store_.layout_prefs(), edit);
  if (prefs.flags != store_.layout_prefs().flags)
    browser_.SetLayoutPrefs(prefs);
}
bool BrowserPort::CanEditShortcuts() const noexcept {
  return KR_HAS_SLOT(&table_, KrBrowser, suspend_shortcuts) &&
         table_.request_shortcuts && table_.set_shortcut &&
         table_.unassign_shortcut && table_.reset_shortcut &&
         table_.suspend_shortcuts;
}
void BrowserPort::RequestShortcuts() const {
  if (CanEditShortcuts())
    table_.request_shortcuts(table_.self);
}
void BrowserPort::SuspendShortcuts(bool active) const {
  if (CanEditShortcuts())
    table_.suspend_shortcuts(table_.self, active);
}
namespace {
ShortcutResult ToShortcutResult(KrShortcutEditResult result) {
  if (result.status == KR_SHORTCUT_EDIT_OK)
    return {ShortcutStatus::kOk, 0};
  if (result.status == KR_SHORTCUT_EDIT_CONFLICT && result.conflicting_id)
    return {ShortcutStatus::kConflict, result.conflicting_id};
  return {};
}
}  // namespace
ShortcutResult BrowserPort::SetShortcut(std::uint32_t id,
                                        ShortcutChord chord,
                                        std::uint32_t replace) const {
  return CanEditShortcuts()
             ? ToShortcutResult(table_.set_shortcut(
                   table_.self, id, {chord.key, chord.modifiers}, replace))
             : ShortcutResult{};
}
ShortcutResult BrowserPort::UnassignShortcut(std::uint32_t id) const {
  return CanEditShortcuts()
             ? ToShortcutResult(table_.unassign_shortcut(table_.self, id))
             : ShortcutResult{};
}
ShortcutResult BrowserPort::ResetShortcut(std::uint32_t id) const {
  return CanEditShortcuts()
             ? ToShortcutResult(table_.reset_shortcut(table_.self, id))
             : ShortcutResult{};
}
bool Shell::RecordShortcut(bool active) {
  const auto& settings = store_.ui().settings;
  if (active && (!settings.open ||
                 settings.section != SettingsSection::kKeyboardShortcuts ||
                 !browser_.CanEditShortcuts()))
    return false;
  if (recording_shortcut_ != active) {
    recording_shortcut_ = active;
    browser_.SuspendShortcuts(active);
  }
  return true;
}
ShortcutResult Shell::SetShortcut(std::uint32_t id,
                                  ShortcutChord chord,
                                  std::uint32_t replace) {
  const auto& settings = store_.ui().settings;
  if (!settings.open || settings.section != SettingsSection::kKeyboardShortcuts)
    return {};
  return browser_.SetShortcut(id, chord, replace);
}
ShortcutResult Shell::UnassignShortcut(std::uint32_t id) {
  const auto& settings = store_.ui().settings;
  if (!settings.open || settings.section != SettingsSection::kKeyboardShortcuts)
    return {};
  return browser_.UnassignShortcut(id);
}
ShortcutResult Shell::ResetShortcut(std::uint32_t id) {
  const auto& settings = store_.ui().settings;
  if (!settings.open || settings.section != SettingsSection::kKeyboardShortcuts)
    return {};
  return browser_.ResetShortcut(id);
}
void Shell::SetShortcuts(std::vector<ShortcutCommand> commands) {
  auto& settings = store_.EditBrowserSettings();
  settings.shortcuts = std::move(commands);
  ++settings.shortcuts_revision;
  ScheduleRender();
}
}  // namespace kr
