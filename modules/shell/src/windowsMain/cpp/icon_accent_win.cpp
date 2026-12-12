#include <algorithm>
#include <array>
#include <iterator>

#include "icon_view.hpp"
#include "krypton/ui/presentation/chrome_layout.hpp"
#include "krypton/ui/presentation/icon_accent.hpp"
#include "krypton/ui/presentation/view_model.hpp"
#include "native_theme.hpp"

namespace kr::win {
namespace {
Color Layer(Color base, Color overlay) noexcept {
  return Mix(base.WithAlpha(255), overlay.WithAlpha(255), overlay.a() / 255.f);
}

Color BrushColor(const media::SolidColorBrush& brush) {
  const auto c = brush.Color();
  return Color::FromArgb(c.A, c.R, c.G, c.B);
}

Color Accent(Color source, std::span<const Color> backgrounds) noexcept {
  return IconAccent(source, backgrounds, kTokens.icon_packs.accent_contrast);
}
}  // namespace

void IconSet::SetThemeAccent(const ThemeVm& theme) {
  const bool enabled = theme.two_tone_icons && !brushes_.high_contrast();
  const bool needs_layers = enabled && !two_tone_;
  two_tone_ = enabled;
  theme_accent_ = enabled ? theme.control_accent : Color{};
  const Color chrome = theme.gradient_start.a()
                           ? theme.gradient_start
                           : Color{theme.palette->page_background};
  const std::array chrome_states{chrome,
                                 Layer(chrome, BrushColor(brushes_.hover)),
                                 Layer(chrome, BrushColor(brushes_.pressed))};
  SetAccentColor(IconSurface::kChrome, Accent(theme_accent_, chrome_states));

  const auto& menu = theme.dark ? kTokens.menu_dark : kTokens.menu_light;
  const Color menu_floor{menu.background};
  const std::array menu_states{menu_floor,
                               Layer(menu_floor, BrushColor(brushes_.hover)),
                               Layer(menu_floor, BrushColor(brushes_.pressed))};
  SetAccentColor(IconSurface::kMenu, Accent(theme_accent_, menu_states));
  SetToolbarAccent(joined_background_, nullptr);

  if (needs_layers && (next_icon_ || next_path_ || !refresh_queued_)) {
    next_icon_ = next_path_ = 0;
    QueueRefresh();
  }
}

void IconSet::SetToolbarAccent(Color background,
                               const SeamlessToolbarPalette* palette) {
  joined_background_ = background;
  if (palette) {
    joined_states_ = {palette->field.argb, palette->hover.argb,
                      palette->pressed.argb};
  }
  if (!background.a()) {
    SetAccentColor(IconSurface::kToolbar,
                   accents_[static_cast<std::size_t>(IconSurface::kChrome)]);
    return;
  }
  const auto field = Layer(background, Color{joined_states_[0]});
  const std::array states{background,
                          field,
                          Layer(background, Color{joined_states_[1]}),
                          Layer(background, Color{joined_states_[2]}),
                          Layer(field, Color{joined_states_[1]}),
                          Layer(field, Color{joined_states_[2]})};
  SetAccentColor(IconSurface::kToolbar, Accent(theme_accent_, states));
}

void IconSet::SetAccentColor(IconSurface surface, Color color) {
  const auto i = static_cast<std::size_t>(surface);
  if (accents_[i] == color)
    return;
  accents_[i] = color;
  if (accent_brushes_[i])
    accent_brushes_[i].Color(NativeColor(color));
  for (const auto& inks : composition_inks_) {
    if (inks.brushes[i])
      inks.brushes[i].Color(NativeColor(color));
  }
}

media::SolidColorBrush IconSet::AccentBrush(IconSurface surface) {
  const auto i = static_cast<std::size_t>(surface);
  auto& brush = accent_brushes_[i];
  if (!brush)
    brush = media::SolidColorBrush(NativeColor(accents_[i]));
  return brush;
}

icon_composition::CompositionColorBrush IconSet::AccentBrush(
    IconSurface surface,
    const icon_composition::Compositor& compositor) {
  auto inks = std::ranges::find(composition_inks_, compositor,
                                &CompositionInks::compositor);
  if (inks == composition_inks_.end()) {
    composition_inks_.push_back({compositor});
    inks = std::prev(composition_inks_.end());
  }
  const auto i = static_cast<std::size_t>(surface);
  auto& brush = inks->brushes[i];
  if (!brush)
    brush = compositor.CreateColorBrush(NativeColor(accents_[i]));
  return brush;
}
}  // namespace kr::win
