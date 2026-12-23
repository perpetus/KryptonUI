#pragma once

#include <windows.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

#include <cstdint>
#include <optional>

#include "krypton/ui/core/geometry.hpp"
#include "xaml_factory.hpp"

namespace kr::win {

// Moves the browser window by a button that takes clicks. A quick window's
// address fills most of its bar, so a press there that travels past the system
// drag distance becomes a window move. A press that stays put is still a click.
class QuickWindowDrag {
 public:
  explicit QuickWindowDrag(const controls::Button& surface);
  ~QuickWindowDrag();
  QuickWindowDrag(const QuickWindowDrag&) = delete;
  QuickWindowDrag& operator=(const QuickWindowDrag&) = delete;

 private:
  using Args = xaml::Input::PointerRoutedEventArgs;
  struct Press {
    std::uint32_t pointer = 0;
    Point origin;
  };

  void OnPressed(const Args& args);
  void OnMoved(const Args& args);

  controls::Button surface_;
  std::optional<Press> press_;
  xaml::Input::PointerEventHandler pressed_{nullptr}, moved_{nullptr},
      ended_{nullptr};
};

}  // namespace kr::win
