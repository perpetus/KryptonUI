#include <windows.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

#include "krypton/ui/platform/platform.hpp"
#include "krypton/ui/presentation/folder_layout.hpp"
#include "tab_list.hpp"

// Sidebar rows show a drop line between them, folders take drops over their
// middle, Essentials open a gap, and the section a tab lands in pins, unpins,
// adds or removes it as an Essential (commonMain's TabDropFlags). The list
// captures the pointer itself. It requests no focus, opens no popup and adds no
// timer; releasing the button or losing capture ends the drag through the
// shell's usual focus hand-back.

namespace kr::win {
namespace {
constexpr const auto& kDrag = kTokens.tab_drag;
using winrt::Microsoft::UI::Input::PointerDeviceType;
using winrt::Microsoft::UI::Input::PointerUpdateKind;

[[nodiscard]] Point ToPoint(winrt::Windows::Foundation::Point point) noexcept {
  return {point.X, point.Y};
}

bool PastDragThreshold(const xaml::FrameworkElement& surface,
                       Point origin,
                       Point position) {
  const auto root = surface.XamlRoot();
  const auto scale = root ? root.RasterizationScale() : 1.0;
  return std::abs(position.x - origin.x) * scale >=
             GetSystemMetrics(SM_CXDRAG) ||
         std::abs(position.y - origin.y) * scale >= GetSystemMetrics(SM_CYDRAG);
}

[[nodiscard]] FolderId FolderOf(const IInspectable& item) {
  const auto value = item.try_as<foundation::IPropertyValue>();
  return value && value.Type() == foundation::PropertyType::Int64
             ? FolderId{std::bit_cast<std::uint64_t>(value.GetInt64())}
             : FolderId{};
}

[[nodiscard]] Color ColorOf(const media::SolidColorBrush& brush) {
  const auto color = brush.Color();
  return Color::FromArgb(color.A, color.R, color.G, color.B);
}

[[nodiscard]] Point OriginIn(const xaml::UIElement& element,
                             const xaml::UIElement& target) {
  return ToPoint(element.TransformToVisual(target).TransformPoint({0, 0}));
}
}  // namespace

void TabList::InstallDrag() {
  using Handler = void (TabList::*)(const xaml::Input::PointerRoutedEventArgs&);
  const auto guarded = [this](Handler handler) {
    return xaml::Input::PointerEventHandler(
        [this, handler](const IInspectable&,
                        const xaml::Input::PointerRoutedEventArgs& args) {
          try {
            (this->*handler)(args);
          } catch (...) {
            platform::WriteDefaultLog(LogLevel::kError, "Tab drag failed");
            CancelDrag();
          }
        });
  };
  // Rows and Essentials handle their own presses (activation, close, menus).
  // The list observes those events too, without changing them, until the
  // pointer passes the system drag threshold.
  drag_pressed_ = guarded(&TabList::OnDragPressed);
  drag_moved_ = guarded(&TabList::OnDragMoved);
  drag_released_ = guarded(&TabList::OnDragReleased);
  drag_lost_ = xaml::Input::PointerEventHandler(
      [this](const IInspectable&,
             const xaml::Input::PointerRoutedEventArgs& args) {
        // A pressed row's own capture ends when the list takes the pointer.
        // Only the list's loss ends a drag.
        try {
          if (drag_.phase == DragPhase::kDragging &&
              args.Pointer().PointerId() == drag_.pointer &&
              args.OriginalSource() == tabs_)
            CancelDrag();
        } catch (...) {
          CancelDrag();
        }
      });
  tabs_.AddHandler(xaml::UIElement::PointerPressedEvent(),
                   winrt::box_value(drag_pressed_), true);
  tabs_.AddHandler(xaml::UIElement::PointerMovedEvent(),
                   winrt::box_value(drag_moved_), true);
  tabs_.AddHandler(xaml::UIElement::PointerReleasedEvent(),
                   winrt::box_value(drag_released_), true);
  tabs_.AddHandler(xaml::UIElement::PointerCaptureLostEvent(),
                   winrt::box_value(drag_lost_), true);
  tabs_.AddHandler(xaml::UIElement::PointerCanceledEvent(),
                   winrt::box_value(drag_lost_), true);
}

void TabList::RemoveDrag() noexcept {
  if (!drag_pressed_)
    return;
  try {
    tabs_.RemoveHandler(xaml::UIElement::PointerPressedEvent(),
                        winrt::box_value(drag_pressed_));
    tabs_.RemoveHandler(xaml::UIElement::PointerMovedEvent(),
                        winrt::box_value(drag_moved_));
    tabs_.RemoveHandler(xaml::UIElement::PointerReleasedEvent(),
                        winrt::box_value(drag_released_));
    tabs_.RemoveHandler(xaml::UIElement::PointerCaptureLostEvent(),
                        winrt::box_value(drag_lost_));
    tabs_.RemoveHandler(xaml::UIElement::PointerCanceledEvent(),
                        winrt::box_value(drag_lost_));
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kWarning,
                              "Tab drag handlers could not detach");
  }
}

