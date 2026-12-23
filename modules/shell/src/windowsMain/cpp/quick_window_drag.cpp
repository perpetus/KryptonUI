#include "quick_window_drag.hpp"

#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Windows.Foundation.h>

#include <cmath>

#include "krypton/ui/platform/platform.hpp"

namespace kr::win {
namespace {
using winrt::Microsoft::UI::Input::PointerDeviceType;
using winrt::Microsoft::UI::Input::PointerUpdateKind;

// The browser window whose island holds `element`.
[[nodiscard]] HWND FrameOf(const xaml::UIElement& element) {
  const auto root = element.XamlRoot();
  if (!root)
    return nullptr;
  const HWND window = winrt::Microsoft::UI::GetWindowFromWindowId(
      root.ContentIslandEnvironment().AppWindowId());
  return GetAncestor(window, GA_ROOT);
}

// Starts the system's window move, as a press on the title bar would. The loop
// runs from the message queue, never inside the pointer event that asked for
// it, and keeps the button's release.
void MoveWindowWithPointer(HWND frame) {
  ReleaseCapture();
  if (!PostMessageW(frame, WM_SYSCOMMAND, SC_MOVE | HTCAPTION,
                    static_cast<LPARAM>(GetMessagePos())))
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "The quick window could not start moving");
}
}  // namespace

QuickWindowDrag::QuickWindowDrag(const controls::Button& surface)
    : surface_(surface) {
  const auto guarded = [this](void (QuickWindowDrag::*handler)(const Args&)) {
    return xaml::Input::PointerEventHandler(
        [this, handler](auto&&, const Args& args) {
          try {
            (this->*handler)(args);
          } catch (const winrt::hresult_error& error) {
            press_.reset();
            platform::WriteDefaultLog(LogLevel::kError,
                                      winrt::to_string(error.message()));
          }
        });
  };
  pressed_ = guarded(&QuickWindowDrag::OnPressed);
  moved_ = guarded(&QuickWindowDrag::OnMoved);
  ended_ = xaml::Input::PointerEventHandler(
      [this](auto&&, auto&&) { press_.reset(); });
  // A button handles its own pointer events, so these see handled ones too.
  surface_.AddHandler(xaml::UIElement::PointerPressedEvent(),
                      winrt::box_value(pressed_), true);
  surface_.AddHandler(xaml::UIElement::PointerMovedEvent(),
                      winrt::box_value(moved_), true);
  surface_.AddHandler(xaml::UIElement::PointerReleasedEvent(),
                      winrt::box_value(ended_), true);
  surface_.AddHandler(xaml::UIElement::PointerCaptureLostEvent(),
                      winrt::box_value(ended_), true);
  surface_.AddHandler(xaml::UIElement::PointerCanceledEvent(),
                      winrt::box_value(ended_), true);
}

QuickWindowDrag::~QuickWindowDrag() {
  try {
    surface_.RemoveHandler(xaml::UIElement::PointerPressedEvent(),
                           winrt::box_value(pressed_));
    surface_.RemoveHandler(xaml::UIElement::PointerMovedEvent(),
                           winrt::box_value(moved_));
    surface_.RemoveHandler(xaml::UIElement::PointerReleasedEvent(),
                           winrt::box_value(ended_));
    surface_.RemoveHandler(xaml::UIElement::PointerCaptureLostEvent(),
                           winrt::box_value(ended_));
    surface_.RemoveHandler(xaml::UIElement::PointerCanceledEvent(),
                           winrt::box_value(ended_));
  } catch (const winrt::hresult_error&) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Quick window drag handlers could not detach");
  }
}

void QuickWindowDrag::OnPressed(const Args& args) {
  press_.reset();
  const auto pointer = args.Pointer();
  const auto device = pointer.PointerDeviceType();
  if (device != PointerDeviceType::Mouse &&
      device != PointerDeviceType::Touchpad)
    return;
  const auto point = args.GetCurrentPoint(surface_);
  if (point.Properties().PointerUpdateKind() !=
      PointerUpdateKind::LeftButtonPressed)
    return;
  const auto at = point.Position();
  press_ = Press{pointer.PointerId(), {at.X, at.Y}};
}

void QuickWindowDrag::OnMoved(const Args& args) {
  if (!press_ || args.Pointer().PointerId() != press_->pointer)
    return;
  const auto point = args.GetCurrentPoint(surface_);
  if (!point.Properties().IsLeftButtonPressed()) {
    press_.reset();
    return;
  }
  const auto at = point.Position();
  const auto root = surface_.XamlRoot();
  const double scale = root ? root.RasterizationScale() : 1.0;
  if (std::abs(at.X - press_->origin.x) * scale < GetSystemMetrics(SM_CXDRAG) &&
      std::abs(at.Y - press_->origin.y) * scale < GetSystemMetrics(SM_CYDRAG))
    return;
  press_.reset();
  const HWND frame = FrameOf(surface_);
  if (!frame)
    return;
  // Losing the pointer ends the button's press without a click.
  surface_.ReleasePointerCaptures();
  MoveWindowWithPointer(frame);
}

}  // namespace kr::win
