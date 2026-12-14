#include "search_input_style.hpp"

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include "native_theme.hpp"
#include "native_typography.hpp"

namespace kr::win {
void StyleBareInput(const controls::TextBox& input,
                    const Brushes& brushes,
                    const xaml::Media::SolidColorBrush& ink,
                    const xaml::Media::SolidColorBrush& placeholder) {
  input.MinHeight(0);
  input.MinWidth(0);
  input.BorderThickness({});
  input.Padding({});
  input.Background(brushes.transparent);
  input.Foreground(ink);
  input.PlaceholderForeground(placeholder);
  input.UseSystemFocusVisuals(false);
  input.VerticalAlignment(xaml::VerticalAlignment::Center);
  input.IsSpellCheckEnabled(false);
  input.IsTextPredictionEnabled(false);
  BindInterfaceFont(input);
  const auto resources = input.Resources();
  for (const auto* key :
       {L"TextControlBackground", L"TextControlBackgroundPointerOver",
        L"TextControlBackgroundFocused", L"TextControlBorderBrush",
        L"TextControlBorderBrushPointerOver", L"TextControlBorderBrushFocused"})
    resources.Insert(winrt::box_value(key), brushes.transparent);
  for (const auto* key :
       {L"TextControlForeground", L"TextControlForegroundPointerOver",
        L"TextControlForegroundFocused", L"TextBoxForegroundThemeBrush",
        L"TextFillColorPrimaryBrush"})
    resources.Insert(winrt::box_value(key), ink);
}

void StyleSearchInput(const controls::TextBox& input, const Brushes& brushes) {
  StyleBareInput(input, brushes, brushes.search_input,
                 brushes.search_description);
  input.FontWeight(kMedium);
}

xaml::Thickness SearchInputPadding(bool attached) noexcept {
  const auto inset = kTokens.spacing.field_padding;
  return attached ? xaml::Thickness{inset, 0, inset, 0}
                  : UniformThickness(kTokens.overlay.input_padding);
}

float SearchInputFontSize(bool attached) noexcept {
  return kTokens.type.size * (attached ? 1 : kTokens.overlay.input_font_scale);
}
}  // namespace kr::win
