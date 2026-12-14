#include "sidebar_splitter.hpp"

#include <windows.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

namespace kr::win {

SidebarSplitter::SidebarSplitter(ViewContext& context) : context_(context) {
  root_.Width(kTokens.spacing.splitter_width);
  root_.Background(context_.brushes.transparent);
  root_.Child(handle_.Root());
  root_.as<xaml::IUIElementProtected>().ProtectedCursor(
      winrt::Microsoft::UI::Input::InputSystemCursor::Create(
          winrt::Microsoft::UI::Input::InputSystemCursorShape::SizeWestEast));
  Accessible(root_, NativeText(UiText::kResizeSidebar));
  SetToolTip(root_, NativeText(UiText::kResizeHint));
  entered_ = root_.PointerEntered(
      winrt::auto_revoke, [this](auto&&, auto&&) { context_.hover_changed(); });
  exited_ = root_.PointerExited(
      winrt::auto_revoke, [this](auto&&, auto&&) { context_.hover_changed(); });
  pressed_ = root_.PointerPressed(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
        if (!args.GetCurrentPoint(root_).Properties().IsLeftButtonPressed())
          return;
        POINT cursor;
        if (!GetCursorPos(&cursor) || !root_.CapturePointer(args.Pointer()))
          return;
        dragging_ = true;
        suppress_hover_ = false;
        right_ = layout_.sidebar_on_right;
        start_x_ = cursor.x;
        start_width_ = layout_.sidebar_width;
        context_.hover_changed();
        args.Handled(true);
      });
  moved_ = root_.PointerMoved(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
        if (!dragging_)
          return;
        POINT cursor;
        if (GetCursorPos(&cursor)) {
          const float delta = static_cast<float>(cursor.x - start_x_) / scale_;
          context_.delegate.OnSidebarResized(
              SidebarWidthAfterDrag(start_width_, delta, right_));
        }
        args.Handled(true);
      });
  released_ = root_.PointerReleased(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
        if (dragging_) {
          Finish();
          args.Handled(true);
        }
      });
  capture_lost_ =
      root_.PointerCaptureLost(winrt::auto_revoke, [this](auto&&, auto&&) {
        if (dragging_) {
          dragging_ = false;
          suppress_hover_ = true;
          context_.hover_changed();
        }
      });
  canceled_ = root_.PointerCanceled(winrt::auto_revoke,
                                    [this](auto&&, auto&&) { Finish(); });
  double_tapped_ = root_.DoubleTapped(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::DoubleTappedRoutedEventArgs& args) {
        Finish();
        context_.delegate.OnSidebarToggled(SidebarToggle::kCollapse);
        args.Handled(true);
      });
}

void SidebarSplitter::SetText(UiTextView text) {
  Accessible(root_, NativeText(UiText::kResizeSidebar, text));
  SetToolTip(root_, NativeText(UiText::kResizeHint, text));
}

void SidebarSplitter::Finish() {
  if (!dragging_)
    return;
  dragging_ = false;
  suppress_hover_ = true;
  root_.ReleasePointerCaptures();
  context_.hover_changed();
}

void SidebarSplitter::CancelInteraction() {
  Finish();
  handle_.Show(false, false);
}

void SidebarSplitter::SetHandleBrush(const media::SolidColorBrush& brush) {
  handle_.SetBrush(brush);
}

void SidebarSplitter::RefreshHover(bool active) {
  const bool over = active && Resizable() && context_.pointer_over(root_);
  if (!over)
    suppress_hover_ = false;
  handle_.Show(
      active && (dragging_ || (over && !suppress_hover_)),
      active && context_.motion.Enabled(context_.brushes.high_contrast()),
      context_.motion.Duration(1.0f));
}

// A compact reveal resizes too. Its capture keeps the reveal open during the
// drag, and the revealed and docked sidebars share one width.
bool SidebarSplitter::Resizable() const noexcept {
  return layout_.sidebar_visible && !layout_.sidebar_icon_only &&
         !layout_.sidebar_creating_space;
}

void SidebarSplitter::SetLayout(const ShellLayout& layout, float scale) {
  layout_ = layout;
  scale_ = scale;
  root_.HorizontalAlignment(layout.sidebar_on_right
                                ? xaml::HorizontalAlignment::Left
                                : xaml::HorizontalAlignment::Right);
  root_.Visibility(Resizable() ? xaml::Visibility::Visible
                               : xaml::Visibility::Collapsed);
  handle_.Place({0, 0, kTokens.spacing.splitter_width, layout.sidebar.height});
  if (!Resizable())
    CancelInteraction();
}

}  // namespace kr::win
