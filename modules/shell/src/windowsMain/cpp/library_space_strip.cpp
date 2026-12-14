#include "library_space_strip.hpp"

#include "krypton/ui/design/library_spaces.generated.hpp"
#include "krypton/ui/presentation/library_spaces.hpp"

namespace kr::win {
namespace {
constexpr auto& kSpaces = design::kLibrarySpacesTokens.library_spaces;
}

LibrarySpaceStrip::LibrarySpaceStrip(ViewContext& context)
    : context_(context), rows_(context, anchors_dirty_) {
  root_.Children().Append(rows_.Root());
  for (const auto& edge : {upper_edge_, lower_edge_}) {
    edge.Height(kSpaces.scroll_line_width);
    edge.Background(edge_ink_);
    edge.IsHitTestVisible(false);
    edge.Visibility(xaml::Visibility::Collapsed);
    root_.Children().Append(edge);
  }
  upper_edge_.VerticalAlignment(xaml::VerticalAlignment::Top);
  lower_edge_.VerticalAlignment(xaml::VerticalAlignment::Bottom);
  rows_.library_scrolled = [this] { RefreshScrollEdges(); };
  resized_ = root_.SizeChanged(
      winrt::auto_revoke, [this](auto&&, auto&&) { RefreshScrollEdges(); });
}

void LibrarySpaceStrip::Render(std::span<const LibrarySpaceRowVm> rows,
                               const LibrarySpaceVm& space,
                               const ShellViewModel& vm) {
  tab_count_ = space.tab_count;
  folders_.clear();
  pinned_.clear();
  regular_.clear();
  drop_rows_.clear();
  std::size_t hidden_depth = kMaxFolderDepth + 1;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    const auto& row = rows[i];
    if (row.depth > hidden_depth)
      continue;
    hidden_depth = kMaxFolderDepth + 1;
    if (row.folder) {
      if (const auto folder = context_.delegate.OnFolderRequested(row.folder)) {
        folders_.push_back({.folder = row.folder, .depth = row.depth});
        if (folder->collapsed)
          hidden_depth = row.depth;
      }
      continue;
    }
    auto tab = context_.delegate.OnTabRequested(row.tab);
    if (!tab)
      continue;
    // A split draws one row keyed by its representative.
    if (const auto split = context_.delegate.OnSplitRowRequested(row.tab);
        split && split->representative != row.tab)
      continue;
    drop_rows_.push_back(
        {.tab = row.tab, .index = row.index, .movable = row.movable});
    tab->active = false;
    if (row.parent)
      folders_.push_back({.tab = row.tab, .depth = row.depth});
    else if (i < space.pinned_row_count)
      pinned_.push_back(*tab);
    else
      regular_.push_back(*tab);
  }
  rows_.RenderLibraryRows(vm, space.id, folders_, pinned_, regular_);
  auto ink = context_.brushes.text.Color();
  if (!context_.brushes.high_contrast())
    ink.A = static_cast<std::uint8_t>(kSpaces.scroll_line_opacity * 255);
  if (edge_ink_.Color() != ink)
    edge_ink_.Color(ink);
  RefreshScrollEdges();
}

void LibrarySpaceStrip::RefreshScrollEdges() {
  const auto [up, down] = rows_.LibraryScrollEdges();
  const auto show = [](const controls::Border& edge, bool visible) {
    const auto state =
        visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
    if (edge.Visibility() != state)
      edge.Visibility(state);
  };
  show(upper_edge_, up);
  show(lower_edge_, down);
}

std::size_t LibrarySpaceStrip::DropIndex(Point point) {
  return rows_.LibraryDropIndex(point, drop_rows_, tab_count_);
}

bool LibrarySpaceStrip::HandleEscape() {
  if (rows_.IsDragging()) {
    rows_.CancelDrag();
    return true;
  }
  if (rows_.TabRenameOwnsInput()) {
    rows_.CloseTabRenameEditor(false);
    return true;
  }
  return false;
}

void LibrarySpaceStrip::Close() {
  rows_.CancelDrag();
  rows_.ResetPointerState();
  rows_.CloseTabRenameEditor(false);
  rows_.DismissHover();
  if (const auto menu = rows_.OpenFolderMenu(); menu && menu.IsOpen())
    menu.Hide();
}

}  // namespace kr::win
