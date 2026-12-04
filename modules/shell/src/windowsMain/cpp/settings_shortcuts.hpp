#pragma once

#include "settings_style.hpp"

namespace kr::win {

class ShortcutSettings {
 public:
  ShortcutSettings(ViewContext& context, const SettingsStyle& style);
  [[nodiscard]] const auto& Root() const noexcept { return root_; }
  [[nodiscard]] bool Recording() const noexcept {
    return recording_ != nullptr;
  }
  void Cancel();
  void KeyDown(const xaml::Input::KeyRoutedEventArgs& args);
  void KeyUp(const xaml::Input::KeyRoutedEventArgs& args);
  void Render(const BrowserSettingsState& settings,
              bool symbols,
              bool editable,
              UiTextView text,
              bool refresh_text);

 private:
  struct Row {
    ShortcutCommand command;
    controls::StackPanel root;
    controls::Border card{nullptr};
    controls::Button binding, reset, unassign, replace;
    controls::TextBlock label, keys, defaults, problem;
    controls::Button::Click_revoker binding_click, reset_click, unassign_click,
        replace_click;
    xaml::UIElement::LostFocus_revoker lost_focus;
    ShortcutChord proposed{};
    std::uint32_t conflict = 0;
  };
  struct Group {
    std::string name;
    controls::StackPanel root;
    controls::TextBlock heading;
    std::vector<std::unique_ptr<Row>> rows;
  };
  void BuildRows(std::span<const ShortcutCommand> commands);
  void RefreshRow(Row& row);
  void Filter();
  void Record(Row& row);
  void Result(Row& row, ShortcutResult result, bool replaceable);

  ViewContext& context_;
  const SettingsStyle& style_;
  controls::StackPanel root_, groups_panel_;
  controls::ToggleSwitch symbols_toggle_;
  controls::TextBlock symbols_title_, symbols_help_;
  controls::TextBox search_;
  controls::Button reset_all_;
  controls::TextBlock empty_, status_;
  std::vector<Group> groups_;
  std::optional<std::uint64_t> revision_;
  Row* recording_ = nullptr;
  ShortcutChord chord_{};
  bool symbols_ = false;
  winrt::hstring record_text_, unassigned_text_, reset_text_, unassign_text_,
      replace_text_, conflict_text_, rejected_text_, defaults_text_;
  controls::TextBox::TextChanged_revoker search_changed_;
  controls::Button::Click_revoker reset_all_click_;
  controls::ToggleSwitch::Toggled_revoker symbols_toggled_;
};

}  // namespace kr::win
