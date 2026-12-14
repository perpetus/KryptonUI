#pragma once

#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <array>

#include "xaml_factory.hpp"

namespace kr::win {
struct ViewContext;

class WorkspacePickerTabs {
 public:
  WorkspacePickerTabs(ViewContext& context,
                      bool allow_empty,
                      bool icons_only,
                      Task clear);
  void SetText(const winrt::hstring& emojis,
               const winrt::hstring& icons,
               const winrt::hstring& remove);
  void Select(bool icons);
  void RefreshTheme();
  [[nodiscard]] bool ShowsIcons() const noexcept { return selected_ == 1; }
  [[nodiscard]] const controls::StackPanel& Page(bool icons) const {
    return pages_[icons ? 1 : 0];
  }
  [[nodiscard]] const controls::StackPanel& Root() const { return root_; }
  std::move_only_function<void(bool)> on_change;

 private:
  void Display(std::size_t index, bool animate);

  ViewContext& context_;
  const bool icons_only_;
  std::size_t selected_ = 0;
  controls::StackPanel root_;
  controls::TabView tabs_;
  std::array<controls::TabViewItem, 2> headers_;
  std::array<controls::StackPanel, 2> pages_;
  std::array<controls::TextBlock, 2> titles_{nullptr, nullptr};
  controls::Grid viewport_, strip_;
  xaml::Media::RectangleGeometry clip_;
  xaml::Media::SolidColorBrush highlight_;
  xaml::Vector3Transition transition_;
  std::unique_ptr<NativeButton> remove_;
  controls::TabView::SelectionChanged_revoker changed_;
  xaml::UIElement::PreviewKeyDown_revoker keys_;
  xaml::FrameworkElement::SizeChanged_revoker resized_;
};
}  // namespace kr::win
