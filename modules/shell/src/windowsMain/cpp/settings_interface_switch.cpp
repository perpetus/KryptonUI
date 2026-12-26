#include "settings_appearance.hpp"

namespace kr::win {
// One interface module loads per process, so a change waits for the next
// start. The host offers the restart while one is pending.
void AppearanceSettings::BuildInterfaceSwitch() {
  legacy_interface_row_ = Row(UiText::kLegacyInterface, legacy_interface_,
                              UiText::kLegacyInterfaceHelp);
  groups_[kFont].Children().Append(legacy_interface_row_);
  legacy_interface_changed_ =
      legacy_interface_.Toggled(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (!reconciling_)
          context_.delegate.OnBrowserSettingEdited(
              BrowserSetting::kLegacyInterface,
              legacy_interface_.IsOn() ? 1u : 0u);
      });

  SettingsStyle::Button(interface_restart_);
  interface_restart_row_ =
      Row(UiText::kLegacyInterfaceRestart, interface_restart_,
          UiText::kLegacyInterfaceRestartHelp);
  auto padding = interface_restart_row_.Padding();
  padding.Left += kTokens.settings.row_inset;
  interface_restart_row_.Padding(padding);
  groups_[kFont].Children().Append(interface_restart_row_);
  interface_restarted_ =
      interface_restart_.Click(winrt::auto_revoke, [this](auto&&, auto&&) {
        context_.delegate.OnSettingsAction(SettingsAction::kRestart);
      });
}

bool AppearanceSettings::RenderInterfaceSwitch(
    const BrowserSettingsState* browser,
    UiTextView text,
    bool text_changed) {
  constexpr auto control = SettingsControl::kLegacyInterface;
  constexpr auto setting = BrowserSetting::kLegacyInterface;
  const auto show = [](const controls::Grid& row, bool visible) {
    const auto state =
        visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
    if (row.Visibility() != state)
      row.Visibility(state);
  };
  const bool supported = browser && browser->Supports(control);
  const bool restart = supported && browser->Supports(SettingsAction::kRestart);
  show(legacy_interface_row_, supported);
  show(interface_restart_row_, restart);
  if (text_changed) {
    Accessible(legacy_interface_, NativeText(UiText::kLegacyInterface, text));
    interface_restart_.Content(
        winrt::box_value(NativeText(UiText::kPrivacyRelaunch, text)));
    Accessible(interface_restart_,
               NativeText(UiText::kLegacyInterfaceRestart, text));
  }
  if (!supported)
    return false;

  const bool enabled = browser->editable && !browser->Managed(control) &&
                       !browser->Pending(setting);
  if (legacy_interface_.IsEnabled() != enabled)
    legacy_interface_.IsEnabled(enabled);
  if (legacy_interface_.IsOn() != browser->value.legacy_interface)
    legacy_interface_.IsOn(browser->value.legacy_interface);
  const bool can_restart = restart && !browser->action.request;
  if (interface_restart_.IsEnabled() != can_restart)
    interface_restart_.IsEnabled(can_restart);
  return true;
}
}  // namespace kr::win
