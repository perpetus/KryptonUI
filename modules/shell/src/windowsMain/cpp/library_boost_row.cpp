#include "library_boost_row.hpp"

#include "icon_view.hpp"
#include "krypton/ui/design/library_history.generated.hpp"
#include "native_appearance.hpp"
#include "view_context.hpp"

namespace kr::win {
namespace {
constexpr auto& kHistory = design::kLibraryHistoryTokens.library_history;

void Show(const xaml::UIElement& element, bool visible) {
  const auto value =
      visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
  if (element.Visibility() != value)
    element.Visibility(value);
}
}  // namespace

LibraryBoostRow::LibraryBoostRow(ViewContext& context,
                                 Task remove,
                                 std::move_only_function<void(bool)> toggle) {
  icon_.Width(kTokens.library.row_icon_size);
  icon_.Height(kTokens.library.row_icon_size);
  SetChromeCorners(icon_, UniformCorners(kHistory.boost_icon_radius));
  icon_.VerticalAlignment(xaml::VerticalAlignment::Center);
  icon_.Child(image_);
  actions_.Orientation(controls::Orientation::Horizontal);
  actions_.Spacing(kHistory.action_gap);
  actions_.VerticalAlignment(xaml::VerticalAlignment::Center);
  remove_ = PackButton(context.icons, context.brushes, IconRole::kDelete, L"",
                       std::move(remove), kHistory.action_icon_size);
  remove_->control.AllowFocusOnInteraction(false);
  remove_->control.Padding(UniformThickness(0));
  remove_->control.Width(kHistory.action_size);
  remove_->control.Height(kHistory.action_size);
  enabled_.AllowFocusOnInteraction(false);
  enabled_.MinWidth(0);
  enabled_.OnContent(winrt::box_value(L""));
  enabled_.OffContent(winrt::box_value(L""));
  actions_.Children().Append(remove_->control);
  actions_.Children().Append(enabled_);
  Show(actions_, false);
  toggled_ = enabled_.Toggled(
      winrt::auto_revoke,
      [this, action = std::move(toggle)](auto&&, auto&&) mutable {
        if (!syncing_ && actions_.Visibility() == xaml::Visibility::Visible)
          action(enabled_.IsOn());
      });
}

void LibraryBoostRow::Render(const xaml::Media::ImageSource& image,
                             bool enabled,
                             bool visible,
                             bool editable,
                             UiTextView text) {
  Show(icon_, visible && image);
  Show(actions_, visible && editable);
  if (!visible)
    return;
  if (image_.Source() != image)
    image_.Source(image);
  if (enabled_.IsOn() != enabled) {
    syncing_ = true;
    enabled_.IsOn(enabled);
    syncing_ = false;
  }
  SetButtonText(*remove_, NativeText(UiText::kLibraryDeleteBoost, text));
  Accessible(enabled_, NativeText(UiText::kLibraryEnableBoost, text));
}
}  // namespace kr::win
