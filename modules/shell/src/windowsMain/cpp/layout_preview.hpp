#pragma once

#include "krypton/ui/model/settings.hpp"
#include "view_context.hpp"

namespace kr::win {

// Shared by all the diagrams on a surface. Existing shapes retain the brushes.
struct LayoutPreviewPalette {
  media::SolidColorBrush page, frame, chrome, control, mark, active;

  void Apply(const ThemeVm& theme,
             const Brushes& system,
             winrt::Windows::UI::Color surface,
             winrt::Windows::UI::Color ink) const;
};

[[nodiscard]] controls::Viewbox MakeLayoutPreview(
    LayoutChoice choice,
    const LayoutPreviewPalette& palette);

}  // namespace kr::win
