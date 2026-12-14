#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "krypton/ui/model/containers.hpp"
#include "view_context.hpp"

namespace kr::win {
struct SettingsStyle;

class SettingsContainers {
 public:
  SettingsContainers(ViewContext& context, const SettingsStyle& style);
  ~SettingsContainers();
  [[nodiscard]] const controls::StackPanel& Root() const { return root_; }
  [[nodiscard]] bool DialogOpen() const noexcept { return dialog_open_; }
  void Render(ProfileId profile,
              const ContainerCatalog& catalog,
              UiTextView text,
              bool show_markers,
              bool editable,
              bool refresh_text);
  void Focus(UiText label);
  void Dismiss();
  void CancelDrag();

 private:
  struct Row;
  std::unique_ptr<Row> MakeRow(const std::string& id);
  void OpenEditor(const std::string& id, bool remove);
  void Move(std::string_view id, int offset);
  void Drop(const xaml::Input::PointerRoutedEventArgs& args);

  ViewContext& context_;
  const SettingsStyle& style_;
  controls::StackPanel root_, card_, rows_;
  controls::Button add_;
  controls::TextBlock marker_label_{nullptr};
  controls::ToggleSwitch markers_;
  media::SolidColorBrush dark_ink_, light_ink_;
  controls::ContentDialog dialog_{nullptr};
  std::vector<Container> catalog_;
  std::unordered_map<std::string, std::unique_ptr<Row>> realized_;
  Row* dragging_ = nullptr;
  ProfileId profile_;
  std::unordered_map<UiText, winrt::hstring> text_;
  bool syncing_ = false, dialog_open_ = false;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  controls::Button::Click_revoker add_click_;
  controls::ToggleSwitch::Toggled_revoker markers_changed_;
  controls::ContentDialog::Closed_revoker closed_;
  controls::ContentDialog::PrimaryButtonClick_revoker submitted_;
};

}  // namespace kr::win
