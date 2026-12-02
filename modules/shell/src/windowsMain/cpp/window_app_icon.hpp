#pragma once

#include <windows.h>
#include <winrt/Microsoft.UI.Windowing.h>

#include <memory>
#include <optional>
#include <type_traits>

#include "krypton/ui/model/settings.hpp"

namespace kr::win {
[[nodiscard]] const wchar_t* BrowserIconResource(BrowserIcon icon) noexcept;
class WindowAppIcon {
 public:
  void Update(const winrt::Microsoft::UI::Windowing::AppWindow& window,
              BrowserIcon value) noexcept;

 private:
  struct Destroy {
    void operator()(HICON icon) const noexcept { DestroyIcon(icon); }
  };
  std::unique_ptr<std::remove_pointer_t<HICON>, Destroy> icon_;
  std::optional<BrowserIcon> value_;
};
}  // namespace kr::win
