#pragma once

#include <functional>
#include <memory>

#include "krypton/ui/presentation/theme_gradient.hpp"
#include "xaml_factory.hpp"

namespace kr::win {
// Rasterizes on the thread pool. The UI thread maps and swaps WinUI surfaces.
class ThemeGradientRenderer {
 public:
  ThemeGradientRenderer(
      const xaml::FrameworkElement& element,
      std::move_only_function<void(const ThemeGradient*)> fallback);
  ~ThemeGradientRenderer();
  ThemeGradientRenderer(const ThemeGradientRenderer&) = delete;
  ThemeGradientRenderer& operator=(const ThemeGradientRenderer&) = delete;

  [[nodiscard]] xaml::Media::Brush Brush() const;
  void Render(const ThemeGradient& gradient,
              Rect client,
              Rect region,
              Point pixel_origin,
              float scale);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

void ShutdownThemeGradientWorker() noexcept;
}  // namespace kr::win
