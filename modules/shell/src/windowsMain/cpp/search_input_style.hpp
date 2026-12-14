#pragma once

#include "xaml_factory.hpp"

namespace kr::win {
class Brushes;

// A textbox with no fill, border or focus underline. Its surface supplies the
// fill and inset, and the caller supplies the ink, so the Space name field can
// match its form while the command-bar editor keeps the search colours.
void StyleBareInput(const controls::TextBox& input,
                    const Brushes& brushes,
                    const xaml::Media::SolidColorBrush& ink,
                    const xaml::Media::SolidColorBrush& placeholder);
void StyleSearchInput(const controls::TextBox& input, const Brushes& brushes);
[[nodiscard]] xaml::Thickness SearchInputPadding(bool attached) noexcept;
[[nodiscard]] float SearchInputFontSize(bool attached) noexcept;
}  // namespace kr::win
