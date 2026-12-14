#pragma once

#include <memory>

#include "xaml_factory.hpp"

namespace kr {
struct UiTextView;
}
namespace kr::win {
struct ViewContext;

class LibraryHistoryRow {
 public:
  LibraryHistoryRow(ViewContext& context,
                    const controls::Control& owner,
                    Task reopen,
                    Task remove,
                    Task background);
  ~LibraryHistoryRow();
  [[nodiscard]] const controls::StackPanel& Root() const noexcept {
    return actions_;
  }
  void SetVisible(bool visible, bool can_open_background, UiTextView text);
  void CancelPress() noexcept { middle_.reset(); }
  void Refresh();
  void Reset();

 private:
  void ShowActions(bool visible);

  ViewContext& context_;
  controls::Control owner_;
  controls::StackPanel actions_;
  std::unique_ptr<NativeButton> reopen_, remove_;
  bool visible_ = false;
  bool shown_ = false;
  bool can_open_background_ = false;
  std::optional<std::uint32_t> middle_;
  xaml::UIElement::PointerEntered_revoker entered_;
  xaml::UIElement::PointerExited_revoker exited_;
  xaml::UIElement::GotFocus_revoker focused_;
  xaml::UIElement::LostFocus_revoker unfocused_;
  xaml::UIElement::PointerPressed_revoker pressed_;
  xaml::UIElement::PointerReleased_revoker released_;
  xaml::UIElement::PointerCaptureLost_revoker lost_;
  xaml::UIElement::PointerCanceled_revoker cancelled_;
};
}  // namespace kr::win
