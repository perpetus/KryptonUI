#pragma once

#include <windows.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Windows.Graphics.h>

#include "island_hide.hpp"
#include "native_input.hpp"
#include "xaml_factory.hpp"

namespace kr::win {
// One stable, client-sized XamlRoot for an explicit transient surface. Raising
// the child site affects only siblings in this browser window.
class TransientSurface {
 public:
  enum class Input {
    kInteractive,
    kShellManaged,
    kPassThrough,
    kNonActivating
  };
  explicit TransientSurface(HWND parent, Input input = Input::kInteractive)
      : parent_(parent), input_(input) {}
  ~TransientSurface();
  TransientSurface(const TransientSurface&) = delete;
  TransientSurface& operator=(const TransientSurface&) = delete;
  TransientSurface(TransientSurface&&) = delete;
  TransientSurface& operator=(TransientSurface&&) = delete;

  void Ensure();
  void Show(Rect client,
            float scale,
            xaml::ElementTheme theme,
            float input_inset = 0);
  void Hide(Task on_hidden = {}) noexcept;
  void Raise() noexcept;
  [[nodiscard]] const controls::Grid& Root() const noexcept { return root_; }
  [[nodiscard]] Rect ClientBounds() const;
  [[nodiscard]] bool IsReady() const;
  [[nodiscard]] bool IsClosing() const noexcept { return hide_.IsPending(); }
  [[nodiscard]] bool Owns(HWND window) const noexcept {
    return input_target_.Owns(window);
  }
  // The island's child window, for frame hit testing; null before Ensure.
  [[nodiscard]] HWND Window() const noexcept;

 private:
  static LRESULT CALLBACK PassiveInput(HWND window,
                                       UINT message,
                                       WPARAM wparam,
                                       LPARAM lparam,
                                       UINT_PTR id,
                                       DWORD_PTR context) noexcept;
  HWND parent_;
  Input input_;
  // Where keyboard focus was when the surface appeared; it returns there.
  HWND return_focus_ = nullptr;
  std::uint64_t show_generation_ = 0;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  NativeInputTarget input_target_;
  IslandHide hide_;
  xaml::Hosting::DesktopWindowXamlSource source_{nullptr};
  controls::Grid root_{nullptr};
  Rect client_;
  winrt::Windows::Graphics::RectInt32 bounds_{};
  bool visible_ = false;
  int input_inset_px_ = 0;
};
}  // namespace kr::win