void TabList::OnDragPressed(const xaml::Input::PointerRoutedEventArgs& args) {
  if (drag_.phase == DragPhase::kDragging)
    return;
  drag_ = {};
  const auto pointer = args.Pointer();
  const auto device = pointer.PointerDeviceType();
  if (device != PointerDeviceType::Mouse && device != PointerDeviceType::Pen &&
      device != PointerDeviceType::Touchpad)
    return;
  const auto point = args.GetCurrentPoint(tabs_);
  const auto buttons = point.Properties();
  if (buttons.PointerUpdateKind() != PointerUpdateKind::LeftButtonPressed ||
      buttons.IsRightButtonPressed() || buttons.IsMiddleButtonPressed())
    return;
  // An Essential, or a row's own surface. Buttons inside rows (close, mute,
  // Clear, New tab) keep their clicks.
  controls::Primitives::ButtonBase pressed_button{nullptr};
  for (auto element = args.OriginalSource().try_as<xaml::DependencyObject>();
       element && element != tabs_;
       element = media::VisualTreeHelper::GetParent(element)) {
    if (const auto essential = favorites_.TileOf(element)) {
      if (horizontal_ || pressed_button)
        return;
      drag_.source = DragSource::kEssential;
      drag_.tab = essential;
      drag_.element = favorites_.TileElement(essential);
      break;
    }
    if (element.try_as<controls::TextBox>())
      return;
    if (const auto button = element.try_as<controls::Primitives::ButtonBase>())
      pressed_button = button;
    if (const auto container = element.try_as<controls::ListViewItem>()) {
      const auto found = rows_.find(winrt::get_abi(container));
      if (found == rows_.end())
        return;
      auto& row = *found->second;
      if (pressed_button) {
        if (!row.split || !row.split->count)
          return;
        const auto pane =
            std::ranges::find_if(row.split->panes, [&](const auto& candidate) {
              return candidate && candidate->select == pressed_button;
            });
        if (pane == row.split->panes.end())
          return;
        drag_.pane = (*pane)->id;
        drag_.element = (*pane)->root;
      }
      if (row.id) {
        drag_.source = DragSource::kTab;
        drag_.tab = row.id;
      } else if (row.folder && !horizontal_) {
        drag_.source = DragSource::kFolder;
        drag_.folder = row.folder;
      } else {
        return;
      }
      drag_.row = &row;
      if (!drag_.element)
        drag_.element = row.background;
      break;
    }
  }
  if (!drag_.element) {
    drag_ = {};
    return;
  }
  drag_.pointer = pointer.PointerId();
  drag_.origin = ToPoint(point.Position());
  drag_.phase = DragPhase::kPressed;
}

void TabList::OnDragMoved(const xaml::Input::PointerRoutedEventArgs& args) {
  const auto pointer = args.Pointer().PointerId();
  const bool tracking_rename =
      rename_press_.tab && rename_press_.pointer == pointer &&
      rename_press_.phase != RenamePressPhase::kReleased;
  const bool tracking_drag =
      drag_.phase != DragPhase::kIdle && drag_.pointer == pointer;
  if (!tracking_rename && !tracking_drag)
    return;
  const auto point = args.GetCurrentPoint(tabs_);
  const auto position = ToPoint(point.Position());
  const bool left_pressed = point.Properties().IsLeftButtonPressed();
  if (tracking_rename &&
      (!left_pressed ||
       PastDragThreshold(tabs_, rename_press_.origin, position)))
    CancelRenameGesture();
  if (!tracking_drag)
    return;
  if (!left_pressed) {
    // The release went elsewhere.
    CancelDrag();
    return;
  }
  if (drag_.phase == DragPhase::kPressed) {
    if (!PastDragThreshold(tabs_, drag_.origin, position))
      return;
    if (!BeginDrag(args)) {
      drag_ = {};
      return;
    }
  }
  UpdateDrag(args);
  args.Handled(true);
}

