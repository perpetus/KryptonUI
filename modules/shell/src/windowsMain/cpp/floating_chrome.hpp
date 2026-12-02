#pragma once

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include <array>
#include <functional>

#include "native_motion.hpp"
#include "view_context.hpp"

namespace kr::win {

// A compact reveal's retained native surface: clipped rounded content over a
// compositor shadow. Shared layout supplies both the surface and island bounds.
class FloatingChrome {
 public:
  void Initialize(const controls::Grid& surface);
  void Update(Rect surface,
              Rect island,
              bool floating,
              bool dark,
              const Brushes& brushes,
              bool show_shadows,
              const ThemeVm& theme,
              bool native_style,
              bool flush = false);
  // The opaque floor beneath a floating surface outside high contrast.
  [[nodiscard]] static Color FloorColor(bool dark,
                                        const ThemeVm& theme,
                                        bool native_style) noexcept;
  void UpdateFlares(const std::array<Rect, 2>& flares,
                    Rect island,
                    Rect client,
                    const Brushes& brushes,
                    const ThemeVm& theme,
                    bool native_style);
  [[nodiscard]] const controls::Grid& Root() const noexcept { return root_; }
  [[nodiscard]] HoverHandle& DragHandle() noexcept { return drag_handle_; }

 private:
  void EnsureFloor();
  controls::Grid root_;
  controls::Grid shadow_host_;
  HoverHandle drag_handle_;
  controls::Canvas flare_host_{nullptr};
  struct Flare {
    xaml::Shapes::Path path{nullptr};
    media::PathFigure figure{nullptr};
    media::LineSegment edge{nullptr};
    media::ArcSegment arc{nullptr};
    media::SolidColorBrush fill{nullptr};
    Rect bounds;
  };
  std::array<Flare, 2> flares_;
  controls::Border flush_floor_{nullptr};
  media::SolidColorBrush flush_fill_{nullptr};
  controls::SystemBackdropElement backdrop_{nullptr};
  WindowMaterialKind backdrop_material_ = WindowMaterialKind::kSolid;
  std::move_only_function<void(bool, Color, Color)> update_backdrop_;
  controls::Grid surface_{nullptr};
  winrt::Microsoft::UI::Composition::CompositionRoundedRectangleGeometry clip_{
      nullptr};
  winrt::Microsoft::UI::Composition::CompositionGeometricClip surface_clip_{
      nullptr};
  winrt::Microsoft::UI::Composition::LayerVisual layer_{nullptr};
  winrt::Microsoft::UI::Composition::ShapeVisual shape_{nullptr};
  winrt::Microsoft::UI::Composition::CompositionRoundedRectangleGeometry
      outline_{nullptr};
  winrt::Microsoft::UI::Composition::DropShadow shadow_{nullptr};
  winrt::Microsoft::UI::Composition::CompositionColorBrush fill_{nullptr};
};

}  // namespace kr::win
