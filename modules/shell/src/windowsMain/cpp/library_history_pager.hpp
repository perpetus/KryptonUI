#pragma once

#include <memory>
#include <optional>

#include "xaml_factory.hpp"

namespace kr::win {
class LibraryHistoryPager {
 public:
  LibraryHistoryPager(ShellViewDelegate& delegate,
                      const controls::ListViewBase& list);
  void Render(const LibraryHistoryState* state);

 private:
  void Attach();
  void Request();
  ShellViewDelegate& delegate_;
  controls::ListViewBase list_;
  controls::ScrollViewer scroll_{nullptr};
  std::optional<std::uint64_t> generation_;
  bool check_pending_ = false;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  xaml::FrameworkElement::Loaded_revoker loaded_;
  controls::ScrollViewer::ViewChanged_revoker scrolled_;
};
}  // namespace kr::win
