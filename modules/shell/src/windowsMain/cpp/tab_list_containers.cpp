#include <cmath>
#include <limits>
#include <utility>

#include "krypton/ui/design/containers.generated.hpp"
#include "krypton/ui/model/containers.hpp"
#include "tab_list.hpp"

namespace kr::win {
namespace {
constexpr const auto& kMarker = design::kContainerTokens.containers;

Color MarkerInk(const ViewContext& context, TabId tab) {
  const auto color = context.delegate.OnTabContainerMarker(tab);
  if (!color.a() || !context.brushes.high_contrast())
    return color;
  const auto ink = context.brushes.chrome_text.Color();
  return Color::FromArgb(ink.A, ink.R, ink.G, ink.B);
}

xaml::CornerRadius PaneCorners(const SplitPaneChrome& pane, double radius) {
  const double leading = pane.index == 0 ? radius : 0;
  const double trailing = pane.index + 1 == pane.total ? radius : 0;
  return {leading, trailing, trailing, leading};
}

}  // namespace

void ContainerMarker::Paint(const controls::Grid& host, Color color) {
  if (color_ == color)
    return;
  color_ = color;
  if (!color.a()) {
    if (slot_)
      slot_.Visibility(xaml::Visibility::Collapsed);
    return;
  }
  if (!slot_) {
    slot_ = controls::Grid();
    slot_.IsHitTestVisible(false);
    stripe_ = controls::Border();
    stripe_.HighContrastAdjustment(xaml::ElementHighContrastAdjustment::None);
    slot_.Children().Append(stripe_);
    host.Children().Append(slot_);
  }
  if (edge_) {
    const auto stops = edge_.GradientStops();
    stops.GetAt(0).Color(NativeColor(color));
    stops.GetAt(1).Color(NativeColor(color));
    stops.GetAt(2).Color(NativeColor(color.WithAlpha(0)));
  }
  if (top_)
    top_.Color(NativeColor(color));
  slot_.Visibility(xaml::Visibility::Visible);
}

void ContainerMarker::Place(const xaml::FrameworkElement& pill,
                            xaml::CornerRadius corners,
                            bool horizontal) {
  if (!visible())
    return;
  const auto margin = pill.Margin();
  if (slot_.Margin() != margin)
    slot_.Margin(margin);
  const double height = pill.Height();
  if (!std::isnan(height) && slot_.Height() != height)
    slot_.Height(height);
  if (horizontal && !top_)
    top_ = media::SolidColorBrush(NativeColor(color_));
  if (!horizontal && !edge_) {
    // A hard stop paints only the leading strip of a full-size rounded fill.
    // The border clips it at the pill's actual top and bottom corners.
    edge_ = media::LinearGradientBrush();
    edge_.MappingMode(media::BrushMappingMode::Absolute);
    edge_.StartPoint({0, 0});
    edge_.EndPoint({kMarker.marker_edge_width, 0});
    const auto add_stop = [&](double offset, Color color) {
      media::GradientStop stop;
      stop.Offset(offset);
      stop.Color(NativeColor(color));
      edge_.GradientStops().Append(stop);
    };
    add_stop(0, color_);
    add_stop(1, color_);
    add_stop(1, color_.WithAlpha(0));
  }
  const auto fill =
      horizontal ? top_.as<media::Brush>() : edge_.as<media::Brush>();
  if (stripe_.Background() != fill) {
    stripe_.Background(fill);
    stripe_.VerticalAlignment(horizontal ? xaml::VerticalAlignment::Top
                                         : xaml::VerticalAlignment::Stretch);
    stripe_.Height(horizontal ? kMarker.marker_top_height
                              : std::numeric_limits<double>::quiet_NaN());
  }
  auto inset = UniformThickness(0);
  if (horizontal) {
    inset.Left = corners.TopLeft * kMarker.marker_top_inset_ratio;
    inset.Right = corners.TopRight * kMarker.marker_top_inset_ratio;
    corners = UniformCorners(kMarker.marker_top_radius);
  }
  if (stripe_.Margin() != inset)
    stripe_.Margin(inset);
  if (stripe_.CornerRadius() != corners)
    stripe_.CornerRadius(corners);
}

void TabList::UpdateContainerMarkers(const ContainerState& containers,
                                     bool theme_changed) {
  const bool high_contrast = context_.brushes.high_contrast();
  const bool previous =
      std::exchange(container_markers_high_contrast_, high_contrast);
  if (theme_changed && (previous || high_contrast)) {
    for (const auto& [key, row] : rows_) {
      if (!row->id)
        continue;
      SetContainerMarker(*row);
      if (row->split)
        for (std::size_t i = 0; i < row->split->count; ++i)
          SetSplitPaneContainerMarker(*row->split->panes[i]);
    }
    return;
  }
  for (const auto tab : containers.changed_tabs()) {
    favorites_.UpdateContainerMarker(tab);
    const auto split = context_.delegate.OnSplitRowRequested(tab);
    const auto it = records_.find(split ? split->representative : tab);
    if (it == records_.end() || !it->second.row)
      continue;
    auto& row = *it->second.row;
    if (!split || !row.split || !row.split->count) {
      SetContainerMarker(row);
      continue;
    }
    for (const auto& pane : row.split->panes)
      if (pane && pane->id == tab) {
        SetSplitPaneContainerMarker(*pane);
        break;
      }
  }
}

void TabList::SetContainerMarker(TabRow& row) {
  const auto color =
      row.split && row.split->count ? Color{} : MarkerInk(context_, row.id);
  row.container_marker.Paint(row.hit_target, color);
  PlaceContainerMarker(row);
}

void TabList::PlaceContainerMarker(TabRow& row) {
  if (row.container_marker.visible())
    row.container_marker.Place(row.background, row.background.CornerRadius(),
                               horizontal_);
  if (row.split)
    for (std::size_t i = 0; i < row.split->count; ++i) {
      auto& pane = *row.split->panes[i];
      pane.container_marker.Place(
          pane.root, PaneCorners(pane, kTokens.radius.tab), horizontal_);
    }
}

void TabList::SetSplitPaneContainerMarker(SplitPaneChrome& pane) {
  pane.container_marker.Paint(pane.root, MarkerInk(context_, pane.id));
  pane.container_marker.Place(pane.root, PaneCorners(pane, kTokens.radius.tab),
                              horizontal_);
}

void FavoritesGrid::UpdateContainerMarker(TabId tab) {
  const auto found = tiles_.find(tab);
  if (found == tiles_.end())
    return;
  auto& tile = found->second;
  const auto& pill = tile.button->control;
  tile.container_marker.Paint(tile.cell, MarkerInk(context_, tab));
  tile.container_marker.Place(pill, pill.CornerRadius(), false);
}

}  // namespace kr::win