void TabList::OnDragReleased(const xaml::Input::PointerRoutedEventArgs& args) {
  if (rename_press_.tab &&
      rename_press_.pointer == args.Pointer().PointerId()) {
    const auto point = args.GetCurrentPoint(tabs_);
    if (point.Properties().PointerUpdateKind() ==
        PointerUpdateKind::LeftButtonReleased) {
      const auto row = records_.find(rename_press_.tab);
      if (row == records_.end() || !row->second.row ||
          row->second.row->id != rename_press_.tab ||
          !context_.pointer_over(row->second.row->hit_target) ||
          PastDragThreshold(tabs_, rename_press_.origin,
                            ToPoint(point.Position()))) {
        CancelRenameGesture();
      } else {
        const bool armed = rename_press_.phase == RenamePressPhase::kArmed;
        rename_press_.phase = RenamePressPhase::kReleased;
        context_.tab_rename_trace(ShellView::TabRenameTrace::kReleased);
        if (armed) {
          const auto press = std::exchange(rename_press_, {});
          context_.delegate.OnTabRenameRequested(press.tab);
        }
      }
    }
  }
  if (drag_.phase == DragPhase::kIdle ||
      args.Pointer().PointerId() != drag_.pointer)
    return;
  if (drag_.phase == DragPhase::kPressed) {
    // An ordinary click; the row or Essential handles it.
    drag_ = {};
    return;
  }
  if (args.GetCurrentPoint(tabs_).Properties().PointerUpdateKind() !=
      PointerUpdateKind::LeftButtonReleased)
    return;
  args.Handled(true);
  const auto drag = drag_;
  const auto point =
      library_drop && drag.tab ? LibraryDragPoint(args) : Point{};
  if (library_drop && drag.tab && library_drop(drag.tab, point, false)) {
    EndDrag(false);
    (void)library_drop(drag.tab, point, true);
    return;
  }
  const auto target = DragTarget(args);
  // Read the drop from the state shown, then end the drag before the host
  // answers.
  std::pair<TabId, TabId> neighbours;
  auto section = TabDropSection::kKeep;
  std::optional<FolderCommand> folder_command;
  if (target.kind == DropTarget::Kind::kEssentials) {
    neighbours = favorites_.Neighbours(target.slot);
    section = TabDropSection::kEssentials;
  } else if (target.kind == DropTarget::Kind::kList) {
    if (drag.source == DragSource::kFolder) {
      folder_command =
          FolderCommand{.kind = FolderCommandKind::kMove,
                        .folder = drag.folder,
                        .parent = target.folder,
                        .index = FolderOrderAt(target.position, target.folder)};
    } else {
      neighbours = NeighboursAt(target.position);
      section = SectionAt(target.position);
    }
  } else if (target.kind == DropTarget::Kind::kFolder) {
    folder_command = drag.source == DragSource::kFolder
                         ? FolderCommand{.kind = FolderCommandKind::kMove,
                                         .folder = drag.folder,
                                         .parent = target.folder}
                         : FolderCommand{.kind = FolderCommandKind::kMoveTab,
                                         .folder = target.folder,
                                         .tab = drag.tab};
  }
  EndDrag(target.kind == DropTarget::Kind::kEssentials &&
          drag.target.kind == DropTarget::Kind::kEssentials &&
          target.slot == drag.target.slot);
  const auto tab = drag.pane ? drag.pane : drag.tab;
  if (target.kind == DropTarget::Kind::kSplit) {
    context_.delegate.OnTabDroppedToSplit(tab, target.pane);
    return;
  }
  const bool move_tab = target.kind == DropTarget::Kind::kEssentials ||
                        target.kind == DropTarget::Kind::kList;
  if (drag.pane && (move_tab || folder_command) &&
      !context_.delegate.DetachSplitPaneForDrop(drag.pane))
    return;
  if (folder_command) {
    if (drag.pane)
      folder_command->tab = drag.pane;
    (void)context_.delegate.OnFolderCommand(*folder_command);
  } else if (move_tab) {
    context_.delegate.OnTabDropped(tab, neighbours.first, neighbours.second,
                                   section, library_space_);
  }
}

