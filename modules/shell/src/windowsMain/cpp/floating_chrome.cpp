#include "floating_chrome.hpp"

#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "menu_material.hpp"
#include "native_appearance.hpp"
#include "theme_backdrop.hpp"

namespace kr::win {
namespace hosting = xaml::Hosting;

void FloatingChrome::Initialize(const controls::Grid& surface) {
  surface_ = surface;
  shadow_host_.IsHitTestVisible(false);
  root_.Children().Append(shadow_host_);
  root_.Children().Append(surface_);
  root_.Children().Append(drag_handle_.Root());
}

void FloatingChrome::EnsureFloor() {
  if (layer_)
    return;
  const auto compositor =
      hosting::ElementCompositionPreview::GetElementVisual(root_).Compositor();
  clip_ = compositor.CreateRoundedRectangleGeometry();
  surface_clip_ = compositor.CreateGeometricClip(clip_);
  layer_ = compositor.CreateLayerVisual();
  shape_ = compositor.CreateShapeVisual();
  outline_ = compositor.CreateRoundedRectangleGeometry();
  auto shape = compositor.CreateSpriteShape(outline_);
  fill_ = compositor.CreateColorBrush(
      NativeColor(Color{kTokens.compact.shadow_mask}));
  shape.FillBrush(fill_);
  shape_.Shapes().Append(shape);
  layer_.Children().InsertAtTop(shape_);
  hosting::ElementCompositionPreview::SetElementChildVisual(shadow_host_,
                                                            layer_);
}

Color FloatingChrome::FloorColor(bool dark,
                                 const ThemeVm& theme,
                                 bool native_style) noexcept {
  const Color solid{dark ? kTokens.dark.overlay : kTokens.light.overlay};
  const Color tint = theme.window_material_tint;
  return (native_style ? Mix(solid.WithAlpha(255), tint.WithAlpha(255),
                             tint.a() / 255.0f)
                       : solid)
      .WithAlpha(255);
}

void FloatingChrome::UpdateFlares(const std::array<Rect, 2>& flares,
                                  Rect island,
                                  Rect client,
                                  const Brushes& brushes,
                                  const ThemeVm& theme,
                                  bool native_style) {
  const auto floor = FloorColor(theme.dark, theme, native_style);
  for (std::size_t i = 0; i < flares.size(); ++i) {
    const auto rect = flares[i];
    auto& flare = flares_[i];
    if (rect.empty()) {
      if (flare.path && flare.path.Visibility() != xaml::Visibility::Collapsed)
        flare.path.Visibility(xaml::Visibility::Collapsed);
      continue;
    }
    if (!flare_host_) {
      flare_host_ = controls::Canvas();
      flare_host_.IsHitTestVisible(false);
      root_.Children().Append(flare_host_);
    }
    const bool right = i != 0;
    if (!flare.path) {
      flare.path = xaml::Shapes::Path();
      flare.figure = media::PathFigure();
      flare.edge = media::LineSegment();
      flare.arc = media::ArcSegment();
      flare.fill = media::SolidColorBrush();
      flare.figure.IsClosed(true);
      flare.figure.Segments().Append(flare.edge);
      flare.figure.Segments().Append(flare.arc);
      flare.arc.SweepDirection(right ? media::SweepDirection::Clockwise
                                     : media::SweepDirection::Counterclockwise);
      const media::PathGeometry geometry;
      geometry.Figures().Append(flare.figure);
      flare.path.Data(geometry);
      flare.path.Fill(flare.fill);
      flare_host_.Children().Append(flare.path);
    }
    const Rect bounds{rect.x - island.x, rect.y - island.y, rect.width,
                      rect.height};
    if (flare.bounds != bounds) {
      if (flare.bounds.width != bounds.width ||
          flare.bounds.height != bounds.height) {
        flare.figure.StartPoint({right ? bounds.width : 0, 0});
        flare.edge.Point({right ? 0 : bounds.width, 0});
        flare.arc.Point({right ? bounds.width : 0, bounds.height});
        flare.arc.Size({bounds.width, bounds.height});
      }
      controls::Canvas::SetLeft(flare.path, bounds.x);
      controls::Canvas::SetTop(flare.path, bounds.y);
      flare.bounds = bounds;
    }
    auto color = NativeColor(floor);
    if (brushes.high_contrast()) {
      color = brushes.overlay.Color();
    } else if (!native_style) {
      const auto tint = ThemeBackdrop::ColorAt(
          theme, client, {rect.x + rect.width / 2, rect.y + rect.height / 2});
      color = NativeColor(Mix(floor, tint.WithAlpha(255), tint.a() / 255.0f));
    }
    color.A = 255;
    if (flare.fill.Color() != color)
      flare.fill.Color(color);
    if (flare.path.Visibility() != xaml::Visibility::Visible)
      flare.path.Visibility(xaml::Visibility::Visible);
  }
}

void FloatingChrome::Update(Rect surface,
                            Rect island,
                            bool floating,
                            bool dark,
                            const Brushes& brushes,
                            bool show_shadows,
                            const ThemeVm& theme,
                            bool native_style,
                            bool flush) {
  const xaml::Thickness margin{surface.x - island.x, surface.y - island.y,
                               island.right() - surface.right(),
                               island.bottom() - surface.bottom()};
  if (surface_.Margin() != margin)
    surface_.Margin(margin);
  // Flush chrome follows the native window's upper corner clipping.
  const float radius = floating && !flush ? kTokens.compact.radius : 0;
  const auto corners = UniformCorners(radius);
  SetChromeCorners(surface_, corners);
  const auto effective_radius =
      static_cast<float>(ChromeRadius(surface_, radius));
  surface_.BorderThickness(
      UniformThickness(floating && !flush ? kTokens.compact.border_width : 0));
  if (flush_floor_) {
    const auto visibility = floating && flush ? xaml::Visibility::Visible
                                              : xaml::Visibility::Collapsed;
    if (flush_floor_.Visibility() != visibility)
      flush_floor_.Visibility(visibility);
  }
  if (!floating) {
    if (surface_clip_)
      hosting::ElementCompositionPreview::GetElementVisual(surface_).Clip(
          nullptr);
    if (layer_)
      layer_.IsVisible(false);
    if (backdrop_ && backdrop_.Opacity() != 0)
      backdrop_.Opacity(0);
    return;
  }
  EnsureFloor();
  const bool high_contrast = brushes.high_contrast();
  // The shadow caster is also an opaque theme-colored floor beneath tinted
  // chrome. A white mask must never show through a translucent dark gradient.
  const Color tint = theme.window_material_tint;
  const Color floor = FloorColor(dark, theme, native_style);
  auto floor_color =
      high_contrast ? brushes.overlay.Color() : NativeColor(floor);
  floor_color.A = 255;
  if (fill_.Color() != floor_color)
    fill_.Color(floor_color);
  if (flush) {
    // The full-width bar needs an opaque backing through the caption area.
    // Keep its paint independent of the compositor's optional shadow caster.
    if (!flush_floor_) {
      flush_floor_ = controls::Border();
      flush_floor_.IsHitTestVisible(false);
      flush_fill_ = media::SolidColorBrush(floor_color);
      flush_floor_.Background(flush_fill_);
      root_.Children().InsertAt(1, flush_floor_);
    }
    if (flush_floor_.Margin() != margin)
      flush_floor_.Margin(margin);
    if (flush_fill_.Color() != floor_color)
      flush_fill_.Color(floor_color);
  }
  clip_.Size({surface.width, surface.height});
  clip_.CornerRadius({effective_radius, effective_radius});
  hosting::ElementCompositionPreview::GetElementVisual(surface_).Clip(
      surface_clip_);
  if (IsNativeWindowMaterial(theme.window_material) && !backdrop_) {
    backdrop_ = controls::SystemBackdropElement();
    backdrop_.IsHitTestVisible(false);
    root_.Children().InsertAt(flush_floor_ ? 2 : 1, backdrop_);
    hosting::ElementCompositionPreview::GetElementVisual(backdrop_).Clip(
        clip_.Compositor().CreateGeometricClip(clip_));
  }
  if (backdrop_) {
    if (backdrop_.Margin() != margin)
      backdrop_.Margin(margin);
    if (backdrop_material_ != theme.window_material) {
      backdrop_material_ = theme.window_material;
      update_backdrop_ = nullptr;
      try {
        auto material =
            MakeRevealBackdrop(backdrop_material_, dark, tint, floor);
        backdrop_.SystemBackdrop(material.surface);
        update_backdrop_ = std::move(material.update);
      } catch (...) {
        // Keep the opaque floor if the platform cannot attach the material.
      }
    } else if (update_backdrop_) {
      update_backdrop_(dark, tint, floor);
    }
    const double opacity = update_backdrop_ ? 1 : 0;
    if (backdrop_.Opacity() != opacity)
      backdrop_.Opacity(opacity);
  }
  layer_.Size({island.width, island.height});
  layer_.Offset({surface.x - island.x, surface.y - island.y, 0});
  shape_.Size({surface.width, surface.height});
  outline_.Size({surface.width, surface.height});
  outline_.CornerRadius({effective_radius, effective_radius});
  if (show_shadows && !high_contrast) {
    if (!shadow_) {
      shadow_ = layer_.Compositor().CreateDropShadow();
      // The island includes transparent padding around the actual caster.
      shadow_.SourcePolicy(
          winrt::Microsoft::UI::Composition::CompositionDropShadowSourcePolicy::
              InheritFromVisualContent);
      shadow_.BlurRadius(kTokens.compact.shadow_blur);
      shadow_.Offset({0, kTokens.compact.shadow_offset, 0});
      layer_.Shadow(shadow_);
    }
    shadow_.Color(NativeColor(Color{dark ? kTokens.compact.shadow_dark
                                         : kTokens.compact.shadow_light}));
  } else if (shadow_) {
    layer_.Shadow(nullptr);
    shadow_ = nullptr;
  }
  layer_.IsVisible(!high_contrast);
}

}  // namespace kr::win
