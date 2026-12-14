#pragma once

#include <functional>
#include <memory>
#include <span>
#include <vector>

#include "view_context.hpp"

namespace kr::win {

// Sidebar choices close with their form, even if the browser is inactive.
class SidebarCreationChoice {
 public:
  explicit SidebarCreationChoice(ViewContext& context);
  ~SidebarCreationChoice();
  [[nodiscard]] const controls::Border& Root() const { return root_; }
  [[nodiscard]] int SelectedIndex() const { return index_; }
  [[nodiscard]] bool OwnsInput() const { return open_; }
  void SetLabel(const winrt::hstring& label);
  void SetFills(const media::SolidColorBrush& field,
                const media::SolidColorBrush& button);
  void Enable(bool enabled);
  void Replace(std::span<const winrt::hstring> choices, int index);
  void Select(int index);
  void Close();
  std::move_only_function<void()> on_select, on_close;

 private:
  void Open();
  ViewContext& context_;
  controls::Border root_;
  controls::TextBlock label_{nullptr};
  controls::Button button_;
  controls::MenuFlyout menu_;
  std::vector<winrt::hstring> choices_;
  std::vector<controls::MenuFlyoutItem::Click_revoker> clicks_;
  int index_ = -1;
  bool open_ = false;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  controls::Button::Click_revoker clicked_;
  controls::Primitives::FlyoutBase::Closed_revoker closed_;
};

}  // namespace kr::win