bool TabList::BeginDrag(const xaml::Input::PointerRoutedEventArgs& args) {
  // A render can re-bind the pressed row to another item before the drag.
  if (drag_.source == DragSource::kTab &&
      (!drag_.row || drag_.row->id != drag_.tab))
    return false;
  if (drag_.source == DragSource::kFolder &&
      (!drag_.row || drag_.row->folder != drag_.folder))
    return false;
  if (drag_.source == DragSource::kEssential &&
      !favorites_.TileElement(drag_.tab))
    return false;
  const auto pointer = args.Pointer();
  // The pressed row or Essential holds the pointer for its click. Taking it
  // ends that press without a click.
  if (drag_.pane) {
    const auto& panes = drag_.row->split->panes;
    const auto pane =
        std::ranges::find_if(panes, [this](const auto& candidate) {
          return candidate && candidate->id == drag_.pane;
        });
    if (pane == panes.end())
      return false;
    (*pane)->select.ReleasePointerCapture(pointer);
  } else if (drag_.row) {
    drag_.row->container.ReleasePointerCapture(pointer);
  } else {
    drag_.element.ReleasePointerCapture(pointer);
  }
  if (!tabs_.CapturePointer(pointer))
    return false;
  drag_.phase = DragPhase::kDragging;
  CancelRenameGesture();
  drag_slots_dirty_ = true;
  WatchScroll();
  // Hover cards close after this input event rather than inside its routing:
  // closing native popups can restore focus.
  tabs_.DispatcherQueue().TryEnqueue(
      [this, weak = std::weak_ptr<int>(lifetime_)] {
        if (!weak.expired())
          DismissHover();
      });
  if (drag_.source != DragSource::kFolder)
    favorites_.BeginDrag(
        drag_.source == DragSource::kEssential ? drag_.tab : TabId{},
        drag_.source == DragSource::kTab && !horizontal_);
  if (library_drop)
    library_drag_origin_ = context_.bounds(tabs_);
  if (!drag_visuals_)
    drag_visuals_ = std::make_unique<TabDragVisuals>(tabs_);
  TabDragVisuals::Row row;
  TabDragVisuals::Tile tile{.icon_size = kTokens.spacing.icon_size,
                            .fill = ColorOf(context_.brushes.favorite),
                            .radius = kTokens.radius.favorite};
  Point tile_grab{-kDrag.tile_cursor_offset, -kDrag.tile_cursor_offset};
  const auto at = OriginIn(drag_.element, tabs_);
  const Point grab{drag_.origin.x - at.x, drag_.origin.y - at.y};
  if (drag_.source == DragSource::kEssential) {
    tile.icon = favorites_.IconOf(drag_.tab);
    tile.width = static_cast<float>(drag_.element.ActualWidth());
    tile.height = static_cast<float>(drag_.element.ActualHeight());
    tile_grab = grab;
  } else {
    auto& source = *drag_.row;
    row = {.element = drag_.element,
           .width = static_cast<float>(drag_.element.ActualWidth()),
           .height = static_cast<float>(drag_.element.ActualHeight()),
           .grab = grab,
           .fill = ColorOf(context_.brushes.active),
           .radius = kTokens.radius.tab};
    if (drag_.source == DragSource::kTab)
      tile.icon = source.image.Source() ? xaml::UIElement(source.image)
                                        : xaml::UIElement(source.glyph);
  }
  drag_visuals_->Begin(row, tile, tile_grab,
                       ToPoint(args.GetCurrentPoint(tabs_).Position()));
  return true;
}

void TabList::UpdateDrag(const xaml::Input::PointerRoutedEventArgs& args) {
  const auto pointer = ToPoint(args.GetCurrentPoint(tabs_).Position());
  drag_visuals_->Move(pointer);
  if (drag_.row &&
      (drag_.source == DragSource::kTab ? drag_.row->id != drag_.tab
                                        : drag_.row->folder != drag_.folder)) {
    // Scrolling recycled the dragged row for another item.
    drag_.row = nullptr;
    drag_visuals_->DetachRow();
  }
  ScrollForDrag(pointer);
  if (library_drop && drag_.tab &&
      library_drop(drag_.tab, LibraryDragPoint(args), false)) {
    ShowDropTarget({}, false);
    return;
  }
  const bool refresh = drag_slots_dirty_;
  const auto previous = drag_.target.kind;
  const auto target = DragTarget(args);
  ShowDropTarget(target, refresh);
  if (target.kind != previous)
    SetDragCursor(target.kind);
}

void TabList::SetDragCursor(DropTarget::Kind kind) {
  using winrt::Microsoft::UI::Input::InputSystemCursor;
  using winrt::Microsoft::UI::Input::InputSystemCursorShape;
  // The list holds the drag's pointer capture, so WinUI takes the cursor from
  // it for the whole drag and keeps it across its own cursor updates.
  const auto protected_cursor = tabs_.as<xaml::IUIElementProtected>();
  if (kind == DropTarget::Kind::kSplit) {
    if (!split_cursor_)
      split_cursor_ = InputSystemCursor::Create(InputSystemCursorShape::Cross);
    protected_cursor.ProtectedCursor(split_cursor_);
  } else if (kind == DropTarget::Kind::kSplitBlocked) {
    if (!blocked_cursor_)
      blocked_cursor_ =
          InputSystemCursor::Create(InputSystemCursorShape::UniversalNo);
    protected_cursor.ProtectedCursor(blocked_cursor_);
  } else if (protected_cursor.ProtectedCursor()) {
    protected_cursor.ProtectedCursor(nullptr);
  }
}

TabList::DropTarget TabList::DragTarget(
    const xaml::Input::PointerRoutedEventArgs& args) {
  const auto pointer = ToPoint(args.GetCurrentPoint(tabs_).Position());
  DropTarget target;
  if (pointer.x >= 0 && pointer.y >= 0 && pointer.x < tabs_.ActualWidth() &&
      pointer.y < tabs_.ActualHeight()) {
    if (favorites_.Dragging())
      if (const auto slot = favorites_.SlotAt(
              ToPoint(args.GetCurrentPoint(favorites_.Root()).Position())))
        target = {.kind = DropTarget::Kind::kEssentials, .slot = *slot};
    if (target.kind == DropTarget::Kind::kNone)
      if (const auto panel = tabs_.ItemsPanelRoot())
        target = ListTarget(ToPoint(args.GetCurrentPoint(panel).Position()));
  }
  return target;
}

