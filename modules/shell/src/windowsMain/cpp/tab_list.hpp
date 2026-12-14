#pragma once

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "container_marker.hpp"
#include "favorites_grid.hpp"
#include "folder_icon.hpp"
#include "krypton/ui/layout/horizontal_layout.hpp"
#include "krypton/ui/model/tab_drop.hpp"
#include "krypton/ui/presentation/folder_menu.hpp"
#include "tab_drag_visuals.hpp"
#include "tab_hover_card.hpp"
#include "view_context.hpp"
#include "workspace_icon_picker.hpp"

namespace kr::win {
class LiveFolderEditor;
struct TabRowData {
  std::string title;
  std::string url;
  winrt::hstring native_title;
  bool title_dirty = true;
  ImageId favicon;
  bool active = false;
  bool audible = false;
  bool agent_working = false;
  bool muted = false;
  bool crashed = false;
  bool attention = false;
  bool essential = false;
  bool sleeping = false;
  bool away_from_pin = false;
};

// Clear button at the end of the separator above unpinned tabs. Its
// row draws the separator itself, under the button until the list is hovered.
struct ClearTabsButton {
  controls::Grid root{nullptr};
  controls::Border line{nullptr};
  controls::Button control{nullptr};
  controls::StackPanel content{nullptr};
  controls::TextBlock label{nullptr};
  xaml::FrameworkElement icon{nullptr};
  controls::Button::Click_revoker click;
  xaml::UIElement::PointerEntered_revoker entered;
  xaml::UIElement::PointerExited_revoker exited;
  xaml::UIElement::GotFocus_revoker focused;
  xaml::UIElement::LostFocus_revoker blurred;
  bool hovered = false;
  bool has_focus = false;
};

struct SplitPaneChrome {
  ~SplitPaneChrome();
  TabId id;
  controls::Grid root{nullptr};
  controls::Button select{nullptr};
  controls::Grid content{nullptr};
  controls::Grid icon{nullptr};
  controls::Image image{nullptr};
  controls::PathIcon glyph{nullptr};
  controls::TextBlock title{nullptr};
  std::unique_ptr<NativeButton> close;
  std::string title_text;
  std::size_t index = kMaxSplitMembers;
  std::size_t total = 0;
  controls::Border separator{nullptr};
  ContainerMarker container_marker;
  controls::Button::Click_revoker selected;
  xaml::UIElement::PointerEntered_revoker entered;
  xaml::UIElement::PointerExited_revoker exited;
  xaml::UIElement::RightTapped_revoker context;
  xaml::Input::PointerEventHandler pressed{nullptr};
  xaml::Input::PointerEventHandler released{nullptr};
  xaml::UIElement::PointerCaptureLost_revoker capture_lost;
  xaml::UIElement::PointerCanceled_revoker canceled;
  xaml::FrameworkElement::SizeChanged_revoker sized;
};

struct SplitRowChrome {
  controls::Grid root{nullptr};
  std::array<std::unique_ptr<SplitPaneChrome>, kMaxSplitMembers> panes;
  std::size_t count = 0;
};

// The top bar groups Essentials, each folder and the loose pinned tabs in
// containers; the remaining tabs follow without one.
enum class StripGroup : std::uint8_t { kNone, kEssentials, kFolder, kPinned };
struct StripSlot {
  StripGroup group = StripGroup::kNone;
  bool first = false, last = false;
  friend bool operator==(const StripSlot&, const StripSlot&) = default;
};

struct TabRow {
  TabId id;
  FolderId folder;
  FolderId editing_folder;
  bool folder_collapsed = false;
  unsigned folder_live_kind = 0;
  bool folder_sign_in_required = false;
  std::string folder_live_status;
  std::size_t depth = 0;
  controls::MenuFlyout folder_menu{nullptr};
  controls::Primitives::FlyoutBase::Opened_revoker folder_menu_opened;
  controls::Primitives::FlyoutBase::Closed_revoker folder_menu_closed;
  std::vector<controls::MenuFlyoutItem::Click_revoker> folder_clicks;
  controls::Flyout rename_flyout{nullptr};
  controls::Primitives::FlyoutBase::Closed_revoker rename_closed;
  controls::TextBox rename_input{nullptr};
  std::unique_ptr<WorkspaceIconPicker> rename_picker;
  controls::Button rename_save{nullptr};
  controls::Button::Click_revoker rename_click;
  TabRowData data;
  controls::ListViewItem container{nullptr};
  bool horizontal_hit_target = false;
  bool dimmed = false;
  controls::Grid hit_target{nullptr};
  controls::Border background{nullptr};
  ContainerMarker container_marker;
  controls::Border divider{nullptr};
  // Top bar: the row's part of its container's fill, and the attached active
  // tab's shape with its concave lower corners.
  controls::Border group_fill{nullptr};
  controls::Border shape{nullptr};
  std::array<xaml::Shapes::Path, 2> flares{nullptr, nullptr};
  StripSlot slot;
  controls::Grid grid{nullptr};
  controls::TextBlock title{nullptr};
  controls::PathIcon glyph{nullptr};
  controls::PathIcon status{nullptr};
  controls::PathIcon agent_working{nullptr};
  controls::Image image{nullptr};
  std::unique_ptr<TabHoverCard> preview;
  std::unique_ptr<SplitRowChrome> split;
  std::unique_ptr<FolderIcon> folder_icon;
  // The content the row's columns are configured for.
  TabRowContent content;
  bool configured = false;
  bool hovered = false;
  bool active = false;
  xaml::UIElement::PointerEntered_revoker entered;
  xaml::UIElement::PointerExited_revoker exited;
  NativeButton close;
  NativeButton audio;
  std::unique_ptr<EssentialAudioBadge> essential_audio;
  winrt::hstring audio_text;
  xaml::UIElement::Tapped_revoker audio_tapped;
  xaml::UIElement::Tapped_revoker tapped;
  xaml::UIElement::DoubleTapped_revoker double_tapped;
  controls::Button pinned_reset{nullptr};
  controls::Button::Click_revoker pinned_reset_clicked;
  xaml::UIElement::RightTapped_revoker context;
  xaml::UIElement::ContextRequested_revoker keyboard_context;
  xaml::UIElement::PointerPressed_revoker pressed;
  xaml::UIElement::PointerReleased_revoker released;
  xaml::UIElement::PointerCaptureLost_revoker capture_lost;
  xaml::UIElement::PointerCanceled_revoker canceled;
  TabId middle_target;
  std::uint32_t middle_pointer = 0;
  // Created when the row first shows the separator above unpinned tabs.
  std::unique_ptr<ClearTabsButton> clear;
  bool today_header = false;
};

struct TabRecord {
  TabId id;
  SplitGroupId group;
  StripSlot slot;
  std::size_t depth = 0;
  std::uint64_t seen = 0;
  TabRow* row = nullptr;
  IInspectable item{nullptr};
};

struct FolderRecord {
  FolderId id;
  StripSlot slot;
  // The top bar's chip: the measured width of its name and chevron.
  winrt::hstring chip_title;
  float chip_width = 0;
  bool contains_active = false;
  std::size_t depth = 0;
  std::uint64_t seen = 0;
  TabRow* row = nullptr;
  IInspectable item{nullptr};
};

class TabList {
 public:
  TabList(ViewContext& context, bool& anchors_dirty);
  ~TabList();
  void Render(const ShellViewModel& vm);
  void RenderLibraryRows(const ShellViewModel& parent,
                         SpaceId space,
                         std::span<const FolderRowVm> folders,
                         std::span<const TabItemVm> pinned,
                         std::span<const TabItemVm> tabs);
  [[nodiscard]] std::size_t LibraryDropIndex(
      Point point,
      std::span<const LibrarySpaceRowVm> rows,
      std::size_t end);
  void ClearLibraryInsertion();
  [[nodiscard]] bool ContainsLibraryTab(TabId tab) const;
  [[nodiscard]] bool ContainsLibraryFolder(FolderId folder) const;
  [[nodiscard]] std::pair<bool, bool> LibraryScrollEdges();
  std::move_only_function<bool(TabId, Point, bool)> library_drop;
  Task clear_library_drop, library_scrolled;
  void UpdateContainerMarkers(const ContainerState& containers,
                              bool theme_changed);
  void SetIconOnly(bool icons, bool narrow);
  void SetDockedFrame(bool sidebar_on_right, float outset, float row_inset);
  void SetHorizontal(bool horizontal);
  // Whether the active tab reaches the strip's bottom edge: where the strip
  // borders the navigation row or the page (Classic and Dynamic).
  void SetAttachedActive(TabLayout layout);
  void SetHorizontalExtentChanged(
      std::move_only_function<void(float)> changed) {
    horizontal_extent_changed_ = std::move(changed);
  }
  void DismissHover(std::uint32_t request = 0);
  void CancelPointerInteraction(bool cancel_rename = true);
  void ResetPointerState();
  void RefreshPointerHover();
  void SetText(UiTextView text);
  [[nodiscard]] bool ShowTabRenameEditor(TabId tab,
                                         TabId anchor,
                                         std::string_view title);
  [[nodiscard]] bool ShowInlineFolderRenameEditor(FolderId folder);
  void CloseTabRenameEditor(bool return_focus = true) noexcept;
  [[nodiscard]] std::optional<std::uint64_t> InlineRenameSession()
      const noexcept {
    return inline_rename_host_ ? std::optional(rename_session_) : std::nullopt;
  }
  [[nodiscard]] bool TabRenameOwnsInput() const noexcept {
    return rename_open_;
  }
  [[nodiscard]] bool FocusNative(TabId target);
  [[nodiscard]] bool IsPreviewOpen() const;
  [[nodiscard]] controls::MenuFlyout OpenFolderMenu() const;
  // A sidebar drag holds the pointer (tab_list_drag.cpp).
  [[nodiscard]] bool IsDragging() const noexcept {
    return drag_.phase == DragPhase::kDragging;
  }
  // Ends any drag without dropping. Never throws: it runs from the pointer
  // handlers' catch blocks, where a second exception would reach XAML.
  void CancelDrag() noexcept;
  void AppendAnchors(std::vector<Anchor>& anchors, const ShellLayout& layout);
  void SetNewTabButton(const xaml::FrameworkElement& button);
  void CancelRenameGesture() noexcept;
  void CancelArmedRename() noexcept;
  [[nodiscard]] const controls::ListView& Root() const noexcept {
    return tabs_;
  }

