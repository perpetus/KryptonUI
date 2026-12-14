#pragma once

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "krypton/ui/core/color.hpp"

namespace kr::win {

class ContainerMarker {
 public:
  [[nodiscard]] bool visible() const noexcept { return color_.a() != 0; }
  void Paint(const winrt::Microsoft::UI::Xaml::Controls::Grid& host,
             Color color);
  void Place(const winrt::Microsoft::UI::Xaml::FrameworkElement& pill,
             winrt::Microsoft::UI::Xaml::CornerRadius corners,
             bool horizontal);

 private:
  winrt::Microsoft::UI::Xaml::Controls::Grid slot_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Border stripe_{nullptr};
  winrt::Microsoft::UI::Xaml::Media::LinearGradientBrush edge_{nullptr};
  winrt::Microsoft::UI::Xaml::Media::SolidColorBrush top_{nullptr};
  Color color_;
};

}  // namespace kr::win