void TabList::WatchScroll() {
  if (tab_scroll_)
    return;
  tab_scroll_ = FindScrollViewer(tabs_);
  if (tab_scroll_)
    tab_scrolled_ =
        tab_scroll_.ViewChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
          DismissHover();
          anchors_dirty_ = true;
          drag_slots_dirty_ = true;
          if (library_scrolled)
            library_scrolled();
        });
}

void TabList::ScrollForDrag(Point pointer) {
  // The horizontal strip fits its tabs and does not scroll.
  if (horizontal_ || !tab_scroll_)
    return;
  const float edge = kTokens.spacing.tab_height;
  const auto height = static_cast<float>(tabs_.ActualHeight());
  float delta = 0;
  if (pointer.y < edge)
    delta = -kDrag.edge_scroll;
  else if (pointer.y > height - edge)
    delta = kDrag.edge_scroll;
  if (delta == 0)
    return;
  const auto offset = std::clamp(tab_scroll_.VerticalOffset() + delta, 0.0,
                                 tab_scroll_.ScrollableHeight());
  if (offset != tab_scroll_.VerticalOffset())
    (void)tab_scroll_.ChangeView(
        nullptr, foundation::IReference<double>(offset), nullptr, true);
}

void TabList::MeasureDragSlots() {
  drag_slots_.clear();
  drag_slots_dirty_ = false;
  const auto panel = tabs_.ItemsPanelRoot();
  if (!panel)
    return;
  const auto append_slot = [&](const controls::ListViewItem& container,
                               const TabRow* row = nullptr) {
    const auto index = tabs_.IndexFromContainer(container);
    if (index < 0 || static_cast<std::size_t>(index) >= displayed_.size() ||
        container.Visibility() != xaml::Visibility::Visible)
      return;
    try {
      const auto origin = OriginIn(container, panel);
      const Rect bounds{origin.x, origin.y,
                        static_cast<float>(container.ActualWidth()),
                        static_cast<float>(container.ActualHeight())};
      DragSlot slot{.index = static_cast<std::size_t>(index),
                    .start = horizontal_ ? bounds.x : bounds.y,
                    .end = horizontal_ ? bounds.right() : bounds.bottom(),
                    .bounds = bounds};
      if (row && row->split && row->split->count) {
        for (std::size_t i = 0; i < row->split->count; ++i) {
          const auto& pane = *row->split->panes[i];
          const auto at = OriginIn(pane.root, panel);
          slot.panes[i] = {
              pane.id,
              {at.x, at.y, static_cast<float>(pane.root.ActualWidth()),
               static_cast<float>(pane.root.ActualHeight())}};
        }
      }
      drag_slots_.push_back(slot);
    } catch (const winrt::hresult_error&) {
      // A container leaving the tree mid-drag has no position to offer.
    }
  };
  for (const auto& [key, row] : rows_)
    append_slot(row->container, row.get());
  if (!horizontal_ && new_tab_item_)
    append_slot(new_tab_item_);
  std::ranges::sort(drag_slots_, {}, &DragSlot::index);
  // Adjacent rows share the gap between them, so every point between two
  // rows belongs to one of them.
  for (std::size_t i = 1; i < drag_slots_.size(); ++i) {
    auto& previous = drag_slots_[i - 1];
    auto& current = drag_slots_[i];
    if (current.index != previous.index + 1)
      continue;
    const float middle = (previous.end + current.start) / 2;
    previous.end = middle;
    current.start = middle;
  }
}