 private:
  [[nodiscard]] xaml::FrameworkElement TabRenameAnchor(TabId tab) const;
  void EnsureTabRenameEditor();
  void EnsureInlineTabRenameEditor();
  [[nodiscard]] bool ShowInlineRename(TabRow& row,
                                      const winrt::hstring& title,
                                      const winrt::hstring& accessible_name);
  void SubmitTabRename(std::string_view title);
  void SubmitFolderRename(std::string_view title);
  void BuildTabs();
  void ActivateRow(TabId id, bool split_pane = false);
  void SetHovered(TabRow& row, bool hovered);
  void LayoutHorizontalRows();
  void SizeHorizontalRow(TabRow& row);
  [[nodiscard]] xaml::Thickness VerticalRowMargin() const;
  void AssignStripSlots();
  void EnsureFlares(TabRow& row);
  [[nodiscard]] bool Attached(const TabRow& row) const noexcept {
    return horizontal_ && attachment_layout_ != TabLayout::kVertical &&
           row.id && row.data.active &&
           (attachment_layout_ != TabLayout::kCompact || !row.data.essential);
  }
  [[nodiscard]] float FolderChipWidth(const winrt::hstring& title);
  [[nodiscard]] winrt::hstring FolderTitle(FolderId id) const;
  [[nodiscard]] TabDropSection StripSectionAt(std::size_t index) const;
  void ApplyRowContent(TabRow& row);
  void UpdatePinnedReset(TabRow& row, bool visible);
  void UpdateSplitRow(TabRow& row, bool animate = false);
  std::unique_ptr<SplitPaneChrome> MakeSplitPane(TabRow& row, TabId id);
  void UpdateSplitPaneLayout(const TabRow& row, SplitPaneChrome& pane);
  void SetSplitPaneContainerMarker(SplitPaneChrome& pane);
  void PaintSplitRow(TabRow& row, bool animate);
  void HideSplitRow(TabRow& row);
  void RefreshSplitHover(TabRow& row, bool hovered);
  void CloseSplitPaneWithPointer(TabId tab);
  [[nodiscard]] TabId TabOf(const IInspectable& item) const;
  void CloseWithPointer(const TabRow& row);
  void SetHoverWidth(float width);
  std::unique_ptr<TabRow> CreateTabRow(const controls::ListViewItem& container,
                                       const controls::Border& background,
                                       const controls::Grid& hit_target);
  void UpdateSleepingTint(TabRow& row);
  bool gray_sleeping_tabs_ = false;
  void UpdateTabRow(TabRecord& record, bool animate_background = true);
  [[nodiscard]] static bool UpdateTabRecord(TabRecord& record,
                                            const TabItemVm& tab);
  void ReconcileTabs(const ShellViewModel& vm);
  void StyleLibraryDivider(TabRow& row);
  void UpdateActiveTab(const ShellViewModel& vm);
  // Sidebar drags (tab_list_drag.cpp). Tabs, folders and Essentials move with
  // the pointer captured by the list rather than through system drag and
  // drop, whose modal session the browser's input routing cannot follow.
  enum class DragPhase : std::uint8_t { kIdle, kPressed, kDragging };
  enum class DragSource : std::uint8_t { kTab, kEssential, kFolder };
  struct DropTarget {
    enum class Kind : std::uint8_t {
      kNone,
      kList,        // between rows, before displayed_[position]
      kEssentials,  // the Essentials grid's `slot`
      kFolder,      // into `folder`
      kSplit,
      kSplitBlocked,
    };
    Kind kind = Kind::kNone;
    std::size_t position = 0;
    std::size_t slot = 0;
    FolderId folder;
    std::size_t depth = 0;
    TabId pane;
    Rect split_bounds;
    friend bool operator==(const DropTarget&, const DropTarget&) = default;
  };
  // A realized row along the list's axis, in ItemsPanelRoot coordinates.
  struct DragSlot {
    std::size_t index = 0;
    float start = 0, end = 0;
    Rect bounds;
    struct Pane {
      TabId id;
      Rect bounds;
    };
    std::array<Pane, kMaxSplitMembers> panes{};
  };
  struct DragState {
    DragPhase phase = DragPhase::kIdle;
    DragSource source = DragSource::kTab;
    TabId tab;
    TabId pane;
    FolderId folder;
    std::uint32_t pointer = 0;
    Point origin;  // in tabs_
    xaml::FrameworkElement element{nullptr};
    TabRow* row = nullptr;
    DropTarget target;
    FolderId highlighted;
  };
  void InstallDrag();
  void RemoveDrag() noexcept;
  void OnDragPressed(const xaml::Input::PointerRoutedEventArgs& args);
  void OnDragMoved(const xaml::Input::PointerRoutedEventArgs& args);
  void OnDragReleased(const xaml::Input::PointerRoutedEventArgs& args);
  [[nodiscard]] bool BeginDrag(const xaml::Input::PointerRoutedEventArgs& args);
  void UpdateDrag(const xaml::Input::PointerRoutedEventArgs& args);
  [[nodiscard]] Point LibraryDragPoint(
      const xaml::Input::PointerRoutedEventArgs& args) const;
  void ScrollForDrag(Point pointer);
  void MeasureDragSlots();
  [[nodiscard]] DropTarget ListTarget(Point point);
  [[nodiscard]] bool AcceptsFolderDrop(FolderId target) const;
  // `refresh` re-places the line after the realized rows were measured.
  void ShowDropTarget(const DropTarget& target, bool refresh);
  [[nodiscard]] Color IndicatorColor() const;
  void WatchScroll();
  void HighlightFolder(FolderId folder);
  void ShowDragTile(bool tile);
  // The split cursor while `kind` is a split target, the inherited one
  // otherwise.
  void SetDragCursor(DropTarget::Kind kind);
  void EndDrag(bool dropped);
  [[nodiscard]] DropTarget DragTarget(
      const xaml::Input::PointerRoutedEventArgs& args);
  [[nodiscard]] TabDropSection SectionAt(std::size_t position) const;
  [[nodiscard]] std::pair<TabId, TabId> NeighboursAt(
      std::size_t position) const;
  [[nodiscard]] std::size_t FolderOrderAt(std::size_t position,
                                          FolderId parent) const;
  [[nodiscard]] std::optional<std::size_t> DisplayedIndex(
      const IInspectable& item) const;
  void UpdateFolderRow(FolderRecord& record);
  void ShowFolderMenu(TabRow& row);
  void RenameFolder(TabRow& row);
  void ShowClear(TabRow& row, bool today_header);
  // Removes the sidebar's New tab button from whichever row holds it.
  void UpdateClear(TabRow& row);
  void UpdateClears();
  void SetListHovered(bool hovered);
  static bool SameItem(const IInspectable& a, const IInspectable& b);
  static controls::ScrollViewer FindScrollViewer(
      const xaml::DependencyObject& parent);
  media::ImageSource Bitmap(ImageId id) {
    return context_.images.Prepare(context_.delegate.OnImageRequested(id));
  }
  ViewContext& context_;
  bool& anchors_dirty_;
  FavoritesGrid favorites_;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  controls::ListView tabs_;
  controls::ScrollViewer tab_scroll_{nullptr};
  controls::ScrollViewer::ViewChanged_revoker tab_scrolled_;
  foundation::Collections::IObservableVector<IInspectable> items_{nullptr};
  // Off-screen records retain only stable collection keys and row links.
  std::unordered_map<TabId, TabRecord> records_;
  controls::ControlTemplate split_pane_template_{nullptr};
  struct SplitListItem {
    IInspectable item{nullptr};
    std::uint64_t seen = 0;
  };
  std::unordered_map<SplitGroupId, SplitListItem> split_items_;
  std::unordered_map<void*, TabId> split_representatives_;
  std::unordered_map<FolderId, FolderRecord> folder_records_;
  ThemeVm folder_theme_;
  std::array<winrt::hstring, kFolderTextKeys.size()> folder_text_{};
  std::vector<std::pair<SpaceId, winrt::hstring>> folder_workspaces_;
  std::array<controls::ItemsPanelTemplate, 2> panels_{nullptr, nullptr};
  bool records_prepared_ = false;
  std::unordered_map<void*, std::unique_ptr<TabRow>> rows_;
  void SetContainerMarker(TabRow& row);
  void PlaceContainerMarker(TabRow& row);
  bool container_markers_high_contrast_ = false;
  bool library_rows_ = false;
  RowHeight row_height_ = RowHeight::kRegular;
  SpaceId library_space_;
  void QueueLibraryReposition();
  struct LibraryPosition {
    TabId tab;
    FolderId folder;
    double y;
  };
  std::vector<LibraryPosition> library_positions_;
  xaml::FrameworkElement::LayoutUpdated_revoker library_layout_;
  winrt::Microsoft::UI::Composition::Vector3KeyFrameAnimation
      library_reposition_{nullptr};
  Rect library_drag_origin_;
  std::vector<IInspectable> desired_, displayed_;
  IInspectable favorites_header_ =
      winrt::box_value(winrt::hstring(L"Favorites"));
  IInspectable pinned_header_ = winrt::box_value(winrt::hstring(L"Pinned"));
  controls::ListViewItem new_tab_item_{nullptr};
  xaml::UIElement::RightTapped_revoker new_tab_context_;
  winrt::weak_ref<controls::MenuFlyout> active_folder_menu_;
  FolderId rename_folder_;
  enum class RenamePressPhase { kPressed, kArmed, kReleased };
  struct RenamePress {
    TabId tab;
    std::uint32_t pointer = 0;
    Point origin;
    RenamePressPhase phase = RenamePressPhase::kPressed;
  };
  RenamePress rename_press_;
  IInspectable today_header_ = winrt::box_value(winrt::hstring(L"Today"));
  std::uint64_t generation_ = 0;
  bool images_dirty_ = false;
  bool icon_only_ = false;
  bool page_on_left_ = false;
  float page_row_inset_ = -1;
  bool narrow_rail_ = false;
  bool horizontal_ = false;
  TabLayout attachment_layout_ = TabLayout::kVertical;
  // The top bar's items in desired_ order (horizontal only), and where its
  // Essentials, folders and pinned tabs end.
  struct StripItem {
    StripSlot slot;
    TabId tab;
    FolderId folder;
    std::size_t depth = 0;
    bool essential = false;
  };
  std::vector<StripItem> strip_items_;
  std::size_t essentials_end_ = 0, folders_end_ = 0, pinned_end_ = 0;
  controls::TextBlock chip_measure_{nullptr};
  bool list_hovered_ = false;
  HorizontalTabWidths tab_widths_;
  std::move_only_function<void(float)> horizontal_extent_changed_;
  float hover_width_ = -1;
  // After a tab is closed with the pointer, the others keep their width until
  // the pointer leaves the list, so the next close button stays under it.
  std::optional<HorizontalTabWidths> held_widths_;
  bool today_idle_ = false;
  TabId scrolled_tab_;
  TabId active_tab_;
  bool rendered_ = false;
  TabPreviewMetrics preview_metrics_ =
      MeasureTabPreview(kTokens.tab_hover.width);
  winrt::hstring agent_working_text_ = NativeText(UiText::kAgentWorking);
  winrt::hstring close_text_ = NativeText(UiText::kCloseTab);
  winrt::hstring pane_position_text_ = NativeText(UiText::kSplitPanePosition);
  winrt::hstring pinned_reset_text_ = NativeText(UiText::kResetPinnedTab);
  winrt::hstring mute_text_ = NativeText(UiText::kMuteTab);
  winrt::hstring unmute_text_ = NativeText(UiText::kUnmuteTab);
  std::array<winrt::hstring, 6> picker_labels_;
  winrt::hstring clear_text_ = NativeText(UiText::kClearTabs);
  winrt::hstring clear_help_text_ = NativeText(UiText::kClearTabsHelp);
  xaml::UIElement::PointerEntered_revoker list_entered_;
  xaml::UIElement::PointerExited_revoker list_exited_;
  xaml::UIElement::RightTapped_revoker list_context_;
  xaml::FrameworkElement::SizeChanged_revoker sized_;
  controls::ListViewBase::ItemClick_revoker tab_click_;
  DragState drag_;
  std::vector<DragSlot> drag_slots_;
  bool drag_slots_dirty_ = true;
  std::unique_ptr<TabDragVisuals> drag_visuals_;
  winrt::Microsoft::UI::Input::InputCursor split_cursor_{nullptr},
      blocked_cursor_{nullptr};
  std::unique_ptr<LiveFolderEditor> live_folder_editor_;
  TabId rename_tab_, rename_anchor_;
  std::uint64_t rename_session_ = 0;
  bool rename_open_ = false;
  controls::Flyout rename_editor_{nullptr};
  controls::TextBox rename_title_{nullptr};
  controls::TextBox inline_rename_{nullptr};
  controls::Grid inline_rename_host_{nullptr};
  controls::TextBlock inline_rename_label_{nullptr};
  xaml::UIElement::LostFocus_revoker inline_rename_lost_focus_;
  xaml::UIElement::PreviewKeyDown_revoker inline_rename_key_;
  xaml::UIElement::RightTapped_revoker inline_rename_right_tap_;
  controls::TextBox::TextCompositionStarted_revoker inline_composition_started_;
  controls::TextBox::TextCompositionEnded_revoker inline_composition_ended_;
  bool inline_rename_composing_ = false;
  controls::TextBlock rename_error_{nullptr};
  controls::Button rename_save_{nullptr}, rename_reset_{nullptr};
  controls::Primitives::FlyoutBase::Opened_revoker rename_opened_;
  controls::Primitives::FlyoutBase::Closed_revoker rename_closed_;
  controls::Button::Click_revoker rename_saved_, rename_reset_clicked_;
  xaml::FrameworkElement::Unloaded_revoker rename_anchor_unloaded_;
  std::array<winrt::hstring, 4> rename_text_;
  xaml::Input::PointerEventHandler drag_pressed_{nullptr}, drag_moved_{nullptr},
      drag_released_{nullptr}, drag_lost_{nullptr};
  controls::ListViewBase::ContainerContentChanging_revoker containers_;
  foundation::TypedEventHandler<controls::ListViewBase,
                                controls::ContainerContentChangingEventArgs>
      realize_tab_{nullptr};
};

}  // namespace kr::win
