#pragma once

#include <array>

#include "settings_style.hpp"
#include "view_context.hpp"

namespace kr::win {
class BrowserIconSettings {
 public:
  BrowserIconSettings(ViewContext& context, const SettingsStyle& style);
  [[nodiscard]] const controls::Grid& Root() const noexcept { return grid_; }
  void Render(BrowserIcon selected, const UiTextView& text, bool refresh_text);
  void ReleasePreviews();

 private:
  void Reflow(double width);
  void Select(std::size_t index);
  void SyncSelection();
  struct Card {
    controls::Border frame{nullptr};
    controls::RadioButton radio{nullptr};
    controls::Image image{nullptr};
    controls::TextBlock label{nullptr};
    controls::Primitives::ToggleButton::Checked_revoker checked;
    xaml::UIElement::PreviewKeyDown_revoker key;
    xaml::UIElement::RightTapped_revoker context;
  };
  ViewContext& context_;
  const SettingsStyle& style_;
  controls::Grid grid_;
  controls::ControlTemplate card_template_{nullptr};
  std::array<Card, kBrowserIconCount> cards_;
  BrowserIcon selected_ = BrowserIcon::kDefault;
  std::size_t columns_ = 0;
  bool has_previews_ = false, text_ready_ = false, selection_ready_ = false,
       updating_selection_ = false;
  xaml::FrameworkElement::SizeChanged_revoker resized_;
};
}  // namespace kr::win