TabList::DropTarget TabList::ListTarget(Point point) {
  if (drag_slots_dirty_)
    MeasureDragSlots();
  if (drag_slots_.empty())
    return {};
  const float at = horizontal_ ? point.x : point.y;
  const DragSlot* hit = nullptr;
  for (const auto& slot : drag_slots_)
    if (at < slot.end) {
      hit = &slot;
      break;
    }
  float fraction = 1;
  if (!hit)
    hit = &drag_slots_.back();
  else
    fraction = std::clamp(
        (at - hit->start) / std::max(1.0f, hit->end - hit->start), 0.0f, 1.0f);
  const auto before = hit->index;
  const auto after = hit->index + 1;
  auto position = fraction < kDrag.move_threshold ? before : after;
  if (drag_.source == DragSource::kFolder) {
    const auto end = DisplayedIndex(pinned_header_).or_else([this] {
      return DisplayedIndex(today_header_);
    });
    if (horizontal_ || icon_only_ || !end || position > *end)
      return {};

    const auto item = displayed_[hit->index];
    FolderId parent;
    std::size_t depth = 0;
    const auto leading =
        tabs_.FlowDirection() == xaml::FlowDirection::RightToLeft
            ? hit->bounds.right() - point.x
            : point.x - hit->bounds.x;
    if (const auto folder = FolderOf(item)) {
      const auto value = context_.delegate.OnFolderRequested(folder);
      if (!value)
        return {};
      const auto record = folder_records_.find(folder);
      if (record == folder_records_.end())
        return {};
      depth = record->second.depth;
      parent = value->parent;
      if (leading >= FolderRowInset(depth) &&
          fraction >= kDrag.folder_threshold &&
          fraction <= 1 - kDrag.folder_threshold && AcceptsFolderDrop(folder))
        return {.kind = DropTarget::Kind::kFolder, .folder = folder};
      if (position == after && !value->collapsed) {
        // The visual gap before the first child can also mean "after this
        // folder". Use the pointer's indent to select the sibling level.
        if (leading >= FolderRowInset(depth + 1) && AcceptsFolderDrop(folder))
          return {.kind = DropTarget::Kind::kList,
                  .position = after,
                  .folder = folder,
                  .depth = depth + 1};
      }
    } else if (const auto tab = TabOf(item)) {
      if (const auto value = context_.delegate.OnTabRequested(tab))
        parent = value->folder;
      if (const auto record = records_.find(tab); record != records_.end())
        depth = record->second.depth;
    }
    const auto container = [&](const IInspectable& item) {
      if (const auto tab = TabOf(item)) {
        if (const auto value = context_.delegate.OnTabRequested(tab))
          return value->folder;
      }
      if (const auto folder = FolderOf(item)) {
        if (const auto value = context_.delegate.OnFolderRequested(folder))
          return value->parent;
      }
      return FolderId{};
    };
    const auto after_subtree = [&](std::size_t i, FolderId folder) {
      for (; i < *end; ++i) {
        auto id = container(displayed_[i]);
        for (std::size_t level = 0;
             id && id != folder && level < kMaxFolderDepth; ++level) {
          const auto value = context_.delegate.OnFolderRequested(id);
          id = value ? value->parent : FolderId{};
        }
        if (id != folder)
          break;
      }
      return i;
    };
    const bool insert_before = position == before;
    if (!insert_before) {
      if (const auto folder = FolderOf(item))
        position = after_subtree(position, folder);
    }
    while (parent &&
           (leading < FolderRowInset(depth) || !AcceptsFolderDrop(parent))) {
      const auto ancestor = context_.delegate.OnFolderRequested(parent);
      const auto record = folder_records_.find(parent);
      if (!ancestor || record == folder_records_.end())
        return {};
      if (insert_before)
        position = DisplayedIndex(record->second.item).value_or(position);
      else
        position = after_subtree(position, parent);
      parent = ancestor->parent;
      if (depth)
        --depth;
    }
    return {.kind = DropTarget::Kind::kList,
            .position = position,
            .folder = parent,
            .depth = depth};
  }
  const auto in = [point](Rect bounds) {
    return point.x >= bounds.x && point.x < bounds.right() &&
           point.y >= bounds.y && point.y < bounds.bottom();
  };
  const float band_inset = (1 - kDrag.split_band_fraction) / 2;
  if (const auto tab = TabOf(displayed_[hit->index]); tab && in(hit->bounds)) {
    auto target = tab;
    auto bounds = hit->bounds;
    if (hit->panes.front().id) {
      target = {};
      for (const auto& pane : hit->panes) {
        if (pane.id && in(pane.bounds)) {
          target = pane.id;
          bounds = pane.bounds;
          break;
        }
      }
    }
    auto middle = bounds;
    if (horizontal_) {
      middle.x += middle.width * band_inset;
      middle.width *= kDrag.split_band_fraction;
    } else {
      middle.y += middle.height * band_inset;
      middle.height *= kDrag.split_band_fraction;
    }
    if (target && in(middle)) {
      switch (context_.delegate.SplitDropAt(drag_.pane ? drag_.pane : drag_.tab,
                                            target)) {
        case SplitDrop::kAvailable:
          return {.kind = DropTarget::Kind::kSplit,
                  .pane = target,
                  .split_bounds = bounds};
        case SplitDrop::kBlocked:
          return {.kind = DropTarget::Kind::kSplitBlocked, .pane = target};
        case SplitDrop::kReorder:
          break;
      }
    }
  }
  if (const auto folder = FolderOf(displayed_[hit->index])) {
    // A folder takes the drop except near its edges. Below an open folder
    // are its own rows, so only a closed one has an edge after it.
    const auto value = context_.delegate.OnFolderRequested(folder);
    const bool collapsed = value && value->collapsed;
    if (fraction < kDrag.folder_threshold)
      position = before;
    else if (collapsed && fraction > 1 - kDrag.folder_threshold)
      position = after;
    else if (AcceptsFolderDrop(folder))
      return {.kind = DropTarget::Kind::kFolder, .folder = folder};
  }
  return {.kind = DropTarget::Kind::kList, .position = position};
}

