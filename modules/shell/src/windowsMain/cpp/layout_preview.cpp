#include "layout_preview.hpp"

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <algorithm>
#include <cstdint>

#include "krypton/ui/layout/horizontal_layout.hpp"
#include "krypton/ui/presentation/settings.hpp"
#include "native_appearance.hpp"

namespace kr::win {
namespace {
constexpr auto& kPreview = kTokens.settings_layout_preview;
constexpr auto& kSpacing = kTokens.spacing;
constexpr std::size_t kDemoTabs = 3;
constexpr int kNavButtons = 3;

void Block(const controls::Canvas& canvas,
           Rect rect,
           float radius,
           const media::SolidColorBrush& fill,
           const media::SolidColorBrush& stroke = nullptr,
           float stroke_width = 0) {
  controls::Border shape;
  shape.Width(rect.width);
  shape.Height(rect.height);
  SetChromeCorners(shape, UniformCorners(radius));
  shape.Background(fill);
  if (stroke) {
    shape.BorderBrush(stroke);
    shape.BorderThickness(UniformThickness(stroke_width));
  }
  controls::Canvas::SetLeft(shape, rect.x);
  controls::Canvas::SetTop(shape, rect.y);
  canvas.Children().Append(shape);
}

Rect Inset(Rect rect, float amount) {
  return rect.Inset(amount, amount, amount, amount);
}

float CenterY(Rect row, float height) {
  return row.y + (row.height - height) / 2;
}

void Chrome(const controls::Canvas& canvas,
            Rect rect,
            const LayoutPreviewPalette& palette) {
  Block(canvas, rect, kPreview.chrome_radius, palette.chrome, palette.frame,
        kPreview.chrome_stroke);
}

// Returns the rest of the navigation row for Compact's inline tabs.
Rect Toolbar(const controls::Canvas& canvas,
             Rect row,
             const LayoutPreviewPalette& palette,
             bool combined) {
  Chrome(canvas, row, palette);
  float x = row.x + kSpacing.tab_padding;
  for (int i = 0; i < kNavButtons; ++i) {
    Block(canvas,
          {x, CenterY(row, kSpacing.icon_size), kSpacing.icon_size,
           kSpacing.icon_size},
          kSpacing.icon_size / 2, palette.mark);
    x += kSpacing.button_size;
  }
  const float available = row.right() - x - kSpacing.tab_padding;
  const float minimum_address =
      2 * (kSpacing.button_size + kSpacing.field_padding);
  const float minimum_tabs = kSpacing.tab_padding + kSpacing.icon_size +
                             kSpacing.tab_icon_gap +
                             kSpacing.close_button_size + kSpacing.button_size;
  const float address_width =
      combined ? CompactAddressWidth(available, minimum_address, minimum_tabs,
                                     kTokens)
               : available;
  const float field_height = std::min(kSpacing.field_height, row.height);
  Block(canvas, {x, CenterY(row, field_height), address_width, field_height},
        kTokens.radius.pill, palette.control, palette.frame,
        kPreview.chrome_stroke);
  x += address_width + kSpacing.tab_icon_gap;
  return {x, row.y, std::max(0.0f, row.right() - x), row.height};
}

void Tab(const controls::Canvas& canvas,
         Rect bounds,
         const LayoutPreviewPalette& palette,
         bool active,
         bool icon_only = false) {
  Block(canvas, bounds, kTokens.radius.tab,
        active ? palette.active : palette.control, palette.frame,
        kPreview.chrome_stroke);
  const auto& ink = active ? palette.page : palette.mark;
  const float size = kSpacing.icon_size;
  const float x =
      bounds.x + (icon_only ? (bounds.width - size) / 2 : kSpacing.tab_padding);
  Block(canvas, {x, CenterY(bounds, size), size, size}, kSpacing.tab_gap, ink);
  if (!icon_only) {
    const float label_x = x + size + kSpacing.tab_icon_gap;
    const float width =
        (bounds.right() - label_x) * kPreview.tab_label_fraction;
    Block(canvas,
          {label_x, CenterY(bounds, kPreview.mark_height), width,
           kPreview.mark_height},
          kPreview.mark_height / 2, ink);
  }
}

void TabStrip(const controls::Canvas& canvas,
              Rect row,
              const LayoutPreviewPalette& palette) {
  const auto widths =
      HorizontalTabWidthsFor(row.width, kDemoTabs, true, kTokens);
  const float height = HorizontalTabHeight(row.height, kTokens);
  float x = row.x + kSpacing.tab_inset;
  for (std::size_t i = 0; i < kDemoTabs; ++i) {
    const bool active = i == 0;
    const float width = active ? widths.active : widths.inactive;
    Tab(canvas, {x, CenterY(row, height), width, height}, palette, active);
    x += width + 2 * kSpacing.tab_inset;
  }
}

void Sidebar(const controls::Canvas& canvas,
             const ShellLayout& layout,
             const LayoutPreviewPalette& palette) {
  const auto sidebar = layout.sidebar;
  Chrome(canvas, sidebar, palette);
  const bool rail = layout.sidebar_icon_only;
  const float padding =
      rail ? kTokens.sidebar.collapsed_padding : kSpacing.sidebar_padding;
  const float x = sidebar.x + padding;
  const float width = sidebar.width - 2 * padding;
  float y = sidebar.y + layout.chrome_row_height;
  if (!layout.toolbar_visible) {
    const float height =
        std::min(kSpacing.pill_height, layout.chrome_row_height);
    Block(canvas, {x, y, width, height}, kTokens.radius.pill, palette.control,
          palette.frame, kPreview.chrome_stroke);
    y += layout.chrome_row_height;
  }
  if (!rail) {
    Block(canvas,
          {x + kSpacing.tab_padding,
           CenterY({x, y, width, kSpacing.workspace_height},
                   kPreview.mark_height),
           width * kPreview.space_label_fraction, kPreview.mark_height},
          kPreview.mark_height / 2, palette.mark);
    y += kSpacing.workspace_height;
  }
  const auto count = static_cast<int>(kSpacing.favorite_columns);
  const float columns = kSpacing.favorite_columns;
  const float gap = kSpacing.favorite_gap;
  const float tile_width =
      rail ? width : (width - (columns - 1) * gap) / columns;
  for (int i = 0; i < count; ++i) {
    const float offset = static_cast<float>(i) * (tile_width + gap);
    const Rect tile{x + (rail ? 0 : offset), y + (rail ? offset : 0),
                    tile_width, rail ? tile_width : kSpacing.favorite_height};
    Block(canvas, tile, kTokens.radius.favorite, palette.control, palette.frame,
          kPreview.chrome_stroke);
    const float size = kSpacing.icon_size;
    Block(canvas,
          {tile.x + (tile.width - size) / 2, CenterY(tile, size), size, size},
          kSpacing.tab_gap, palette.mark);
  }
  y += (rail ? columns * tile_width + (columns - 1) * gap
             : kSpacing.favorite_height) +
       kSpacing.section_gap;
  for (std::size_t i = 0; i < kDemoTabs; ++i) {
    Tab(canvas, {x, y, width, kSpacing.tab_height}, palette, i == 0, rail);
    y += kSpacing.tab_height + 2 * kSpacing.tab_gap;
  }
}

void Window(const controls::Canvas& canvas,
            Rect bounds,
            LayoutChoice choice,
            const LayoutPreviewPalette& palette) {
  Block(canvas, bounds, kPreview.window_radius, palette.page);
  const WindowState window{.flags = {},
                           .client = Inset(bounds, kPreview.inset)};
  const auto layout = ComputeLayout(window, SelectLayout({}, choice), false,
                                    false, kTokens, {}, kDemoTabs);
  if (layout.sidebar_visible)
    Sidebar(canvas, layout, palette);
  if (layout.toolbar_visible) {
    const bool horizontal = layout.tabs != TabLayout::kVertical;
    const bool combined = layout.tabs == TabLayout::kCompact;
    const auto remaining =
        Toolbar(canvas, horizontal ? layout.navigation : layout.toolbar,
                palette, combined);
    if (layout.tab_strip_visible) {
      if (!combined)
        Chrome(canvas, layout.tab_strip, palette);
      TabStrip(canvas, combined ? remaining : layout.tab_strip, palette);
    }
  }
  Block(canvas, bounds, kPreview.window_radius, nullptr, palette.frame,
        kPreview.frame_stroke);
}
}  // namespace

void LayoutPreviewPalette::Apply(const ThemeVm& theme,
                                 const Brushes& system,
                                 winrt::Windows::UI::Color surface,
                                 winrt::Windows::UI::Color ink) const {
  const auto set = [](const media::SolidColorBrush& brush,
                      winrt::Windows::UI::Color color) {
    if (brush.Color() != color)
      brush.Color(color);
  };
  const auto muted = [](winrt::Windows::UI::Color color, float opacity) {
    color.A = static_cast<std::uint8_t>(color.A * opacity);
    return color;
  };
  const bool contrast = system.high_contrast();
  const auto system_page = contrast ? system.pill.Color() : surface;
  const auto system_ink = contrast ? system.text.Color() : ink;
  set(page, system_page);
  set(frame, contrast ? system_ink : muted(ink, kPreview.frame_opacity));
  set(chrome, contrast ? system_page : muted(ink, kPreview.chrome_opacity));
  set(control, contrast ? system_page : muted(ink, kPreview.control_opacity));
  set(mark, contrast ? system_ink : muted(ink, kPreview.mark_opacity));
  set(active, contrast
                  ? system.active.Color()
                  : muted(NativeColor(theme.accent), kPreview.active_opacity));
}

controls::Viewbox MakeLayoutPreview(LayoutChoice choice,
                                    const LayoutPreviewPalette& palette) {
  controls::Canvas canvas;
  canvas.Width(kPreview.width);
  canvas.Height(kPreview.height);
  Window(canvas, {0, 0, kPreview.width, kPreview.height}, choice, palette);
  controls::Viewbox preview;
  preview.Child(canvas);
  preview.Stretch(media::Stretch::Uniform);
  preview.IsHitTestVisible(false);
  xaml::Automation::AutomationProperties::SetAccessibilityView(
      preview, xaml::Automation::Peers::AccessibilityView::Raw);
  return preview;
}

}  // namespace kr::win
