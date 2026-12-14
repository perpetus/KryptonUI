#pragma once

#include <span>
#include <vector>

#include "tab_list.hpp"

namespace kr::win {

// The card uses the same virtualized rows, editors and pointer drag as the
// sidebar.
class LibrarySpaceStrip {
 public:
  explicit LibrarySpaceStrip(ViewContext& context);
  [[nodiscard]] const controls::Grid& Root() const { return root_; }
  void Render(std::span<const LibrarySpaceRowVm> rows,
              const LibrarySpaceVm& space,
              const ShellViewModel& vm);
  [[nodiscard]] std::size_t DropIndex(Point point);
  [[nodiscard]] bool HandleEscape();
  void Close();
  TabList& Rows() noexcept { return rows_; }

 private:
  void RefreshScrollEdges();
  ViewContext& context_;
  controls::Grid root_;
  controls::Border upper_edge_, lower_edge_;
  media::SolidColorBrush edge_ink_;
  xaml::FrameworkElement::SizeChanged_revoker resized_;
  bool anchors_dirty_ = false;
  TabList rows_;
  std::size_t tab_count_ = 0;
  std::vector<LibrarySpaceRowVm> drop_rows_;
  std::vector<FolderRowVm> folders_;
  std::vector<TabItemVm> pinned_, regular_;
};

}  // namespace kr::win