bool TabList::AcceptsFolderDrop(FolderId target) const {
  if (drag_.source != DragSource::kFolder)
    return true;
  // A folder cannot enter itself or one of its subfolders.
  auto id = target;
  for (std::size_t depth = 0; id && depth <= folder_records_.size(); ++depth) {
    if (id == drag_.folder)
      return false;
    const auto folder = context_.delegate.OnFolderRequested(id);
    if (!folder)
      break;
    id = folder->parent;
  }
  return true;
}

void TabList::ShowDropTarget(const DropTarget& target, bool refresh) {
  if (target == drag_.target && !refresh)
    return;
  drag_.target = target;
  favorites_.ShowGap(target.kind == DropTarget::Kind::kEssentials
                         ? std::optional<std::size_t>(target.slot)
                         : std::nullopt);
  HighlightFolder(target.kind == DropTarget::Kind::kFolder ? target.folder
                                                           : FolderId{});
  ShowDragTile(target.kind == DropTarget::Kind::kEssentials ||
               drag_.source == DragSource::kEssential);
  const auto panel = tabs_.ItemsPanelRoot();
  drag_visuals_->HideIndicator();
  if (target.kind != DropTarget::Kind::kList || !panel) {
    if (target.kind == DropTarget::Kind::kSplit && panel) {
      const auto offset = OriginIn(panel, tabs_);
      drag_visuals_->ShowSplitOutline(
          target.split_bounds.Offset(offset.x, offset.y), IndicatorColor());
    }
    return;
  }
  // The line sits in the gap before displayed_[position].
  const DragSlot* previous = nullptr;
  const DragSlot* next = nullptr;
  for (const auto& slot : drag_slots_) {
    if (slot.index + 1 == target.position)
      previous = &slot;
    if (slot.index == target.position)
      next = &slot;
  }
  if (!previous && !next) {
    drag_visuals_->HideIndicator();
    return;
  }
  const float pad =
      horizontal_ ? kTokens.spacing.tab_inset : kTokens.spacing.tab_gap;
  const float at = previous && next ? previous->end
                   : previous       ? previous->end + pad
                                    : next->start - pad;
  const auto offset = OriginIn(panel, tabs_);
  const auto& reference = previous ? *previous : *next;
  auto bounds = reference.bounds.Offset(offset.x, offset.y);
  if (drag_.source == DragSource::kFolder && target.depth) {
    const auto inset = std::min(bounds.width, FolderRowInset(target.depth));
    if (tabs_.FlowDirection() != xaml::FlowDirection::RightToLeft)
      bounds.x += inset;
    bounds.width -= inset;
  }
  drag_visuals_->ShowIndicator(bounds, at + (horizontal_ ? offset.x : offset.y),
                               horizontal_, IndicatorColor());
}

Color TabList::IndicatorColor() const {
  if (context_.brushes.high_contrast())
    return ColorOf(context_.brushes.text);
  // Mix the primary colour half and half with near-black or near-white.
  return Mix(
      folder_theme_.accent,
      Color{folder_theme_.dark ? kDrag.indicator_dark : kDrag.indicator_light},
      kDrag.indicator_mix);
}

void TabList::HighlightFolder(FolderId folder) {
  if (drag_.highlighted == folder)
    return;
  const auto paint = [this](FolderId id, bool highlighted) {
    const auto record = folder_records_.find(id);
    if (record == folder_records_.end() || !record->second.row ||
        record->second.row->folder != id)
      return;
    // A folder that takes the drop fills with the primary colour.
    record->second.row->background.Background(
        !highlighted ? context_.brushes.transparent
        : context_.brushes.high_contrast()
            ? context_.brushes.active
            : context_.brushes.For(folder_theme_.accent));
  };
  paint(drag_.highlighted, false);
  drag_.highlighted = folder;
  paint(folder, true);
}

void TabList::ShowDragTile(bool tile) {
  auto size = favorites_.CellSize();
  if (size.x <= 0)
    size.x = size.y;
  drag_visuals_->ShowTile(tile, size.x, size.y);
}

void TabList::EndDrag(bool dropped) {
  const bool dragging = drag_.phase == DragPhase::kDragging;
  if (dragging) {
    SetDragCursor(DropTarget::Kind::kNone);
    HighlightFolder({});
    if (drag_visuals_)
      drag_visuals_->End();
    favorites_.EndDrag(dropped &&
                       drag_.target.kind == DropTarget::Kind::kEssentials);
  }
  drag_ = {};
  drag_slots_.clear();
  drag_slots_dirty_ = true;
  if (dragging) {
    if (clear_library_drop)
      clear_library_drop();
    tabs_.ReleasePointerCaptures();
    context_.hover_changed();
  }
}

