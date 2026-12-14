#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "view_context.hpp"

namespace kr::win {
class WorkspacePickerTabs;
class WorkspaceIconPicker {
 public:
  explicit WorkspaceIconPicker(ViewContext& context,
                               bool allow_empty = false,
                               bool icons_only = false);
  ~WorkspaceIconPicker();
  void SetValue(std::string_view value);
  void Close() noexcept;
  void SetCompactButton(double width,
                        bool keep_open_on_selection = false,
                        double height = 0);
  void SetPreviewGlyphSize(double size) { preview_glyph_.FontSize(size); }
  [[nodiscard]] bool OwnsInput() const noexcept { return popup_active_; }
  std::move_only_function<void()> on_close;
  std::move_only_function<void()> on_selection_changed;
  [[nodiscard]] std::string Value() const { return value_; }
  [[nodiscard]] const controls::StackPanel& Root() const { return root_; }
  // Header, choose, search, icons, emoji, more-emoji hint.
  void SetLabels(std::array<winrt::hstring, 6> labels);
  void SetText(UiTextView text);

 private:
  void EnsurePopup();
  void Filter();
  void RefreshPageFocus(bool icons);
  ViewContext& context_;
  controls::StackPanel root_;
  controls::TextBlock header_, preview_glyph_;
  controls::Button preview_;
  controls::Flyout flyout_{nullptr};
  std::unique_ptr<WorkspacePickerTabs> tabs_;
  controls::TextBox search_{nullptr};
  std::array<controls::GridView, 2> grids_{nullptr, nullptr};
  winrt::Windows::Foundation::Collections::IObservableVector<IInspectable>
      emojis_{nullptr}, icons_{nullptr};
  // boxed_ holds one index per symbol, plus a last entry for typed_: an emoji
  // typed or entered with Windows + . that the catalog doesn't list.
  std::vector<IInspectable> filtered_, filtered_icons_, boxed_;
  std::string typed_;
  std::array<winrt::hstring, 6> labels_;
  winrt::hstring remove_label_;
  std::string value_, query_;
  bool popup_active_ = false;
  bool allow_empty_ = false;
  bool icons_only_ = false;
  bool filtered_once_ = false;
  bool keep_open_on_selection_ = false;
  bool compact_ = false;
  bool preview_ready_ = false;
  media::FontFamily symbol_font_{nullptr}, emoji_font_{nullptr};
  controls::Button::Click_revoker opened_;
  controls::TextBox::TextChanged_revoker searched_;
  std::array<controls::ListViewBase::ContainerContentChanging_revoker, 2>
      containers_;
  foundation::TypedEventHandler<controls::ListViewBase,
                                controls::ContainerContentChangingEventArgs>
      realize_{nullptr};
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  controls::Primitives::FlyoutBase::Opened_revoker popup_opened_;
  controls::Primitives::FlyoutBase::Closed_revoker popup_closed_;
  std::array<controls::ListViewBase::ItemClick_revoker, 2> selected_;
};
}  // namespace kr::win
