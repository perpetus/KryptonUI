#pragma once

#include <array>
#include <vector>

#include "xaml_factory.hpp"

namespace kr {
enum class AppearanceOption;
struct AppearancePrefs;
}  // namespace kr

namespace kr::win {
struct SettingsStyle;
struct ViewContext;

class AppearanceOptions {
 public:
  AppearanceOptions(ViewContext& context, const SettingsStyle& style);
  void Render(const AppearancePrefs& prefs,
              UiTextView text,
              bool text_changed,
              bool packs_enabled);
  bool Focus(UiText key);

  // One row each: the cards share the width equally.
  controls::Grid packs, corners;
  controls::Border rows, motion, speed;
  controls::StackPanel font, opacity;

 private:
  struct Choice {
    controls::RadioButton button;
    controls::Border frame;
    controls::TextBlock title{nullptr};
    UiText label;
    std::uint32_t value;
    controls::Primitives::ToggleButton::Checked_revoker checked;
    xaml::UIElement::KeyDown_revoker key;
  };
  struct Group {
    std::vector<Choice> choices;
  };

  void AddChoice(Group& group,
                 const controls::Panel& parent,
                 AppearanceOption option,
                 std::uint32_t value,
                 UiText label,
                 const xaml::UIElement& preview = nullptr);
  void Update(Group& group,
              std::uint32_t selected,
              bool enabled,
              UiTextView text,
              bool text_changed);
  void StepFont(int step);

  ViewContext& context_;
  const SettingsStyle& style_;
  xaml::Controls::ControlTemplate radio_template_{nullptr};
  Group pack_group_, corner_group_, row_group_, motion_group_, speed_group_;
  controls::Button font_down_, font_up_;
  controls::TextBlock font_size_{nullptr}, percent_{nullptr};
  controls::Slider opacity_slider_;
  controls::Button::Click_revoker down_, up_;
  controls::Primitives::RangeBase::ValueChanged_revoker opacity_changed_;
  std::uint32_t size_value_ = 0;
  std::uint32_t opacity_value_ = 0;
  bool updating_ = false;
};

}  // namespace kr::win
