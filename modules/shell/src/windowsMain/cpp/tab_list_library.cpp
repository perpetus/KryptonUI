#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>

#include <algorithm>

#include "krypton/ui/design/library_spaces.generated.hpp"
#include "krypton/ui/presentation/library_spaces.hpp"
#include "tab_drag_visuals.hpp"
#include "tab_list.hpp"

namespace kr::win {

void TabList::StyleLibraryDivider(TabRow& row) {
  constexpr auto& style = design::kLibrarySpacesTokens.library_spaces;
  row.background.Height(style.divider_height);
  row.divider.Height(style.divider_stroke);
  row.divider.Margin({style.divider_inset, 0, style.divider_inset, 0});
}

void TabList::RenderLibraryRows(const ShellViewModel& parent,
                                SpaceId space,
                                std::span<const FolderRowVm> folders,
                                std::span<const TabItemVm> pinned,
                                std::span<const TabItemVm> tabs) {
  library_space_ = space;
  if (!library_rows_) {
    library_rows_ = true;
    controls::ScrollViewer::SetVerticalScrollBarVisibility(
        tabs_, controls::ScrollBarVisibility::Hidden);
    tabs_.ItemContainerTransitions(
        xaml::Media::Animation::TransitionCollection());
  }
  ShellViewModel card;
  card.layout = parent.layout;
  card.layout.tabs = TabLayout::kVertical;
  card.layout.sidebar_visible = true;
  card.layout.sidebar_icon_only = false;
  card.layout.narrow_sidebar_rail = false;
  card.layout.sidebar = context_.bounds(tabs_);
  card.changed = parent.changed;
  if (!rendered_)
    card.changed |= Dirty::kTabs;
  card.theme = parent.theme;
  card.images = parent.images;
  card.header.window_active = parent.header.window_active;
  card.gray_sleeping_tabs = parent.gray_sleeping_tabs;
  card.text = parent.text;
  card.spaces = parent.spaces;
  card.folder_rows = folders;
  card.pinned = pinned;
  card.today = tabs;
  const bool initial = !rendered_;
  if (initial || parent.changed.Has(Dirty::kText))
    SetText(card.text);
  Render(card);
  if (parent.containers &&
      (initial || parent.changed.HasAny(Dirty::kContainers | Dirty::kTheme)))
    UpdateContainerMarkers(*parent.containers,
                           initial || parent.changed.Has(Dirty::kTheme));
}

void TabList::QueueLibraryReposition() {
  if (!context_.motion.Enabled(context_.brushes.high_contrast()) ||
      IsDragging() || !library_positions_.empty())
    return;
  for (const auto& [key, row] : rows_) {
    if ((row->id || row->folder) && row->container.IsLoaded())
      library_positions_.push_back(
          {row->id, row->folder,
           row->container.TransformToVisual(tabs_).TransformPoint({0, 0}).Y});
  }
  if (library_positions_.empty())
    return;
  library_layout_ = tabs_.LayoutUpdated(
      winrt::auto_revoke,
      [this, weak = std::weak_ptr(lifetime_)](auto&&, auto&&) {
        if (weak.expired())
          return;
        library_layout_.revoke();
        if (!context_.motion.Enabled(context_.brushes.high_contrast()) ||
            IsDragging()) {
          library_positions_.clear();
          return;
        }
        for (const auto& [key, row] : rows_) {
          if ((!row->id && !row->folder) || !row->container.IsLoaded())
            continue;
          const auto from =
              std::ranges::find_if(library_positions_, [&](const auto& old) {
                return old.tab == row->id && old.folder == row->folder;
              });
          if (from == library_positions_.end())
            continue;
          const auto y =
              row->container.TransformToVisual(tabs_).TransformPoint({0, 0}).Y;
          if (y == from->y)
            continue;
          namespace hosting = xaml::Hosting;
          hosting::ElementCompositionPreview::SetIsTranslationEnabled(
              row->container, true);
          const auto visual =
              hosting::ElementCompositionPreview::GetElementVisual(
                  row->container);
          constexpr auto& style = design::kLibrarySpacesTokens.library_spaces;
          if (!library_reposition_) {
            const auto compositor = visual.Compositor();
            library_reposition_ = compositor.CreateVector3KeyFrameAnimation();
            library_reposition_.InsertExpressionKeyFrame(0, L"origin");
            library_reposition_.InsertKeyFrame(
                1, {}, Bezier(compositor, style.drag_easing));
          }
          library_reposition_.Duration(
              Ms(context_.motion.Duration(style.drag_duration)));
          library_reposition_.SetVector3Parameter(
              L"origin", {0, static_cast<float>(from->y - y), 0});
          visual.StartAnimation(L"Translation", library_reposition_);
        }
        library_positions_.clear();
      });
}

void TabList::ActivateRow(TabId id, bool split_pane) {
  if (library_rows_)
    context_.delegate.OnLibraryDismissed();
  if (split_pane)
    context_.delegate.OnSplitPaneActivated(id);
  else
    context_.delegate.OnTabActivated(id);
}

std::size_t TabList::LibraryDropIndex(Point point,
                                      std::span<const LibrarySpaceRowVm> rows,
                                      std::size_t end) {
  if (drag_slots_dirty_)
    MeasureDragSlots();
  const auto panel = tabs_.ItemsPanelRoot();
  if (!panel)
    return end;
  const auto bounds = context_.bounds(tabs_);
  const auto panel_offset =
      panel.TransformToVisual(tabs_).TransformPoint({0, 0});
  const auto y = point.y - bounds.y - panel_offset.Y;
  const DragSlot* last = nullptr;
  const auto show = [&](const DragSlot& slot, float at) {
    if (!drag_visuals_)
      drag_visuals_ = std::make_unique<TabDragVisuals>(tabs_);
    const auto box = slot.bounds.Offset(panel_offset.X, panel_offset.Y);
    drag_visuals_->ShowIndicator(box, at + panel_offset.Y, false,
                                 IndicatorColor());
  };
  for (const auto& slot : drag_slots_) {
    const auto id = TabOf(displayed_[slot.index]);
    const auto row = std::ranges::find(rows, id, &LibrarySpaceRowVm::tab);
    if (row == rows.end() || !row->movable)
      continue;
    if (y < (slot.start + slot.end) / 2) {
      show(slot, slot.start);
      return row->index;
    }
    last = &slot;
  }
  if (last)
    show(*last, last->end);
  return end;
}

Point TabList::LibraryDragPoint(
    const xaml::Input::PointerRoutedEventArgs& args) const {
  const auto local = args.GetCurrentPoint(tabs_).Position();
  return {local.X + library_drag_origin_.x, local.Y + library_drag_origin_.y};
}

void TabList::ClearLibraryInsertion() {
  if (drag_visuals_)
    drag_visuals_->HideIndicator();
}

bool TabList::ContainsLibraryTab(TabId tab) const {
  return library_rows_ && records_.contains(tab);
}

bool TabList::ContainsLibraryFolder(FolderId folder) const {
  return library_rows_ && folder_records_.contains(folder);
}

std::pair<bool, bool> TabList::LibraryScrollEdges() {
  WatchScroll();
  if (!tab_scroll_)
    return {};
  const auto offset = tab_scroll_.VerticalOffset();
  return {offset > 0, offset < tab_scroll_.ScrollableHeight()};
}

}  // namespace kr::win
