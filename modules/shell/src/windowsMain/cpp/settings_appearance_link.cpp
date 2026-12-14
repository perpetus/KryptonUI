#include "settings_window.hpp"

namespace kr::win {

void SettingsWindow::RenderAppearanceMotionLink(
    const ShellViewModel::SettingsVm& vm,
    UiTextView text) {
  const bool showing = vm.state.section == SettingsSection::kAccessibility &&
                       vm.state.appearance_editable &&
                       vm.appearance.customization.available;
  if (!showing && !appearance_motion_link_)
    return;
  if (!appearance_motion_link_) {
    appearance_motion_link_ = controls::HyperlinkButton();
    appearance_motion_link_.AllowFocusOnInteraction(false);
    BindInterfaceFont(appearance_motion_link_, InterfaceFontDefault::kSettings);
    appearance_motion_link_clicked_ = appearance_motion_link_.Click(
        winrt::auto_revoke, [this](auto&&, auto&&) {
          focus_target_ = UiText::kAppearanceReduceMotion;
          context_.delegate.OnSettingsSectionSelected(
              SettingsSection::kAppearance);
        });
    content_.Children().Append(appearance_motion_link_);
  }
  appearance_motion_link_.Visibility(showing ? xaml::Visibility::Visible
                                             : xaml::Visibility::Collapsed);
  if (showing) {
    const auto title = NativeText(UiText::kAppearanceReduceMotion, text);
    if (winrt::unbox_value_or<winrt::hstring>(appearance_motion_link_.Content(),
                                              {}) != title)
      appearance_motion_link_.Content(winrt::box_value(title));
  }
}

}  // namespace kr::win
