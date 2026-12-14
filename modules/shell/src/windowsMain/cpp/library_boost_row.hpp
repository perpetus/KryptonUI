#pragma once

#include <memory>

#include "xaml_factory.hpp"

namespace kr::win {
struct ViewContext;

class LibraryBoostRow {
 public:
  LibraryBoostRow(ViewContext& context,
                  Task remove,
                  std::move_only_function<void(bool)> toggle);
  [[nodiscard]] const controls::StackPanel& Actions() const noexcept {
    return actions_;
  }
  [[nodiscard]] const controls::Border& Icon() const noexcept { return icon_; }
  void Render(const xaml::Media::ImageSource& image,
              bool enabled,
              bool visible,
              bool editable,
              UiTextView text);

 private:
  controls::Border icon_;
  controls::Image image_;
  controls::StackPanel actions_;
  controls::ToggleSwitch enabled_;
  std::unique_ptr<NativeButton> remove_;
  controls::ToggleSwitch::Toggled_revoker toggled_;
  bool syncing_ = false;
};
}  // namespace kr::win
