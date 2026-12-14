#include "library_history_row.hpp"

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <utility>

#include "icon_view.hpp"
#include "krypton/ui/design/library_history.generated.hpp"
#include "view_context.hpp"

namespace kr::win {
namespace {
constexpr auto& kHistory = design::kLibraryHistoryTokens.library_history;
}

LibraryHistoryRow::LibraryHistoryRow(ViewContext& context,
                                     const controls::Control& owner,
                                     Task reopen,
                                     Task remove,
                                     Task background)
    : context_(context), owner_(owner) {
  actions_.Orientation(controls::Orientation::Horizontal);
  actions_.Spacing(kHistory.action_gap);
  actions_.VerticalAlignment(xaml::VerticalAlignment::Center);
  reopen_ = PackButton(
      context_.icons, context_.brushes, IconRole::kUndo, L"",
      [this, action = std::move(reopen)]() mutable {
        if (shown_)
          action();
      },
      kHistory.action_icon_size);
  remove_ = PackButton(
      context_.icons, context_.brushes, IconRole::kDelete, L"",
      [this, action = std::move(remove)]() mutable {
        if (shown_)
          action();
      },
      kHistory.action_icon_size);
  for (const auto* button : {reopen_.get(), remove_.get()}) {
    button->control.AllowFocusOnInteraction(false);
    button->control.Padding(UniformThickness(0));
    button->control.Width(kHistory.action_size);
    button->control.Height(kHistory.action_size);
    actions_.Children().Append(button->control);
  }
  const auto refresh = [this](auto&&, auto&&) {
    if (visible_)
      context_.hover_changed();
  };
  entered_ = owner_.PointerEntered(winrt::auto_revoke, refresh);
  exited_ = owner_.PointerExited(winrt::auto_revoke, refresh);
  focused_ = owner_.GotFocus(winrt::auto_revoke, refresh);
  unfocused_ = owner_.LostFocus(winrt::auto_revoke, refresh);
  using winrt::Microsoft::UI::Input::PointerUpdateKind;
  pressed_ = owner_.PointerPressed(
      winrt::auto_revoke,
      [this](auto&&, const xaml::Input::PointerRoutedEventArgs& args) {
        CancelPress();
        if (visible_ && can_open_background_ && context_.pointer_over(owner_) &&
            args.GetCurrentPoint(owner_).Properties().PointerUpdateKind() ==
                PointerUpdateKind::MiddleButtonPressed) {
          middle_ = args.Pointer().PointerId();
          args.Handled(true);
        }
      });
  released_ = owner_.PointerReleased(
      winrt::auto_revoke,
      [this, action = std::move(background)](
          auto&&, const xaml::Input::PointerRoutedEventArgs& args) mutable {
        if (args.GetCurrentPoint(owner_).Properties().PointerUpdateKind() !=
            PointerUpdateKind::MiddleButtonReleased)
          return;
        const auto pointer = std::exchange(middle_, std::nullopt);
        if (visible_ && can_open_background_ &&
            pointer == args.Pointer().PointerId() &&
            context_.pointer_over(owner_)) {
          args.Handled(true);
          action();
        }
      });
  const auto cancel = [this](auto&&, auto&&) { CancelPress(); };
  lost_ = owner_.PointerCaptureLost(winrt::auto_revoke, cancel);
  cancelled_ = owner_.PointerCanceled(winrt::auto_revoke, cancel);
  actions_.Visibility(xaml::Visibility::Collapsed);
}

LibraryHistoryRow::~LibraryHistoryRow() = default;

void LibraryHistoryRow::SetVisible(bool visible,
                                   bool can_open_background,
                                   UiTextView text) {
  can_open_background_ = can_open_background;
  if (!visible) {
    Reset();
    return;
  }
  SetButtonText(*reopen_, NativeText(UiText::kLibraryReopenPage, text));
  SetButtonText(*remove_, NativeText(UiText::kLibraryForgetPage, text));
  if (!visible_) {
    visible_ = true;
    context_.hover_changed();
  }
}

void LibraryHistoryRow::Refresh() {
  if (!visible_)
    return;
  if (context_.pointer_over(owner_)) {
    ShowActions(true);
    return;
  }
  CancelPress();
  const auto root = owner_.XamlRoot();
  auto element = root ? xaml::Input::FocusManager::GetFocusedElement(root)
                            .try_as<xaml::DependencyObject>()
                      : nullptr;
  while (element && element != owner_)
    element = xaml::Media::VisualTreeHelper::GetParent(element);
  ShowActions(static_cast<bool>(element));
}

void LibraryHistoryRow::Reset() {
  visible_ = false;
  CancelPress();
  if (shown_) {
    reopen_->control.ReleasePointerCaptures();
    remove_->control.ReleasePointerCaptures();
  }
  ShowActions(false);
}

void LibraryHistoryRow::ShowActions(bool visible) {
  if (shown_ == visible)
    return;
  shown_ = visible;
  actions_.Visibility(visible ? xaml::Visibility::Visible
                              : xaml::Visibility::Collapsed);
}
}  // namespace kr::win
