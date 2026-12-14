#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "view_context.hpp"

namespace kr {
struct ContainerCatalog;
}

namespace kr::win {

class ContainerPicker {
 public:
  explicit ContainerPicker(ViewContext& context);
  void Render(const ContainerCatalog* catalog,
              ProfileId profile,
              std::string_view confirmed,
              UiTextView text,
              bool draft);
  void Reset();
  [[nodiscard]] bool OwnsInput() const;
  [[nodiscard]] const controls::ComboBox& Root() const { return combo_; }
  [[nodiscard]] std::string_view Selected() const;
  [[nodiscard]] bool Changed() const {
    return combo_.IsEnabled() && Selected() != confirmed_;
  }

 private:
  ViewContext& context_;
  controls::ComboBox combo_;
  ProfileId profile_;
  bool opened_ = false;
  bool syncing_ = false, touched_ = false;
  std::string confirmed_;
  std::vector<std::string> ids_, names_;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  controls::ComboBox::DropDownOpened_revoker opened_event_;
  controls::ComboBox::DropDownClosed_revoker closed_event_;
  controls::ComboBox::SelectionChanged_revoker selected_event_;
};

}  // namespace kr::win
