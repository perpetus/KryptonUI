#pragma once

#include <winrt/Windows.UI.Xaml.Interop.h>

#include "layout_preview.hpp"

namespace kr::win {
// One retained palette for the settings window and its lazily created pages.
// Updating these brushes also updates existing cards without rebuilding them.
struct SettingsStyle {
  media::SolidColorBrush background, surface, border, text, secondary;
  media::SolidColorBrush toggle_fill, toggle_thumb;
  LayoutPreviewPalette layout_preview;

  void Apply(const ThemeVm& theme, const Brushes& system) const {
    const auto& palette =
        theme.dark ? kTokens.settings_dark : kTokens.settings_light;
    const auto set = [](auto brush, auto color) {
      if (brush.Color() != color)
        brush.Color(color);
    };
    const bool contrast = system.high_contrast();
    set(background, contrast ? system.overlay.Color()
                             : NativeColor(Color{palette.background}));
    set(surface, contrast ? system.overlay.Color()
                          : NativeColor(Color{palette.surface}));
    set(border,
        contrast ? system.text.Color() : NativeColor(Color{palette.border}));
    set(text, contrast ? system.text.Color()
                       : NativeColor(Color{palette.foreground}));
    set(secondary, contrast ? system.muted.Color()
                            : NativeColor(Color{palette.secondary}));
    layout_preview.Apply(theme, system, surface.Color(), text.Color());
  }
  // Switches take the control accent and the ink that reads on it.
  void ApplyAccent(winrt::Windows::UI::Color fill,
                   winrt::Windows::UI::Color thumb) const {
    if (toggle_fill.Color() != fill)
      toggle_fill.Color(fill);
    if (toggle_thumb.Color() != thumb)
      toggle_thumb.Color(thumb);
  }
  void Dropdown(const controls::ComboBox& control) const {
    BindInterfaceFont(control, InterfaceFontDefault::kSettings);
    control.Width(kTokens.settings.dropdown_width);
    control.MaxDropDownHeight(kTokens.settings.dropdown_max_height);
    control.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    xaml::Style items{winrt::xaml_typename<controls::ComboBoxItem>()};
    items.Setters().Append(xaml::Setter(
        xaml::FrameworkElement::MaxWidthProperty(),
        winrt::box_value(
            static_cast<double>(kTokens.settings.dropdown_width))));
    control.ItemContainerStyle(items);
  }
  static void Button(const controls::Button& control) {
    BindInterfaceFont(control, InterfaceFontDefault::kSettings);
    control.MinHeight(kTokens.settings.button_min_height);
    const auto horizontal = kTokens.settings.button_padding_inline;
    const auto vertical = kTokens.settings.button_padding_block;
    control.Padding({horizontal, vertical, horizontal, vertical});
  }

  void Toggle(const controls::ToggleSwitch& control) const {
    BindInterfaceFont(control, InterfaceFontDefault::kSettings);
    control.OnContent(nullptr);
    control.OffContent(nullptr);
    // The native template otherwise reserves 154 DIPs for its state labels.
    // Keep its thumb, capture, keyboarding and compositor animations intact.
    control.MinWidth(0);
    control.Width(kTokens.settings.toggle_width);
    control.MinHeight(kTokens.settings.toggle_min_height);
    control.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    control.VerticalAlignment(xaml::VerticalAlignment::Center);
    for (const auto key :
         {L"ToggleSwitchFillOn", L"ToggleSwitchFillOnPointerOver",
          L"ToggleSwitchFillOnPressed", L"ToggleSwitchStrokeOn",
          L"ToggleSwitchStrokeOnPointerOver", L"ToggleSwitchStrokeOnPressed"})
      control.Resources().Insert(winrt::box_value(key), toggle_fill);
    for (const auto key :
         {L"ToggleSwitchKnobFillOn", L"ToggleSwitchKnobFillOnPointerOver",
          L"ToggleSwitchKnobFillOnPressed"})
      control.Resources().Insert(winrt::box_value(key), toggle_thumb);
  }

  [[nodiscard]] controls::Border Card(const xaml::UIElement& content) const {
    controls::Border card;
    card.Background(surface);
    card.BorderBrush(border);
    card.BorderThickness(UniformThickness(kTokens.settings.border_width));
    card.CornerRadius(UniformCorners(kTokens.settings.card_radius));
    card.Child(content);
    return card;
  }
};
}  // namespace kr::win
