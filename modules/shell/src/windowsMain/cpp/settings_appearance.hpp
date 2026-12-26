#pragma once

#include <array>
#include <string_view>
#include <vector>

#include "native_typography.hpp"
#include "settings_appearance_options.hpp"
#include "settings_style.hpp"
#include "view_context.hpp"

namespace kr::win {
class AppearanceSettings {
 public:
  AppearanceSettings(ViewContext& context, const SettingsStyle& style);
  AppearanceSettings(const AppearanceSettings&) = delete;
  AppearanceSettings& operator=(const AppearanceSettings&) = delete;
  void Render(const ShellViewModel::SettingsVm& vm,
              UiTextView text,
              const ThemeVm& theme,
              bool refresh_text);
  [[nodiscard]] const controls::StackPanel& Root() const noexcept {
    return root_;
  }
  [[nodiscard]] const controls::StackPanel& TabBehaviorRoot() const noexcept {
    return tab_behavior_;
  }
  bool Focus(UiText key);
  void InvalidateText() noexcept { text_ready_ = false; }

 private:
  struct LabelEntry {
    controls::TextBlock label{nullptr};
    UiText key;
  };
  struct SettingRow {
    controls::Grid grid{nullptr};
    controls::TextBlock label{nullptr};
    controls::StackPanel labels{nullptr};
    controls::TextBlock detail{nullptr};
    xaml::FrameworkElement control{nullptr};
    xaml::FrameworkElement input{nullptr};
    bool stacked = false;
    xaml::FrameworkElement::SizeChanged_revoker resized;
  };
  struct ToggleRow {
    controls::Grid row{nullptr};
    controls::ToggleSwitch control{nullptr};
    LayoutOption option{};
    controls::ToggleSwitch::Toggled_revoker changed;
  };
  struct LayoutTile {
    LayoutChoice choice{};
    controls::RadioButton control{nullptr};
    controls::Border frame{nullptr};
    controls::TextBlock label{nullptr};
    controls::Primitives::ToggleButton::Checked_revoker checked;
  };
  controls::TextBlock Text(UiText key, bool heading = false);
  controls::Grid Row(UiText key,
                     const xaml::UIElement& control,
                     UiText description = UiText::kCount);
  void BuildLayouts(bool horizontal, controls::Grid group);
  // The legacy interface switch, in settings_interface_switch.cpp.
  void BuildInterfaceSwitch();
  bool RenderInterfaceSwitch(const BrowserSettingsState* browser,
                             UiTextView text,
                             bool text_changed);
  void RequestFonts();
  void SetFontChoices(std::vector<FontChoice> choices);
  void ReconcileFontSelection();
  void ReflowRows();
  ViewContext& context_;
  const SettingsStyle& style_;
  AppearanceOptions options_;
  enum Section {
    kTheme,
    kIcons,
    kCorners,
    kFont,
    kLayout,
    kSidebar,
    kAddress,
    kTabs,
    kWindow,
    kTabPreviews,
    kSectionCount
  };
  std::array<controls::StackPanel, kSectionCount> sections_, groups_;
  controls::StackPanel root_, frameless_, tab_behavior_, behavior_rows_;
  controls::TextBlock seamless_detail_{nullptr};
  controls::TextBlock pin_top_detail_{nullptr},
      frameless_margins_detail_{nullptr};
  controls::ComboBox scheme_, material_, search_bar_, new_tab_, middle_click_,
      page_margins_, window_material_;
  controls::ComboBox archive_tabs_;
  std::array<controls::ComboBoxItem, 5> archive_choices_{};
  controls::ComboBox::SelectionChanged_revoker archive_changed_;
  controls::ComboBox font_picker_;
  controls::ToggleSwitch legacy_interface_;
  controls::ToggleSwitch::Toggled_revoker legacy_interface_changed_;
  controls::Button interface_restart_;
  controls::Button::Click_revoker interface_restarted_;
  controls::Grid legacy_interface_row_{nullptr},
      interface_restart_row_{nullptr};
  controls::Grid opacity_row_{nullptr}, font_row_{nullptr},
      row_height_row_{nullptr}, reduce_motion_row_{nullptr},
      animation_speed_row_{nullptr};
  controls::ComboBoxItem default_font_{nullptr}, bundled_fonts_{nullptr},
      installed_fonts_{nullptr};
  std::vector<FontChoice> fonts_;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>();
  std::string selected_font_;
  winrt::hstring font_default_label_, font_bundled_label_,
      font_installed_label_;
  bool fonts_requested_ = false, fonts_ready_ = false;
  controls::Primitives::Selector::SelectionChanged_revoker font_changed_;
  controls::ComboBox::DropDownClosed_revoker font_closed_;
  std::array<controls::ComboBoxItem, 4> window_material_choices_{
      nullptr, nullptr, nullptr, nullptr};
  controls::Primitives::Selector::SelectionChanged_revoker
      window_material_changed_;
  std::array<controls::ComboBoxItem, 3> page_margin_choices_{nullptr, nullptr,
                                                             nullptr};
  controls::Primitives::Selector::SelectionChanged_revoker
      page_margins_changed_;
  controls::ToggleSwitch new_tabs_at_top_;
  controls::ToggleSwitch::Toggled_revoker new_tabs_at_top_changed_;
  controls::Grid new_tabs_at_top_row_{nullptr};
  controls::Grid middle_click_row_{nullptr};
  controls::Primitives::Selector::SelectionChanged_revoker
      middle_click_changed_;
  std::array<controls::ComboBoxItem, 3> search_bar_choices_{nullptr, nullptr,
                                                            nullptr};
  controls::ToggleSwitch switcher_awake_;
  controls::ToggleSwitch::Toggled_revoker switcher_awake_changed_;
  controls::ToggleSwitch gray_sleeping_;
  controls::ToggleSwitch::Toggled_revoker gray_sleeping_changed_;
  controls::ToggleSwitch show_shadows_;
  controls::ToggleSwitch::Toggled_revoker shadows_changed_;
  controls::ComboBox menu_density_;
  std::array<controls::ComboBoxItem, 3> menu_densities_{nullptr, nullptr,
                                                        nullptr};
  controls::ComboBox::SelectionChanged_revoker menu_density_changed_;
  controls::ComboBox::DropDownClosed_revoker menu_density_closed_;
  controls::ComboBox::DropDownClosed_revoker archive_closed_;
  controls::ToggleSwitch two_tone_icons_;
  controls::ToggleSwitch::Toggled_revoker two_tone_changed_;
  controls::ToggleSwitch windows_accent_;
  controls::ToggleSwitch::Toggled_revoker windows_accent_changed_;
  std::array<controls::ComboBoxItem, 3> new_tab_choices_{nullptr, nullptr,
                                                         nullptr};
  controls::Primitives::Selector::SelectionChanged_revoker search_bar_changed_,
      new_tab_changed_;
  controls::Grid horizontal_, vertical_, sidebar_width_row_;
  controls::NumberBox sidebar_width_;
  controls::ToggleSwitch hover_images_, hover_memory_, address_glow_,
      search_bar_menu_backdrop_;
  std::vector<LabelEntry> labels_;
  std::vector<SettingRow> rows_;
  std::vector<ToggleRow> toggles_;
  std::vector<LayoutTile> tiles_;
  std::array<controls::ComboBoxItem, 3> schemes_{nullptr, nullptr, nullptr};
  std::array<controls::ComboBoxItem, 5> materials_{nullptr, nullptr, nullptr,
                                                   nullptr, nullptr};
  bool reconciling_ = false, reflowing_rows_ = false, text_ready_ = false;
  controls::Primitives::Selector::SelectionChanged_revoker scheme_changed_,
      material_changed_;
  controls::NumberBox::ValueChanged_revoker width_changed_;
  controls::ToggleSwitch::Toggled_revoker images_changed_, memory_changed_,
      search_bar_backdrop_changed_, glow_changed_;
};
}  // namespace kr::win
