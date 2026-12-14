#pragma once

#include <memory>

#include "xaml_factory.hpp"

namespace kr::win {
struct ViewContext;

class LibraryConfirmationDialog {
 public:
  LibraryConfirmationDialog(ViewContext& context,
                            const xaml::FrameworkElement& owner);
  void Render(const LibraryConfirmation* request,
              bool archive,
              UiTextView text);
  void Close();
  [[nodiscard]] bool HandleEscape();

 private:
  ViewContext& context_;
  xaml::FrameworkElement owner_;
  controls::ContentDialog dialog_{nullptr};
  controls::TextBlock detail_{nullptr};
  std::uint64_t serial_ = 0;
  bool open_ = false;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  controls::ContentDialog::Closed_revoker closed_;
};
}  // namespace kr::win