void TabList::CancelDrag() noexcept {
  if (drag_.phase == DragPhase::kIdle)
    return;
  const bool dragging = drag_.phase == DragPhase::kDragging;
  try {
    EndDrag(false);
    return;
  } catch (...) {
    platform::WriteDefaultLog(LogLevel::kError, "Tab drag did not end cleanly");
  }
  // EndDrag stopped partway. Leave no drag state, image or capture behind.
  drag_ = {};
  drag_slots_.clear();
  drag_slots_dirty_ = true;
  if (!dragging)
    return;
  try {
    if (drag_visuals_)
      drag_visuals_->End();
  } catch (...) {
  }
  try {
    favorites_.EndDrag(false);
  } catch (...) {
  }
  try {
    tabs_.ReleasePointerCaptures();
  } catch (...) {
  }
  try {
    SetDragCursor(DropTarget::Kind::kNone);
  } catch (...) {
  }
}

TabDropSection TabList::StripSectionAt(std::size_t index) const {
  return index < essentials_end_ ? TabDropSection::kEssentials
         : index < pinned_end_   ? TabDropSection::kPinned
                                 : TabDropSection::kRegular;
}

TabDropSection TabList::SectionAt(std::size_t position) const {
  if (horizontal_) {
    // Between two of the top bar's sections, a drop stays in the dragged
    // tab's own section, so it can reach either end; otherwise it joins the
    // next section.
    const auto after = StripSectionAt(position);
    if (position == 0)
      return after;
    const auto before = StripSectionAt(position - 1);
    if (before == after)
      return before;
    const auto origin = records_.find(drag_.tab);
    const auto index = origin != records_.end()
                           ? DisplayedIndex(origin->second.item)
                           : std::nullopt;
    return index && StripSectionAt(*index) == before ? before : after;
  }
  const auto today = DisplayedIndex(today_header_);
  return !today || position <= *today ? TabDropSection::kPinned
                                      : TabDropSection::kRegular;
}

std::pair<TabId, TabId> TabList::NeighboursAt(std::size_t position) const {
  // Neighbours come from the drop's own part of the list: folders, pinned
  // tabs below the Pinned header, or unpinned tabs below Today.
  std::size_t begin = 0;
  std::size_t end = displayed_.size();
  if (horizontal_) {
    switch (SectionAt(position)) {
      case TabDropSection::kEssentials:
        end = essentials_end_;
        break;
      case TabDropSection::kPinned:
        begin = essentials_end_;
        end = pinned_end_;
        break;
      default:
        begin = pinned_end_;
        break;
    }
  } else {
    const auto today = DisplayedIndex(today_header_);
    const auto pinned = DisplayedIndex(pinned_header_);
    if (today && position > *today) {
      begin = *today + 1;
    } else {
      if (today)
        end = *today;
      if (pinned && position > *pinned)
        begin = *pinned + 1;
      else if (pinned)
        end = *pinned;
    }
  }
  // A pane dragged out of its split leaves that split's other members in
  // place, so the split row still bounds the drop: by its last surviving
  // member before the drop and its first one after it.
  const auto neighbour = [this](std::size_t i, bool last) -> TabId {
    const auto tab = TabOf(displayed_[i]);
    if (!tab || tab != drag_.tab)
      return tab;
    if (!drag_.pane || !drag_.row || !drag_.row->split)
      return {};
    const SplitPaneChrome* found = nullptr;
    const auto& split = *drag_.row->split;
    for (std::size_t p = 0; p < std::min(split.count, split.panes.size());
         ++p) {
      const auto* pane = split.panes[p].get();
      if (!pane || !pane->id || pane->id == drag_.pane)
        continue;
      if (!found ||
          (last ? pane->index > found->index : pane->index < found->index))
        found = pane;
    }
    return found ? found->id : TabId{};
  };
  TabId previous, next;
  for (auto i = std::min(position, end); !previous && i > begin;)
    previous = neighbour(--i, true);
  for (auto i = std::max(position, begin); !next && i < end; ++i)
    next = neighbour(i, false);
  return {previous, next};
}

std::size_t TabList::FolderOrderAt(std::size_t position,
                                   FolderId parent) const {
  std::size_t order = 0;
  for (std::size_t i = 0; i < std::min(position, displayed_.size()); ++i) {
    const auto folder = FolderOf(displayed_[i]);
    if (!folder || folder == drag_.folder)
      continue;
    if (const auto value = context_.delegate.OnFolderRequested(folder);
        value && value->parent == parent)
      ++order;
  }
  return order;
}

std::optional<std::size_t> TabList::DisplayedIndex(
    const IInspectable& item) const {
  for (std::size_t i = 0; i < displayed_.size(); ++i)
    if (SameItem(displayed_[i], item))
      return i;
  return std::nullopt;
}

}  // namespace kr::win
